package com.flyos.companion.net

import com.flyos.companion.data.CityOption
import com.flyos.companion.data.ForecastItem
import com.flyos.companion.data.WeatherData
import com.flyos.companion.data.WeatherWarning
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.json.JSONObject
import java.io.BufferedReader
import java.io.InputStreamReader
import java.net.HttpURLConnection
import java.net.URL
import java.net.URLEncoder
import java.text.SimpleDateFormat
import java.util.*
import kotlin.math.roundToInt

/**
 * Weather provider:
 *  - For Hong Kong: calls official Hong Kong Observatory (HKO) Open Data API
 *    (`rhrread`, `fnd`, `warnsum`, `warningInfo`) with weather warning signals!
 *    Supplements wind speed & US AQI from Open-Meteo on a best-effort basis.
 *  - For all other cities: calls Open-Meteo forecast + Air Quality API (free, no key).
 */
object WeatherRepository {

    private const val HKO_BASE = "https://data.weather.gov.hk/weatherAPI/opendata/weather.php"

    val PRESET_CITIES = listOf(
        CityOption("香港", "香港天文台", "中国香港", 22.3193, 114.1694),
        CityOption("深圳", "广东", "中国", 22.5431, 114.0579),
        CityOption("广州", "广东", "中国", 23.1291, 113.2644),
        CityOption("澳门", "澳门", "中国澳门", 22.1987, 113.5439),
        CityOption("北京", "北京", "中国", 39.9042, 116.4074),
        CityOption("上海", "上海", "中国", 31.2304, 121.4737),
    )

    private fun httpGetJson(urlStr: String): JSONObject {
        val conn = (URL(urlStr).openConnection() as HttpURLConnection).apply {
            requestMethod = "GET"
            connectTimeout = 8000
            readTimeout = 8000
            setRequestProperty("Accept", "application/json")
        }
        val text = conn.inputStream.use { BufferedReader(InputStreamReader(it, Charsets.UTF_8)).readText() }
        conn.disconnect()
        return JSONObject(text)
    }

    fun isHongKong(city: String, lat: Double, lon: Double): Boolean {
        val lc = city.lowercase(Locale.ROOT)
        val hkKeywords = listOf(
            "香港", "hong kong", "九龙", "九龍", "kowloon", "新界", "尖沙咀", "tsim sha tsui",
            "中环", "旺角", "铜锣湾", "沙田", "屯门", "元朗", "大屿山", "hko",
        )
        if (hkKeywords.any { lc.contains(it) }) return true
        // Geographic box covering Hong Kong Island, Kowloon, NT & Airport (kept south of Shenzhen core)
        return lat in 22.14..22.46 && lon in 113.83..114.42
    }

    suspend fun searchCities(query: String): Result<List<CityOption>> = withContext(Dispatchers.IO) {
        runCatching {
            val q = URLEncoder.encode(query.trim(), "UTF-8")
            val json = httpGetJson("https://geocoding-api.open-meteo.com/v1/search?name=$q&count=6&language=zh&format=json")
            val arr = json.optJSONArray("results") ?: return@runCatching emptyList()
            val out = mutableListOf<CityOption>()
            for (i in 0 until arr.length()) {
                val o = arr.getJSONObject(i)
                out.add(
                    CityOption(
                        name = o.optString("name"),
                        admin = o.optString("admin1"),
                        country = o.optString("country"),
                        lat = o.optDouble("latitude"),
                        lon = o.optDouble("longitude"),
                    )
                )
            }
            out
        }
    }

    suspend fun fetchWeather(city: String, lat: Double, lon: Double): Result<WeatherData> =
        withContext(Dispatchers.IO) {
            if (isHongKong(city, lat, lon)) {
                fetchHongKongWeather(city.ifBlank { "香港" }, lat, lon)
            } else {
                fetchOpenMeteoWeather(city, lat, lon)
            }
        }

