package com.flyos.companion.net

import android.content.Context
import android.net.Uri
import android.net.nsd.NsdManager
import android.net.nsd.NsdServiceInfo
import android.os.Build
import com.flyos.companion.data.*
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import java.io.BufferedReader
import java.io.InputStreamReader
import java.net.HttpURLConnection
import java.net.Inet4Address
import java.net.URL

object WatchApiClient {

    /**
     * Strictly allows only private local-network IPv4 literals (RFC1918 / link-local / loopback).
     * Guarantees pairing tokens, messages, photos, and audio NEVER leave the LAN or hit a domain/relay.
     */
    fun isPrivateLanIp(host: String): Boolean {
        val parts = host.trim().split('.')
        if (parts.size != 4) return false
        val octets = parts.map { p ->
            if (p.isEmpty() || !p.all { it.isDigit() }) return false
            p.toIntOrNull()?.takeIf { it in 0..255 } ?: return false
        }
        val a = octets[0]
        val b = octets[1]
        return a == 10 ||
            (a == 172 && b in 16..31) ||
            (a == 192 && b == 168) ||
            (a == 169 && b == 254) ||
            a == 127
    }

    fun isPrivateLanAddress(addr: java.net.InetAddress?): Boolean {
        if (addr == null) return false
        if (addr.isLoopbackAddress || addr.isSiteLocalAddress || addr.isLinkLocalAddress) return true
        return addr is Inet4Address && isPrivateLanIp(addr.hostAddress.orEmpty())
    }

    fun parseQrPayload(raw: String): QrPairPayload? {
        val text = raw.trim()
        val uri = runCatching { Uri.parse(text) }.getOrNull() ?: return null
        if (uri.scheme != "m5sw") return null
        val ip = uri.getQueryParameter("ip")?.takeIf { isPrivateLanIp(it) } ?: return null
        val port = uri.getQueryParameter("p")?.toIntOrNull()?.takeIf { it in 1..65535 } ?: 8765
        val token = uri.getQueryParameter("t")?.takeIf { it.isNotBlank() } ?: return null
        val id = uri.getQueryParameter("id") ?: ""
        return QrPairPayload(ip, port, token, id)
    }

    private fun request(
        urlStr: String,
        method: String = "GET",
        token: String = "",
        body: JSONObject? = null,
        timeoutMs: Int = 4500,
    ): Result<JSONObject> = runCatching {
        val parsed = URL(urlStr)
        if (parsed.protocol != "http" || !isPrivateLanIp(parsed.host)) {
            throw SecurityException("已阻止非局域网直连地址：${parsed.host}")
        }
        val conn = (parsed.openConnection() as HttpURLConnection).apply {
            requestMethod = method
            connectTimeout = timeoutMs
            readTimeout = timeoutMs
            setRequestProperty("Accept", "application/json")
            if (token.isNotBlank()) setRequestProperty("X-M5SW-Token", token)
            if (body != null) {
                doOutput = true
                setRequestProperty("Content-Type", "application/json; charset=utf-8")
                outputStream.use { it.write(body.toString().toByteArray(Charsets.UTF_8)) }
            }
        }
        val code = conn.responseCode
        val stream = if (code in 200..299) conn.inputStream else conn.errorStream
        val text = stream?.use { BufferedReader(InputStreamReader(it, Charsets.UTF_8)).readText() } ?: "{}"
        conn.disconnect()
        if (code !in 200..299) {
            throw RuntimeException("HTTP $code: $text")
        }
        JSONObject(text)
    }

    suspend fun pairByQr(payload: QrPairPayload, battery: Int, charging: Boolean): Result<PairingConfig> =
        withContext(Dispatchers.IO) {
            val body = JSONObject()
                .put("token", payload.token)
                .put("phoneName", "${Build.MANUFACTURER} ${Build.MODEL}".trim())
                .put("phoneBattery", battery)
                .put("phoneCharging", charging)
                .put("mediaPort", 8766)
            request("http://${payload.ip}:${payload.port}/api/pair", "POST", body = body).map { json ->
                if (!json.optBoolean("ok", false)) error(json.optString("err", "配对失败"))
                PairingConfig(
                    paired = true,
                    watchIp = payload.ip,
                    watchPort = payload.port,
                    authToken = json.optString("token", payload.token),
                    deviceId = json.optString("deviceId", payload.deviceId),
                    watchName = json.optString("name", "M5StopWatch"),
                )
            }
        }

