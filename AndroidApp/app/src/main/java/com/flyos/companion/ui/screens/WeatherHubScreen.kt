package com.flyos.companion.ui.screens

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp
import com.flyos.companion.data.*
import com.flyos.companion.net.WeatherRepository
import com.flyos.companion.ui.components.*
import kotlinx.coroutines.launch

@Composable
fun WeatherHubScreen(
    weather: WeatherData,
    media: MediaInfo,
    settings: SyncSettings,
    onRefreshWeather: () -> Unit,
    onSelectCity: (CityOption) -> Unit,
    onUpdateSettings: (SyncSettings) -> Unit,
) {
    val scope = rememberCoroutineScope()
    var showCityDialog by remember { mutableStateOf(false) }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(horizontal = 16.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        Spacer(Modifier.height(4.dp))

        // Active Weather Warning Signals (Hong Kong Observatory Typhoon / Rainstorm / Thunderstorm / etc.)
        weather.warnings.forEach { warn ->
            var expanded by remember(warn.code, warn.issueTime) { mutableStateOf(false) }
            val (bg, fg) = when {
                warn.level >= 3 -> Color(0xFF4A121C) to Color(0xFFFF8A95)
                warn.level == 2 -> Color(0xFF4E1C19) to Color(0xFFF28B82)
                else -> Color(0xFF3E3008) to Color(0xFFFDD663)
            }
            Surface(
                shape = RoundedCornerShape(22.dp),
                color = bg,
                modifier = Modifier
                    .fillMaxWidth()
                    .clickable(enabled = warn.details.isNotBlank()) { expanded = !expanded },
            ) {
                Column(modifier = Modifier.padding(horizontal = 16.dp, vertical = 14.dp)) {
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(10.dp),
                    ) {
                        Icon(
                            imageVector = if (warn.level >= 2) Icons.Rounded.Warning else Icons.Rounded.WarningAmber,
                            contentDescription = null,
                            tint = fg,
                        )
                        Column(modifier = Modifier.weight(1f)) {
                            Text(warn.name, style = MaterialTheme.typography.titleMedium, color = fg)
                            val sub = buildString {
                                append("香港天文台")
                                if (warn.issueTime.isNotBlank()) append(" · ${warn.issueTime} 发出")
                                if (warn.code.isNotBlank() && warn.code != "HKO") append(" · ${warn.code}")
                            }
                            Text(sub, style = MaterialTheme.typography.labelMedium, color = fg.copy(alpha = 0.8f))
                        }
                        if (warn.details.isNotBlank()) {
                            Icon(
                                imageVector = if (expanded) Icons.Rounded.ExpandLess else Icons.Rounded.ExpandMore,
                                contentDescription = null,
                                tint = fg,
                            )
                        }
                    }
                    AnimatedVisibility(visible = expanded && warn.details.isNotBlank()) {
                        Text(
                            text = warn.details,
                            style = MaterialTheme.typography.bodyMedium,
                            color = fg.copy(alpha = 0.92f),
                            modifier = Modifier.padding(top = 10.dp),
                        )
                    }
                }
            }
        }

        // Google Weather hero card
        Surface(
            shape = RoundedCornerShape(32.dp),
            color = MaterialTheme.colorScheme.secondaryContainer,
            modifier = Modifier.fillMaxWidth(),
        ) {
            Column(modifier = Modifier.padding(22.dp)) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        modifier = Modifier.weight(1f),
                    ) {
                        Icon(
                            Icons.Rounded.LocationOn,
                            contentDescription = null,
                            tint = MaterialTheme.colorScheme.onSecondaryContainer,
                            modifier = Modifier.size(18.dp),
                        )
                        Spacer(Modifier.width(4.dp))
                        Text(
                            weather.city.ifBlank { "未选择城市" },
                            style = MaterialTheme.typography.titleMedium,
                            color = MaterialTheme.colorScheme.onSecondaryContainer,
                        )
                        if (weather.source.isNotBlank()) {
                            Spacer(Modifier.width(8.dp))
                            Surface(
                                shape = RoundedCornerShape(50),
                                color = MaterialTheme.colorScheme.surface.copy(alpha = 0.55f),
                            ) {
                                Text(
                                    text = if (weather.source == "HKO") "香港天文台" else "Open-Meteo",
                                    style = MaterialTheme.typography.labelSmall,
                                    color = MaterialTheme.colorScheme.onSecondaryContainer,
                                    modifier = Modifier.padding(horizontal = 8.dp, vertical = 3.dp),
                                )
                            }
                        }
                    }
                    FilledTonalIconButton(onClick = { showCityDialog = true }) {
                        Icon(Icons.Rounded.Search, contentDescription = "搜索城市")
                    }
                    FilledTonalIconButton(onClick = onRefreshWeather) {
                        Icon(Icons.Rounded.Refresh, contentDescription = "刷新天气")
                    }
                }

                Spacer(Modifier.height(12.dp))

                Row(verticalAlignment = Alignment.CenterVertically) {
                    Icon(
                        imageVector = weatherIcon(weather.code),
                        contentDescription = null,
                        tint = weatherTint(weather.code),
                        modifier = Modifier.size(72.dp),
                    )
                    Spacer(Modifier.width(20.dp))
                    Column {
                        Text(
                            text = if (weather.valid) "${weather.temp}°" else "--°",
                            style = MaterialTheme.typography.displayLarge,
                            color = MaterialTheme.colorScheme.onSecondaryContainer,
                        )
                        Text(
                            text = if (weather.valid) {
                                "${weather.conditionText} · 体感 ${weather.feelsLike}° · ↑${weather.high}° ↓${weather.low}°"
                            } else {
                                "香港自动调用香港天文台实时天气与预警"
                            },
                            style = MaterialTheme.typography.bodyMedium,
                            color = MaterialTheme.colorScheme.onSecondaryContainer.copy(alpha = 0.85f),
                        )
                    }
                }

                if (weather.valid && weather.generalSituation.isNotBlank()) {
                    Spacer(Modifier.height(10.dp))
                    Text(
                        text = weather.generalSituation,
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSecondaryContainer.copy(alpha = 0.78f),
                    )
                }

                if (weather.valid) {
                    Spacer(Modifier.height(16.dp))
                    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                        WeatherMetricChip("湿度", "${weather.humidity}%", Modifier.weight(1f))
                        WeatherMetricChip("风速", if (weather.windKmh > 0) "${weather.windKmh} km/h" else "—", Modifier.weight(1f))
                        if (weather.uvIndex >= 0) {
                            WeatherMetricChip("紫外线", "${weather.uvIndex}", Modifier.weight(1f))
                        } else if (weather.aqi > 0) {
                            WeatherMetricChip("空气 AQI", "${weather.aqi}", Modifier.weight(1f))
                        } else {
                            WeatherMetricChip("紫外线", "夜间", Modifier.weight(1f))
                        }
                    }
                    if (weather.source != "HKO") {
                        Spacer(Modifier.height(10.dp))
                        FilledTonalButton(
                            onClick = { onSelectCity(WeatherRepository.PRESET_CITIES.first()) },
                            shape = RoundedCornerShape(50),
                        ) {
                            Icon(Icons.Rounded.LocationOn, null, modifier = Modifier.size(16.dp))
                            Spacer(Modifier.width(6.dp))
                            Text("切换到香港天文台（含预警信号）")
                        }
                    } else if (weather.warnings.isEmpty()) {
                        Spacer(Modifier.height(10.dp))
                        Row(
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(6.dp),
                        ) {
                            Icon(
                                Icons.Rounded.VerifiedUser,
                                contentDescription = null,
                                tint = Color(0xFF7DDB98),
                                modifier = Modifier.size(16.dp),
                            )
                            Text(
                                "香港天文台当前无生效天气警告信号",
                                style = MaterialTheme.typography.labelMedium,
                                color = MaterialTheme.colorScheme.onSecondaryContainer.copy(alpha = 0.8f),
                            )
                        }
                    }
                }
            }
        }

        // 3-day outlook
        if (weather.forecast.isNotEmpty()) {
            SectionHeader("未来三天预报")
            Surface(
                shape = RoundedCornerShape(26.dp),
                color = MaterialTheme.colorScheme.surfaceContainer,
                modifier = Modifier.fillMaxWidth(),
            ) {
                Column(modifier = Modifier.padding(horizontal = 18.dp, vertical = 12.dp)) {
                    weather.forecast.forEachIndexed { idx, f ->
                        Row(
                            modifier = Modifier.fillMaxWidth().padding(vertical = 8.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Text(f.dayLabel, style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f))
                            Icon(weatherIcon(f.code), null, tint = weatherTint(f.code), modifier = Modifier.size(26.dp))
                            Spacer(Modifier.width(18.dp))
                            Text(
                                "${f.high}° / ${f.low}°",
                                style = MaterialTheme.typography.titleMedium,
                                color = MaterialTheme.colorScheme.onSurfaceVariant,
                            )
                        }
                        if (idx < weather.forecast.lastIndex) {
                            HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
                        }
                    }
                }
            }
        }

        // Active Media Card
        if (media.title.isNotBlank()) {
            SectionHeader("正在同步媒体")
            Surface(
                shape = RoundedCornerShape(26.dp),
                color = MaterialTheme.colorScheme.surfaceContainer,
                modifier = Modifier.fillMaxWidth(),
            ) {
                Row(
                    modifier = Modifier.padding(18.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(14.dp),
                ) {
                    Icon(Icons.Rounded.MusicNote, null, tint = MaterialTheme.colorScheme.primary, modifier = Modifier.size(32.dp))
                    Column(modifier = Modifier.weight(1f)) {
                        Text(media.title, style = MaterialTheme.typography.titleMedium, maxLines = 1)
                        Text(media.artist, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant, maxLines = 1)
                    }
                    Text(if (media.playing) "播放中" else "已暂停", style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.primary)
                }
            }
        }

        // Phone data bridge switches
        SectionHeader("手机数据提供服务")
        Surface(
            shape = RoundedCornerShape(26.dp),
            color = MaterialTheme.colorScheme.surfaceContainer,
            modifier = Modifier.fillMaxWidth(),
        ) {
            Column(modifier = Modifier.padding(horizontal = 18.dp, vertical = 8.dp)) {
                BridgeToggleRow(
                    Icons.Rounded.Cloud,
                    "同步天气到手表",
                    "每 ${settings.weatherIntervalMin} 分钟自动更新（含预警信号）",
                    settings.syncWeather,
                ) { onUpdateSettings(settings.copy(syncWeather = it)) }
                HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
                BridgeToggleRow(
                    Icons.Rounded.MyLocation,
                    "使用手机定位",
                    "自动跟随当前所在位置",
                    settings.useGpsLocation,
                ) { onUpdateSettings(settings.copy(useGpsLocation = it)) }
                HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
                BridgeToggleRow(
                    Icons.Rounded.Notifications,
                    "转发通知与消息",
                    "微信/QQ/短信及快捷回复",
                    settings.syncNotifications,
                ) { onUpdateSettings(settings.copy(syncNotifications = it)) }
                HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
                BridgeToggleRow(
                    Icons.Rounded.LibraryMusic,
                    "同步媒体控制",
                    "在手表查看歌名并切歌",
                    settings.syncMedia,
                ) { onUpdateSettings(settings.copy(syncMedia = it)) }
                HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
                BridgeToggleRow(
                    Icons.Rounded.Schedule,
                    "同步手机时间与时区",
                    "离线也能校准手表 RTC",
                    settings.syncTime,
                ) { onUpdateSettings(settings.copy(syncTime = it)) }
                HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
                BridgeToggleRow(
                    Icons.Rounded.BatteryChargingFull,
                    "同步手机电量",
                    "在手表配对页显示电量",
                    settings.syncPhoneBattery,
                ) { onUpdateSettings(settings.copy(syncPhoneBattery = it)) }
            }
        }

        // Extra spacing so content clears the floating Apple-style pill nav bar
        Spacer(Modifier.height(104.dp))
    }

    if (showCityDialog) {
        var query by remember { mutableStateOf("") }
        var results by remember { mutableStateOf<List<CityOption>>(emptyList()) }
        var loading by remember { mutableStateOf(false) }

        AlertDialog(
            onDismissRequest = { showCityDialog = false },
            title = { Text("选择城市") },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    Row(
                        modifier = Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()),
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        WeatherRepository.PRESET_CITIES.forEach { preset ->
                            FilterChip(
                                selected = weather.city == preset.name,
                                onClick = {
                                    onSelectCity(preset)
                                    showCityDialog = false
                                },
                                label = {
                                    Text(if (preset.name == "香港") "香港（天文台）" else preset.name)
                                },
                            )
                        }
                    }
                    OutlinedTextField(
                        value = query,
                        onValueChange = { query = it },
                        placeholder = { Text("例如：香港、深圳、北京、Tokyo") },
                        singleLine = true,
                        trailingIcon = {
                            IconButton(
                                onClick = {
                                    if (query.isNotBlank()) {
                                        loading = true
                                        scope.launch {
                                            results = WeatherRepository.searchCities(query).getOrDefault(emptyList())
                                            loading = false
                                        }
                                    }
                                }
                            ) {
                                Icon(Icons.Rounded.Search, null)
                            }
                        },
                        shape = RoundedCornerShape(16.dp),
                    )
                    if (loading) LinearProgressIndicator(modifier = Modifier.fillMaxWidth())
                    results.forEach { c ->
                        Surface(
                            onClick = {
                                onSelectCity(c)
                                showCityDialog = false
                            },
                            shape = RoundedCornerShape(14.dp),
                            color = MaterialTheme.colorScheme.surfaceContainerHigh,
                            modifier = Modifier.fillMaxWidth(),
                        ) {
                            Column(modifier = Modifier.padding(12.dp)) {
                                Text(c.name, style = MaterialTheme.typography.titleMedium)
                                Text(
                                    listOf(c.admin, c.country).filter { it.isNotBlank() }.joinToString(" · "),
                                    style = MaterialTheme.typography.bodyMedium,
                                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                                )
                            }
                        }
                    }
                }
            },
            confirmButton = {
                TextButton(onClick = { showCityDialog = false }) { Text("关闭") }
            },
        )
    }
}

@Composable
private fun WeatherMetricChip(label: String, value: String, modifier: Modifier = Modifier) {
    Surface(
        shape = RoundedCornerShape(18.dp),
        color = MaterialTheme.colorScheme.surface.copy(alpha = 0.5f),
        modifier = modifier,
    ) {
        Column(
            modifier = Modifier.padding(vertical = 10.dp, horizontal = 8.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
        ) {
            Text(label, style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
            Spacer(Modifier.height(2.dp))
            Text(value, style = MaterialTheme.typography.titleMedium)
        }
    }
}

@Composable
private fun BridgeToggleRow(
    icon: androidx.compose.ui.graphics.vector.ImageVector,
    title: String,
    subtitle: String,
    checked: Boolean,
    onCheckedChange: (Boolean) -> Unit,
) {
    Row(
        modifier = Modifier.fillMaxWidth().padding(vertical = 10.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Icon(icon, null, tint = MaterialTheme.colorScheme.primary)
        Spacer(Modifier.width(14.dp))
        Column(modifier = Modifier.weight(1f)) {
            Text(title, style = MaterialTheme.typography.titleMedium)
            Text(subtitle, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        Switch(checked = checked, onCheckedChange = onCheckedChange)
    }
}
