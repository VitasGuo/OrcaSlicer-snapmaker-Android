package com.snapmaker.orca.mobile.engine

/**
 * JNI entry points of liborcacore.so (android/mobile/jni/orcacore.cpp). Every call answers JSON:
 * {"ok": true, ...} or {"ok": false, "error": "..."}.
 */
object Native {
    init { System.loadLibrary("orcacore") }

    /** Mirror the vendor catalog into [data] and run the desktop preset startup; returns engine info. */
    external fun init(resources: String, data: String): String

    /** The preset catalog: prints, filaments, printers (each with a `visible` flag) plus the selections. */
    external fun presets(): String

    /** Select a preset by name; [kind] is "print", "filament" or "printer". */
    external fun selectPreset(kind: String, name: String): String

    /** Effective parameter values of the current selection (edits included). */
    external fun config(): String

    /** Override one parameter on top of the selected presets. */
    external fun setConfig(key: String, value: String): String

    /** Load STL / 3MF / OBJ and report the objects it contains. */
    external fun importModel(path: String): String

    /** The currently loaded model, or {"loaded": false}. */
    external fun model(): String

    external fun clearModel(): String
}
