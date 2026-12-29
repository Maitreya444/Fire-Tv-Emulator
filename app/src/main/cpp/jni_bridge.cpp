// jni_bridge.cpp — the only place Kotlin calls into C++ (NativeEngine.kt is
// the other side). Every function here is thin: convert arguments, call the
// engine, convert the result.
//
// A game session is passed to Kotlin as a `Long` holding a Session pointer.
// Kotlin must call close() exactly once, after the GL thread has stopped.
//
// JNI names follow Java_<package>_<class>_<method>, dots becoming underscores.

#include <jni.h>

#include "android_log.h"
#include "session.h"

#include "khel/console.h"
#include "khel/game_scanner.h"
#include "khel/ice_link.h"
#include "khel/log.h"
#include "khel/save_store.h"
#include "khel/version.h"

#include <sstream>
#include <string>
#include <vector>

using khel::android::Session;

namespace {

thread_local std::string g_last_error;

std::string to_string(JNIEnv* env, jstring s) {
    if (!s) return {};
    const char* chars = env->GetStringUTFChars(s, nullptr);
    std::string out = chars ? chars : "";
    if (chars) env->ReleaseStringUTFChars(s, chars);
    return out;
}

std::vector<std::string> to_strings(JNIEnv* env, jobjectArray array) {
    std::vector<std::string> out;
    if (!array) return out;
    const jsize n = env->GetArrayLength(array);
    for (jsize i = 0; i < n; ++i) {
        auto item = static_cast<jstring>(env->GetObjectArrayElement(array, i));
        out.push_back(to_string(env, item));
        env->DeleteLocalRef(item);
    }
    return out;
}

jstring to_jstring(JNIEnv* env, const std::string& s) { return env->NewStringUTF(s.c_str()); }

Session* session(jlong handle) { return reinterpret_cast<Session*>(handle); }

}  // namespace