    suspend fun pairByCode(
        ip: String,
        port: Int,
        code: String,
        battery: Int,
        charging: Boolean,
    ): Result<PairingConfig> = withContext(Dispatchers.IO) {
        val body = JSONObject()
            .put("code", code.trim())
            .put("phoneName", "${Build.MANUFACTURER} ${Build.MODEL}".trim())
            .put("phoneBattery", battery)
            .put("phoneCharging", charging)
            .put("mediaPort", 8766)
        request("http://$ip:$port/api/pair", "POST", body = body).map { json ->
            if (!json.optBoolean("ok", false)) error(json.optString("err", "配对码错误"))
            PairingConfig(
                paired = true,
                watchIp = ip.trim(),
                watchPort = port,
                authToken = json.optString("token"),
                deviceId = json.optString("deviceId"),
                watchName = json.optString("name", "M5StopWatch"),
            )
        }
    }

    suspend fun unpair(cfg: PairingConfig): Result<Unit> = withContext(Dispatchers.IO) {
        request("${cfg.baseUrl}/api/unpair", "POST", cfg.authToken, JSONObject()).map { }
    }

    suspend fun fetchStatus(cfg: PairingConfig): Result<Pair<WatchStatus, List<MissingGlyph>>> =
        withContext(Dispatchers.IO) {
            request("${cfg.baseUrl}/api/status", "GET", cfg.authToken).map { o ->
                val sizes = mutableListOf<Int>()
                o.optJSONArray("fontSizes")?.let { arr ->
                    for (i in 0 until arr.length()) sizes.add(arr.optInt(i))
                }
                val st = WatchStatus(
                    online = true,
                    battery = o.optInt("battery"),
                    charging = o.optBoolean("charging"),
                    wifiSsid = o.optString("wifiSsid"),
                    rssi = o.optInt("rssi"),
                    fwVersion = o.optString("fw", "2.0"),
                    brightness = o.optInt("brightness", 75),
                    volume = o.optInt("volume", 64),
                    lang = o.optInt("lang", 0),
                    swRunning = o.optBoolean("swRunning"),
                    swElapsedMs = o.optLong("swElapsedMs"),
                    msgCount = o.optInt("msgCount"),
                    msgUnread = o.optInt("msgUnread"),
                    fontSizes = if (sizes.isNotEmpty()) sizes else listOf(15, 20, 28),
                    lastSeenMs = System.currentTimeMillis(),
                )
                st to parseMissing(o)
            }
        }

    suspend fun syncTime(cfg: PairingConfig): Result<Unit> = withContext(Dispatchers.IO) {
        val tz = java.util.TimeZone.getDefault()
        val nowMs = System.currentTimeMillis()
        val body = JSONObject()
            .put("epoch", nowMs / 1000L)
            .put("tzOffsetSec", tz.getOffset(nowMs) / 1000)
        request("${cfg.baseUrl}/api/time", "POST", cfg.authToken, body).map { }
    }

    suspend fun pushPhoneStatus(cfg: PairingConfig, battery: Int, charging: Boolean): Result<List<MissingGlyph>> =
        withContext(Dispatchers.IO) {
            val body = JSONObject()
                .put("battery", battery)
                .put("charging", charging)
                .put("mediaPort", 8766)
                .put("name", "${Build.MANUFACTURER} ${Build.MODEL}".trim())
            request("${cfg.baseUrl}/api/phone", "POST", cfg.authToken, body).map { parseMissing(it) }
        }

