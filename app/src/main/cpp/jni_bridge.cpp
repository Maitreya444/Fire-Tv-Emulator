// jni_bridge.cpp — the only place Kotlin calls into C++.
//
// Each function name follows JNI's rule: Java_<package>_<class>_<method>, with
// dots in the package replaced by underscores. Keep these functions thin:
// convert arguments, call the engine, convert the result.

#include <jni.h>

#include "khel/version.h"

extern "C" JNIEXPORT jstring JNICALL
Java_com_khel_app_NativeEngine_engineVersion(JNIEnv* env, jobject /* this */) {
    return env->NewStringUTF(khel::engine_version());
}
