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
import androidx.compose.ui.unit.dp
import com.flyos.companion.data.PairingConfig
import com.flyos.companion.data.WatchStatus
import com.flyos.companion.ui.components.SectionHeader

@Composable
fun DeviceSettingsScreen(
    pairing: PairingConfig,
    status: WatchStatus,
    onScanQr: () -> Unit,
    onConnectBle: () -> Unit,
    onManualPair: (ip: String, port: Int, code: String) -> Unit,
    onFindWatch: () -> Unit,
    onSyncTime: () -> Unit,
    onSetLanguage: (Int) -> Unit,
    onUnpair: () -> Unit,
) {
    var showManualDialog by remember { mutableStateOf(false) }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(horizontal = 16.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        Spacer(Modifier.height(4.dp))

        // Featured pairing card
        Surface(
            onClick = onScanQr,
            shape = RoundedCornerShape(28.dp),
            color = MaterialTheme.colorScheme.primaryContainer,
            modifier = Modifier.fillMaxWidth(),
        ) {
            Row(
                modifier = Modifier.padding(20.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(16.dp),
            ) {
                Surface(shape = RoundedCornerShape(18.dp), color = MaterialTheme.colorScheme.primary) {
                    Icon(
                        Icons.Rounded.QrCodeScanner,
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.onPrimary,
                        modifier = Modifier.padding(14.dp).size(28.dp),
                    )
                }
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        if (pairing.paired) "重新扫描二维码配对" else "扫描手表二维码",
                        style = MaterialTheme.typography.titleMedium,
                        color = MaterialTheme.colorScheme.onPrimaryContainer,
                    )
                    Text(
                        "连接同一 Wi-Fi 后，打开手表设置 → 手机配对",
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onPrimaryContainer.copy(alpha = 0.85f),
                    )
                }
                Icon(Icons.Rounded.ChevronRight, null, tint = MaterialTheme.colorScheme.onPrimaryContainer)
            }
        }

        // Dual-channel quick buttons: Bluetooth BLE direct + Manual IP fallback
        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            FilledTonalButton(
                onClick = onConnectBle,
                modifier = Modifier.weight(1f).height(48.dp),
                shape = RoundedCornerShape(24.dp),
            ) {
                Icon(Icons.Rounded.Bluetooth, null, modifier = Modifier.size(18.dp))
                Spacer(Modifier.width(6.dp))
                Text(if (status.transport == "BLE") "蓝牙已连接" else "蓝牙直连")
            }
            OutlinedButton(
                onClick = { showManualDialog = true },
                modifier = Modifier.weight(1f).height(48.dp),
                shape = RoundedCornerShape(24.dp),
            ) {
                Icon(Icons.Rounded.Pin, null, modifier = Modifier.size(18.dp))
                Spacer(Modifier.width(6.dp))
                Text("手动配对")
            }
        }

        if (pairing.paired) {
            SectionHeader("已连接设备")
            Surface(
                shape = RoundedCornerShape(26.dp),
                color = MaterialTheme.colorScheme.surfaceContainer,
                modifier = Modifier.fillMaxWidth(),
            ) {
                Column(modifier = Modifier.padding(18.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    InfoRow("设备名称", pairing.watchName)
                    HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
                    InfoRow("局域网地址", "${pairing.watchIp}:${pairing.watchPort}")
                    HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
                    InfoRow("设备 ID", pairing.deviceId.ifBlank { "-" })
                    HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
                    InfoRow("固件版本", "Fly OS ${status.fwVersion}")
                    HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
                    InfoRow(
                        "连接状态",
                        if (status.online) "在线 (${status.transport.ifBlank { "Wi-Fi" }})" else "离线",
                    )
                }
            }

            SectionHeader("手表语言")
            SingleChoiceSegmentedButtonRow(modifier = Modifier.fillMaxWidth()) {
                val langs = listOf("简体", "繁體", "EN")
                langs.forEachIndexed { idx, label ->
                    SegmentedButton(
                        selected = status.lang == idx,
                        onClick = { onSetLanguage(idx) },
                        shape = SegmentedButtonDefaults.itemShape(idx, langs.size),
                    ) {
                        Text(label)
                    }
                }
            }

            SectionHeader("设备操作")
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                FilledTonalButton(
                    onClick = onFindWatch,
                    modifier = Modifier.weight(1f).height(48.dp),
                    shape = RoundedCornerShape(24.dp),
                ) {
                    Icon(Icons.Rounded.NotificationsActive, null, modifier = Modifier.size(18.dp))
                    Spacer(Modifier.width(6.dp))
                    Text("查找手表")
                }
                FilledTonalButton(
                    onClick = onSyncTime,
                    modifier = Modifier.weight(1f).height(48.dp),
                    shape = RoundedCornerShape(24.dp),
                ) {
                    Icon(Icons.Rounded.Schedule, null, modifier = Modifier.size(18.dp))
                    Spacer(Modifier.width(6.dp))
                    Text("校时")
                }
            }

            FilledTonalButton(
                onClick = onUnpair,
                colors = ButtonDefaults.filledTonalButtonColors(
                    containerColor = MaterialTheme.colorScheme.errorContainer,
                    contentColor = MaterialTheme.colorScheme.onErrorContainer,
                ),
                modifier = Modifier.fillMaxWidth().height(48.dp),
                shape = RoundedCornerShape(24.dp),
            ) {
                Icon(Icons.Rounded.LinkOff, null, modifier = Modifier.size(18.dp))
                Spacer(Modifier.width(8.dp))
                Text("断开配对")
            }
        }

        SectionHeader("关于")
        Surface(
            shape = RoundedCornerShape(26.dp),
            color = MaterialTheme.colorScheme.surfaceContainer,
            modifier = Modifier.fillMaxWidth(),
        ) {
            Column(modifier = Modifier.padding(18.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Text("FlyWatch Companion 2.0", style = MaterialTheme.typography.titleMedium)
                Text(
                    "完全基于本地 Wi-Fi 局域网与 M5Stack StopWatch 直连，无需登录云端账号。天气由 Open-Meteo 提供，通知仅在你授权后在局域网内同步。",
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }

        Spacer(Modifier.height(16.dp))
    }

    if (showManualDialog) {
        var ip by remember { mutableStateOf(pairing.watchIp.ifBlank { "192.168.1." }) }
        var port by remember { mutableStateOf(pairing.watchPort.toString()) }
        var code by remember { mutableStateOf("") }

        AlertDialog(
            onDismissRequest = { showManualDialog = false },
            title = { Text("手动配对") },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    OutlinedTextField(
                        value = ip,
                        onValueChange = { ip = it },
                        label = { Text("手表 IP 地址") },
                        singleLine = true,
                        shape = RoundedCornerShape(14.dp),
                    )
                    OutlinedTextField(
                        value = port,
                        onValueChange = { port = it },
                        label = { Text("端口") },
                        singleLine = true,
                        shape = RoundedCornerShape(14.dp),
                    )
                    OutlinedTextField(
                        value = code,
                        onValueChange = { code = it },
                        label = { Text("4 位配对码") },
                        singleLine = true,
                        shape = RoundedCornerShape(14.dp),
                    )
                }
            },
            confirmButton = {
                Button(
                    onClick = {
                        onManualPair(ip.trim(), port.toIntOrNull() ?: 8765, code.trim())
                        showManualDialog = false
                    },
                    enabled = ip.isNotBlank() && code.length >= 4,
                ) { Text("配对") }
            },
            dismissButton = {
                TextButton(onClick = { showManualDialog = false }) { Text("取消") }
            },
        )
    }
}

@Composable
private fun InfoRow(label: String, value: String) {
    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
        Text(label, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
        Text(value, style = MaterialTheme.typography.titleMedium)
    }
}
