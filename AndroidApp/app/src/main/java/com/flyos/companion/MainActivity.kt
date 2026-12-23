package com.flyos.companion

import android.Manifest
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import android.provider.Settings
import androidx.core.content.ContextCompat
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.animateColorAsState
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.outlined.*
import androidx.compose.material.icons.rounded.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.app.NotificationManagerCompat
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.flyos.companion.data.*
import com.flyos.companion.net.PhoneMediaRepository
import com.flyos.companion.net.WatchApiClient
import com.flyos.companion.net.WeatherRepository
import com.flyos.companion.service.WatchSyncService
import com.flyos.companion.ui.screens.*
import com.flyos.companion.ui.theme.FlyWatchTheme
import kotlinx.coroutines.launch
import java.text.SimpleDateFormat
import java.util.*

private enum class Tab(val label: String, val icon: ImageVector, val selectedIcon: ImageVector) {
    Home("首页", Icons.Outlined.Watch, Icons.Rounded.Watch),
    Media("媒体", Icons.Outlined.PermMedia, Icons.Rounded.PermMedia),
    Messages("消息", Icons.Outlined.Chat, Icons.Rounded.Chat),
    Weather("天气", Icons.Outlined.WbSunny, Icons.Rounded.WbSunny),
    Device("设备", Icons.Outlined.Settings, Icons.Rounded.Settings),
}

class MainActivity : ComponentActivity() {

    private val permLauncher = registerForActivityResult(
        ActivityResultContracts.RequestMultiplePermissions()
    ) { }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        CompanionStore.init(this)
        WatchSyncService.start(this)

