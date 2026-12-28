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

    /** Per-object bed fit: {"all_fit":bool,"bed_size":[x,y,z],"objects":[{"name","inside_bed","height_ok"}]}. */
    external fun bedFit(): String

    /** Move / rotate (degrees around Z) / scale one object, then drop it onto the bed. */
    external fun transformModel(index: Int, dx: Double, dy: Double, dz: Double, rotate: Double, scale: Double): String

    /** Grid-arrange every object inside printable_area; answers like bedFit() with "ok". */
    external fun arrange(): String

    /** Slice with the current presets. Blocking, tens of seconds; poll sliceStatus() meanwhile. */
    external fun slice(): String

    /** Lock-free progress read, usable while slice() is running. */
    external fun sliceStatus(): String

    /** Ask the running slice to stop. */
    external fun cancelSlice(): String

    // Layers of the last slice: z per layer, segment count per layer, bed bbox [minx,miny,maxx,maxy],
    // and the legend of the kind indices.
    external fun previewInfo(): String

    // One layer: z, segments as x0,y0,x1,y1..., kinds one byte per segment.
    external fun previewLayer(index: Int): String
}
