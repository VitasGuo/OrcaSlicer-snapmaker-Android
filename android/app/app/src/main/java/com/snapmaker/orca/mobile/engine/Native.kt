package com.snapmaker.orca.mobile.engine

/**
 * JNI entry points of liborcacore.so (android/mobile/jni/orcacore.cpp). Both answer JSON:
 * {"ok": true, ...} or {"ok": false, "error": "..."}.
 */
object Native {
    init { System.loadLibrary("orcacore") }

    /** Mirror the vendor catalog into [data] and run the desktop preset startup; returns engine info. */
    external fun init(resources: String, data: String): String

    /** The preset catalog the last [init] loaded: prints, filaments and printers. */
    external fun presets(): String
}