        val perms = mutableListOf(
            Manifest.permission.ACCESS_COARSE_LOCATION,
            Manifest.permission.ACCESS_FINE_LOCATION,
        )
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            perms.add(Manifest.permission.POST_NOTIFICATIONS)
            perms.add(Manifest.permission.READ_MEDIA_AUDIO)
            perms.add(Manifest.permission.READ_MEDIA_IMAGES)
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            perms.add(Manifest.permission.BLUETOOTH_SCAN)
            perms.add(Manifest.permission.BLUETOOTH_CONNECT)
        }
        permLauncher.launch(perms.toTypedArray())

        // Handle deep link m5sw://p?... if opened from system camera
        intent?.dataString?.takeIf { it.startsWith("m5sw://") }?.let { raw ->
            handleQrLink(raw)
        }

        setContent {
            FlyWatchTheme {
                FlyWatchApp()
            }
        }
    }

    private fun handleQrLink(raw: String) {
        val payload = WatchApiClient.parseQrPayload(raw) ?: return
        val (bat, chg) = WatchSyncService.readPhoneBattery(this)
        kotlinx.coroutines.CoroutineScope(kotlinx.coroutines.Dispatchers.Main).launch {
            WatchApiClient.pairByQr(payload, bat, chg).onSuccess { cfg ->
                CompanionStore.savePairing(cfg)
                WatchApiClient.syncTime(cfg)
                WatchSyncService.start(this@MainActivity)
            }.onFailure {
                CompanionStore.setError("配对失败：${it.message}")
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun FlyWatchApp() {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    val snackbarHostState = remember { SnackbarHostState() }

    val pairing by CompanionStore.pairing.collectAsStateWithLifecycle()
    val status by CompanionStore.status.collectAsStateWithLifecycle()
    val weather by CompanionStore.weather.collectAsStateWithLifecycle()
    val messages by CompanionStore.messages.collectAsStateWithLifecycle()
    val settings by CompanionStore.settings.collectAsStateWithLifecycle()
    val media by CompanionStore.media.collectAsStateWithLifecycle()
    val audioTracks by CompanionStore.audioTracks.collectAsStateWithLifecycle()
    val imageItems by CompanionStore.imageItems.collectAsStateWithLifecycle()
    val activeAudioId by CompanionStore.activeAudioId.collectAsStateWithLifecycle()
    val activeOutputWatch by CompanionStore.activeOutputWatch.collectAsStateWithLifecycle()
    val findPhoneAlert by CompanionStore.findPhoneAlert.collectAsStateWithLifecycle()
    val error by CompanionStore.lastError.collectAsStateWithLifecycle()

    var currentTab by remember { mutableStateOf(Tab.Home) }
    var showScanner by remember { mutableStateOf(false) }

    fun hasMediaPerm(): Boolean {
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            ContextCompat.checkSelfPermission(context, Manifest.permission.READ_MEDIA_AUDIO) == PackageManager.PERMISSION_GRANTED &&
                ContextCompat.checkSelfPermission(context, Manifest.permission.READ_MEDIA_IMAGES) == PackageManager.PERMISSION_GRANTED
        } else {
            ContextCompat.checkSelfPermission(context, Manifest.permission.READ_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED
        }
    }
    var mediaPermGranted by remember { mutableStateOf(hasMediaPerm()) }

    fun toast(msg: String) {
        scope.launch { snackbarHostState.showSnackbar(msg) }
    }

    fun scanAndPushMedia(notifyUser: Boolean = false) {
        val tracks = PhoneMediaRepository.scanAudio(context, 120)
        val imgs = PhoneMediaRepository.scanImages(context, 120)
        CompanionStore.updateAudioTracks(tracks)
        CompanionStore.updateImageItems(imgs)
        if (pairing.paired) {
            scope.launch {
                var aOk = true
                var iOk = true
                var errMsg = ""
                if (tracks.isNotEmpty()) {
                    WatchApiClient.pushAudioLibrary(pairing, tracks).onSuccess { missing ->
                        WatchApiClient.uploadGlyphs(pairing, missing, status.fontSizes)
                    }.onFailure { aOk = false; errMsg = it.message.orEmpty() }
                }
                if (imgs.isNotEmpty()) {
                    WatchApiClient.pushImageLibrary(pairing, imgs).onFailure { iOk = false; errMsg = it.message.orEmpty() }
                }
                if (notifyUser) {
                    if (aOk && iOk) toast("已同步 ${tracks.size} 首音频、${imgs.size} 张图片到手表")
                    else toast("同步媒体失败：$errMsg")
                }
            }
        } else if (notifyUser) {
            toast("已扫描 ${tracks.size} 首音频、${imgs.size} 张图片（配对后自动推送）")
        }
    }

    val mediaPermLauncher = androidx.activity.compose.rememberLauncherForActivityResult(
        ActivityResultContracts.RequestMultiplePermissions()
    ) {
        mediaPermGranted = hasMediaPerm()
        if (mediaPermGranted) scanAndPushMedia(notifyUser = true)
    }

    LaunchedEffect(currentTab, mediaPermGranted, pairing.paired, pairing.watchIp) {
        if (mediaPermGranted && (pairing.paired || currentTab == Tab.Media)) {
            scanAndPushMedia(notifyUser = false)
        }
    }

    val notifGranted = remember(currentTab) {
        NotificationManagerCompat.getEnabledListenerPackages(context).contains(context.packageName)
    }

    fun performPair(raw: String) {
        val payload = WatchApiClient.parseQrPayload(raw)
        if (payload == null) {
            toast("二维码格式无效，请扫描手表配对页上的二维码")
            return
        }
        val (bat, chg) = WatchSyncService.readPhoneBattery(context)
        scope.launch {
            WatchApiClient.pairByQr(payload, bat, chg).onSuccess { cfg ->
                CompanionStore.savePairing(cfg)
                CompanionStore.setError(null)
                WatchApiClient.syncTime(cfg)
                WatchSyncService.start(context)
                toast("已配对 ${cfg.watchName} (${cfg.watchIp})")
                currentTab = Tab.Home
            }.onFailure {
                toast("配对失败：${it.message}")
            }
        }
    }

    fun refreshWeather() {
        val w = CompanionStore.weather.value
        scope.launch {
            WeatherRepository.fetchWeather(w.city.ifBlank { "香港" }, w.lat, w.lon).onSuccess { fresh ->
                CompanionStore.updateWeather(fresh)
                val cfg = CompanionStore.pairing.value
                if (cfg.paired) {
                    WatchApiClient.pushWeather(cfg, fresh).onSuccess { missing ->
                        WatchApiClient.uploadGlyphs(cfg, missing, CompanionStore.status.value.fontSizes)
                    }
                }
                val src = if (fresh.source == "HKO") "香港天文台" else "Open-Meteo"
                val warnSuffix = fresh.primaryWarning?.let { " · ⚠${it.name}" } ?: ""
                toast("已更新($src)：${fresh.city} ${fresh.temp}° ${fresh.conditionText}$warnSuffix")
            }.onFailure {
                toast("获取天气失败：${it.message}")
            }
        }
    }

    if (showScanner) {
        QrScannerScreen(
            onQrDetected = { raw ->
                showScanner = false
                performPair(raw)
            },
            onClose = { showScanner = false },
        )
        return
    }

    Scaffold(
        snackbarHost = {
            SnackbarHost(
                hostState = snackbarHostState,
                modifier = Modifier.navigationBarsPadding().padding(bottom = 88.dp),
            )
        },
        topBar = {
            CenterAlignedTopAppBar(
                title = {
                    Text(
                        when (currentTab) {
                            Tab.Home -> "FlyWatch"
                            Tab.Media -> "音乐与相册"
                            Tab.Messages -> "消息"
                            Tab.Weather -> "天气与同步"
                            Tab.Device -> "设备与配对"
                        },
                        style = MaterialTheme.typography.titleLarge,
                    )
                },
                actions = {
                    IconButton(onClick = { showScanner = true }) {
                        Icon(Icons.Rounded.QrCodeScanner, contentDescription = "扫码配对")
                    }
                },
                colors = TopAppBarDefaults.centerAlignedTopAppBarColors(
                    containerColor = MaterialTheme.colorScheme.background,
                ),
            )
        },
    ) { innerPadding ->
        Box(
            modifier = Modifier
                .fillMaxSize()
                .padding(top = innerPadding.calculateTopPadding()),
        ) {
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .padding(bottom = if (currentTab == Tab.Media || currentTab == Tab.Messages || currentTab == Tab.Device) 92.dp else 0.dp),
            ) {
            when (currentTab) {
                Tab.Home -> HomeScreen(
                    pairing = pairing,
                    status = status,
                    weather = weather,
                    error = error,
                    onScanQr = { showScanner = true },
                    onSyncTime = {
                        scope.launch {
                            WatchApiClient.syncTime(pairing)
                                .onSuccess { toast("已同步时间到手表") }
                                .onFailure { toast("同步失败：${it.message}") }
                        }
                    },
                    onFindWatch = {
                        scope.launch {
                            WatchApiClient.updateWatchSettings(pairing, findWatch = true)
                                .onSuccess { toast("手表正在响铃提示") }
                                .onFailure { toast("发送失败：${it.message}") }
                        }
                    },
                    onRefreshWeather = { refreshWeather() },
                    onOpenMessages = { currentTab = Tab.Messages },
                    onOpenWeather = { currentTab = Tab.Weather },
                    onAdjustBrightness = { br ->
                        scope.launch { WatchApiClient.updateWatchSettings(pairing, brightness = br) }
                    },
                    onAdjustVolume = { vol ->
                        scope.launch { WatchApiClient.updateWatchSettings(pairing, volume = vol) }
                    },
                )

                Tab.Media -> MediaManagerScreen(
                    pairing = pairing,
                    tracks = audioTracks,
                    images = imageItems,
                    activeAudioId = activeAudioId,
                    outputWatch = activeOutputWatch,
                    mediaInfo = media,
                    hasPermission = mediaPermGranted,
                    onRequestPermission = {
                        val req = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                            arrayOf(Manifest.permission.READ_MEDIA_AUDIO, Manifest.permission.READ_MEDIA_IMAGES)
                        } else {
                            arrayOf(Manifest.permission.READ_EXTERNAL_STORAGE)
                        }
                        mediaPermLauncher.launch(req)
                    },
                    onRefresh = {
                        scanAndPushMedia(notifyUser = true)
                    },
                    onPlayOnPhone = { tr ->
                        PhoneMediaRepository.playOnPhone(context, tr)
                        if (pairing.paired) {
                            scope.launch {
                                WatchApiClient.pushMedia(
                                    pairing,
                                    MediaInfo(tr.title, tr.artist, true, 0, tr.durationSec),
                                ).onSuccess { missing ->
                                    WatchApiClient.uploadGlyphs(pairing, missing, status.fontSizes)
                                }
                            }
                        }
                        toast("手机正在播放：${tr.title}")
                    },
                    onPlayOnWatch = { tr ->
                        CompanionStore.setActiveAudio(tr.id, onWatch = true)
                        CompanionStore.updateMedia(MediaInfo(tr.title, tr.artist, true, 0, tr.durationSec))
                        scope.launch {
                            WatchApiClient.triggerWatchAudioPlay(pairing, tr).onSuccess { missing ->
                                WatchApiClient.uploadGlyphs(pairing, missing, status.fontSizes)
                                toast("已推送到手表播放：${tr.title}")
                            }.onFailure {
                                toast("推送播放失败：${it.message}")
                            }
                        }
                    },
                    onTogglePlayPause = {
                        if (activeOutputWatch && pairing.paired) {
                            scope.launch {
                                if (media.playing) {
                                    WatchApiClient.triggerWatchAudioPlay(pairing, null, stop = true)
                                    CompanionStore.updateMedia(media.copy(playing = false))
                                } else {
                                    val tr = audioTracks.firstOrNull { it.id == activeAudioId }
                                    if (tr != null) {
                                        WatchApiClient.triggerWatchAudioPlay(pairing, tr)
                                        CompanionStore.updateMedia(media.copy(playing = true))
                                    }
                                }
                            }
                        } else {
                            val nowPlaying = PhoneMediaRepository.togglePhonePlayPause()
                            if (pairing.paired) {
                                scope.launch { WatchApiClient.pushMedia(pairing, media.copy(playing = nowPlaying)) }
                            }
                        }
                    },
                    onStepTrack = { delta ->
                        if (audioTracks.isEmpty()) return@MediaManagerScreen
                        val cur = audioTracks.indexOfFirst { it.id == activeAudioId }.coerceAtLeast(0)
                        val next = audioTracks[((cur + delta) % audioTracks.size + audioTracks.size) % audioTracks.size]
                        if (activeOutputWatch && pairing.paired) {
                            CompanionStore.setActiveAudio(next.id, onWatch = true)
                            CompanionStore.updateMedia(MediaInfo(next.title, next.artist, true, 0, next.durationSec))
                            scope.launch { WatchApiClient.triggerWatchAudioPlay(pairing, next) }
                        } else {
                            PhoneMediaRepository.playOnPhone(context, next)
                        }
                    },
                    onDeleteTrack = { tr ->
                        if (PhoneMediaRepository.deleteMediaUri(context, tr.contentUri)) {
                            scanAndPushMedia()
                            toast("已删除：${tr.title}")
                        } else {
                            toast("删除失败（可能需要系统确认）")
                        }
                    },
                    onViewPhotoOnWatch = { img, save ->
                        scope.launch {
                            WatchApiClient.triggerWatchPhotoPull(pairing, img.id, save)
                                .onSuccess { toast(if (save) "正在推送并保存到手表相册" else "已在手表打开图片") }
                                .onFailure { toast("推送图片失败：${it.message}") }
                        }
                    },
                    onDeletePhoto = { img ->
                        if (PhoneMediaRepository.deleteMediaUri(context, img.contentUri)) {
                            scanAndPushMedia()
                            toast("已删除图片：${img.name}")
                        } else {
                            toast("删除失败（可能需要系统确认）")
                        }
                    },
                )

                Tab.Messages -> MessagesScreen(
                    pairing = pairing,
                    messages = messages,
                    settings = settings,
                    notifPermissionGranted = notifGranted,
                    onOpenNotifSettings = {
                        context.startActivity(Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS))
                    },
                    onSendMessage = { txt ->
                        val tStr = SimpleDateFormat("HH:mm", Locale.getDefault()).format(Date())
                        val msg = ChatMessage(
                            id = CompanionStore.nextMessageId(),
                            app = "FlyWatch",
                            sender = "手机",
                            text = txt,
                            time = tStr,
                            fromWatch = false,
                            canReply = true,
                        )
                        CompanionStore.appendMessage(msg)
                        scope.launch {
                            WatchApiClient.pushMessage(pairing, msg).onSuccess { missing ->
                                WatchApiClient.uploadGlyphs(pairing, missing, status.fontSizes)
                            }.onFailure {
                                toast("发送失败：${it.message}")
                            }
                        }
                    },
                    onClearMessages = {
                        CompanionStore.clearMessages()
                        if (pairing.paired) scope.launch { WatchApiClient.clearMessages(pairing) }
                    },
                    onTogglePackage = { pkg ->
                        val next = settings.forwardPackages.toMutableSet()
                        if (!next.add(pkg)) next.remove(pkg)
                        CompanionStore.updateSettings(settings.copy(forwardPackages = next))
                    },
                )

                Tab.Weather -> WeatherHubScreen(
                    weather = weather,
                    media = media,
                    settings = settings,
                    onRefreshWeather = { refreshWeather() },
                    onSelectCity = { city ->
                        // Manual city selection turns off GPS auto-override so it stays pinned
                        CompanionStore.updateSettings(settings.copy(useGpsLocation = false))
                        CompanionStore.updateWeather(
                            weather.copy(city = city.name, lat = city.lat, lon = city.lon)
                        )
                        refreshWeather()
                    },
                    onUpdateSettings = { CompanionStore.updateSettings(it) },
                )

                Tab.Device -> DeviceSettingsScreen(
                    pairing = pairing,
                    status = status,
                    onScanQr = { showScanner = true },
                    onConnectBle = {
                        WatchSyncService.connectBleNow()
                        toast("正在搜索附近 M5StopWatch 蓝牙…")
                    },
                    onManualPair = { ip, port, code ->
                        val (bat, chg) = WatchSyncService.readPhoneBattery(context)
                        scope.launch {
                            WatchApiClient.pairByCode(ip, port, code, bat, chg).onSuccess { cfg ->
                                CompanionStore.savePairing(cfg)
                                CompanionStore.setError(null)
                                WatchApiClient.syncTime(cfg)
                                WatchSyncService.start(context)
                                toast("配对成功：${cfg.watchName}")
                            }.onFailure { toast("配对失败：${it.message}") }
                        }
                    },
                    onFindWatch = {
                        scope.launch {
                            WatchApiClient.updateWatchSettings(pairing, findWatch = true)
                                .onSuccess { toast("手表正在响铃") }
                        }
                    },
                    onSyncTime = {
                        scope.launch {
                            WatchApiClient.syncTime(pairing)
                                .onSuccess { toast("时间已同步") }
                        }
                    },
                    onSetLanguage = { langIdx ->
                        scope.launch {
                            WatchApiClient.updateWatchSettings(pairing, lang = langIdx)
                                .onSuccess { toast("已切换手表语言") }
                        }
                    },
                    onUnpair = {
                        scope.launch {
                            WatchApiClient.unpair(pairing)
                            CompanionStore.clearPairing()
                            toast("已断开与手表的配对")
                        }
                    },
                )
            }
            }

            // Apple-style floating long capsule / pill bottom navigation bar
            FloatingPillNavBar(
                tabs = Tab.entries,
                currentTab = currentTab,
                onSelect = { currentTab = it },
                modifier = Modifier
                    .align(Alignment.BottomCenter)
                    .navigationBarsPadding()
                    .padding(horizontal = 16.dp, vertical = 12.dp),
            )
        }
    }

    if (findPhoneAlert) {
        AlertDialog(
            onDismissRequest = { WatchSyncService.stopFindPhoneRing(context) },
            icon = { Icon(Icons.Rounded.NotificationsActive, null) },
            title = { Text("手表正在查找手机") },
            text = { Text("点击下方按钮停止响铃与震动。") },
            confirmButton = {
                Button(onClick = { WatchSyncService.stopFindPhoneRing(context) }) {
                    Text("我找到了")
                }
            },
        )
    }
}