    private fun fetchHongKongWeather(city: String, lat: Double, lon: Double): Result<WeatherData> =
        runCatching {
            val rhr = httpGetJson("$HKO_BASE?dataType=rhrread&lang=sc")
            val fnd = runCatching { httpGetJson("$HKO_BASE?dataType=fnd&lang=sc") }.getOrNull()
            val warnSum = runCatching { httpGetJson("$HKO_BASE?dataType=warnsum&lang=sc") }.getOrNull()
            val warnInfo = runCatching { httpGetJson("$HKO_BASE?dataType=warningInfo&lang=sc") }.getOrNull()

            // Temperature: prefer "香港天文台" station, fallback to first station
            val tempArr = rhr.optJSONObject("temperature")?.optJSONArray("data")
            var temp = 24
            if (tempArr != null && tempArr.length() > 0) {
                var picked = tempArr.getJSONObject(0)
                for (i in 0 until tempArr.length()) {
                    val item = tempArr.getJSONObject(i)
                    val place = item.optString("place")
                    if (place.contains("香港天文台") || place.contains("Hong Kong Observatory", true)) {
                        picked = item
                        break
                    }
                }
                temp = picked.optDouble("value", 24.0).roundToInt()
            }

            // Humidity
            val rhArr = rhr.optJSONObject("humidity")?.optJSONArray("data")
            val humidity = if (rhArr != null && rhArr.length() > 0) {
                rhArr.getJSONObject(0).optDouble("value", 65.0).roundToInt()
            } else 65

            // UV Index (note: HKO returns "" when UV is unavailable at night)
            val uvVal = runCatching {
                val uvObj = rhr.optJSONObject("uvindex")
                val uvData = uvObj?.optJSONArray("data")
                if (uvData != null && uvData.length() > 0) {
                    uvData.getJSONObject(0).optInt("value", -1)
                } else -1
            }.getOrDefault(-1)

            // Icon code (rhrread returns array of integers, pick first primary icon)
            val hkoIcon = rhr.optJSONArray("icon")?.optInt(0, 50) ?: 50
            val (code, condLabel) = mapHkoIcon(hkoIcon)

            // Parse active HKO warnings from warnsum + enrich details from warningInfo
            val detailMap = mutableMapOf<String, String>()
            warnInfo?.optJSONArray("details")?.let { detArr ->
                for (i in 0 until detArr.length()) {
                    val d = detArr.optJSONObject(i) ?: continue
                    val wCode = d.optString("warningStatementCode").ifBlank { d.optString("warningCode") }
                    val sub = d.optString("subtype")
                    val contentsArr = d.optJSONArray("contents")
                    val lines = buildString {
                        if (contentsArr != null) {
                            for (j in 0 until contentsArr.length()) {
                                val line = contentsArr.optString(j).trim()
                                if (line.isNotEmpty()) {
                                    if (isNotEmpty()) append("\n")
                                    append(line)
                                }
                            }
                        }
                    }
                    if (wCode.isNotBlank() && lines.isNotBlank()) {
                        detailMap[wCode] = lines
                        if (sub.isNotBlank()) detailMap[sub] = lines
                    }
                }
            }

            val warnings = mutableListOf<WeatherWarning>()
            if (warnSum != null) {
                val keys = warnSum.keys()
                while (keys.hasNext()) {
                    val k = keys.next()
                    val wo = warnSum.optJSONObject(k) ?: continue
                    val action = wo.optString("actionCode")
                    if (action.equals("CANCEL", ignoreCase = true)) continue
                    val wCode = wo.optString("code").ifBlank { k }
                    val wName = wo.optString("name").ifBlank { hkoWarningNameFallback(wCode) }
                    val rawIssue = wo.optString("issueTime")
                    val issueTime = rawIssue.substringAfter('T', "").take(5)
                    val detailText = detailMap[wCode] ?: detailMap[k] ?: ""
                    warnings.add(
                        WeatherWarning(
                            code = wCode,
                            name = wName,
                            level = classifyHkoWarningLevel(wCode, wName),
                            issueTime = issueTime,
                            details = detailText,
                        )
                    )
                }
            }
            // Fallback: check rhrread.warningMessage if warnsum returned empty unexpectedly
            if (warnings.isEmpty()) {
                val wmArr = rhr.optJSONArray("warningMessage")
                if (wmArr != null) {
                    for (i in 0 until wmArr.length()) {
                        val msg = wmArr.optString(i).trim()
                        if (msg.isNotEmpty() && !msg.contains("并无", true)) {
                            warnings.add(
                                WeatherWarning(
                                    code = "HKO",
                                    name = msg.take(18),
                                    level = classifyHkoWarningLevel("", msg),
                                    details = msg,
                                )
                            )
                        }
                    }
                }
            }
            warnings.sortByDescending { it.level }

            // 9-day forecast -> today high/low + next 3 days
            var high = temp + 2
            var low = temp - 3
            var general = ""
            val fc = mutableListOf<ForecastItem>()
            if (fnd != null) {
                general = fnd.optString("generalSituation").trim()
                val arr = fnd.optJSONArray("weatherForecast")
                val todayKey = SimpleDateFormat("yyyyMMdd", Locale.US).format(Date())
                val dayLabels = listOf("明天", "后天")
                if (arr != null && arr.length() > 0) {
                    val startIdx = if (arr.getJSONObject(0).optString("forecastDate") == todayKey) {
                        val today = arr.getJSONObject(0)
                        high = today.optJSONObject("forecastMaxtemp")?.optDouble("value", high.toDouble())?.roundToInt() ?: high
                        low = today.optJSONObject("forecastMintemp")?.optDouble("value", low.toDouble())?.roundToInt() ?: low
                        1
                    } else 0
                    for (off in 0 until 3) {
                        val idx = startIdx + off
                        if (idx >= arr.length()) break
                        val f = arr.getJSONObject(idx)
                        val dl = if (off < dayLabels.size) dayLabels[off]
                        else f.optString("week").replace("星期", "周")
                        val (dc, _) = mapHkoIcon(f.optInt("ForecastIcon", 50))
                        fc.add(
                            ForecastItem(
                                dayLabel = dl.ifBlank { "后日" },
                                code = dc,
                                high = f.optJSONObject("forecastMaxtemp")?.optDouble("value", 25.0)?.roundToInt() ?: 25,
                                low = f.optJSONObject("forecastMintemp")?.optDouble("value", 19.0)?.roundToInt() ?: 19,
                            )
                        )
                    }
                }
            }

            // Strictly official HKO Open Data ONLY — never send user coordinates to any third-party host.
            // Parse rough Beaufort wind speed from fnd.forecastWind if available (optional display).
            var windKmh = 0
            val todayWind = fnd?.optJSONArray("weatherForecast")?.optJSONObject(0)?.optString("forecastWind").orEmpty()
            val numMatch = Regex("(\\d+)").findAll(todayWind).map { it.value.toIntOrNull() ?: 0 }.toList()
            if (numMatch.isNotEmpty()) {
                val bft = numMatch.last().coerceIn(0, 12)
                windKmh = when (bft) {
                    0 -> 0; 1 -> 4; 2 -> 9; 3 -> 16; 4 -> 24; 5 -> 34; 6 -> 44
                    7 -> 56; 8 -> 68; 9 -> 82; 10 -> 96; 11 -> 110; else -> 125
                }
            }

            val updated = SimpleDateFormat("HH:mm", Locale.getDefault()).format(Date())
            WeatherData(
                valid = true,
                city = city,
                lat = lat,
                lon = lon,
                code = code,
                temp = temp,
                feelsLike = temp,
                high = high,
                low = low,
                humidity = humidity,
                windKmh = windKmh,
                aqi = 0,
                uvIndex = uvVal,
                conditionText = condLabel,
                generalSituation = general,
                updatedTime = updated,
                source = "HKO",
                warnings = warnings,
                forecast = fc,
            )
        }

