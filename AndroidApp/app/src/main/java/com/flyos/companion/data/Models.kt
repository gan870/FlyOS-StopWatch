package com.flyos.companion.data

data class PairingConfig(
    val paired: Boolean = false,
    val watchIp: String = "",
    val watchPort: Int = 8765,
    val authToken: String = "",
    val deviceId: String = "",
    val watchName: String = "M5StopWatch",
) {
    val baseUrl: String get() = "http://$watchIp:$watchPort"
}

data class WatchStatus(
    val online: Boolean = false,
    val transport: String = "", // "Wi-Fi" | "BLE" | ""
    val battery: Int = 0,
    val charging: Boolean = false,
    val wifiSsid: String = "",
    val rssi: Int = 0,
    val fwVersion: String = "2.0",
    val brightness: Int = 75,
    val volume: Int = 64,
    val lang: Int = 0, // 0=简 1=繁 2=EN
    val swRunning: Boolean = false,
    val swElapsedMs: Long = 0L,
    val msgCount: Int = 0,
    val msgUnread: Int = 0,
    val fontSizes: List<Int> = listOf(15, 20, 28),
    val lastSeenMs: Long = 0L,
)

data class ForecastItem(
    val dayLabel: String,
    val code: Int,
    val high: Int,
    val low: Int,
)

data class WeatherWarning(
    val code: String,
    val name: String,
    val level: Int,        // 1=amber/advisory, 2=red/high, 3=extreme/black/TC8+
    val issueTime: String = "",
    val details: String = "",
)

data class WeatherData(
    val valid: Boolean = false,
    val city: String = "香港",
    val lat: Double = 22.3193,
    val lon: Double = 114.1694,
    val code: Int = 0, // 0=sun 1=partly 2=cloud 3=rain 4=storm 5=snow 6=fog 7=night
    val temp: Int = 22,
    val feelsLike: Int = 21,
    val high: Int = 26,
    val low: Int = 16,
    val humidity: Int = 55,
    val windKmh: Int = 12,
    val aqi: Int = 28,
    val uvIndex: Int = -1,
    val conditionText: String = "晴",
    val generalSituation: String = "",
    val updatedTime: String = "",
    val source: String = "", // "HKO" | "OpenMeteo"
    val warnings: List<WeatherWarning> = emptyList(),
    val forecast: List<ForecastItem> = emptyList(),
) {
    val primaryWarning: WeatherWarning? get() = warnings.maxByOrNull { it.level }
}

data class CityOption(
    val name: String,
    val admin: String,
    val country: String,
    val lat: Double,
    val lon: Double,
)

data class ChatMessage(
    val id: Long,
    val app: String,
    val sender: String,
    val text: String,
    val time: String,
    val fromWatch: Boolean,
    val canReply: Boolean = true,
    val packageName: String = "",
)

data class SyncSettings(
    val syncWeather: Boolean = true,
    val weatherIntervalMin: Int = 30,
    val useGpsLocation: Boolean = false,
    val syncNotifications: Boolean = true,
    val syncMedia: Boolean = true,
    val syncTime: Boolean = true,
    val syncPhoneBattery: Boolean = true,
    val forwardPackages: Set<String> = DEFAULT_PACKAGES,
) {
    companion object {
        val DEFAULT_PACKAGES = setOf(
            "com.tencent.mm",          // WeChat
            "com.tencent.mobileqq",    // QQ
            "com.google.android.apps.messaging", // Google Messages
            "com.android.mms",         // SMS
            "com.google.android.gm",   // Gmail
            "org.telegram.messenger",  // Telegram
            "com.whatsapp",            // WhatsApp
            "com.alibaba.android.rimet", // DingTalk
            "com.ss.android.lark",     // Feishu
        )
    }
}

data class MediaInfo(
    val title: String = "",
    val artist: String = "",
    val playing: Boolean = false,
    val posSec: Int = 0,
    val durSec: Int = 0,
)

data class WatchEvent(
    val seq: Long,
    val type: String, // reply | find_phone | media | weather_refresh | unpair
    val msgId: Long,
    val cmd: String,
    val text: String,
)

data class MissingGlyph(val sizeIdx: Int, val codePoint: Int)

data class QrPairPayload(
    val ip: String,
    val port: Int,
    val token: String,
    val deviceId: String,
)

data class PhoneAudioTrack(
    val id: Long,
    val title: String,
    val artist: String,
    val album: String,
    val durationSec: Int,
    val sizeBytes: Long,
    val contentUri: String,
)

data class PhoneImageItem(
    val id: Long,
    val name: String,
    val dateSec: Long,
    val width: Int,
    val height: Int,
    val sizeBytes: Long,
    val contentUri: String,
)

