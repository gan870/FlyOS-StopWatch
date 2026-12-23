package com.flyos.companion.ui.screens

import android.Manifest
import android.content.pm.PackageManager
import android.util.Size
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.camera.core.*
import androidx.camera.core.resolutionselector.ResolutionSelector
import androidx.camera.core.resolutionselector.ResolutionStrategy
import androidx.camera.lifecycle.ProcessCameraProvider
import androidx.camera.view.PreviewView
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.rounded.FlashlightOff
import androidx.compose.material.icons.rounded.FlashlightOn
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.BlendMode
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.core.content.ContextCompat
import androidx.lifecycle.compose.LocalLifecycleOwner
import com.google.zxing.*
import com.google.zxing.common.GlobalHistogramBinarizer
import com.google.zxing.common.HybridBinarizer
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean

private fun extractYPlaneTight(proxy: ImageProxy): ByteArray {
    val plane = proxy.planes[0]
    val buf = plane.buffer
    val w = proxy.width
    val h = proxy.height
    val rowStride = plane.rowStride
    val pixelStride = plane.pixelStride
    val out = ByteArray(w * h)
    buf.rewind()
    if (pixelStride == 1 && rowStride == w) {
        buf.get(out, 0, minOf(buf.remaining(), out.size))
        return out
    }
    val rowBuf = ByteArray(rowStride)
    var dst = 0
    for (y in 0 until h) {
        val rem = buf.remaining()
        if (rem <= 0) break
        val toRead = if (y == h - 1) minOf(rem, rowStride) else rowStride
        buf.get(rowBuf, 0, toRead)
        if (pixelStride == 1) {
            val copy = minOf(w, toRead)
            System.arraycopy(rowBuf, 0, out, dst, copy)
        } else {
            var x = 0
            var srcIdx = 0
            while (x < w && srcIdx < toRead) {
                out[dst + x] = rowBuf[srcIdx]
                x++
                srcIdx += pixelStride
            }
        }
        dst += w
    }
    return out
}

