package com.snapmaker.orca.mobile.ui

import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import com.snapmaker.orca.mobile.AppState
import org.json.JSONObject

/**
 * Import through SAF and show what the engine actually loaded. No 3D view yet (M2.4 brings a 2D layer
 * preview): the numbers below are read straight from the engine's geometry.
 */
@Composable
fun ModelTab(app: AppState, onPick: () -> Unit) {
    val model = app.model
    val loaded = model.optBoolean("loaded")
    Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState())) {
        Button(
            onClick = onPick,
            enabled = !app.busy,
            modifier = Modifier.fillMaxWidth().padding(16.dp),
        ) {
            Text(if (loaded) "重新导入模型" else "导入模型（STL / 3MF / OBJ）")
        }
        if (!loaded) {
            Text(
                "还没有模型。导入后这里会显示对象数、三角面数与包围盒；摆放到热床是 M2.2。",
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
        val objects = model.optJSONArray("objects")
        if (objects != null) {
            for (index in 0 until objects.length()) {
                val item: JSONObject = objects.optJSONObject(index) ?: continue
                HorizontalDivider(Modifier.padding(vertical = 4.dp))
                Text(
                    item.optString("name").ifEmpty { "对象 ${index + 1}" },
                    style = MaterialTheme.typography.titleSmall,
                    modifier = Modifier.padding(horizontal = 16.dp),
                )
                Text(
                    "三角面 ${item.optInt("triangles")} · 实例 ${item.optInt("instances")} · ${millimetres(item.optJSONArray("size"))}",
                    style = MaterialTheme.typography.labelMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                    modifier = Modifier.padding(horizontal = 16.dp, vertical = 2.dp),
                )
            }
        }
        OutlinedButton(
            onClick = { app.clearModel() },
            enabled = !app.busy,
            modifier = Modifier.padding(16.dp),
        ) {
            Text("清空模型")
        }
    }
}
