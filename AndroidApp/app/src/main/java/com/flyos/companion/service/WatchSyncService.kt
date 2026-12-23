package com.flyos.companion.service

import android.annotation.SuppressLint
import android.app.*
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageManager
import android.location.LocationManager
import android.media.AudioAttributes
import android.media.Ringtone
import android.media.RingtoneManager
import android.os.*
import androidx.core.app.NotificationCompat
import androidx.core.content.ContextCompat
import com.flyos.companion.MainActivity
import com.flyos.companion.R
import com.flyos.companion.data.*
import com.flyos.companion.net.BleCompanionClient
import com.flyos.companion.net.PhoneMediaRepository
import com.flyos.companion.net.PhoneMediaServer
import com.flyos.companion.net.WatchApiClient
import com.flyos.companion.net.WeatherRepository
import kotlinx.coroutines.*
import java.text.SimpleDateFormat
import java.util.*
import java.util.concurrent.ConcurrentLinkedQueue

class WatchSyncService : Service() {

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private var lastAckSeq = 0L
    private var lastWeatherPushMs = 0L
    private var lastTimeSyncMs = 0L
    private var lastPhonePushMs = 0L
    private var lastMediaPushMs = 0L
    private var lastMediaKey = ""
    private var lastLibraryPushMs = 0L
    private var mediaServer: PhoneMediaServer? = null
    private var bleClient: BleCompanionClient? = null
    private var mdnsStop: (() -> Unit)? = null

    companion object {
        private const val CHANNEL_ID = "flywatch_sync"
        private const val NOTIF_ID = 1001
        private val outgoingMessages = ConcurrentLinkedQueue<ChatMessage>()
        private var ringtone: Ringtone? = null
        @Volatile
        var activeBle: BleCompanionClient? = null
            private set

        fun start(context: Context) {
            val intent = Intent(context, WatchSyncService::class.java)
            ContextCompat.startForegroundService(context, intent)
        }

        fun connectBleNow() {
            activeBle?.scanAndConnect()
        }

        fun enqueueOutgoingMessage(context: Context, msg: ChatMessage) {
            outgoingMessages.add(msg)
            start(context)
        }

        fun stopFindPhoneRing(context: Context) {
            runCatching { ringtone?.stop() }
            ringtone = null
            val v = context.getSystemService(Context.VIBRATOR_SERVICE) as? Vibrator
            v?.cancel()
            CompanionStore.setFindPhoneAlert(false)
        }

        fun readPhoneBattery(context: Context): Pair<Int, Boolean> {
            val intent = context.registerReceiver(null, IntentFilter(Intent.ACTION_BATTERY_CHANGED))
                ?: return 0 to false
            val level = intent.getIntExtra(BatteryManager.EXTRA_LEVEL, -1)
            val scale = intent.getIntExtra(BatteryManager.EXTRA_SCALE, 100).coerceAtLeast(1)
            val status = intent.getIntExtra(BatteryManager.EXTRA_STATUS, -1)
            val charging = status == BatteryManager.BATTERY_STATUS_CHARGING ||
                status == BatteryManager.BATTERY_STATUS_FULL
            return ((level * 100) / scale).coerceIn(0, 100) to charging
        }
    }

