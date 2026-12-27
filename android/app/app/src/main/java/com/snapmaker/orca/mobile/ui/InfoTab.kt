package com.snapmaker.orca.mobile.ui

import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import com.snapmaker.orca.mobile.AppState

/** What the engine reported at startup: version, paths, and how much of the catalog is usable. */
@Composable
fun InfoTab(app: AppState) {
    val info = app.info ?: return
    val catalog = app.catalog ?: return
    val rows = listOf(
        "引擎版本" to info.optString("version"),
        "当前机型" to catalog.optString("printer"),
        "当前耗材" to catalog.optString("filament"),
        "当前打印预设" to catalog.optString("print"),
        "可用机型" to visibleNames(catalog.optJSONArray("printers")).size.toString(),
        "可用耗材" to visibleNames(catalog.optJSONArray("filaments")).size.toString(),
        "可用打印预设" to visibleNames(catalog.optJSONArray("prints")).size.toString(),
        "资源目录" to info.optString("resources"),
        "数据目录" to info.optString("data"),
        "载入文件数" to info.optString("vendor_files"),
        "兼容替换" to info.optString("substitutions"),
    )
    Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState())) {
        app.lastError?.let { message ->
            Text(
                "上次错误：$message",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.error,
                modifier = Modifier.fillMaxWidth().padding(16.dp, 8.dp),
            )
        }
        rows.forEach { (label, value) ->
            Column(Modifier.fillMaxWidth().padding(16.dp, 8.dp)) {
                Text(label, style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                Text(value, style = MaterialTheme.typography.bodyMedium)
            }
        }
    }
}