    private fun fetchOpenMeteoWeather(city: String, lat: Double, lon: Double): Result<WeatherData> =
        runCatching {
            // Round coordinates to ~11km (0.1°) so precise location is never sent externally.
            val cLat = (lat * 10.0).roundToInt() / 10.0
            val cLon = (lon * 10.0).roundToInt() / 10.0
            val wUrl = "https://api.open-meteo.com/v1/forecast?latitude=$cLat&longitude=$cLon" +
                "&current=temperature_2m,relative_humidity_2m,apparent_temperature,weather_code,wind_speed_10m" +
                "&daily=weather_code,temperature_2m_max,temperature_2m_min&timezone=auto&forecast_days=4"
            val wJson = httpGetJson(wUrl)
            val cur = wJson.getJSONObject("current")
            val daily = wJson.getJSONObject("daily")
            val wmo = cur.optInt("weather_code")
            val (code, label) = mapWmo(wmo)

            val fc = mutableListOf<ForecastItem>()
            val dCodes = daily.getJSONArray("weather_code")
            val dMax = daily.getJSONArray("temperature_2m_max")
            val dMin = daily.getJSONArray("temperature_2m_min")
            val dayLabels = listOf("今天", "明天", "后天", "大后天")
            val cal = Calendar.getInstance()
            val weekFmt = SimpleDateFormat("E", Locale.CHINA)
            for (i in 1..3) {
                if (i >= dCodes.length()) break
                cal.time = Date()
                cal.add(Calendar.DAY_OF_YEAR, i)
                val dl = if (i <= 2) dayLabels[i] else weekFmt.format(cal.time)
                val (dc, _) = mapWmo(dCodes.optInt(i))
                fc.add(
                    ForecastItem(
                        dayLabel = dl,
                        code = dc,
                        high = dMax.optDouble(i).roundToInt(),
                        low = dMin.optDouble(i).roundToInt(),
                    )
                )
            }

            val aqi = runCatching {
                val aqJson = httpGetJson(
                    "https://air-quality-api.open-meteo.com/v1/air-quality?latitude=$cLat&longitude=$cLon&current=us_aqi"
                )
                aqJson.getJSONObject("current").optInt("us_aqi", 32)
            }.getOrDefault(32)

            val updated = SimpleDateFormat("HH:mm", Locale.getDefault()).format(Date())
            WeatherData(
                valid = true,
                city = city,
                lat = lat,
                lon = lon,
                code = code,
                temp = cur.optDouble("temperature_2m").roundToInt(),
                feelsLike = cur.optDouble("apparent_temperature").roundToInt(),
                high = dMax.optDouble(0).roundToInt(),
                low = dMin.optDouble(0).roundToInt(),
                humidity = cur.optDouble("relative_humidity_2m").roundToInt(),
                windKmh = cur.optDouble("wind_speed_10m").roundToInt(),
                aqi = aqi,
                uvIndex = -1,
                conditionText = label,
                generalSituation = "",
                updatedTime = updated,
                source = "OpenMeteo",
                warnings = emptyList(),
                forecast = fc,
            )
        }

