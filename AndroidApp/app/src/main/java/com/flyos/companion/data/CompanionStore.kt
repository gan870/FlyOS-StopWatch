package com.flyos.companion.data

import android.content.Context
import android.content.SharedPreferences
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import org.json.JSONArray
import org.json.JSONObject

object CompanionStore {
    private const val PREFS = "flywatch_store"
    private lateinit var prefs: SharedPreferences

    private val _pairing = MutableStateFlow(PairingConfig())
    val pairing: StateFlow<PairingConfig> = _pairing.asStateFlow()

    private val _status = MutableStateFlow(WatchStatus())
    val status: StateFlow<WatchStatus> = _status.asStateFlow()

    private val _weather = MutableStateFlow(WeatherData())
    val weather: StateFlow<WeatherData> = _weather.asStateFlow()

    private val _messages = MutableStateFlow<List<ChatMessage>>(emptyList())
    val messages: StateFlow<List<ChatMessage>> = _messages.asStateFlow()

    private val _settings = MutableStateFlow(SyncSettings())
    val settings: StateFlow<SyncSettings> = _settings.asStateFlow()

    private val _media = MutableStateFlow(MediaInfo())
    val media: StateFlow<MediaInfo> = _media.asStateFlow()

    private val _audioTracks = MutableStateFlow<List<PhoneAudioTrack>>(emptyList())
    val audioTracks: StateFlow<List<PhoneAudioTrack>> = _audioTracks.asStateFlow()

    private val _imageItems = MutableStateFlow<List<PhoneImageItem>>(emptyList())
    val imageItems: StateFlow<List<PhoneImageItem>> = _imageItems.asStateFlow()

    private val _activeAudioId = MutableStateFlow<Long?>(null)
    val activeAudioId: StateFlow<Long?> = _activeAudioId.asStateFlow()

    private val _activeOutputWatch = MutableStateFlow(false)
    val activeOutputWatch: StateFlow<Boolean> = _activeOutputWatch.asStateFlow()

    private val _findPhoneAlert = MutableStateFlow(false)
    val findPhoneAlert: StateFlow<Boolean> = _findPhoneAlert.asStateFlow()

    private val _lastError = MutableStateFlow<String?>(null)
    val lastError: StateFlow<String?> = _lastError.asStateFlow()

    private var initialized = false
    private var nextMsgId = 100L

    fun init(context: Context) {
        if (initialized) return
        initialized = true
        prefs = context.applicationContext.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
        loadAll()
    }

    private fun loadAll() {
        _pairing.value = PairingConfig(
            paired = prefs.getBoolean("paired", false),
            watchIp = prefs.getString("watch_ip", "") ?: "",
            watchPort = prefs.getInt("watch_port", 8765),
            authToken = prefs.getString("auth_token", "") ?: "",
            deviceId = prefs.getString("device_id", "") ?: "",
            watchName = prefs.getString("watch_name", "M5StopWatch") ?: "M5StopWatch",
        )

        val migratedHk = prefs.getBoolean("migrated_hk_v1", false)
        val pkgs = prefs.getStringSet("forward_pkgs", null) ?: SyncSettings.DEFAULT_PACKAGES
        _settings.value = SyncSettings(
            syncWeather = prefs.getBoolean("sync_weather", true),
            weatherIntervalMin = prefs.getInt("weather_interval", 30),
            useGpsLocation = if (migratedHk) prefs.getBoolean("use_gps", false) else false,
            syncNotifications = prefs.getBoolean("sync_notif", true),
            syncMedia = prefs.getBoolean("sync_media", true),
            syncTime = prefs.getBoolean("sync_time", true),
            syncPhoneBattery = prefs.getBoolean("sync_bat", true),
            forwardPackages = pkgs.toSet(),
        )

        val wJson = prefs.getString("weather_json", null)
        if (!wJson.isNullOrBlank()) {
            runCatching {
                val o = JSONObject(wJson)
                val savedCity = o.optString("city", "香港")
                if (!migratedHk && (savedCity == "深圳" || savedCity.isBlank())) {
                    // One-time migration: switch legacy Shenzhen default over to Hong Kong Observatory
                    _weather.value = WeatherData(valid = false, city = "香港", lat = 22.3193, lon = 114.1694)
                    prefs.edit()
                        .putBoolean("migrated_hk_v1", true)
                        .putBoolean("use_gps", false)
                        .remove("weather_json")
                        .apply()
                } else {
                    if (!migratedHk) prefs.edit().putBoolean("migrated_hk_v1", true).apply()
                    val fc = mutableListOf<ForecastItem>()
                    val arr = o.optJSONArray("forecast")
                    if (arr != null) {
                        for (i in 0 until arr.length()) {
                            val fo = arr.getJSONObject(i)
                            fc.add(
                                ForecastItem(
                                    fo.optString("day"),
                                    fo.optInt("code"),
                                    fo.optInt("high"),
                                    fo.optInt("low"),
                                )
                            )
                        }
                    }
                    val warns = mutableListOf<WeatherWarning>()
                    o.optJSONArray("warnings")?.let { wa ->
                        for (i in 0 until wa.length()) {
                            val wo = wa.getJSONObject(i)
                            warns.add(
                                WeatherWarning(
                                    code = wo.optString("code"),
                                    name = wo.optString("name"),
                                    level = wo.optInt("level", 1),
                                    issueTime = wo.optString("issueTime"),
                                    details = wo.optString("details"),
                                )
                            )
                        }
                    }
                    _weather.value = WeatherData(
                        valid = o.optBoolean("valid", false),
                        city = savedCity,
                        lat = o.optDouble("lat", 22.3193),
                        lon = o.optDouble("lon", 114.1694),
                        code = o.optInt("code"),
                        temp = o.optInt("temp"),
                        feelsLike = o.optInt("feels"),
                        high = o.optInt("high"),
                        low = o.optInt("low"),
                        humidity = o.optInt("humidity"),
                        windKmh = o.optInt("wind"),
                        aqi = o.optInt("aqi"),
                        uvIndex = o.optInt("uv", -1),
                        conditionText = o.optString("cond"),
                        generalSituation = o.optString("general"),
                        updatedTime = o.optString("updated"),
                        source = o.optString("source"),
                        warnings = warns,
                        forecast = fc,
                    )
                }
            }
        } else if (!migratedHk) {
            prefs.edit().putBoolean("migrated_hk_v1", true).putBoolean("use_gps", false).apply()
        }

        val mJson = prefs.getString("messages_json", null)
        if (!mJson.isNullOrBlank()) {
            runCatching {
                val arr = JSONArray(mJson)
                val list = mutableListOf<ChatMessage>()
                for (i in 0 until arr.length()) {
                    val o = arr.getJSONObject(i)
                    val id = o.optLong("id")
                    if (id >= nextMsgId) nextMsgId = id + 1
                    list.add(
                        ChatMessage(
                            id = id,
                            app = o.optString("app"),
                            sender = o.optString("sender"),
                            text = o.optString("text"),
                            time = o.optString("time"),
                            fromWatch = o.optBoolean("fromWatch"),
                            canReply = o.optBoolean("canReply", true),
                            packageName = o.optString("pkg"),
                        )
                    )
                }
                _messages.value = list
            }
        }
    }

