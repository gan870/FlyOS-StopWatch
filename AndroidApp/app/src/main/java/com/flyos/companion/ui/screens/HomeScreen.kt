package com.flyos.companion.ui.screens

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
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.flyos.companion.data.*
import com.flyos.companion.ui.components.*

@Composable
fun HomeScreen(
    pairing: PairingConfig,
    status: WatchStatus,
    weather: WeatherData,
    error: String?,
    onScanQr: () -> Unit,
    onSyncTime: () -> Unit,
    onFindWatch: () -> Unit,
    onRefreshWeather: () -> Unit,
    onOpenMessages: () -> Unit,
    onOpenWeather: () -> Unit,
    onAdjustBrightness: (Int) -> Unit,
    onAdjustVolume: (Int) -> Unit,
) {
    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(horizontal = 16.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        Spacer(Modifier.height(4.dp))

        // Hero Pixel Watch Card
        Surface(
            shape = RoundedCornerShape(28.dp),
            color = MaterialTheme.colorScheme.surfaceContainer,
            modifier = Modifier.fillMaxWidth(),
        ) {
            Row(
                modifier = Modifier.padding(20.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(18.dp),
            ) {
                WatchDialPreview(
                    online = status.online,
                    battery = status.battery,
                    charging = status.charging,
                    weatherTemp = if (weather.valid) weather.temp else null,
                    size = 128.dp,
                )
                Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    Text(
                        text = if (pairing.paired) pairing.watchName else "M5Stack StopWatch",
                        style = MaterialTheme.typography.titleLarge,
                        color = MaterialTheme.colorScheme.onSurface,
                    )
                    val badgeColor = when {
                        !pairing.paired -> MaterialTheme.colorScheme.surfaceContainerHigh
                        status.online -> MaterialTheme.colorScheme.tertiaryContainer
                        else -> MaterialTheme.colorScheme.errorContainer
                    }
                    val badgeTextColor = when {
                        !pairing.paired -> MaterialTheme.colorScheme.onSurfaceVariant
                        status.online -> MaterialTheme.colorScheme.onTertiaryContainer
                        else -> MaterialTheme.colorScheme.onErrorContainer
                    }
                    Surface(shape = RoundedCornerShape(50), color = badgeColor) {
                        Row(
                            modifier = Modifier.padding(horizontal = 10.dp, vertical = 4.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(6.dp),
                        ) {
                            Icon(
                                imageVector = when {
                                    !pairing.paired -> Icons.Rounded.QrCodeScanner
                                    status.online -> Icons.Rounded.CheckCircle
                                    else -> Icons.Rounded.WifiOff
                                },
                                contentDescription = null,
                                tint = badgeTextColor,
                                modifier = Modifier.size(14.dp),
                            )
                            Text(
                                text = when {
                                    status.online && status.transport.isNotBlank() ->
                                        "已连接 · ${status.transport} · ${status.battery}%"
                                    !pairing.paired -> "未配对"
                                    status.online -> "已连接 · ${status.battery}%"
                                    else -> "等待上线"
                                },
                                style = MaterialTheme.typography.labelMedium,
                                color = badgeTextColor,
                            )
                        }
                    }
                    if (pairing.paired && status.wifiSsid.isNotBlank()) {
                        Text(
                            text = "${status.wifiSsid} · ${pairing.watchIp}",
                            style = MaterialTheme.typography.bodyMedium,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                            maxLines = 1,
                        )
                    } else if (!pairing.paired) {
                        Text(
                            text = "手表设置 → 手机配对 → 扫码",
                            style = MaterialTheme.typography.bodyMedium,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                    }
                }
            }
        }

        if (!error.isNullOrBlank()) {
            Surface(
                shape = RoundedCornerShape(20.dp),
                color = MaterialTheme.colorScheme.errorContainer,
                modifier = Modifier.fillMaxWidth(),
            ) {
                Row(
                    modifier = Modifier.padding(horizontal = 16.dp, vertical = 12.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    Icon(
                        Icons.Rounded.WarningAmber,
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.onErrorContainer,
                    )
                    Text(
                        error,
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onErrorContainer,
                    )
                }
            }
        }

        // Primary action if unpaired
        if (!pairing.paired) {
            Button(
                onClick = onScanQr,
                modifier = Modifier.fillMaxWidth().height(56.dp),
                shape = RoundedCornerShape(28.dp),
            ) {
                Icon(Icons.Rounded.QrCodeScanner, contentDescription = null)
                Spacer(Modifier.width(10.dp))
                Text("扫描手表二维码配对", style = MaterialTheme.typography.titleMedium)
            }
        } else {
            // 2x2 Quick Control Pills
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                QuickPillButton(
                    icon = Icons.Rounded.Schedule,
                    label = "同步时间",
                    onClick = onSyncTime,
                    containerColor = MaterialTheme.colorScheme.primaryContainer,
                    contentColor = MaterialTheme.colorScheme.onPrimaryContainer,
                    modifier = Modifier.weight(1f),
                )
                QuickPillButton(
                    icon = Icons.Rounded.NotificationsActive,
                    label = "响铃找表",
                    onClick = onFindWatch,
                    containerColor = MaterialTheme.colorScheme.secondaryContainer,
                    contentColor = MaterialTheme.colorScheme.onSecondaryContainer,
                    modifier = Modifier.weight(1f),
                )
            }
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                QuickPillButton(
                    icon = Icons.Rounded.CloudSync,
                    label = "推送天气",
                    onClick = onRefreshWeather,
                    modifier = Modifier.weight(1f),
                )
                QuickPillButton(
                    icon = Icons.Rounded.Chat,
                    label = "发消息",
                    onClick = onOpenMessages,
                    modifier = Modifier.weight(1f),
                )
            }
        }

        // Live Weather Glance Card (Google Weather tonal style)
        Surface(
            onClick = onOpenWeather,
            shape = RoundedCornerShape(28.dp),
            color = MaterialTheme.colorScheme.surfaceContainer,
            modifier = Modifier.fillMaxWidth(),
        ) {
            Row(
                modifier = Modifier.padding(20.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Icon(
                    imageVector = weatherIcon(weather.code),
                    contentDescription = null,
                    tint = weatherTint(weather.code),
                    modifier = Modifier.size(46.dp),
                )
                Spacer(Modifier.width(16.dp))
                Column(modifier = Modifier.weight(1f)) {
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        Text(
                            text = if (weather.valid) "${weather.city} · ${weather.conditionText}" else "点击配置天气与位置",
                            style = MaterialTheme.typography.titleMedium,
                            color = MaterialTheme.colorScheme.onSurface,
                        )
                        if (weather.source == "HKO") {
                            Surface(
                                shape = RoundedCornerShape(50),
                                color = MaterialTheme.colorScheme.secondaryContainer,
                            ) {
                                Text(
                                    "天文台",
                                    style = MaterialTheme.typography.labelSmall,
                                    color = MaterialTheme.colorScheme.onSecondaryContainer,
                                    modifier = Modifier.padding(horizontal = 6.dp, vertical = 2.dp),
                                )
                            }
                        }
                    }
                    Spacer(Modifier.height(2.dp))
                    Text(
                        text = if (weather.valid) {
                            "最高 ${weather.high}° / 最低 ${weather.low}° · 湿度 ${weather.humidity}%"
                        } else {
                            "香港调用香港天文台实时数据与预警信号"
                        },
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                    weather.primaryWarning?.let { warn ->
                        Spacer(Modifier.height(4.dp))
                        Surface(
                            shape = RoundedCornerShape(50),
                            color = if (warn.level >= 2) androidx.compose.ui.graphics.Color(0xFF4E1C19)
                            else androidx.compose.ui.graphics.Color(0xFF3E3008),
                        ) {
                            Text(
                                text = "⚠ ${warn.name}" + if (weather.warnings.size > 1) " (+${weather.warnings.size - 1})" else "",
                                style = MaterialTheme.typography.labelSmall,
                                color = if (warn.level >= 2) androidx.compose.ui.graphics.Color(0xFFF28B82)
                                else androidx.compose.ui.graphics.Color(0xFFFDD663),
                                modifier = Modifier.padding(horizontal = 8.dp, vertical = 3.dp),
                                maxLines = 1,
                            )
                        }
                    }
                }
                if (weather.valid) {
                    Text(
                        text = "${weather.temp}°",
                        style = MaterialTheme.typography.headlineLarge,
                        fontWeight = FontWeight.Medium,
                        color = MaterialTheme.colorScheme.primary,
                    )
                }
            }
        }

        // Quick Brightness & Volume Sliders when paired
        if (pairing.paired) {
            var brightSlider by remember(status.brightness) { mutableFloatStateOf(status.brightness.toFloat()) }
            var volSlider by remember(status.volume) { mutableFloatStateOf(status.volume.toFloat()) }

            Surface(
                shape = RoundedCornerShape(28.dp),
                color = MaterialTheme.colorScheme.surfaceContainer,
                modifier = Modifier.fillMaxWidth(),
            ) {
                Column(modifier = Modifier.padding(20.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Icon(Icons.Rounded.Brightness6, null, tint = MaterialTheme.colorScheme.primary)
                        Spacer(Modifier.width(12.dp))
                        Text("手表亮度", style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f))
                        Text("${brightSlider.toInt()}%", style = MaterialTheme.typography.labelLarge, color = MaterialTheme.colorScheme.primary)
                    }
                    Slider(
                        value = brightSlider,
                        onValueChange = { brightSlider = it },
                        onValueChangeFinished = { onAdjustBrightness(brightSlider.toInt()) },
                        valueRange = 10f..100f,
                    )
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Icon(Icons.Rounded.VolumeUp, null, tint = MaterialTheme.colorScheme.secondary)
                        Spacer(Modifier.width(12.dp))
                        Text("手表音量", style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f))
                        Text("${volSlider.toInt()}%", style = MaterialTheme.typography.labelLarge, color = MaterialTheme.colorScheme.secondary)
                    }
                    Slider(
                        value = volSlider,
                        onValueChange = { volSlider = it },
                        onValueChangeFinished = { onAdjustVolume(volSlider.toInt()) },
                        valueRange = 0f..100f,
                    )
                }
            }
        }

        // Extra spacing so content clears the floating Apple-style pill nav bar
        Spacer(Modifier.height(104.dp))
    }
}
