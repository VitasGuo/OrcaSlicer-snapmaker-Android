package com.snapmaker.orca.mobile.engine

import android.content.Context
import org.json.JSONObject
import java.io.File
import java.util.zip.ZipInputStream

class EngineException(message: String) : Exception(message)

/**
 * Host side of liborcacore.so: unpacks the profile payload shipped as an APK asset on first start
 * (and again after an app update) and owns the engine's resources / data directories.
 */
class Engine(private val context: Context) {
    val resourcesDir get() = File(context.filesDir, "resources")
    val dataDir get() = File(context.filesDir, "data")

    /** Unpack the asset when it changed, then bring the engine up. Blocking: call it off the UI thread. */
    fun start(progress: (String) -> Unit): JSONObject {
        val stamp = File(context.filesDir, "resources.stamp")
        val want = context.packageManager.getPackageInfo(context.packageName, 0).lastUpdateTime.toString()
        if (!stamp.exists() || stamp.readText() != want || !resourcesDir.isDirectory) {
            progress("解压资源配置…")
            resourcesDir.deleteRecursively()
            context.assets.open("resources.zip").use { unzip(it, resourcesDir) }
            // Written last: an interrupted unpack is redone on the next start.
            stamp.writeText(want)
        }
        progress("加载 Snapmaker 配置…")
        return unwrap(Native.init(resourcesDir.absolutePath, dataDir.absolutePath))
    }

    fun presets(): JSONObject = unwrap(Native.presets())

    fun selectPreset(kind: String, name: String): JSONObject = unwrap(Native.selectPreset(kind, name))

    fun config(): JSONObject = unwrap(Native.config())

    fun setConfig(key: String, value: String): JSONObject = unwrap(Native.setConfig(key, value))

    fun importModel(file: File): JSONObject = unwrap(Native.importModel(file.absolutePath))

    fun model(): JSONObject = unwrap(Native.model())

    fun clearModel(): JSONObject = unwrap(Native.clearModel())

    fun bedFit(): JSONObject = unwrap(Native.bedFit())

    fun transformModel(index: Int, dx: Double, dy: Double, dz: Double, rotate: Double, scale: Double): JSONObject =
        unwrap(Native.transformModel(index, dx, dy, dz, rotate, scale))

    fun arrange(): JSONObject = unwrap(Native.arrange())

    fun slice(): JSONObject = unwrap(Native.slice())

    fun sliceStatus(): JSONObject = unwrap(Native.sliceStatus())

    fun cancelSlice(): JSONObject = unwrap(Native.cancelSlice())

    fun previewInfo(): JSONObject = unwrap(Native.previewInfo())

    fun previewLayer(index: Int): JSONObject = unwrap(Native.previewLayer(index))

    private fun unzip(input: java.io.InputStream, destination: File) {
        ZipInputStream(input.buffered(1 shl 16)).use { zip ->
            val buffer = ByteArray(1 shl 16)
            while (true) {
                val entry = zip.nextEntry ?: break
                val file = File(destination, entry.name)
                if (!file.canonicalPath.startsWith(destination.canonicalPath)) continue
                if (entry.isDirectory) {
                    file.mkdirs()
                    continue
                }
                file.parentFile?.mkdirs()
                file.outputStream().use { out ->
                    while (true) {
                        val read = zip.read(buffer)
                        if (read <= 0) break
                        out.write(buffer, 0, read)
                    }
                }
            }
        }
    }

    private fun unwrap(text: String): JSONObject {
        val json = JSONObject(text)
        if (!json.optBoolean("ok")) throw EngineException(json.optString("error", "engine call failed"))
        return json
    }
}
