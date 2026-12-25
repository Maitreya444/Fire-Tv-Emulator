#include "android_log.h"

#include "khel/log.h"

#include <android/log.h>

namespace khel::android {

void install_log_sink() {
    khel::set_log_sink([](khel::LogLevel level, const char* message) {
        int priority = ANDROID_LOG_DEBUG;
        switch (level) {
            case khel::LogLevel::Debug: priority = ANDROID_LOG_DEBUG; break;
            case khel::LogLevel::Info: priority = ANDROID_LOG_INFO; break;
            case khel::LogLevel::Warn: priority = ANDROID_LOG_WARN; break;
            case khel::LogLevel::Error: priority = ANDROID_LOG_ERROR; break;
        }
        __android_log_write(priority, "khel", message);
    });
}

}  // namespace khel::android
