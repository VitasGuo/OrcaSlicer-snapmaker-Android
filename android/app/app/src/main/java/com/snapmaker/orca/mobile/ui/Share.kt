package com.snapmaker.orca.mobile.ui

import android.content.Context
import android.content.Intent
import androidx.core.content.FileProvider
import java.io.File

/**
 * Hands the sliced G-code to the system share sheet: save to Files/Downloads, send to a printer app,
 * mail it to yourself. The file provider authority is declared in AndroidManifest.xml.
 */
fun shareGcode(context: Context, path: String) {
    val file = File(path)
    require(file.isFile) { "G-code 不存在：$path" }
    val uri = FileProvider.getUriForFile(context, "${context.packageName}.files", file)
    val intent = Intent(Intent.ACTION_SEND).apply {
        type = "text/x-gcode"
        putExtra(Intent.EXTRA_STREAM, uri)
        putExtra(Intent.EXTRA_SUBJECT, file.name)
        addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
    }
    context.startActivity(
        Intent.createChooser(intent, "分享 G-code").addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
    )
}
