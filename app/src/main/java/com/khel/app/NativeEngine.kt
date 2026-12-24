package com.khel.app

/**
 * The only Kotlin file that talks to C++. Every native call goes through here
 * and lands in app/src/main/cpp/jni_bridge.cpp.
 */
object NativeEngine {
    init {
        System.loadLibrary("khel")
    }

    /** Version string from engine/src/version.cpp. Proves the C++ side is linked. */
    external fun engineVersion(): String
}
