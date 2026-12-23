package com.flyos.companion.ui.components

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.delay
import java.text.SimpleDateFormat
import java.util.*

/**
 * Live circular watch dial preview mirroring the redesigned Pixel Watch-style M5SW watch face.
 */
@Composable
fun WatchDialPreview(
    online: Boolean,
    battery: Int,
    charging: Boolean,
    weatherTemp: Int?,
    modifier: Modifier = Modifier,
    size: Dp = 128.dp,
) {
    var timeStr by remember { mutableStateOf(SimpleDateFormat("HH:mm", Locale.getDefault()).format(Date())) }
    var dateStr by remember { mutableStateOf(SimpleDateFormat("M/d E", Locale.CHINA).format(Date())) }
    LaunchedEffect(Unit) {
        while (true) {
            val now = Date()
            timeStr = SimpleDateFormat("HH:mm", Locale.getDefault()).format(now)
            dateStr = SimpleDateFormat("M/d E", Locale.CHINA).format(now)
            delay(10_000)
        }
    }

    val arcColor = when {
        !online -> Color(0xFF555963)
        charging -> Color(0xFF7DDB98)
        battery <= 20 -> Color(0xFFF28B82)
        else -> Color(0xFFA8C7FA)
    }

    Box(
        modifier = modifier
            .size(size)
            .clip(CircleShape)
            .background(Color(0xFF000000)),
        contentAlignment = Alignment.Center,
    ) {
        Canvas(modifier = Modifier.fillMaxSize().padding(6.dp)) {
            drawCircle(color = Color(0xFF1E222A), style = Stroke(width = 3.dp.toPx()))
            // Upper battery arc mirroring firmware watch face
            drawArc(
                color = Color(0xFF282D37),
                startAngle = -135f,
                sweepAngle = 90f,
                useCenter = false,
                topLeft = Offset(4.dp.toPx(), 4.dp.toPx()),
                size = Size(this.size.width - 8.dp.toPx(), this.size.height - 8.dp.toPx()),
                style = Stroke(width = 3.5.dp.toPx(), cap = StrokeCap.Round),
            )
            val pct = if (online) battery.coerceIn(0, 100) / 100f else 0f
            if (pct > 0f) {
                drawArc(
                    color = arcColor,
                    startAngle = -135f,
                    sweepAngle = 90f * pct,
                    useCenter = false,
                    topLeft = Offset(4.dp.toPx(), 4.dp.toPx()),
                    size = Size(this.size.width - 8.dp.toPx(), this.size.height - 8.dp.toPx()),
                    style = Stroke(width = 3.5.dp.toPx(), cap = StrokeCap.Round),
                )
            }
        }
        Column(horizontalAlignment = Alignment.CenterHorizontally) {
            Text(
                text = if (online) "$battery%" else "离线",
                color = arcColor,
                fontSize = 10.sp,
                fontWeight = FontWeight.Medium,
            )
            Text(
                text = timeStr,
                color = Color(0xFFE8EAED),
                fontSize = 30.sp,
                fontWeight = FontWeight.Bold,
                letterSpacing = (-0.5).sp,
            )
            Spacer(Modifier.height(2.dp))
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(4.dp),
            ) {
                Text(
                    text = dateStr,
                    color = Color(0xFFBCC2CE),
                    fontSize = 9.sp,
                    modifier = Modifier
                        .background(Color(0xFF1B1D22), RoundedCornerShape(10.dp))
                        .padding(horizontal = 6.dp, vertical = 2.dp),
                )
                if (weatherTemp != null) {
                    Text(
                        text = "${weatherTemp}°",
                        color = Color(0xFF7FCFFF),
                        fontSize = 9.sp,
                        fontWeight = FontWeight.SemiBold,
                        modifier = Modifier
                            .background(Color(0xFF0E3650), RoundedCornerShape(10.dp))
                            .padding(horizontal = 6.dp, vertical = 2.dp),
                    )
                }
            }
        }
    }
}

fun weatherIcon(code: Int): ImageVector = when (code) {
    0 -> Icons.Rounded.WbSunny
    1 -> Icons.Rounded.WbCloudy
    2 -> Icons.Rounded.Cloud
    3 -> Icons.Rounded.Grain
    4 -> Icons.Rounded.Thunderstorm
    5 -> Icons.Rounded.AcUnit
    6 -> Icons.Rounded.Dehaze
    else -> Icons.Rounded.WbCloudy
}

fun weatherTint(code: Int): Color = when (code) {
    0 -> Color(0xFFFFC94A)
    1 -> Color(0xFF7FCFFF)
    2 -> Color(0xFFA0B0C4)
    3 -> Color(0xFF64B5F6)
    4 -> Color(0xFFFFD54F)
    5 -> Color(0xFFD6EEFF)
    6 -> Color(0xFF9EA8B8)
    else -> Color(0xFF7FCFFF)
}

@Composable
fun SectionHeader(title: String, modifier: Modifier = Modifier) {
    Text(
        text = title,
        style = MaterialTheme.typography.labelLarge,
        color = MaterialTheme.colorScheme.primary,
        modifier = modifier.padding(start = 4.dp, top = 12.dp, bottom = 6.dp),
    )
}

@Composable
fun QuickPillButton(
    icon: ImageVector,
    label: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    containerColor: Color = MaterialTheme.colorScheme.surfaceContainerHigh,
    contentColor: Color = MaterialTheme.colorScheme.onSurface,
) {
    Surface(
        onClick = onClick,
        shape = RoundedCornerShape(22.dp),
        color = containerColor,
        contentColor = contentColor,
        modifier = modifier.height(52.dp),
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 14.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.Center,
        ) {
            Icon(icon, contentDescription = null, modifier = Modifier.size(18.dp))
            Spacer(Modifier.width(8.dp))
            Text(label, style = MaterialTheme.typography.labelLarge, maxLines = 1)
        }
    }
}