    suspend fun pushWeather(cfg: PairingConfig, w: WeatherData): Result<List<MissingGlyph>> =
        withContext(Dispatchers.IO) {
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
            val body = JSONObject()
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
                .put("updated", w.updatedTime)
                .put("source", w.source)
                .put("warnCode", topWarn?.code ?: "")
                .put("warnText", topWarn?.name?.take(16) ?: "")
                .put("warnLevel", topWarn?.level ?: 0)
                .put("warnCount", w.warnings.size)
                .put("forecast", fc)
            request("${cfg.baseUrl}/api/weather", "POST", cfg.authToken, body).map { parseMissing(it) }
        }

    suspend fun pushMessage(cfg: PairingConfig, msg: ChatMessage): Result<List<MissingGlyph>> =
        withContext(Dispatchers.IO) {
            val body = JSONObject()
                .put("id", msg.id)
                .put("app", msg.app)
                .put("sender", msg.sender)
                .put("text", msg.text)
                .put("time", msg.time)
                .put("canReply", msg.canReply)
            request("${cfg.baseUrl}/api/messages", "POST", cfg.authToken, body).map { parseMissing(it) }
        }

    suspend fun clearMessages(cfg: PairingConfig): Result<Unit> = withContext(Dispatchers.IO) {
        request("${cfg.baseUrl}/api/messages/clear", "POST", cfg.authToken, JSONObject()).map { }
    }

    suspend fun pushMedia(cfg: PairingConfig, m: MediaInfo): Result<List<MissingGlyph>> =
        withContext(Dispatchers.IO) {
            val body = JSONObject()
                .put("title", m.title)
                .put("artist", m.artist)
                .put("playing", m.playing)
                .put("posSec", m.posSec)
                .put("durSec", m.durSec)
            request("${cfg.baseUrl}/api/media", "POST", cfg.authToken, body).map { parseMissing(it) }
        }

    suspend fun updateWatchSettings(
        cfg: PairingConfig,
        brightness: Int? = null,
        volume: Int? = null,
        lang: Int? = null,
        findWatch: Boolean = false,
    ): Result<Unit> = withContext(Dispatchers.IO) {
        val body = JSONObject()
        brightness?.let { body.put("brightness", it) }
        volume?.let { body.put("volume", it) }
        lang?.let { body.put("lang", it) }
        if (findWatch) body.put("findWatch", true)
        request("${cfg.baseUrl}/api/settings", "POST", cfg.authToken, body).map { }
    }

    suspend fun pushAudioLibrary(
        cfg: PairingConfig,
        tracks: List<PhoneAudioTrack>,
    ): Result<List<MissingGlyph>> = withContext(Dispatchers.IO) {
        val arr = JSONArray()
        tracks.take(16).forEach {
            arr.put(
                JSONObject()
                    .put("id", it.id)
                    .put("title", it.title.take(36))
                    .put("artist", it.artist.take(24))
                    .put("dur", it.durationSec)
            )
        }
        val body = JSONObject()
            .put("mediaPort", 8766)
            .put("tracks", arr)
        request("${cfg.baseUrl}/api/library/audio", "POST", cfg.authToken, body).map { parseMissing(it) }
    }

    suspend fun pushImageLibrary(
        cfg: PairingConfig,
        images: List<PhoneImageItem>,
    ): Result<Unit> = withContext(Dispatchers.IO) {
        val arr = JSONArray()
        images.take(24).forEach {
            arr.put(
                JSONObject()
                    .put("id", it.id)
                    .put("name", it.name.take(24))
            )
        }
        val body = JSONObject()
            .put("mediaPort", 8766)
            .put("images", arr)
        request("${cfg.baseUrl}/api/library/images", "POST", cfg.authToken, body).map { }
    }

    suspend fun triggerWatchPhotoPull(
        cfg: PairingConfig,
        imageId: Long,
        saveToFlash: Boolean,
    ): Result<Unit> = withContext(Dispatchers.IO) {
        val body = JSONObject()
            .put("id", imageId)
            .put("mediaPort", 8766)
            .put("save", saveToFlash)
        request("${cfg.baseUrl}/api/photo_pull", "POST", cfg.authToken, body).map { }
    }