    override fun onCreate() {
        super.onCreate()
        CompanionStore.init(this)
        createChannel()
        startForeground(NOTIF_ID, buildNotification("正在同步…"))
        mediaServer = PhoneMediaServer(this, 8766).also { it.start() }
        bleClient = BleCompanionClient(
            context = this,
            onConnectedChange = { connected ->
                if (connected) {
                    CompanionStore.setError(null)
                    updateNotif("已连接 M5StopWatch (蓝牙 BLE)")
                    scope.launch {
                        bleClient?.sendTime()
                        val (bat, chg) = readPhoneBattery(this@WatchSyncService)
                        bleClient?.sendPhoneStatus(bat, chg)
                        val w = CompanionStore.weather.value
                        if (w.valid) bleClient?.sendWeather(w)
                    }
                }
            },
            onJsonLine = { json ->
                scope.launch {
                    val op = json.optString("op")
                    if (op == "status") {
                        val cur = CompanionStore.status.value
                        CompanionStore.updateStatus(
                            cur.copy(
                                online = true,
                                transport = "BLE",
                                battery = json.optInt("battery", cur.battery),
                                charging = json.optBoolean("charging", cur.charging),
                                brightness = json.optInt("brightness", cur.brightness),
                                volume = json.optInt("volume", cur.volume),
                                lang = json.optInt("lang", cur.lang),
                                lastSeenMs = System.currentTimeMillis(),
                            )
                        )
                        val ip = json.optString("wifiIp")
                        if (ip.isNotBlank() && ip != "0.0.0.0") {
                            val p = CompanionStore.pairing.value
                            if (!p.paired || p.watchIp != ip) {
                                CompanionStore.savePairing(p.copy(paired = true, watchIp = ip, deviceId = json.optString("deviceId", p.deviceId)))
                            }
                        }
                    } else if (op == "event") {
                        val ev = WatchEvent(
                            seq = json.optLong("seq"),
                            type = json.optString("type"),
                            msgId = json.optLong("msgId"),
                            cmd = json.optString("cmd"),
                            text = json.optString("text"),
                        )
                        handleWatchEvent(CompanionStore.pairing.value, ev, mutableListOf())
                    }
                }
            },
        ).also { activeBle = it }
        startSyncLoop()
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        return START_STICKY
    }

    override fun onDestroy() {
        bleClient?.disconnect()
        activeBle = null
        mediaServer?.stop()
        mdnsStop?.invoke()
        scope.cancel()
        super.onDestroy()
    }

    override fun onBind(intent: Intent?): IBinder? = null

    private fun createChannel() {
        val nm = getSystemService(NotificationManager::class.java)
        val ch = NotificationChannel(
            CHANNEL_ID,
            getString(R.string.sync_channel_name),
            NotificationManager.IMPORTANCE_LOW,
        ).apply {
            description = getString(R.string.sync_channel_desc)
            setShowBadge(false)
        }
        nm.createNotificationChannel(ch)
    }

    private fun buildNotification(text: String): Notification {
        val pi = PendingIntent.getActivity(
            this,
            0,
            Intent(this, MainActivity::class.java),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT,
        )
        return NotificationCompat.Builder(this, CHANNEL_ID)
            .setSmallIcon(android.R.drawable.ic_menu_compass)
            .setContentTitle("FlyWatch")
            .setContentText(text)
            .setOngoing(true)
            .setContentIntent(pi)
            .setPriority(NotificationCompat.PRIORITY_LOW)
            .build()
    }

    private fun updateNotif(text: String) {
        val nm = getSystemService(NotificationManager::class.java)
        nm.notify(NOTIF_ID, buildNotification(text))
    }

