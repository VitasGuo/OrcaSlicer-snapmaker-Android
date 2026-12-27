package com.snapmaker.orca.mobile

import android.content.Context
import android.os.Bundle
import android.util.Log
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Tab
import androidx.compose.material3.TabRow
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.snapmaker.orca.mobile.engine.Engine
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject

/**
 * What the M1 screen shows: the engine's own report of its startup plus the preset catalog it loaded.
 * One engine start per process, exactly like the desktop app reads its presets once at startup.
 */
class AppState(private val context: Context) {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)

    var status by mutableStateOf("启动中…")
        private set
    var error by mutableStateOf<String?>(null)
        private set
    var info by mutableStateOf<JSONObject?>(null)
        private set
    var catalog by mutableStateOf<JSONObject?>(null)
        private set

    fun start() {
        scope.launch {
            try {
                val engine = Engine(context)
                info = withContext(Dispatchers.IO) { engine.start { message -> scope.launch { status = message } } }
                catalog = withContext(Dispatchers.IO) { engine.presets() }
                status = "就绪"
            } catch (t: Throwable) {
                Log.e(TAG, "engine start failed", t)
                error = t.message ?: t.toString()
                status = "启动失败"
            }
        }
    }

    private companion object {
        const val TAG = "SnapmakerOrca"
    }
}

class MainActivity : ComponentActivity() {
    private lateinit var app: AppState

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        app = AppState(applicationContext)
        app.start()
        setContent {
            MaterialTheme(colorScheme = if (isSystemInDarkTheme()) darkColorScheme() else lightColorScheme()) {
                Surface(Modifier.fillMaxSize()) { MainScreen(app) }
            }
        }
    }
}

private val TABS = listOf("信息", "机型", "耗材")

@Composable
private fun MainScreen(app: AppState) {
    var tab by remember { mutableIntStateOf(0) }
    Column(Modifier.fillMaxSize()) {
        Text("Snapmaker Orca", style = MaterialTheme.typography.titleLarge, modifier = Modifier.padding(16.dp, 12.dp))
        TabRow(selectedTabIndex = tab) {
            TABS.forEachIndexed { index, title ->
                Tab(selected = tab == index, onClick = { tab = index }, text = { Text(title) })
            }
        }
        val failure = app.error
        val catalog = app.catalog
        val info = app.info
        when {
            failure != null -> Message("启动失败：$failure")
            catalog == null || info == null -> Column(
                Modifier.fillMaxSize(),
                horizontalAlignment = Alignment.CenterHorizontally,
                verticalArrangement = Arrangement.Center,
            ) {
                CircularProgressIndicator()
                Spacer(Modifier.height(16.dp))
                Text(app.status)
            }
            tab == 0 -> InfoTab(info, catalog)
            tab == 1 -> PresetTab(catalog.optJSONArray("printers") ?: JSONArray(), "机型")
            else -> PresetTab(catalog.optJSONArray("filaments") ?: JSONArray(), "耗材")
        }
    }
}

@Composable
private fun Message(text: String) {
    Text(text, modifier = Modifier.padding(16.dp), color = MaterialTheme.colorScheme.error)
}

@Composable
private fun InfoTab(info: JSONObject, catalog: JSONObject) {
    val rows = listOf(
        "引擎版本" to info.optString("version"),
        "当前机型" to catalog.optString("printer"),
        "机型预设" to visible(catalog.optJSONArray("printers")).size.toString(),
        "耗材预设" to visible(catalog.optJSONArray("filaments")).size.toString(),
        "打印预设" to visible(catalog.optJSONArray("prints")).size.toString(),
        "资源目录" to info.optString("resources"),
        "数据目录" to info.optString("data"),
        "载入文件数" to info.optString("vendor_files"),
        "兼容替换" to info.optString("substitutions"),
    )
    LazyColumn(Modifier.fillMaxSize()) {
        items(rows) { (label, value) ->
            Column(Modifier.fillMaxWidth().padding(16.dp, 10.dp)) {
                Text(label, style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                Text(value, style = MaterialTheme.typography.bodyMedium)
            }
        }
    }
}

@Composable
private fun PresetTab(presets: JSONArray, title: String) {
    val names = visible(presets)
    Column(Modifier.fillMaxSize()) {
        Text(
            "$title：${names.size} / ${presets.length()} 对当前机型可见",
            style = MaterialTheme.typography.labelMedium,
            modifier = Modifier.padding(16.dp, 10.dp),
        )
        LazyColumn(Modifier.fillMaxSize()) {
            items(names) { name ->
                Text(
                    name,
                    style = MaterialTheme.typography.bodyMedium,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp),
                )
            }
        }
    }
}

private fun visible(presets: JSONArray?): List<String> {
    if (presets == null) return emptyList()
    val names = ArrayList<String>(presets.length())
    for (index in 0 until presets.length()) {
        val preset = presets.optJSONObject(index) ?: continue
        if (preset.optBoolean("visible", true)) names.add(preset.optString("name"))
    }
    return names
}