@Composable
private fun FloatingPillNavBar(
    tabs: List<Tab>,
    currentTab: Tab,
    onSelect: (Tab) -> Unit,
    modifier: Modifier = Modifier,
) {
    val pillShape = RoundedCornerShape(50)
    Surface(
        shape = pillShape,
        color = MaterialTheme.colorScheme.surfaceContainerHigh.copy(alpha = 0.94f),
        border = BorderStroke(0.8.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.45f)),
        shadowElevation = 12.dp,
        tonalElevation = 6.dp,
        modifier = modifier
            .fillMaxWidth()
            .height(64.dp),
    ) {
        Row(
            modifier = Modifier
                .fillMaxSize()
                .padding(horizontal = 6.dp, vertical = 5.dp),
            horizontalArrangement = Arrangement.spacedBy(2.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            tabs.forEach { tab ->
                val selected = (currentTab == tab)
                val bgColor by animateColorAsState(
                    targetValue = if (selected) {
                        MaterialTheme.colorScheme.primary.copy(alpha = 0.16f)
                    } else {
                        Color.Transparent
                    },
                    label = "pillBg",
                )
                val contentColor by animateColorAsState(
                    targetValue = if (selected) {
                        MaterialTheme.colorScheme.primary
                    } else {
                        MaterialTheme.colorScheme.onSurfaceVariant
                    },
                    label = "pillFg",
                )
                Box(
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxHeight()
                        .clip(RoundedCornerShape(50))
                        .background(bgColor)
                        .clickable(
                            interactionSource = remember { MutableInteractionSource() },
                            indication = null,
                        ) { onSelect(tab) },
                    contentAlignment = Alignment.Center,
                ) {
                    Column(
                        horizontalAlignment = Alignment.CenterHorizontally,
                        verticalArrangement = Arrangement.Center,
                    ) {
                        Icon(
                            imageVector = if (selected) tab.selectedIcon else tab.icon,
                            contentDescription = tab.label,
                            tint = contentColor,
                            modifier = Modifier.size(22.dp),
                        )
                        Spacer(Modifier.height(2.dp))
                        Text(
                            text = tab.label,
                            color = contentColor,
                            fontSize = 10.sp,
                            fontWeight = if (selected) FontWeight.SemiBold else FontWeight.Medium,
                            maxLines = 1,
                        )
                    }
                }
            }
        }
    }
}
