package com.snapmaker.orca.mobile.ui

import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.snapmaker.orca.mobile.AppState
import org.json.JSONArray
import org.json.JSONObject

/**
 * Printer / filament / print selection plus the parameters M2.1 exposes. Edits are buffered and sent in
 * one call: the engine keeps them as an override layer on top of the presets.
 */
@Composable
fun PresetsTab(app: AppState) {
    val catalog = app.catalog ?: return
    Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState())) {
        PresetPicker("机型", catalog.optJSONArray("printers"), catalog.optString("printer")) {
            app.selectPreset("printer", it)
        }
        PresetPicker("耗材", catalog.optJSONArray("filaments"), catalog.optString("filament")) {
            app.selectPreset("filament", it)
        }
        PresetPicker("打印预设", catalog.optJSONArray("prints"), catalog.optString("print")) {
            app.selectPreset("print", it)
        }
        app.config?.let { ParameterEditor(app, it) }
    }
}

@Composable
private fun PresetPicker(label: String, presets: JSONArray?, current: String, onPick: (String) -> Unit) {
    var expanded by remember { mutableStateOf(false) }
    val names = visibleNames(presets)
    Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 6.dp)) {
        Text(label, style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
        Box {
            OutlinedButton(
                onClick = { expanded = true },
                enabled = names.isNotEmpty(),
                modifier = Modifier.fillMaxWidth(),
            ) {
                Text(
                    current.ifEmpty { "未选择" },
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.weight(1f),
                )
                Text("▾")
            }
            DropdownMenu(expanded = expanded, onDismissRequest = { expanded = false }, modifier = Modifier.heightIn(max = 420.dp)) {
                names.forEach { name ->
                    DropdownMenuItem(text = { Text(name) }, onClick = {
                        expanded = false
                        onPick(name)
                    })
                }
            }
        }
    }
}

@Composable
private fun ParameterEditor(app: AppState, config: JSONObject) {
    val values = config.optJSONObject("values") ?: JSONObject()
    val keys = values.keys().asSequence().sorted().toList()
    // Reset the buffer whenever the engine reports a new state (preset switch or a successful apply).
    val edits = remember(config) { mutableStateMapOf<String, String>() }
    Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp)) {
        Text("参数（覆盖当前预设）", style = MaterialTheme.typography.titleSmall)
        Text(
            "改完点「应用参数」，未改的项仍取预设值。",
            style = MaterialTheme.typography.labelMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            modifier = Modifier.padding(top = 2.dp, bottom = 6.dp),
        )
        keys.forEach { key ->
            val entry = values.optJSONObject(key) ?: return@forEach
            val original = entry.optString("value")
            val numeric = entry.optBoolean("numeric")
            Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.fillMaxWidth()) {
                Text(
                    key,
                    style = MaterialTheme.typography.labelMedium,
                    modifier = Modifier.weight(1f),
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
                OutlinedTextField(
                    value = edits[key] ?: original,
                    onValueChange = { edits[key] = it },
                    singleLine = true,
                    textStyle = MaterialTheme.typography.bodyMedium,
                    keyboardOptions = KeyboardOptions(keyboardType = if (numeric) KeyboardType.Decimal else KeyboardType.Text),
                    modifier = Modifier.weight(1.1f).padding(vertical = 2.dp),
                )
            }
        }
        Button(
            onClick = { app.applyConfig(edits.toMap()) },
            enabled = edits.isNotEmpty() && !app.busy,
            modifier = Modifier.padding(top = 12.dp, bottom = 16.dp),
        ) {
            Text(if (edits.isEmpty()) "应用参数" else "应用参数（${edits.size}）")
        }
    }
}
