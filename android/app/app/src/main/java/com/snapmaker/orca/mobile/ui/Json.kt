package com.snapmaker.orca.mobile.ui

import org.json.JSONArray
import java.util.Locale

/** Names of the presets the engine reports as visible for the current selection. */
fun visibleNames(presets: JSONArray?): List<String> {
    if (presets == null) return emptyList()
    val names = ArrayList<String>(presets.length())
    for (index in 0 until presets.length()) {
        val preset = presets.optJSONObject(index) ?: continue
        if (preset.optBoolean("visible", true)) names.add(preset.optString("name"))
    }
    return names
}

/** "86.0 × 86.0 × 12.4 mm" from a JSON [x, y, z] array. */
fun millimetres(size: JSONArray?): String {
    if (size == null || size.length() < 3) return "—"
    return String.format(Locale.US, "%.1f × %.1f × %.1f mm", size.optDouble(0), size.optDouble(1), size.optDouble(2))
}
