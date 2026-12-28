package com.snapmaker.orca.mobile

import android.content.Context
import android.net.Uri
import android.provider.OpenableColumns
import android.util.Log
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import com.snapmaker.orca.mobile.engine.Engine
import com.snapmaker.orca.mobile.ui.shareGcode
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONObject
import java.io.File

/**
 * UI state of the app: what the engine reported plus the calls the screens make. Engine entry points are
 * blocking C++, so the work happens on Dispatchers.IO and the results land in Compose state.
 */
class AppState(private val context: Context) {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)
    private val engine = Engine(context)

    var status by mutableStateOf("启动中…")
    var error by mutableStateOf<String?>(null)
    /** Last failure, kept for the 信息 tab: a snackbar is gone before a long message can be read. */
    var lastError by mutableStateOf<String?>(null)
    var toast by mutableStateOf<String?>(null)
    var busy by mutableStateOf(false)
    var info by mutableStateOf<JSONObject?>(null)
    var catalog by mutableStateOf<JSONObject?>(null)
    var config by mutableStateOf<JSONObject?>(null)
    var model by mutableStateOf(JSONObject().put("loaded", false))
    var bed by mutableStateOf<JSONObject?>(null)
    var slicing by mutableStateOf(false)
    var progress by mutableStateOf(0)
    var stage by mutableStateOf("")
    var sliceResult by mutableStateOf<JSONObject?>(null)
    var previewInfo by mutableStateOf<JSONObject?>(null)
    var previewLayer by mutableStateOf<JSONObject?>(null)
    private val previewCache = HashMap<Int, JSONObject>()

    fun start() {
        run("引擎启动失败") {
            info = engine.start { message -> status = message }
            catalog = engine.presets()
            config = engine.config()
            status = "就绪"
        }
    }

    fun selectPreset(kind: String, name: String) {
        run("切换预设失败") {
            config = engine.selectPreset(kind, name)
            catalog = engine.presets()
            toast = "已切换到 $name"
        }
    }

    fun applyConfig(edits: Map<String, String>) {
        if (edits.isEmpty()) return
        run("参数未生效") {
            var last: JSONObject? = null
            for ((key, value) in edits) last = engine.setConfig(key, value)
            config = last ?: engine.config()
            toast = "已应用 ${edits.size} 个参数"
        }
    }

    fun importModel(uri: Uri) {
        run("导入失败") {
            val file = copyToCache(uri)
            model = engine.importModel(file)
            bed = engine.bedFit()
            sliceResult = null
            val count = model.optJSONArray("objects")?.length() ?: 0
            toast = "已导入 $count 个对象"
        }
    }

    fun clearModel() {
        run("清空失败") {
            model = engine.clearModel()
            bed = null
            sliceResult = null
            toast = "已清空模型"
        }
    }

    fun transform(index: Int, dx: Double = 0.0, dy: Double = 0.0, dz: Double = 0.0, rotate: Double = 0.0, scale: Double = 1.0) {
        run("调整失败") {
            model = engine.transformModel(index, dx, dy, dz, rotate, scale)
            bed = engine.bedFit()
            sliceResult = null
        }
    }

    fun arrange() {
        run("自动摆放失败") {
            engine.arrange()
            model = engine.model()
            bed = engine.bedFit()
            sliceResult = null
            toast = "已自动摆放"
        }
    }

    fun slice() {
        run("切片失败") {
            slicing = true
            progress = 0
            stage = "准备切片"
            sliceResult = null
            // slice() holds the engine lock for the whole run; the progress read is lock-free by design.
            val poller = scope.launch {
                while (slicing) {
                    val status = withContext(Dispatchers.IO) { engine.sliceStatus() }
                    progress = status.optInt("percent")
                    stage = status.optString("stage")
                    delay(300)
                }
            }
            try {
                val result = engine.slice()
                sliceResult = result
                if (!result.optBoolean("canceled")) {
                    previewInfo = engine.previewInfo()
                    previewCache.clear()
                    previewLayer = null
                }
                toast = if (result.optBoolean("canceled")) "已取消切片"
                        else "切片完成：${result.optInt("preview_layers")} 层"
            } finally {
                poller.cancel()
                slicing = false
            }
        }
    }

    fun cancelSlice() {
        scope.launch { withContext(Dispatchers.IO) { engine.cancelSlice() } }
    }

    /** System share sheet for the sliced G-code; failures stay visible like any other engine error. */
    fun shareGcodeFile(path: String) {
        try {
            shareGcode(context, path)
        } catch (t: Throwable) {
            Log.e("SnapmakerOrca", "分享失败", t)
            lastError = "分享失败：${t.message ?: t.toString()}"
            error = lastError
        }
    }

    /** Loads one layer's segments, cached: dragging the slider re-visits the same layers constantly. */    fun loadPreview(index: Int) {
        previewCache[index]?.let {
            previewLayer = it
            return
        }
        scope.launch {
            try {
                val layer = withContext(Dispatchers.IO) { engine.previewLayer(index) }
                previewCache[index] = layer
                previewLayer = layer
            } catch (t: Throwable) {
                Log.e("SnapmakerOrca", "预览加载失败", t)
                lastError = "预览加载失败：${t.message ?: t.toString()}"
            }
        }
    }

    /** SAF hands out a content:// uri; the engine wants a real path, so the bytes are copied first. */
    private suspend fun copyToCache(uri: Uri): File = withContext(Dispatchers.IO) {
        val name = displayName(uri) ?: "model.stl"
        val extension = name.substringAfterLast('.', "").lowercase()
        require(extension in setOf("stl", "3mf", "obj")) { "只支持 STL / 3MF / OBJ，收到的是 $name" }
        val target = File(File(context.cacheDir, "import").apply { mkdirs() }, "model.$extension")
        context.contentResolver.openInputStream(uri)?.use { input ->
            target.outputStream().use { output -> input.copyTo(output) }
        } ?: error("无法读取所选文件：$name")
        target
    }

    private fun displayName(uri: Uri): String? =
        context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { cursor ->
            if (cursor.moveToFirst()) cursor.getString(0) else null
        } ?: uri.lastPathSegment

    private fun run(failure: String, body: suspend () -> Unit) {
        if (busy) return
        busy = true
        error = null
        scope.launch {
            try {
                withContext(Dispatchers.IO) { body() }
            } catch (t: Throwable) {
                Log.e("SnapmakerOrca", failure, t)
                error = "$failure：${t.message ?: t.toString()}"
                lastError = error
            } finally {
                busy = false
            }
        }
    }
}
