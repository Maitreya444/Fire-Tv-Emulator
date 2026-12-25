#include "khel/log.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>

namespace khel {
namespace {

void stderr_sink(LogLevel level, const char* message) {
    static const char* const kNames[] = {"D", "I", "W", "E"};
    std::fprintf(stderr, "[khel %s] %s\n", kNames[static_cast<int>(level)], message);
}

std::atomic<LogSink> g_sink{&stderr_sink};

}  // namespace

void set_log_sink(LogSink sink) noexcept { g_sink.store(sink ? sink : &stderr_sink); }

void log(LogLevel level, const char* fmt, ...) noexcept {
    char buffer[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buffer, sizeof buffer, fmt, args);
    va_end(args);
    g_sink.load()(level, buffer);
}

}  // namespace khel