    /** Classify HKO warning severity: 1=amber/advisory, 2=red/high, 3=extreme (Black rain / TC8-10). */
    fun classifyHkoWarningLevel(code: String, name: String): Int {
        val c = code.uppercase(Locale.ROOT)
        return when {
            c == "WRAINB" || c.startsWith("TC8") || c == "TC9" || c == "TC10" ||
                name.contains("黑色暴雨") || name.contains("八号") || name.contains("九号") || name.contains("十号") -> 3
            c == "WRAINR" || c == "WFIRER" || c == "TC3" || c == "WTMW" || c == "WL" ||
                name.contains("红色暴雨") || name.contains("红色火灾") || name.contains("三号") || name.contains("海啸") -> 2
            else -> 1
        }
    }

    private fun hkoWarningNameFallback(code: String): String = when (code.uppercase(Locale.ROOT)) {
        "TC1" -> "一号戒备信号"
        "TC3" -> "三号强风信号"
        "TC8NE" -> "八号东北烈风信号"
        "TC8SE" -> "八号东南烈风信号"
        "TC8NW" -> "八号西北烈风信号"
        "TC8SW" -> "八号西南烈风信号"
        "TC9" -> "九号烈风增强信号"
        "TC10" -> "十号飓风信号"
        "WRAINA" -> "黄色暴雨警告信号"
        "WRAINR" -> "红色暴雨警告信号"
        "WRAINB" -> "黑色暴雨警告信号"
        "WTS" -> "雷暴警告"
        "WHOT" -> "酷热天气警告"
        "WCOLD" -> "寒冷天气警告"
        "WFIREY" -> "黄色火灾危险警告"
        "WFIRER" -> "红色火灾危险警告"
        "WMSGNL" -> "强烈季候风信号"
        "WFROST" -> "霜冻警告"
        "WL" -> "山泥倾泻警告"
        "WTMW" -> "海啸警告"
        else -> "天气警告"
    }

    /** Map official HKO icon numbers (50..93) to (watchIconId, simplifiedChineseLabel). */
    fun mapHkoIcon(icon: Int): Pair<Int, String> = when (icon) {
        50 -> 0 to "晴朗"
        51 -> 1 to "阳光间中"
        52 -> 1 to "短暂阳光"
        53 -> 3 to "几阵骤雨"
        54 -> 3 to "间中骤雨"
        60 -> 2 to "多云"
        61 -> 2 to "密云"
        62 -> 3 to "微雨"
        63 -> 3 to "雨"
        64 -> 3 to "大雨"
        65 -> 4 to "雷暴"
        70, 71, 72, 73, 74, 75, 77 -> 7 to "天色良好"
        76 -> 2 to "大致多云"
        80 -> 2 to "大风"
        81 -> 0 to "干燥"
        82 -> 2 to "潮湿"
        83, 84, 85 -> 6 to "有雾"
        90 -> 0 to "炎热"
        91 -> 1 to "温暖"
        92 -> 1 to "清凉"
        93 -> 2 to "寒冷"
        else -> 1 to "多云"
    }

    fun mapWmo(wmo: Int): Pair<Int, String> = when (wmo) {
        0 -> 0 to "晴"
        1, 2 -> 1 to "多云"
        3 -> 2 to "阴"
        45, 48 -> 6 to "雾"
        51, 53, 55, 56, 57, 61, 63, 65, 66, 67, 80, 81, 82 -> 3 to "雨"
        71, 73, 75, 77, 85, 86 -> 5 to "雪"
        95, 96, 99 -> 4 to "雷雨"
        else -> 1 to "多云"
    }
}
