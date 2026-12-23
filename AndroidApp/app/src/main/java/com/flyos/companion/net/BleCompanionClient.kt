package com.flyos.companion.net

import android.annotation.SuppressLint
import android.bluetooth.*
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanFilter
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.ParcelUuid
import androidx.core.content.ContextCompat
import com.flyos.companion.data.ChatMessage
import com.flyos.companion.data.MediaInfo
import com.flyos.companion.data.WeatherData
import org.json.JSONArray
import org.json.JSONObject
import java.util.*
import java.util.concurrent.ConcurrentLinkedQueue

/**
 * BLE GATT dual-channel client for M5StopWatch.
 * Lets the phone & watch sync time, weather, messages, quick replies, battery, and
 * media controls outdoors without Wi-Fi or a hotspot!
 */
class BleCompanionClient(
    private val context: Context,
    private val onConnectedChange: (Boolean) -> Unit,
    private val onJsonLine: (JSONObject) -> Unit,
) {
    companion object {
        val SERVICE_UUID: UUID = UUID.fromString("6E400001-B5A3-F393-E0A9-E50E24DCCA9E")
        val RX_UUID: UUID = UUID.fromString("6E400002-B5A3-F393-E0A9-E50E24DCCA9E")
        val TX_UUID: UUID = UUID.fromString("6E400003-B5A3-F393-E0A9-E50E24DCCA9E")
        val CCCD_UUID: UUID = UUID.fromString("00002902-0000-1000-8000-00805F9B34FB")
    }

    private val mainHandler = Handler(Looper.getMainLooper())
    private var gatt: BluetoothGatt? = null
    private var rxChar: BluetoothGattCharacteristic? = null
    private var mtuPayload = 120
    private val writeQueue = ConcurrentLinkedQueue<ByteArray>()
    private var writing = false
    private val rxBuf = StringBuilder()

    @Volatile
    var isConnected: Boolean = false
        private set

    @Volatile
    private var scanning = false

    fun hasPermissions(): Boolean {
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            ContextCompat.checkSelfPermission(context, android.Manifest.permission.BLUETOOTH_SCAN) ==
                PackageManager.PERMISSION_GRANTED &&
                ContextCompat.checkSelfPermission(context, android.Manifest.permission.BLUETOOTH_CONNECT) ==
                PackageManager.PERMISSION_GRANTED
        } else {
            true
        }
    }

    @SuppressLint("MissingPermission")
    fun scanAndConnect() {
        if (!hasPermissions() || isConnected || scanning) return
        val mgr = context.getSystemService(Context.BLUETOOTH_SERVICE) as? BluetoothManager ?: return
        val adapter = mgr.adapter ?: return
        if (!adapter.isEnabled) return
        val scanner = adapter.bluetoothLeScanner ?: return

        scanning = true
        val filter = ScanFilter.Builder().setServiceUuid(ParcelUuid(SERVICE_UUID)).build()
        val settings = ScanSettings.Builder()
            .setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY)
            .build()

        runCatching {
            scanner.startScan(listOf(filter), settings, scanCallback)
            mainHandler.postDelayed({ stopScan() }, 10_000L)
        }.onFailure { scanning = false }
    }

    @SuppressLint("MissingPermission")
    fun stopScan() {
        if (!scanning) return
        scanning = false
        val mgr = context.getSystemService(Context.BLUETOOTH_SERVICE) as? BluetoothManager ?: return
        runCatching { mgr.adapter?.bluetoothLeScanner?.stopScan(scanCallback) }
    }

    @SuppressLint("MissingPermission")
    fun disconnect() {
        stopScan()
        runCatching { gatt?.disconnect() }
        runCatching { gatt?.close() }
        gatt = null
        rxChar = null
        writeQueue.clear()
        writing = false
        if (isConnected) {
            isConnected = false
            onConnectedChange(false)
        }
    }

    private val scanCallback = object : ScanCallback() {
        @SuppressLint("MissingPermission")
        override fun onScanResult(callbackType: Int, result: ScanResult) {
            val device = result.device ?: return
            stopScan()
            gatt = device.connectGatt(context, false, gattCallback, BluetoothDevice.TRANSPORT_LE)
        }

        override fun onScanFailed(errorCode: Int) {
            scanning = false
        }
    }

    private val gattCallback = object : BluetoothGattCallback() {
        @SuppressLint("MissingPermission")
        override fun onConnectionStateChange(g: BluetoothGatt, status: Int, newState: Int) {
            if (newState == BluetoothProfile.STATE_CONNECTED) {
                runCatching { g.requestMtu(247) }
                mainHandler.postDelayed({ runCatching { g.discoverServices() } }, 350L)
            } else if (newState == BluetoothProfile.STATE_DISCONNECTED) {
                isConnected = false
                rxChar = null
                writeQueue.clear()
                writing = false
                onConnectedChange(false)
                runCatching { g.close() }
                if (gatt === g) gatt = null
            }
        }

        override fun onMtuChanged(g: BluetoothGatt, mtu: Int, status: Int) {
            if (status == BluetoothGatt.GATT_SUCCESS) {
                mtuPayload = (mtu - 5).coerceIn(20, 220)
            }
        }

        @SuppressLint("MissingPermission")
        override fun onServicesDiscovered(g: BluetoothGatt, status: Int) {
            if (status != BluetoothGatt.GATT_SUCCESS) return
            val svc = g.getService(SERVICE_UUID) ?: return
            rxChar = svc.getCharacteristic(RX_UUID)
            val tx = svc.getCharacteristic(TX_UUID)
            if (tx != null) {
                g.setCharacteristicNotification(tx, true)
                tx.getDescriptor(CCCD_UUID)?.let { desc ->
                    @Suppress("DEPRECATION")
                    desc.value = BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE
                    @Suppress("DEPRECATION")
                    g.writeDescriptor(desc)
                }
            }
            if (rxChar != null) {
                isConnected = true
                onConnectedChange(true)
                sendPing()
            }
        }

        @Deprecated("Deprecated in Java")
        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic) {
            @Suppress("DEPRECATION")
            val bytes = c.value ?: return
            handleRxChunk(bytes)
        }

        override fun onCharacteristicWrite(g: BluetoothGatt, c: BluetoothGattCharacteristic, status: Int) {
            writing = false
            flushNextWrite()
        }
    }

    private fun handleRxChunk(bytes: ByteArray) {
        val text = String(bytes, Charsets.UTF_8)
        synchronized(rxBuf) {
            for (ch in text) {
                if (ch == '\n') {
                    val line = rxBuf.toString().trim()
                    rxBuf.setLength(0)
                    if (line.startsWith("{")) {
                        runCatching { JSONObject(line) }.getOrNull()?.let { onJsonLine(it) }
                    }
                } else {
                    rxBuf.append(ch)
                }
            }
        }
    }

    fun sendJson(obj: JSONObject): Boolean {
        if (!isConnected || rxChar == null || gatt == null) return false
        val bytes = (obj.toString() + "\n").toByteArray(Charsets.UTF_8)
        var off = 0
        while (off < bytes.size) {
            val end = (off + mtuPayload).coerceAtMost(bytes.size)
            writeQueue.add(bytes.copyOfRange(off, end))
            off = end
        }
        flushNextWrite()
        return true
    }

    @SuppressLint("MissingPermission")
    private fun flushNextWrite() {
        val g = gatt ?: return
        val ch = rxChar ?: return
        if (writing) return
        val chunk = writeQueue.poll() ?: return
        writing = true
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            val rc = g.writeCharacteristic(ch, chunk, BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE)
            if (rc != BluetoothStatusCodes.SUCCESS) {
                writing = false
            } else {
                // WRITE_TYPE_NO_RESPONSE may not always trigger callback immediately on all stacks
                mainHandler.postDelayed({
                    if (writing) {
                        writing = false
                        flushNextWrite()
                    }
                }, 25L)
            }
        } else {
            @Suppress("DEPRECATION")
            ch.writeType = BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE
            @Suppress("DEPRECATION")
            ch.value = chunk
            @Suppress("DEPRECATION")
            if (!g.writeCharacteristic(ch)) writing = false
        }
    }

    fun sendPing() = sendJson(JSONObject().put("op", "ping"))

    fun sendTime() {
        val tz = TimeZone.getDefault()
        val nowMs = System.currentTimeMillis()
        sendJson(
            JSONObject()
                .put("op", "time")
                .put("epoch", nowMs / 1000L)
                .put("tzOffsetSec", tz.getOffset(nowMs) / 1000)
        )
    }

    fun sendPhoneStatus(battery: Int, charging: Boolean) {
        sendJson(
            JSONObject()
                .put("op", "phone")
                .put("battery", battery)
                .put("charging", charging)
                .put("name", "${Build.MANUFACTURER} ${Build.MODEL}".trim())
        )
    }

    fun sendWeather(w: WeatherData) {
        val fc = JSONArray()
        w.forecast.take(3).forEach {
            fc.put(
                JSONObject()
                    .put("day", it.dayLabel)
                    .put("code", it.code)
                    .put("high", it.high)
                    .put("low", it.low)
            )
        }
        val topWarn = w.primaryWarning
        sendJson(
            JSONObject()
                .put("op", "weather")
                .put("city", w.city)
                .put("cond", w.conditionText)
                .put("code", w.code)
                .put("temp", w.temp)
                .put("feels", w.feelsLike)
                .put("high", w.high)
                .put("low", w.low)
                .put("humidity", w.humidity)
                .put("wind", w.windKmh)
                .put("aqi", w.aqi)
                .put("source", w.source)
                .put("warnCode", topWarn?.code ?: "")
                .put("warnText", topWarn?.name?.take(16) ?: "")
                .put("warnLevel", topWarn?.level ?: 0)
                .put("warnCount", w.warnings.size)
                .put("forecast", fc)
        )
    }

    fun sendMessage(msg: ChatMessage) {
        sendJson(
            JSONObject()
                .put("op", "msg")
                .put("id", msg.id)
                .put("app", msg.app)
                .put("sender", msg.sender)
                .put("text", msg.text)
                .put("time", msg.time)
                .put("canReply", msg.canReply)
        )
    }

    fun sendMedia(m: MediaInfo) {
        sendJson(
            JSONObject()
                .put("op", "media")
                .put("title", m.title)
                .put("artist", m.artist)
                .put("playing", m.playing)
                .put("posSec", m.posSec)
                .put("durSec", m.durSec)
        )
    }

    fun sendSettings(brightness: Int? = null, volume: Int? = null, lang: Int? = null, findWatch: Boolean = false) {
        val o = JSONObject().put("op", "settings")
        brightness?.let { o.put("brightness", it) }
        volume?.let { o.put("volume", it) }
        lang?.let { o.put("lang", it) }
        if (findWatch) o.put("findWatch", true)
        sendJson(o)
    }
}