    suspend fun triggerWatchAudioPlay(
        cfg: PairingConfig,
        track: PhoneAudioTrack?,
        stop: Boolean = false,
    ): Result<List<MissingGlyph>> = withContext(Dispatchers.IO) {
        val body = JSONObject().put("mediaPort", 8766).put("stop", stop)
        if (track != null) {
            body.put("id", track.id)
                .put("title", track.title.take(36))
                .put("artist", track.artist.take(24))
                .put("dur", track.durationSec)
        }
        request("${cfg.baseUrl}/api/audio_play", "POST", cfg.authToken, body).map { parseMissing(it) }
    }

    suspend fun uploadGlyphs(cfg: PairingConfig, missing: List<MissingGlyph>, fontSizes: List<Int>) {
        if (missing.isEmpty()) return
        val payload = GlyphRenderer.buildPayload(missing, fontSizes) ?: return
        withContext(Dispatchers.IO) {
            request("${cfg.baseUrl}/api/glyphs", "POST", cfg.authToken, payload, timeoutMs = 6000)
        }
    }

    suspend fun pollEvents(cfg: PairingConfig, ackSeq: Long): Result<Pair<List<WatchEvent>, List<MissingGlyph>>> =
        withContext(Dispatchers.IO) {
            request("${cfg.baseUrl}/api/events?ack=$ackSeq", "GET", cfg.authToken).map { o ->
                val list = mutableListOf<WatchEvent>()
                val arr = o.optJSONArray("events")
                if (arr != null) {
                    for (i in 0 until arr.length()) {
                        val eo = arr.getJSONObject(i)
                        list.add(
                            WatchEvent(
                                seq = eo.optLong("seq"),
                                type = eo.optString("type"),
                                msgId = eo.optLong("msgId"),
                                cmd = eo.optString("cmd"),
                                text = eo.optString("text"),
                            )
                        )
                    }
                }
                list to parseMissing(o)
            }
        }

    private fun parseMissing(o: JSONObject): List<MissingGlyph> {
        val arr = o.optJSONArray("missing") ?: return emptyList()
        val list = mutableListOf<MissingGlyph>()
        for (i in 0 until arr.length()) {
            val item = arr.optJSONObject(i) ?: continue
            list.add(MissingGlyph(item.optInt("s"), item.optInt("cp")))
        }
        return list
    }

    /** Optional mDNS auto-rediscovery when watch IP changes on DHCP renewal. */
    fun startMdnsDiscovery(
        context: Context,
        expectedDeviceId: String,
        onFound: (ip: String, port: Int) -> Unit,
    ): (() -> Unit)? {
        val nsd = context.getSystemService(Context.NSD_SERVICE) as? NsdManager ?: return null
        val listener = object : NsdManager.DiscoveryListener {
            override fun onDiscoveryStarted(regType: String) {}
            override fun onServiceFound(service: NsdServiceInfo) {
                if (service.serviceType.contains("_m5sw")) {
                    runCatching {
                        @Suppress("DEPRECATION")
                        nsd.resolveService(service, object : NsdManager.ResolveListener {
                            override fun onResolveFailed(info: NsdServiceInfo, errorCode: Int) {}
                            override fun onServiceResolved(info: NsdServiceInfo) {
                                val id = info.serviceName
                                if (expectedDeviceId.isBlank() || id.contains(expectedDeviceId, ignoreCase = true)) {
                                    val host = info.host?.hostAddress ?: return
                                    onFound(host, info.port)
                                }
                            }
                        })
                    }
                }
            }
            override fun onServiceLost(service: NsdServiceInfo) {}
            override fun onDiscoveryStopped(serviceType: String) {}
            override fun onStartDiscoveryFailed(serviceType: String, errorCode: Int) {}
            override fun onStopDiscoveryFailed(serviceType: String, errorCode: Int) {}
        }
        runCatching {
            nsd.discoverServices("_m5sw._tcp.", NsdManager.PROTOCOL_DNS_SD, listener)
        }.onFailure { return null }
        return { runCatching { nsd.stopServiceDiscovery(listener) } }
    }
}