extern "C" {

JNIEXPORT jint JNI_OnLoad(JavaVM*, void*) {
    khel::android::install_log_sink();
    return JNI_VERSION_1_6;
}

JNIEXPORT jstring JNICALL Java_com_khel_app_NativeEngine_engineVersion(JNIEnv* env, jobject) {
    return env->NewStringUTF(khel::engine_version());
}

JNIEXPORT jstring JNICALL Java_com_khel_app_NativeEngine_lastError(JNIEnv* env, jobject) {
    return to_jstring(env, g_last_error);
}

// One line per game: path \t title \t console-key \t crc \t size \t cover
JNIEXPORT jstring JNICALL Java_com_khel_app_NativeEngine_scanGames(JNIEnv* env, jobject, jobjectArray roots,
                                                                     jstring cache_path) {
    const auto games = khel::scan_games(to_strings(env, roots), to_string(env, cache_path));
    std::ostringstream out;
    for (const auto& g : games) {
        out << g.path << '\t' << g.title << '\t' << khel::console_info(g.console).key << '\t' << g.crc << '\t'
            << g.size << '\t' << g.cover_path << '\n';
    }
    return to_jstring(env, out.str());
}

JNIEXPORT jstring JNICALL Java_com_khel_app_NativeEngine_titleOf(JNIEnv* env, jobject, jstring file_name) {
    return to_jstring(env, khel::clean_title(to_string(env, file_name)));
}

// options: "key=value" strings. Returns 0 on failure (see lastError()).
JNIEXPORT jlong JNICALL Java_com_khel_app_NativeEngine_open(JNIEnv* env, jobject, jstring core_path,
                                                            jstring game_path, jstring system_dir,
                                                            jstring save_dir, jstring cache_dir,
                                                            jobjectArray options, jfloat display_fps,
                                                            jboolean runahead) {
    khel::EmulatorConfig config;
    config.core_path = to_string(env, core_path);
    config.game_path = to_string(env, game_path);
    config.system_dir = to_string(env, system_dir);
    config.save_dir = to_string(env, save_dir);
    config.cache_dir = to_string(env, cache_dir);
    config.display_fps = display_fps > 1.0f ? display_fps : 60.0;
    config.runahead = runahead;
    for (const auto& kv : to_strings(env, options)) {
        const auto eq = kv.find('=');
        if (eq != std::string::npos) config.core_options.emplace_back(kv.substr(0, eq), kv.substr(eq + 1));
    }
    g_last_error.clear();
    auto emulator = khel::Emulator::open(config, g_last_error);
    if (!emulator) {
        KHEL_LOGE("open failed: %s", g_last_error.c_str());
        return 0;
    }
    return reinterpret_cast<jlong>(new Session(std::move(emulator)));
}

JNIEXPORT void JNICALL Java_com_khel_app_NativeEngine_close(JNIEnv*, jobject, jlong handle) {
    delete session(handle);  // stops audio, writes saves, unloads the core
}

// ---- GL thread ----

JNIEXPORT void JNICALL Java_com_khel_app_NativeEngine_surfaceCreated(JNIEnv*, jobject, jlong handle) {
    session(handle)->surface_created();
}

JNIEXPORT void JNICALL Java_com_khel_app_NativeEngine_surfaceChanged(JNIEnv*, jobject, jlong handle, jint w,
                                                                     jint h) {
    session(handle)->surface_changed(w, h);
}

JNIEXPORT jboolean JNICALL Java_com_khel_app_NativeEngine_drawFrame(JNIEnv*, jobject, jlong handle,
                                                                jlong frame_time_ns) {
    return session(handle)->draw_frame(frame_time_ns);
}

JNIEXPORT void JNICALL Java_com_khel_app_NativeEngine_runUnseen(JNIEnv*, jobject, jlong handle,
                                                                jlong frame_time_ns) {
    session(handle)->run_unseen(frame_time_ns);
}

// ---- any thread ----

JNIEXPORT void JNICALL Java_com_khel_app_NativeEngine_setButtons(JNIEnv*, jobject, jlong handle, jint port,
                                                                 jint mask) {
    session(handle)->emulator().input().set(static_cast<unsigned>(port), static_cast<std::uint32_t>(mask));
}

JNIEXPORT void JNICALL Java_com_khel_app_NativeEngine_setScreen(JNIEnv*, jobject, jlong handle, jint mode,
                                                                jboolean crisp, jfloat fit_percent,
                                                                jfloat zoom_shift) {
    khel::android::ScreenSettings s;
    s.mode = static_cast<khel::ScreenMode>(mode < 0 || mode > 3 ? 1 : mode);
    s.crisp = crisp;
    s.fit_percent = fit_percent;
    s.zoom_shift = zoom_shift;
    session(handle)->set_screen(s);
}

JNIEXPORT jboolean JNICALL Java_com_khel_app_NativeEngine_startAudio(JNIEnv*, jobject, jlong handle) {
    return session(handle)->audio().start();
}

JNIEXPORT void JNICALL Java_com_khel_app_NativeEngine_stopAudio(JNIEnv*, jobject, jlong handle) {
    session(handle)->audio().stop();
}

JNIEXPORT void JNICALL Java_com_khel_app_NativeEngine_setPaused(JNIEnv*, jobject, jlong handle,
                                                                jboolean paused) {
    session(handle)->emulator().set_paused(paused);
}

JNIEXPORT void JNICALL Java_com_khel_app_NativeEngine_reset(JNIEnv*, jobject, jlong handle) {
    session(handle)->emulator().reset();
}

JNIEXPORT void JNICALL Java_com_khel_app_NativeEngine_setRunahead(JNIEnv*, jobject, jlong handle,
                                                                  jboolean on) {
    session(handle)->emulator().set_runahead(on);
}

JNIEXPORT void JNICALL Java_com_khel_app_NativeEngine_setDisplayFps(JNIEnv*, jobject, jlong handle, jfloat fps) {
    session(handle)->emulator().set_display_fps(fps);
}

JNIEXPORT void JNICALL Java_com_khel_app_NativeEngine_requestAutoSave(JNIEnv*, jobject, jlong handle) {
    session(handle)->emulator().request_auto_save();
}

// Returns null on success, otherwise the reason.
JNIEXPORT jstring JNICALL Java_com_khel_app_NativeEngine_saveSlot(JNIEnv* env, jobject, jlong handle, jint slot) {
    std::string error;
    if (session(handle)->emulator().save_slot(slot, &error)) return nullptr;
    return to_jstring(env, error);
}

// Returns "OK", "OK:<warning>" or "ERR:<reason>".
JNIEXPORT jstring JNICALL Java_com_khel_app_NativeEngine_loadSlot(JNIEnv* env, jobject, jlong handle, jint slot) {
    std::string message;
    const bool ok = session(handle)->emulator().load_slot(slot, &message);
    if (ok) return to_jstring(env, message.empty() ? "OK" : "OK:" + message);
    return to_jstring(env, "ERR:" + message);
}

// One line per slot (0 = auto): slot \t exists(0/1) \t saved-at-millis
JNIEXPORT jstring JNICALL Java_com_khel_app_NativeEngine_slotInfo(JNIEnv* env, jobject, jlong handle) {
    std::ostringstream out;
    for (const auto& s : session(handle)->emulator().slots()) {
        out << s.slot << '\t' << (s.exists ? 1 : 0) << '\t' << s.saved_at_ms << '\n';
    }
    return to_jstring(env, out.str());
}

// ---- online play: UI thread ----

// their_description: empty for a host. Returns null on success, otherwise the reason.
JNIEXPORT jstring JNICALL Java_com_khel_app_NativeEngine_openOnline(
    JNIEnv* env, jobject, jlong handle, jboolean host, jlong key, jstring stun_host, jint stun_port,
    jstring relay_host, jint relay_port, jstring relay_user, jstring relay_password, jstring their_description) {
    khel::IceServers servers;
    servers.stun_host = to_string(env, stun_host);
    servers.stun_port = static_cast<std::uint16_t>(stun_port);
    servers.relay_host = to_string(env, relay_host);
    servers.relay_port = static_cast<std::uint16_t>(relay_port);
    servers.relay_user = to_string(env, relay_user);
    servers.relay_password = to_string(env, relay_password);
    std::string error;
    if (session(handle)->open_online(host ? khel::OnlineRole::Host : khel::OnlineRole::Guest,
                                     static_cast<std::uint64_t>(key), servers, to_string(env, their_description),
                                     error)) {
        return nullptr;
    }
    return to_jstring(env, error);
}

JNIEXPORT jstring JNICALL Java_com_khel_app_NativeEngine_onlineDescription(JNIEnv* env, jobject, jlong handle) {
    return to_jstring(env, session(handle)->online_description());
}

JNIEXPORT jboolean JNICALL Java_com_khel_app_NativeEngine_connectOnline(JNIEnv* env, jobject, jlong handle,
                                                                        jstring their_description) {
    return session(handle)->connect_online(to_string(env, their_description));
}

// phase \t end \t round-trip-ms \t delay-frames \t waiting(0/1) \t friend-paused(0/1), or empty
JNIEXPORT jstring JNICALL Java_com_khel_app_NativeEngine_onlineStatus(JNIEnv* env, jobject, jlong handle) {
    const auto s = session(handle)->emulator().online_status();
    if (!s) return to_jstring(env, {});
    std::ostringstream out;
    out << static_cast<int>(s->phase) << '\t' << static_cast<int>(s->end) << '\t'
        << static_cast<int>(s->round_trip_ms + 0.5f) << '\t' << s->delay_frames << '\t' << (s->waiting ? 1 : 0)
        << '\t' << (s->friend_paused ? 1 : 0);
    return to_jstring(env, out.str());
}

JNIEXPORT void JNICALL Java_com_khel_app_NativeEngine_stopOnline(JNIEnv*, jobject, jlong handle) {
    session(handle)->stop_online();
}

// console-key \t crc \t aspect \t fps \t core-name \t core-version
JNIEXPORT jstring JNICALL Java_com_khel_app_NativeEngine_gameInfo(JNIEnv* env, jobject, jlong handle) {
    auto& emu = session(handle)->emulator();
    const auto av = emu.av();
    std::ostringstream out;
    out << khel::console_info(emu.console()).key << '\t' << emu.game_id() << '\t' << av.display_aspect() << '\t'
        << av.fps << '\t' << emu.core_info().name << '\t' << emu.core_info().version;
    return to_jstring(env, out.str());
}

// For the lag test overlay: "key=value" pairs separated by spaces.
JNIEXPORT jstring JNICALL Java_com_khel_app_NativeEngine_stats(JNIEnv* env, jobject, jlong handle) {
    const auto s = session(handle)->emulator().stats();
    std::ostringstream out;
    out << "frames=" << s.frames_emulated << " frame_ms=" << s.last_frame_ms << " underruns=" << s.audio_underruns
        << " overruns=" << s.audio_overruns << " audio_fill=" << s.audio_fill << " ratio=" << s.audio_ratio
        << " locked=" << (s.locked_to_display ? 1 : 0) << " runahead=" << (s.runahead_on ? 1 : 0);
    return to_jstring(env, out.str());
}

}  // extern "C"
