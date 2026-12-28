package com.snapmaker.orca.mobile.ui

import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.snapmaker.orca.mobile.AppState
import org.json.JSONObject
import java.util.Locale

/**
 * Import, place and slice. Fits are computed by the engine against printable_area (ray casting on the
 * footprint corners), so a round bed is handled correctly; there is no 3D view yet.
 */
@Composable
fun ModelTab(app: AppState, onPick: () -> Unit) {
    val model = app.model
    val loaded = model.optBoolean("loaded")
    Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState())) {
        Button(
            onClick = onPick,
            enabled = !app.busy,
            modifier = Modifier.fillMaxWidth().padding(16.dp, 12.dp, 16.dp, 4.dp),
        ) {
            Text(if (loaded) "重新导入模型" else "导入模型（STL / 3MF / OBJ）")
        }
        if (!loaded) {
            Text(
                "还没有模型。导入后可自动摆放、改位置/旋转/缩放，再切片。",
                style = MaterialTheme.typography.bodyMedium,
                modifier = Modifier.padding(horizontal = 16.dp),
            )
            return@Column
        }

        Text(
            "整体尺寸：${millimetres(model.optJSONArray("size"))}",
            style = MaterialTheme.typography.bodyMedium,
            modifier = Modifier.padding(horizontal = 16.dp, vertical = 4.dp),
        )
        app.bed?.let { bed ->
            val fits = bed.optBoolean("all_fit")
            Text(
                if (fits) "热床：" + millimetres(bed.optJSONArray("bed_size")) + "，全部在范围内"
                else "热床：" + millimetres(bed.optJSONArray("bed_size")) + "，有对象超出范围",
                style = MaterialTheme.typography.labelMedium,
                color = if (fits) MaterialTheme.colorScheme.onSurfaceVariant else MaterialTheme.colorScheme.error,
                modifier = Modifier.padding(horizontal = 16.dp),
            )
        }

        Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp)) {
            OutlinedButton(onClick = { app.arrange() }, enabled = !app.busy) { Text("自动摆放") }
            OutlinedButton(
                onClick = { app.clearModel() },
                enabled = !app.busy,
                modifier = Modifier.padding(start = 8.dp),
            ) { Text("清空") }
        }

        val objects = model.optJSONArray("objects")
        for (index in 0 until (objects?.length() ?: 0)) {
            val item: JSONObject = objects?.optJSONObject(index) ?: continue
            ObjectRow(app, index, item)
        }

        SliceSection(app)
    }
}

@Composable
private fun ObjectRow(app: AppState, index: Int, item: JSONObject) {
    val fit: JSONObject? = app.bed?.optJSONArray("objects")?.optJSONObject(index)
    val inside = fit?.optBoolean("inside_bed", true) ?: true
    val heightOk = fit?.optBoolean("height_ok", true) ?: true
    HorizontalDivider(Modifier.padding(vertical = 4.dp))
    Text(
        item.optString("name").ifEmpty { "对象 ${index + 1}" },
        style = MaterialTheme.typography.titleSmall,
        maxLines = 1,
        overflow = TextOverflow.Ellipsis,
        modifier = Modifier.padding(horizontal = 16.dp),
    )
    Text(
        "三角面 ${item.optInt("triangles")} · 实例 ${item.optInt("instances")} · ${millimetres(item.optJSONArray("size"))}",
        style = MaterialTheme.typography.labelMedium,
        color = MaterialTheme.colorScheme.onSurfaceVariant,
        modifier = Modifier.padding(horizontal = 16.dp, vertical = 2.dp),
    )
    if (!inside || !heightOk) {
        Text(
            if (!inside) "超出热床范围" else "超出最大高度",
            style = MaterialTheme.typography.labelMedium,
            color = MaterialTheme.colorScheme.error,
            modifier = Modifier.padding(horizontal = 16.dp),
        )
    }
    Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()).padding(horizontal = 8.dp)) {
        MiniButton("X−10") { app.transform(index, dx = -10.0) }
        MiniButton("X+10") { app.transform(index, dx = 10.0) }
        MiniButton("Y−10") { app.transform(index, dy = -10.0) }
        MiniButton("Y+10") { app.transform(index, dy = 10.0) }
        MiniButton("Z+1") { app.transform(index, dz = 1.0) }
    }
    Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()).padding(horizontal = 8.dp)) {
        MiniButton("旋转 90°") { app.transform(index, rotate = 90.0) }
        MiniButton("旋转 −90°") { app.transform(index, rotate = -90.0) }
        MiniButton("放大 10%") { app.transform(index, scale = 1.1) }
        MiniButton("缩小 10%") { app.transform(index, scale = 1.0 / 1.1) }
    }
}