    private fun startSyncLoop() {
        scope.launch {
            var failCount = 0
            while (isActive) {
                val cfg = CompanionStore.pairing.value
                val ble = bleClient
                if (!cfg.paired || cfg.watchIp.isBlank()) {
                    if (ble != null && ble.isConnected) {
                        drainBleCycle(ble)
                    } else {
                        updateNotif("未配对 · 请扫码或点击蓝牙直连")
                    }
                    delay(2500)
                    continue
                }

                // 1) Try Wi-Fi HTTP first (high-speed pipe for audio streaming & HD photos)
                val statusRes = WatchApiClient.fetchStatus(cfg)
                if (statusRes.isSuccess) {
                    failCount = 0
                    mdnsStop?.invoke(); mdnsStop = null
                    val (st0, missing0) = statusRes.getOrThrow()
                    val st = st0.copy(transport = "Wi-Fi")
                    CompanionStore.updateStatus(st)
                    CompanionStore.setError(null)
                    updateNotif("已连接 ${cfg.watchName} (Wi-Fi) · 电量 ${st.battery}%")

                    // 2) Flush queued outgoing messages (notifications / user chats)
                    val allMissing = missing0.toMutableList()
                    while (true) {
                        val m = outgoingMessages.poll() ?: break
                        WatchApiClient.pushMessage(cfg, m).onSuccess { allMissing.addAll(it) }
                    }

                    val now = System.currentTimeMillis()
                    val settings = CompanionStore.settings.value

                    // 3) Sync time every 30 minutes (or right after pairing/connect)
                    if (settings.syncTime && (lastTimeSyncMs == 0L || now - lastTimeSyncMs > 30 * 60_000L)) {
                        WatchApiClient.syncTime(cfg)
                        lastTimeSyncMs = now
                    }

                    // 4) Sync phone battery every 60 seconds
                    if (settings.syncPhoneBattery && (lastPhonePushMs == 0L || now - lastPhonePushMs > 60_000L)) {
                        val (bat, chg) = readPhoneBattery(this@WatchSyncService)
                        WatchApiClient.pushPhoneStatus(cfg, bat, chg).onSuccess { allMissing.addAll(it) }
                        lastPhonePushMs = now
                    }

                    // 5) Sync weather on interval
                    val wInterval = settings.weatherIntervalMin.coerceAtLeast(10) * 60_000L
                    if (settings.syncWeather && (lastWeatherPushMs == 0L || now - lastWeatherPushMs > wInterval)) {
                        refreshAndPushWeather(cfg, allMissing)
                        lastWeatherPushMs = now
                    }

                    // 6) Sync active media session (prefer local FlyWatch player when active)
                    if (settings.syncMedia && (now - lastMediaPushMs > 2500L)) {
                        lastMediaPushMs = now
                        val media = PhoneMediaRepository.currentPhoneMedia()
                            ?: WatchNotificationListener.readCurrentMedia(this@WatchSyncService)
                        if (media != null && !CompanionStore.activeOutputWatch.value) {
                            CompanionStore.updateMedia(media)
                            val key = "${media.title}|${media.artist}|${media.playing}|${media.posSec / 5}"
                            if (key != lastMediaKey) {
                                lastMediaKey = key
                                WatchApiClient.pushMedia(cfg, media).onSuccess { allMissing.addAll(it) }
                            }
                        }
                    }

                    // 6b) Periodically sync phone audio & photo library metadata to watch
                    if (lastLibraryPushMs == 0L || now - lastLibraryPushMs > 20_000L) {
                        lastLibraryPushMs = now
                        val tracks = PhoneMediaRepository.scanAudio(this@WatchSyncService, 40)
                        val imgs = PhoneMediaRepository.scanImages(this@WatchSyncService, 40)
                        CompanionStore.updateAudioTracks(tracks)
                        CompanionStore.updateImageItems(imgs)
                        if (tracks.isNotEmpty()) {
                            WatchApiClient.pushAudioLibrary(cfg, tracks).onSuccess { allMissing.addAll(it) }
                        }
                        if (imgs.isNotEmpty()) {
                            WatchApiClient.pushImageLibrary(cfg, imgs)
                        }
                    }

                    // 7) Poll watch -> phone events (quick replies, find phone, media control, refresh)
                    WatchApiClient.pollEvents(cfg, lastAckSeq).onSuccess { (events, missingEv) ->
                        allMissing.addAll(missingEv)
                        for (ev in events) {
                            handleWatchEvent(cfg, ev, allMissing)
                            if (ev.seq > lastAckSeq) lastAckSeq = ev.seq
                        }
                    }

                    // 8) Render & upload any missing CJK/Unicode glyphs back to watch!
                    if (allMissing.isNotEmpty()) {
                        WatchApiClient.uploadGlyphs(cfg, allMissing.distinct(), st.fontSizes)
                    }
                } else {
                    failCount++
                    // Automatic seamless fallback to Bluetooth LE when Wi-Fi/hotspot isn't available!
                    if (ble != null) {
                        if (ble.isConnected) {
                            drainBleCycle(ble)
                            delay(2500)
                            continue
                        } else if (failCount >= 2) {
                            ble.scanAndConnect()
                        }
                    }
                    val cur = CompanionStore.status.value
                    if (cur.online) CompanionStore.updateStatus(cur.copy(online = false, transport = ""))
                    CompanionStore.setError("Wi-Fi 未连接，正在尝试蓝牙直连…")
                    updateNotif("等待手表上线 (Wi-Fi / 蓝牙)…")
                    // Start mDNS auto-rediscovery if watch IP changed
                    if (failCount >= 3 && mdnsStop == null) {
                        mdnsStop = WatchApiClient.startMdnsDiscovery(
                            this@WatchSyncService,
                            cfg.deviceId,
                        ) { newIp, newPort ->
                            val latest = CompanionStore.pairing.value
                            if (latest.paired && (latest.watchIp != newIp || latest.watchPort != newPort)) {
                                CompanionStore.savePairing(latest.copy(watchIp = newIp, watchPort = newPort))
                            }
                        }
                    }
                }

                delay(if (failCount == 0) 1500 else 3500)
            }
        }
    }

