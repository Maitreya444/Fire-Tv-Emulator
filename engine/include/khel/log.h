// log.h — tiny logging hook. The engine never prints directly; the platform
// (Android logcat, or stderr on a PC) installs a sink once at start-up.
#pragma once

namespace khel {

enum class LogLevel { Debug, Info, Warn, Error };

using LogSink = void (*)(LogLevel level, const char* message);

// Installs the sink. Pass nullptr to restore the default (stderr).
void set_log_sink(LogSink sink) noexcept;

// printf-style. Never call from the audio callback: formatting may allocate.
void log(LogLevel level, const char* fmt, ...) noexcept
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;

}  // namespace khel

#define KHEL_LOGD(...) ::khel::log(::khel::LogLevel::Debug, __VA_ARGS__)
#define KHEL_LOGI(...) ::khel::log(::khel::LogLevel::Info, __VA_ARGS__)
#define KHEL_LOGW(...) ::khel::log(::khel::LogLevel::Warn, __VA_ARGS__)
#define KHEL_LOGE(...) ::khel::log(::khel::LogLevel::Error, __VA_ARGS__)