@Composable
private fun MiniButton(label: String, onClick: () -> Unit) {
    TextButton(onClick = onClick, modifier = Modifier.padding(horizontal = 2.dp)) {
        Text(label, style = MaterialTheme.typography.labelMedium)
    }
}

@Composable
private fun SliceSection(app: AppState) {
    HorizontalDivider(Modifier.padding(vertical = 8.dp))
    Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp)) {
        Row {
            Button(onClick = { app.slice() }, enabled = !app.busy) { Text("切片") }
            if (app.slicing) {
                OutlinedButton(onClick = { app.cancelSlice() }, modifier = Modifier.padding(start = 8.dp)) {
                    Text("取消")
                }
            }
        }
        if (app.slicing) {
            LinearProgressIndicator(
                progress = { app.progress / 100f },
                modifier = Modifier.fillMaxWidth().padding(top = 12.dp),
            )
            Text(
                "${app.stage} ${app.progress}%",
                style = MaterialTheme.typography.labelMedium,
                modifier = Modifier.padding(top = 4.dp),
            )
        }
        app.sliceResult?.let { result ->
            if (result.optBoolean("canceled")) {
                Text("切片已取消", style = MaterialTheme.typography.bodyMedium)
                return@Column
            }
            Text("切片结果", style = MaterialTheme.typography.titleSmall, modifier = Modifier.padding(top = 12.dp))
            InfoRow("预计时间", formatDuration(result.optDouble("seconds")))
            InfoRow("耗材", String.format(Locale.US, "%.2f g", result.optDouble("grams")))
            InfoRow("层数", result.optInt("layers").toString())
            InfoRow("路径段", result.optInt("moves").toString())
            InfoRow("G-code", result.optString("gcode"))
            val warnings = result.optJSONArray("warnings")
            if (warnings != null && warnings.length() > 0) {
                Text(
                    "引擎提示：${(0 until warnings.length()).joinToString("；") { warnings.optString(it) }}",
                    style = MaterialTheme.typography.labelMedium,
                    color = MaterialTheme.colorScheme.error,
                )
            }
            OutlinedButton(
                onClick = { app.shareGcodeFile(result.optString("gcode")) },
                modifier = Modifier.padding(top = 8.dp),
            ) {
                Text("分享 G-code")
            }
        }
        Text(
            "切完到「预览」页逐层看路径；G-code 另存与分享是 M2.5。",
            style = MaterialTheme.typography.labelSmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            modifier = Modifier.padding(top = 8.dp, bottom = 16.dp),
        )
    }
}

@Composable
private fun InfoRow(label: String, value: String) {
    Row(Modifier.fillMaxWidth().padding(vertical = 1.dp)) {
        Text(label, style = MaterialTheme.typography.labelMedium, modifier = Modifier.weight(0.35f))
        Text(
            value,
            style = MaterialTheme.typography.labelMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            modifier = Modifier.weight(0.65f),
        )
    }
}

private fun formatDuration(seconds: Double): String {
    val total = seconds.toInt()
    val hours = total / 3600
    val minutes = (total % 3600) / 60
    return if (hours > 0) "${hours}h ${minutes}m" else "${minutes}m ${total % 60}s"
}