    private suspend fun drainBleCycle(ble: BleCompanionClient) {
        ble.sendPing()
        while (true) {
            val m = outgoingMessages.poll() ?: break
            ble.sendMessage(m)
        }
        val now = System.currentTimeMillis()
        val settings = CompanionStore.settings.value
        if (settings.syncTime && (lastTimeSyncMs == 0L || now - lastTimeSyncMs > 30 * 60_000L)) {
            ble.sendTime()
            lastTimeSyncMs = now
        }
        if (settings.syncPhoneBattery && (lastPhonePushMs == 0L || now - lastPhonePushMs > 60_000L)) {
            val (bat, chg) = readPhoneBattery(this@WatchSyncService)
            ble.sendPhoneStatus(bat, chg)
            lastPhonePushMs = now
        }
        val wInterval = settings.weatherIntervalMin.coerceAtLeast(10) * 60_000L
        if (settings.syncWeather && (lastWeatherPushMs == 0L || now - lastWeatherPushMs > wInterval)) {
            val w = CompanionStore.weather.value
            WeatherRepository.fetchWeather(w.city.ifBlank { "香港" }, w.lat, w.lon).onSuccess { fresh ->
                CompanionStore.updateWeather(fresh)
                ble.sendWeather(fresh)
            }.onFailure {
                if (w.valid) ble.sendWeather(w)
            }
            lastWeatherPushMs = now
        }
        if (settings.syncMedia && (now - lastMediaPushMs > 3000L)) {
            lastMediaPushMs = now
            val media = PhoneMediaRepository.currentPhoneMedia()
                ?: WatchNotificationListener.readCurrentMedia(this@WatchSyncService)
            if (media != null) {
                val key = "${media.title}|${media.artist}|${media.playing}"
                if (key != lastMediaKey) {
                    lastMediaKey = key
                    ble.sendMedia(media)
                }
            }
        }
        updateNotif("已连接 M5StopWatch (蓝牙 BLE)")
    }

    private suspend fun refreshAndPushWeather(cfg: PairingConfig, missingOut: MutableList<MissingGlyph>) {
        val w = CompanionStore.weather.value
        val settings = CompanionStore.settings.value
        var lat = w.lat
        var lon = w.lon
        var city = w.city
        if (settings.useGpsLocation) {
            getLastLocation()?.let { loc ->
                lat = loc.latitude
                lon = loc.longitude
                if (WeatherRepository.isHongKong("", lat, lon)) {
                    city = "香港"
                } else {
                    val geoCity = runCatching {
                        @Suppress("DEPRECATION")
                        android.location.Geocoder(this, Locale.CHINA).getFromLocation(lat, lon, 1)
                            ?.firstOrNull()?.locality
                    }.getOrNull()
                    if (!geoCity.isNullOrBlank()) city = geoCity
                }
            }
        }
        WeatherRepository.fetchWeather(city.ifBlank { "香港" }, lat, lon).onSuccess { fresh ->
            CompanionStore.updateWeather(fresh)
            WatchApiClient.pushWeather(cfg, fresh).onSuccess { missingOut.addAll(it) }
        }.onFailure {
            // Still push cached weather so watch gets data even offline
            if (w.valid) {
                WatchApiClient.pushWeather(cfg, w).onSuccess { missingOut.addAll(it) }
            }
        }
    }

