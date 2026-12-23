package com.flyos.companion.ui.screens

import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.Send
import androidx.compose.material.icons.rounded.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import com.flyos.companion.data.ChatMessage
import com.flyos.companion.data.PairingConfig
import com.flyos.companion.data.SyncSettings

@Composable
fun MessagesScreen(
    pairing: PairingConfig,
    messages: List<ChatMessage>,
    settings: SyncSettings,
    notifPermissionGranted: Boolean,
    onOpenNotifSettings: () -> Unit,
    onSendMessage: (String) -> Unit,
    onClearMessages: () -> Unit,
    onTogglePackage: (String) -> Unit,
) {
    var draft by remember { mutableStateOf("") }
    var showAppFilter by remember { mutableStateOf(false) }
    val listState = rememberLazyListState()

    LaunchedEffect(messages.size) {
        if (messages.isNotEmpty()) listState.animateScrollToItem(messages.size - 1)
    }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .padding(horizontal = 16.dp),
    ) {
        // Status & Permission card
        if (!notifPermissionGranted) {
            Surface(
                onClick = onOpenNotifSettings,
                shape = RoundedCornerShape(24.dp),
                color = MaterialTheme.colorScheme.secondaryContainer,
                modifier = Modifier.fillMaxWidth().padding(vertical = 6.dp),
            ) {
                Row(
                    modifier = Modifier.padding(16.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(12.dp),
                ) {
                    Icon(
                        Icons.Rounded.NotificationsActive,
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.onSecondaryContainer,
                    )
                    Column(modifier = Modifier.weight(1f)) {
                        Text(
                            "开启通知读取权限",
                            style = MaterialTheme.typography.titleMedium,
                            color = MaterialTheme.colorScheme.onSecondaryContainer,
                        )
                        Text(
                            "用于将微信/QQ/短信转发到手表，并支持手表快捷回复",
                            style = MaterialTheme.typography.bodyMedium,
                            color = MaterialTheme.colorScheme.onSecondaryContainer.copy(alpha = 0.85f),
                        )
                    }
                    Icon(Icons.Rounded.ChevronRight, null, tint = MaterialTheme.colorScheme.onSecondaryContainer)
                }
            }
        }

        // Action chips row
        Row(
            modifier = Modifier.fillMaxWidth().padding(vertical = 6.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            FilterChip(
                selected = settings.syncNotifications,
                onClick = { showAppFilter = true },
                leadingIcon = { Icon(Icons.Rounded.Tune, null, modifier = Modifier.size(16.dp)) },
                label = { Text("转发应用 (${settings.forwardPackages.size})") },
                shape = RoundedCornerShape(50),
            )
            Spacer(Modifier.weight(1f))
            if (messages.isNotEmpty()) {
                TextButton(onClick = onClearMessages) {
                    Icon(Icons.Rounded.DeleteOutline, null, modifier = Modifier.size(16.dp))
                    Spacer(Modifier.width(4.dp))
                    Text("清空")
                }
            }
        }

        // Message stream (Google Messages rounded bubbles)
        if (messages.isEmpty()) {
            Box(modifier = Modifier.weight(1f).fillMaxWidth(), contentAlignment = Alignment.Center) {
                Column(horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Icon(
                        Icons.Rounded.Forum,
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.5f),
                        modifier = Modifier.size(56.dp),
                    )
                    Text("暂无消息记录", style = MaterialTheme.typography.titleMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                    Text(
                        if (pairing.paired) "在下方输入消息即可实时推送到手表" else "配对后即可收发消息与同步通知",
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.75f),
                    )
                }
            }
        } else {
            LazyColumn(
                state = listState,
                modifier = Modifier.weight(1f).fillMaxWidth(),
                verticalArrangement = Arrangement.spacedBy(10.dp),
                contentPadding = PaddingValues(vertical = 8.dp),
            ) {
                items(messages, key = { "${it.id}_${it.fromWatch}" }) { msg ->
                    val isPhoneSent = !msg.fromWatch
                    Column(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalAlignment = if (isPhoneSent) Alignment.End else Alignment.Start,
                    ) {
                        Text(
                            text = "${msg.sender} · ${msg.app} · ${msg.time}",
                            style = MaterialTheme.typography.labelMedium,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                            modifier = Modifier.padding(horizontal = 8.dp, vertical = 2.dp),
                        )
                        Surface(
                            shape = RoundedCornerShape(
                                topStart = 22.dp,
                                topEnd = 22.dp,
                                bottomStart = if (isPhoneSent) 22.dp else 6.dp,
                                bottomEnd = if (isPhoneSent) 6.dp else 22.dp,
                            ),
                            color = if (isPhoneSent) {
                                MaterialTheme.colorScheme.primaryContainer
                            } else {
                                MaterialTheme.colorScheme.surfaceContainerHigh
                            },
                            modifier = Modifier.widthIn(max = 290.dp),
                        ) {
                            Text(
                                text = msg.text,
                                style = MaterialTheme.typography.bodyLarge,
                                color = if (isPhoneSent) {
                                    MaterialTheme.colorScheme.onPrimaryContainer
                                } else {
                                    MaterialTheme.colorScheme.onSurface
                                },
                                modifier = Modifier.padding(horizontal = 16.dp, vertical = 12.dp),
                            )
                        }
                    }
                }
            }
        }

        // Google Messages pill composer bar
        Surface(
            shape = RoundedCornerShape(28.dp),
            color = MaterialTheme.colorScheme.surfaceContainerHigh,
            modifier = Modifier
                .fillMaxWidth()
                .padding(top = 8.dp, bottom = 12.dp),
        ) {
            Row(
                modifier = Modifier.padding(start = 16.dp, end = 6.dp, top = 4.dp, bottom = 4.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                TextField(
                    value = draft,
                    onValueChange = { draft = it },
                    placeholder = { Text("发送消息到手表…") },
                    singleLine = true,
                    colors = TextFieldDefaults.colors(
                        focusedContainerColor = androidx.compose.ui.graphics.Color.Transparent,
                        unfocusedContainerColor = androidx.compose.ui.graphics.Color.Transparent,
                        focusedIndicatorColor = androidx.compose.ui.graphics.Color.Transparent,
                        unfocusedIndicatorColor = androidx.compose.ui.graphics.Color.Transparent,
                    ),
                    modifier = Modifier.weight(1f),
                )
                FilledIconButton(
                    onClick = {
                        val txt = draft.trim()
                        if (txt.isNotEmpty()) {
                            onSendMessage(txt)
                            draft = ""
                        }
                    },
                    enabled = draft.isNotBlank() && pairing.paired,
                ) {
                    Icon(Icons.AutoMirrored.Rounded.Send, contentDescription = "发送")
                }
            }
        }
    }

    if (showAppFilter) {
        val knownApps = listOf(
            "com.tencent.mm" to "微信 (WeChat)",
            "com.tencent.mobileqq" to "QQ",
            "com.google.android.apps.messaging" to "Google 信息",
            "com.android.mms" to "短信",
            "com.google.android.gm" to "Gmail",
            "org.telegram.messenger" to "Telegram",
            "com.whatsapp" to "WhatsApp",
            "com.alibaba.android.rimet" to "钉钉",
            "com.ss.android.lark" to "飞书",
        )
        AlertDialog(
            onDismissRequest = { showAppFilter = false },
            title = { Text("选择同步通知的应用") },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
                    knownApps.forEach { (pkg, label) ->
                        val checked = pkg in settings.forwardPackages
                        Row(
                            modifier = Modifier.fillMaxWidth().padding(vertical = 4.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Text(label, modifier = Modifier.weight(1f), style = MaterialTheme.typography.bodyLarge)
                            Switch(checked = checked, onCheckedChange = { onTogglePackage(pkg) })
                        }
                    }
                }
            },
            confirmButton = {
                TextButton(onClick = { showAppFilter = false }) { Text("完成") }
            },
        )
    }
}
