package com.snapmaker.orca.mobile.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Slider
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp
import com.snapmaker.orca.mobile.AppState
import java.util.Locale
import kotlin.math.min

/** 2D layer preview: the extrusion segments of one layer, coloured by role. */
@Composable
fun PreviewTab(app: AppState) {
    val info = app.previewInfo
    val zs = info?.optJSONArray("layers")
    if (info == null || zs == null || zs.length() == 0) {
        Column(Modifier.fillMaxSize().padding(16.dp)) {
            Text("还没有可预览的层。先到「模型」页导入模型并切片。")
            Text(
                "预览只画当前切好的那一份 G-code；改了参数或摆放后需要重新切片。",
                style = MaterialTheme.typography.labelMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                modifier = Modifier.padding(top = 8.dp),
            )
        }
        return
    }
    val count = zs.length()
    var index by remember(count) { mutableIntStateOf(count - 1) }
    LaunchedEffect(index) { app.loadPreview(index) }

    val bed = info.optJSONArray("bed")
    val minX = bed?.optDouble(0) ?: 0.0
    val minY = bed?.optDouble(1) ?: 0.0
    val maxX = bed?.optDouble(2) ?: 1.0
    val maxY = bed?.optDouble(3) ?: 1.0
    val bedWidth = (maxX - minX).takeIf { it > 0.0 } ?: 1.0
    val bedHeight = (maxY - minY).takeIf { it > 0.0 } ?: 1.0

    Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState())) {
        val layer = app.previewLayer
        Canvas(
            Modifier.fillMaxWidth()
                .padding(12.dp)
                .aspectRatio((bedWidth / bedHeight).toFloat())
                .background(MaterialTheme.colorScheme.surfaceVariant)
        ) {
            val scale = min(size.width / bedWidth.toFloat(), size.height / bedHeight.toFloat())
            val offsetX = (size.width - bedWidth.toFloat() * scale) / 2f
            val offsetY = (size.height - bedHeight.toFloat() * scale) / 2f
            val segments = layer?.optJSONArray("segments")
            val kinds = layer?.optJSONArray("kinds")
            if (segments != null && kinds != null) {
                for (segment in 0 until kinds.length()) {
                    val base = segment * 4
                    if (base + 3 >= segments.length()) break
                    val x0 = offsetX + ((segments.optDouble(base) - minX).toFloat()) * scale
                    val y0 = offsetY + ((maxY - segments.optDouble(base + 1)).toFloat()) * scale
                    val x1 = offsetX + ((segments.optDouble(base + 2) - minX).toFloat()) * scale
                    val y1 = offsetY + ((maxY - segments.optDouble(base + 3)).toFloat()) * scale
                    drawLine(kindColor(kinds.optInt(segment)), Offset(x0, y0), Offset(x1, y1), strokeWidth = 1.1f)
                }
            }
        }
        Text(
            String.format(Locale.US, "层 %d/%d · Z = %.2f mm · %d 段", index + 1, count,
                zs.optDouble(index), info.optJSONArray("segments")?.optInt(index) ?: 0),
            style = MaterialTheme.typography.labelMedium,
            modifier = Modifier.padding(horizontal = 16.dp),
        )
        if (count > 1) {
            Slider(
                value = index.toFloat(),
                onValueChange = { index = it.toInt().coerceIn(0, count - 1) },
                valueRange = 0f..(count - 1).toFloat(),
                modifier = Modifier.padding(horizontal = 12.dp),
            )
        }
        Legend(info.optJSONArray("kinds"))
    }
}

@Composable
private fun Legend(kinds: org.json.JSONArray?) {
    Row(
        Modifier.fillMaxWidth().padding(16.dp),
        horizontalArrangement = Arrangement.spacedBy(12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        for (kind in 0 until (kinds?.length() ?: 0)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Box(Modifier.size(10.dp).background(kindColor(kind)))
                Text(
                    kinds?.optString(kind) ?: "",
                    style = MaterialTheme.typography.labelSmall,
                    modifier = Modifier.padding(start = 4.dp),
                )
            }
        }
    }
}

private fun kindColor(kind: Int): Color = when (kind) {
    0 -> Color(0xFFE53935)   // 外壁
    1 -> Color(0xFFFB8C00)   // 内壁
    2 -> Color(0xFF1E88E5)   // 填充
    3 -> Color(0xFF8E8E8E)   // 支撑
    else -> Color(0xFFBDBDBD)
}