    @SuppressLint("MissingPermission")
    private fun getLastLocation(): android.location.Location? {
        val okFine = ContextCompat.checkSelfPermission(this, android.Manifest.permission.ACCESS_FINE_LOCATION) ==
            PackageManager.PERMISSION_GRANTED
        val okCoarse = ContextCompat.checkSelfPermission(this, android.Manifest.permission.ACCESS_COARSE_LOCATION) ==
            PackageManager.PERMISSION_GRANTED
        if (!okFine && !okCoarse) return null
        val lm = getSystemService(Context.LOCATION_SERVICE) as? LocationManager ?: return null
        return listOf(LocationManager.NETWORK_PROVIDER, LocationManager.GPS_PROVIDER, LocationManager.PASSIVE_PROVIDER)
            .mapNotNull { runCatching { lm.getLastKnownLocation(it) }.getOrNull() }
            .maxByOrNull { it.time }
    }

    private suspend fun handleWatchEvent(
        cfg: PairingConfig,
        ev: WatchEvent,
        missingOut: MutableList<MissingGlyph>,
    ) {
        when (ev.type) {
            "reply" -> {
                val timeStr = SimpleDateFormat("HH:mm", Locale.getDefault()).format(Date())
                // Try forwarding reply straight to original app notification (WeChat/QQ/SMS)
                val forwarded = if (ev.msgId != 0L) {
                    WatchNotificationListener.sendRemoteReply(this, ev.msgId, ev.text)
                } else false
                CompanionStore.appendMessage(
                    ChatMessage(
                        id = CompanionStore.nextMessageId(),
                        app = if (forwarded) "已转发回复" else "手表消息",
                        sender = "M5StopWatch",
                        text = ev.text,
                        time = timeStr,
                        fromWatch = true,
                        canReply = false,
                    )
                )
            }
            "find_phone" -> {
                triggerFindPhoneRing()
            }
            "media" -> {
                val handledLocal = PhoneMediaRepository.currentPhoneMedia() != null &&
                    when (ev.cmd) {
                        "toggle" -> { PhoneMediaRepository.togglePhonePlayPause(); true }
                        "next" -> { PhoneMediaRepository.stepPhoneTrack(this, +1); true }
                        "prev" -> { PhoneMediaRepository.stepPhoneTrack(this, -1); true }
                        else -> false
                    }
                if (!handledLocal) {
                    WatchNotificationListener.dispatchMediaCommand(this, ev.cmd)
                }
            }
            "play_track" -> {
                val id = ev.cmd.toLongOrNull() ?: ev.msgId
                if (id > 0) {
                    PhoneMediaRepository.playByIdOnPhone(this, id)
                }
            }
            "weather_refresh" -> {
                refreshAndPushWeather(cfg, missingOut)
                lastWeatherPushMs = System.currentTimeMillis()
            }
            "unpair" -> {
                CompanionStore.clearPairing()
            }
        }
    }

    private fun triggerFindPhoneRing() {
        CompanionStore.setFindPhoneAlert(true)
        runCatching {
            val uri = RingtoneManager.getDefaultUri(RingtoneManager.TYPE_ALARM)
                ?: RingtoneManager.getDefaultUri(RingtoneManager.TYPE_RINGTONE)
            ringtone?.stop()
            val rt = RingtoneManager.getRingtone(this, uri)
            rt.audioAttributes = AudioAttributes.Builder()
                .setUsage(AudioAttributes.USAGE_ALARM)
                .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION)
                .build()
            rt.play()
            ringtone = rt
        }
        runCatching {
            val vib = getSystemService(Context.VIBRATOR_SERVICE) as? Vibrator
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                vib?.vibrate(VibrationEffect.createWaveform(longArrayOf(0, 450, 250, 450, 250), 0))
            }
        }
    }
}
