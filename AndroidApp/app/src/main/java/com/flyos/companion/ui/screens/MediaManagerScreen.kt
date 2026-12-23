package com.flyos.companion.ui.screens

import android.content.Intent
import android.graphics.Bitmap
import android.net.Uri
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.flyos.companion.data.MediaInfo
import com.flyos.companion.data.PairingConfig
import com.flyos.companion.data.PhoneAudioTrack
import com.flyos.companion.data.PhoneImageItem
import com.flyos.companion.net.PhoneMediaRepository

@Composable
fun MediaManagerScreen(
    pairing: PairingConfig,
    tracks: List<PhoneAudioTrack>,
    images: List<PhoneImageItem>,
    activeAudioId: Long?,
    outputWatch: Boolean,
    mediaInfo: MediaInfo,
    hasPermission: Boolean,
    onRequestPermission: () -> Unit,
    onRefresh: () -> Unit,
    onPlayOnPhone: (PhoneAudioTrack) -> Unit,
    onPlayOnWatch: (PhoneAudioTrack) -> Unit,
    onTogglePlayPause: () -> Unit,
    onStepTrack: (Int) -> Unit,
    onDeleteTrack: (PhoneAudioTrack) -> Unit,
    onViewPhotoOnWatch: (PhoneImageItem, Boolean) -> Unit,
    onDeletePhoto: (PhoneImageItem) -> Unit,
) {
    val context = LocalContext.current
    var subTab by remember { mutableIntStateOf(0) } // 0=音频 1=图片
    var search by remember { mutableStateOf("") }
    var previewPhoto by remember { mutableStateOf<PhoneImageItem?>(null) }

    Column(modifier = Modifier.fillMaxSize()) {
        // Material 3 Segmented switcher: Audio | Photos
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 16.dp, vertical = 6.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            SingleChoiceSegmentedButtonRow(modifier = Modifier.weight(1f)) {
                SegmentedButton(
                    selected = subTab == 0,
                    onClick = { subTab = 0 },
                    shape = SegmentedButtonDefaults.itemShape(0, 2),
                    icon = { Icon(Icons.Rounded.LibraryMusic, null, modifier = Modifier.size(18.dp)) },
                ) { Text("音频 (${tracks.size})") }
                SegmentedButton(
                    selected = subTab == 1,
                    onClick = { subTab = 1 },
                    shape = SegmentedButtonDefaults.itemShape(1, 2),
                    icon = { Icon(Icons.Rounded.PhotoLibrary, null, modifier = Modifier.size(18.dp)) },
                ) { Text("相册 (${images.size})") }
            }
            FilledTonalIconButton(onClick = onRefresh) {
                Icon(Icons.Rounded.Refresh, contentDescription = "刷新媒体")
            }
        }

        if (!hasPermission) {
            Box(modifier = Modifier.weight(1f).fillMaxWidth().padding(24.dp), contentAlignment = Alignment.Center) {
                Surface(
                    shape = RoundedCornerShape(28.dp),
                    color = MaterialTheme.colorScheme.secondaryContainer,
                    modifier = Modifier.fillMaxWidth(),
                ) {
                    Column(
                        modifier = Modifier.padding(24.dp),
                        horizontalAlignment = Alignment.CenterHorizontally,
                        verticalArrangement = Arrangement.spacedBy(12.dp),
                    ) {
                        Icon(Icons.Rounded.PermMedia, null, modifier = Modifier.size(48.dp), tint = MaterialTheme.colorScheme.onSecondaryContainer)
                        Text("允许访问手机音频与图片", style = MaterialTheme.typography.titleMedium)
                        Text(
                            "授权后可直接在本应用管理音乐并推送到手表外放，以及在手表上浏览手机相册。",
                            style = MaterialTheme.typography.bodyMedium,
                            color = MaterialTheme.colorScheme.onSecondaryContainer.copy(alpha = 0.85f),
                        )
                        Button(onClick = onRequestPermission, shape = RoundedCornerShape(24.dp)) {
                            Text("授予媒体权限")
                        }
                    }
                }
            }
            return@Column
        }

        if (subTab == 0) {
            // Search bar
            OutlinedTextField(
                value = search,
                onValueChange = { search = it },
                placeholder = { Text("搜索歌曲、艺术家…") },
                leadingIcon = { Icon(Icons.Rounded.Search, null) },
                singleLine = true,
                shape = RoundedCornerShape(28.dp),
                modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 4.dp),
            )

            var defaultWatchOutput by remember { mutableStateOf(true) }
    val filtered = remember(tracks, search) {
                if (search.isBlank()) tracks
                else tracks.filter {
                    it.title.contains(search, ignoreCase = true) ||
                        it.artist.contains(search, ignoreCase = true)
                }
            }

            // Output selector right under search bar (defaults to Watch Speaker!)
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 16.dp, vertical = 2.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                Text("点击播放到：", style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                FilterChip(
                    selected = defaultWatchOutput,
                    onClick = { defaultWatchOutput = true },
                    leadingIcon = { Icon(Icons.Rounded.Watch, null, modifier = Modifier.size(16.dp)) },
                    label = { Text("手表外放") },
                )
                FilterChip(
                    selected = !defaultWatchOutput,
                    onClick = { defaultWatchOutput = false },
                    leadingIcon = { Icon(Icons.Rounded.PhoneAndroid, null, modifier = Modifier.size(16.dp)) },
                    label = { Text("手机") },
                )
            }

            if (filtered.isEmpty()) {
                Box(modifier = Modifier.weight(1f).fillMaxWidth(), contentAlignment = Alignment.Center) {
                    Text("未找到手机音频文件", style = MaterialTheme.typography.titleMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                }
            } else {
                LazyColumn(
                    modifier = Modifier.weight(1f).fillMaxWidth(),
                    contentPadding = PaddingValues(horizontal = 16.dp, vertical = 8.dp),
                    verticalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    items(filtered, key = { it.id }) { track ->
                        val active = (activeAudioId == track.id)
                        AudioTrackRow(
                            track = track,
                            active = active,
                            outputWatch = active && outputWatch,
                            watchPaired = pairing.paired,
                            preferWatch = defaultWatchOutput && pairing.paired,
                            onPlayPhone = { onPlayOnPhone(track) },
                            onPlayWatch = { onPlayOnWatch(track) },
                            onShare = {
                                val intent = Intent(Intent.ACTION_SEND).apply {
                                    type = "audio/*"
                                    putExtra(Intent.EXTRA_STREAM, Uri.parse(track.contentUri))
                                    addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                                }
                                context.startActivity(Intent.createChooser(intent, "分享音频"))
                            },
                            onDelete = { onDeleteTrack(track) },
                        )
                    }
                }
            }

            // Sleek Google Music Mini-Player Bar
            if (mediaInfo.title.isNotBlank()) {
                Surface(
                    shape = RoundedCornerShape(26.dp),
                    color = MaterialTheme.colorScheme.primaryContainer,
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 14.dp, vertical = 8.dp),
                ) {
                    Row(
                        modifier = Modifier.padding(horizontal = 14.dp, vertical = 10.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Surface(
                            shape = CircleShape,
                            color = MaterialTheme.colorScheme.primary,
                            modifier = Modifier.size(40.dp),
                        ) {
                            Box(contentAlignment = Alignment.Center) {
                                Icon(
                                    if (outputWatch) Icons.Rounded.Watch else Icons.Rounded.MusicNote,
                                    null,
                                    tint = MaterialTheme.colorScheme.onPrimary,
                                    modifier = Modifier.size(20.dp),
                                )
                            }
                        }
                        Spacer(Modifier.width(12.dp))
                        Column(modifier = Modifier.weight(1f)) {
                            Text(
                                mediaInfo.title,
                                style = MaterialTheme.typography.titleMedium,
                                color = MaterialTheme.colorScheme.onPrimaryContainer,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                            )
                            Text(
                                "${mediaInfo.artist} · ${if (outputWatch) "手表外放" else "手机播放"}",
                                style = MaterialTheme.typography.labelMedium,
                                color = MaterialTheme.colorScheme.onPrimaryContainer.copy(alpha = 0.8f),
                                maxLines = 1,
                            )
                        }
                        IconButton(onClick = { onStepTrack(-1) }) {
                            Icon(Icons.Rounded.SkipPrevious, null, tint = MaterialTheme.colorScheme.onPrimaryContainer)
                        }
                        FilledIconButton(onClick = onTogglePlayPause) {
                            Icon(if (mediaInfo.playing) Icons.Rounded.Pause else Icons.Rounded.PlayArrow, null)
                        }
                        IconButton(onClick = { onStepTrack(+1) }) {
                            Icon(Icons.Rounded.SkipNext, null, tint = MaterialTheme.colorScheme.onPrimaryContainer)
                        }
                    }
                }
            }
        } else {
            // Google Photos style 3-column rounded grid
            if (images.isEmpty()) {
                Box(modifier = Modifier.weight(1f).fillMaxWidth(), contentAlignment = Alignment.Center) {
                    Text("未找到手机图片", style = MaterialTheme.typography.titleMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                }
            } else {
                LazyVerticalGrid(
                    columns = GridCells.Fixed(3),
                    modifier = Modifier.weight(1f).fillMaxWidth(),
                    contentPadding = PaddingValues(12.dp),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    verticalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    items(images, key = { it.id }) { img ->
                        PhotoGridCell(item = img, onClick = { previewPhoto = img })
                    }
                }
            }
        }
    }

    // Full-screen photo preview dialog with Watch View / Save / Share / Delete
    previewPhoto?.let { img ->
        var fullBmp by remember(img.id) { mutableStateOf<Bitmap?>(null) }
        LaunchedEffect(img.id) {
            fullBmp = PhoneMediaRepository.loadThumbnail(context, img, 720)
        }
        AlertDialog(
            onDismissRequest = { previewPhoto = null },
            title = { Text(img.name, maxLines = 1, overflow = TextOverflow.Ellipsis) },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(12.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                    Box(
                        modifier = Modifier
                            .fillMaxWidth()
                            .aspectRatio(1f)
                            .clip(RoundedCornerShape(22.dp))
                            .background(Color.Black),
                        contentAlignment = Alignment.Center,
                    ) {
                        val bmp = fullBmp
                        if (bmp != null) {
                            Image(
                                bitmap = bmp.asImageBitmap(),
                                contentDescription = img.name,
                                contentScale = ContentScale.Crop,
                                modifier = Modifier.fillMaxSize(),
                            )
                        } else {
                            CircularProgressIndicator()
                        }
                    }
                    Text(
                        "${img.width}×${img.height} · ${formatSize(img.sizeBytes)}",
                        style = MaterialTheme.typography.labelMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        Button(
                            onClick = { onViewPhotoOnWatch(img, false); previewPhoto = null },
                            enabled = pairing.paired,
                            modifier = Modifier.weight(1f),
                            shape = RoundedCornerShape(20.dp),
                        ) {
                            Icon(Icons.Rounded.Watch, null, modifier = Modifier.size(16.dp))
                            Spacer(Modifier.width(6.dp))
                            Text("手表查看")
                        }
                        FilledTonalButton(
                            onClick = { onViewPhotoOnWatch(img, true); previewPhoto = null },
                            enabled = pairing.paired,
                            modifier = Modifier.weight(1f),
                            shape = RoundedCornerShape(20.dp),
                        ) {
                            Icon(Icons.Rounded.Download, null, modifier = Modifier.size(16.dp))
                            Spacer(Modifier.width(6.dp))
                            Text("存到手表")
                        }
                    }
                }
            },
            confirmButton = {
                TextButton(onClick = { previewPhoto = null }) { Text("关闭") }
            },
            dismissButton = {
                TextButton(
                    onClick = {
                        onDeletePhoto(img)
                        previewPhoto = null
                    },
                    colors = ButtonDefaults.textButtonColors(contentColor = MaterialTheme.colorScheme.error),
                ) { Text("删除") }
            },
        )
    }
}