    fun savePairing(cfg: PairingConfig) {
        _pairing.value = cfg
        prefs.edit()
            .putBoolean("paired", cfg.paired)
            .putString("watch_ip", cfg.watchIp)
            .putInt("watch_port", cfg.watchPort)
            .putString("auth_token", cfg.authToken)
            .putString("device_id", cfg.deviceId)
            .putString("watch_name", cfg.watchName)
            .apply()
    }

    fun clearPairing() {
        savePairing(PairingConfig())
        _status.value = WatchStatus()
    }

    fun updateStatus(st: WatchStatus) {
        _status.value = st
    }

    fun updateWeather(w: WeatherData) {
        _weather.value = w
        val o = JSONObject()
            .put("valid", w.valid)
            .put("city", w.city)
            .put("lat", w.lat)
            .put("lon", w.lon)
            .put("code", w.code)
            .put("temp", w.temp)
            .put("feels", w.feelsLike)
            .put("high", w.high)
            .put("low", w.low)
            .put("humidity", w.humidity)
            .put("wind", w.windKmh)
            .put("aqi", w.aqi)
            .put("uv", w.uvIndex)
            .put("cond", w.conditionText)
            .put("general", w.generalSituation)
            .put("updated", w.updatedTime)
            .put("source", w.source)
        val wArr = JSONArray()
        w.warnings.forEach {
            wArr.put(
                JSONObject()
                    .put("code", it.code)
                    .put("name", it.name)
                    .put("level", it.level)
                    .put("issueTime", it.issueTime)
                    .put("details", it.details)
            )
        }
        o.put("warnings", wArr)
        val arr = JSONArray()
        w.forecast.forEach {
            arr.put(
                JSONObject()
                    .put("day", it.dayLabel)
                    .put("code", it.code)
                    .put("high", it.high)
                    .put("low", it.low)
            )
        }
        o.put("forecast", arr)
        prefs.edit().putString("weather_json", o.toString()).apply()
    }

    fun updateSettings(s: SyncSettings) {
        _settings.value = s
        prefs.edit()
            .putBoolean("sync_weather", s.syncWeather)
            .putInt("weather_interval", s.weatherIntervalMin)
            .putBoolean("use_gps", s.useGpsLocation)
            .putBoolean("sync_notif", s.syncNotifications)
            .putBoolean("sync_media", s.syncMedia)
            .putBoolean("sync_time", s.syncTime)
            .putBoolean("sync_bat", s.syncPhoneBattery)
            .putStringSet("forward_pkgs", s.forwardPackages)
            .apply()
    }

    fun nextMessageId(): Long = nextMsgId++

    fun appendMessage(msg: ChatMessage) {
        val updated = (_messages.value + msg).takeLast(60)
        _messages.value = updated
        val arr = JSONArray()
        updated.forEach {
            arr.put(
                JSONObject()
                    .put("id", it.id)
                    .put("app", it.app)
                    .put("sender", it.sender)
                    .put("text", it.text)
                    .put("time", it.time)
                    .put("fromWatch", it.fromWatch)
                    .put("canReply", it.canReply)
                    .put("pkg", it.packageName)
            )
        }
        prefs.edit().putString("messages_json", arr.toString()).apply()
    }

    fun clearMessages() {
        _messages.value = emptyList()
        prefs.edit().remove("messages_json").apply()
    }

    fun updateMedia(info: MediaInfo) {
        _media.value = info
    }

    fun updateAudioTracks(list: List<PhoneAudioTrack>) {
        _audioTracks.value = list
    }

    fun updateImageItems(list: List<PhoneImageItem>) {
        _imageItems.value = list
    }

    fun setActiveAudio(id: Long?, onWatch: Boolean = false) {
        _activeAudioId.value = id
        _activeOutputWatch.value = onWatch
    }

    fun setFindPhoneAlert(active: Boolean) {
        _findPhoneAlert.value = active
    }

    fun setError(msg: String?) {
        _lastError.value = msg
    }
}