@Composable
fun QrScannerScreen(
    onQrDetected: (String) -> Unit,
    onClose: () -> Unit,
) {
    val context = LocalContext.current
    val lifecycleOwner = LocalLifecycleOwner.current
    var hasPermission by remember {
        mutableStateOf(
            ContextCompat.checkSelfPermission(context, Manifest.permission.CAMERA) ==
                PackageManager.PERMISSION_GRANTED
        )
    }
    var torchOn by remember { mutableStateOf(false) }
    var cameraRef by remember { mutableStateOf<Camera?>(null) }
    var previewRef by remember { mutableStateOf<PreviewView?>(null) }
    var hintText by remember { mutableStateOf("确保手机与手表连接到同一 Wi-Fi（轻触画面可对焦）") }
    val detectedOnce = remember { AtomicBoolean(false) }
    val analyzerExec = remember { Executors.newSingleThreadExecutor() }

    DisposableEffect(Unit) {
        onDispose {
            runCatching { analyzerExec.shutdownNow() }
        }
    }

    val launcher = rememberLauncherForActivityResult(
        ActivityResultContracts.RequestPermission()
    ) { granted -> hasPermission = granted }

    LaunchedEffect(Unit) {
        if (!hasPermission) launcher.launch(Manifest.permission.CAMERA)
    }

    Box(
        modifier = Modifier
            .fillMaxSize()
            .background(Color.Black)
            .pointerInput(cameraRef, previewRef) {
                detectTapGestures { offset ->
                    val cam = cameraRef ?: return@detectTapGestures
                    val pv = previewRef ?: return@detectTapGestures
                    val point = pv.meteringPointFactory.createPoint(offset.x, offset.y)
                    val action = FocusMeteringAction.Builder(point, FocusMeteringAction.FLAG_AF or FocusMeteringAction.FLAG_AE)
                        .setAutoCancelDuration(3, java.util.concurrent.TimeUnit.SECONDS)
                        .build()
                    runCatching { cam.cameraControl.startFocusAndMetering(action) }
                }
            }
    ) {
        if (hasPermission) {
            AndroidView(
                factory = { ctx ->
                    val previewView = PreviewView(ctx).apply {
                        scaleType = PreviewView.ScaleType.FILL_CENTER
                    }
                    previewRef = previewView
                    val providerFuture = ProcessCameraProvider.getInstance(ctx)
                    val hints = mapOf(
                        DecodeHintType.POSSIBLE_FORMATS to listOf(BarcodeFormat.QR_CODE),
                        DecodeHintType.TRY_HARDER to true,
                        DecodeHintType.CHARACTER_SET to "UTF-8",
                    )
                    val reader = MultiFormatReader().apply { setHints(hints) }
                    providerFuture.addListener({
                        val provider = providerFuture.get()
                        val preview = Preview.Builder().build().also {
                            it.setSurfaceProvider(previewView.surfaceProvider)
                        }
                        val resSelector = ResolutionSelector.Builder()
                            .setResolutionStrategy(
                                ResolutionStrategy(
                                    Size(1280, 960),
                                    ResolutionStrategy.FALLBACK_RULE_CLOSEST_HIGHER_THEN_LOWER,
                                )
                            )
                            .build()
                        val analysis = ImageAnalysis.Builder()
                            .setResolutionSelector(resSelector)
                            .setBackpressureStrategy(ImageAnalysis.STRATEGY_KEEP_ONLY_LATEST)
                            .build()
                        analysis.setAnalyzer(analyzerExec) { proxy ->
                            if (detectedOnce.get()) {
                                proxy.close()
                                return@setAnalyzer
                            }
                            runCatching {
                                // Copy tightly respecting rowStride & pixelStride (fixes sheared frames!)
                                val bytes = extractYPlaneTight(proxy)
                                val src = PlanarYUVLuminanceSource(
                                    bytes,
                                    proxy.width,
                                    proxy.height,
                                    0, 0,
                                    proxy.width,
                                    proxy.height,
                                    false,
                                )
                                // Try GlobalHistogram first (excels on backlit AMOLED), then Hybrid, then inverted.
                                val result = runCatching {
                                    reader.decodeWithState(BinaryBitmap(GlobalHistogramBinarizer(src)))
                                }.getOrElse {
                                    reader.reset()
                                    runCatching {
                                        reader.decodeWithState(BinaryBitmap(HybridBinarizer(src)))
                                    }.getOrElse {
                                        reader.reset()
                                        reader.decodeWithState(BinaryBitmap(HybridBinarizer(src.invert())))
                                    }
                                }
                                val text = result.text.trim()
                                if (text.startsWith("m5sw://") && detectedOnce.compareAndSet(false, true)) {
                                    previewView.post { onQrDetected(text) }
                                } else if (!text.startsWith("m5sw://")) {
                                    previewView.post {
                                        hintText = "已扫到非配对码，请对准手表设置里的配对二维码"
                                    }
                                }
                            }
                            reader.reset()
                            proxy.close()
                        }
                        runCatching {
                            provider.unbindAll()
                            val cam = provider.bindToLifecycle(
                                lifecycleOwner,
                                CameraSelector.DEFAULT_BACK_CAMERA,
                                preview,
                                analysis,
                            )
                            cameraRef = cam
                            // Slightly lower exposure so bright white QR on black AMOLED never blows out
                            val range = cam.cameraInfo.exposureState.exposureCompensationRange
                            if (range.lower <= -1) {
                                cam.cameraControl.setExposureCompensationIndex(-1)
                            }
                        }
                    }, ContextCompat.getMainExecutor(ctx))
                    previewView
                },
                modifier = Modifier.fillMaxSize(),
            )
        } else {
            Column(
                modifier = Modifier.align(Alignment.Center).padding(32.dp),
                horizontalAlignment = Alignment.CenterHorizontally,
                verticalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                Text("需要相机权限以扫描手表二维码", color = Color.White, style = MaterialTheme.typography.titleMedium)
                Button(onClick = { launcher.launch(Manifest.permission.CAMERA) }) {
                    Text("授予相机权限")
                }
            }
        }

        // Google Lens style rounded cutout overlay
        Canvas(modifier = Modifier.fillMaxSize()) {
            val boxSize = size.minDimension * 0.66f
            val left = (size.width - boxSize) / 2f
            val top = (size.height - boxSize) / 2f - 28.dp.toPx()
            drawRect(color = Color.Black.copy(alpha = 0.54f))
            drawRoundRect(
                color = Color.Transparent,
                topLeft = Offset(left, top),
                size = androidx.compose.ui.geometry.Size(boxSize, boxSize),
                cornerRadius = CornerRadius(28.dp.toPx(), 28.dp.toPx()),
                blendMode = BlendMode.Clear,
            )
            drawRoundRect(
                color = Color(0xFFA8C7FA),
                topLeft = Offset(left, top),
                size = androidx.compose.ui.geometry.Size(boxSize, boxSize),
                cornerRadius = CornerRadius(28.dp.toPx(), 28.dp.toPx()),
                style = Stroke(width = 3.dp.toPx()),
            )
        }

        // Top bar
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .statusBarsPadding()
                .padding(horizontal = 12.dp, vertical = 12.dp),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            FilledTonalIconButton(onClick = onClose) {
                Icon(Icons.AutoMirrored.Rounded.ArrowBack, contentDescription = "返回")
            }
            Text("扫描手表二维码", color = Color.White, style = MaterialTheme.typography.titleLarge)
            FilledTonalIconButton(
                onClick = {
                    torchOn = !torchOn
                    cameraRef?.cameraControl?.enableTorch(torchOn)
                }
            ) {
                Icon(
                    if (torchOn) Icons.Rounded.FlashlightOn else Icons.Rounded.FlashlightOff,
                    contentDescription = "手电筒",
                )
            }
        }

        // Bottom hint pill
        Surface(
            shape = RoundedCornerShape(50),
            color = Color(0xCC1B1D22),
            modifier = Modifier
                .align(Alignment.BottomCenter)
                .navigationBarsPadding()
                .padding(bottom = 44.dp, start = 20.dp, end = 20.dp),
        ) {
            Text(
                text = hintText,
                color = Color.White,
                style = MaterialTheme.typography.bodyMedium,
                modifier = Modifier.padding(horizontal = 20.dp, vertical = 12.dp),
            )
        }
    }
}