@Composable
private fun AudioTrackRow(
    track: PhoneAudioTrack,
    active: Boolean,
    outputWatch: Boolean,
    watchPaired: Boolean,
    preferWatch: Boolean,
    onPlayPhone: () -> Unit,
    onPlayWatch: () -> Unit,
    onShare: () -> Unit,
    onDelete: () -> Unit,
) {
    var menuOpen by remember { mutableStateOf(false) }

    Surface(
        onClick = if (preferWatch) onPlayWatch else onPlayPhone,
        shape = RoundedCornerShape(22.dp),
        color = if (active) MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.7f)
                else MaterialTheme.colorScheme.surfaceContainer,
        modifier = Modifier.fillMaxWidth(),
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 12.dp, vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Surface(
                shape = CircleShape,
                color = if (active) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.surfaceContainerHigh,
                modifier = Modifier.size(44.dp),
            ) {
                Box(contentAlignment = Alignment.Center) {
                    Icon(
                        if (active && outputWatch) Icons.Rounded.Watch else Icons.Rounded.MusicNote,
                        null,
                        tint = if (active) MaterialTheme.colorScheme.onPrimary else MaterialTheme.colorScheme.primary,
                    )
                }
            }
            Spacer(Modifier.width(12.dp))
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    track.title,
                    style = MaterialTheme.typography.titleMedium,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
                Text(
                    "${track.artist} · ${formatDuration(track.durationSec)} · ${formatSize(track.sizeBytes)}",
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
            FilledTonalIconButton(onClick = onPlayWatch, enabled = watchPaired) {
                Icon(Icons.Rounded.Watch, contentDescription = "推到手表外放", modifier = Modifier.size(18.dp))
            }
            Box {
                IconButton(onClick = { menuOpen = true }) {
                    Icon(Icons.Rounded.MoreVert, contentDescription = "管理")
                }
                DropdownMenu(expanded = menuOpen, onDismissRequest = { menuOpen = false }) {
                    DropdownMenuItem(
                        text = { Text("在手机播放") },
                        leadingIcon = { Icon(Icons.Rounded.PlayArrow, null) },
                        onClick = { menuOpen = false; onPlayPhone() },
                    )
                    DropdownMenuItem(
                        text = { Text("推到手表外放") },
                        leadingIcon = { Icon(Icons.Rounded.Watch, null) },
                        enabled = watchPaired,
                        onClick = { menuOpen = false; onPlayWatch() },
                    )
                    DropdownMenuItem(
                        text = { Text("分享音频") },
                        leadingIcon = { Icon(Icons.Rounded.Share, null) },
                        onClick = { menuOpen = false; onShare() },
                    )
                    DropdownMenuItem(
                        text = { Text("删除文件", color = MaterialTheme.colorScheme.error) },
                        leadingIcon = { Icon(Icons.Rounded.DeleteOutline, null, tint = MaterialTheme.colorScheme.error) },
                        onClick = { menuOpen = false; onDelete() },
                    )
                }
            }
        }
    }
}

@Composable
private fun PhotoGridCell(item: PhoneImageItem, onClick: () -> Unit) {
    val context = LocalContext.current
    var bmp by remember(item.id) { mutableStateOf<Bitmap?>(null) }
    LaunchedEffect(item.id) {
        bmp = PhoneMediaRepository.loadThumbnail(context, item, 260)
    }
    Box(
        modifier = Modifier
            .aspectRatio(1f)
            .clip(RoundedCornerShape(16.dp))
            .background(MaterialTheme.colorScheme.surfaceContainerHigh)
            .clickable(onClick = onClick),
        contentAlignment = Alignment.Center,
    ) {
        val b = bmp
        if (b != null) {
            Image(
                bitmap = b.asImageBitmap(),
                contentDescription = item.name,
                contentScale = ContentScale.Crop,
                modifier = Modifier.fillMaxSize(),
            )
        } else {
            Icon(Icons.Rounded.Image, null, tint = MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.4f))
        }
    }
}

private fun formatDuration(sec: Int): String {
    val m = sec / 60
    val s = sec % 60
    return "$m:${s.toString().padStart(2, '0')}"
}

private fun formatSize(bytes: Long): String {
    val mb = bytes / (1024.0 * 1024.0)
    return if (mb >= 1.0) String.format("%.1f MB", mb) else "${(bytes / 1024).coerceAtLeast(1)} KB"
}
