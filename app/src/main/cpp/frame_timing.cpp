#include "frame_timing.h"

#include "khel/log.h"

#include <algorithm>
#include <cstring>

namespace khel::android {
namespace {

constexpr int kWindowSamples = 15;      // a quarter of a second
constexpr int kMaxWaitWindows = 32;     // about eight seconds
constexpr int kGoodWindowsToReset = 4;  // about a second

}  // namespace

bool FrameTiming::attach(EGLDisplay display, EGLSurface surface) {
    surface_ = surface;
    sent_ = {};
    samples_ = 0;
    least_delay_ns_ = INT64_MAX;
    const char* extensions = eglQueryString(display, EGL_EXTENSIONS);
    if (!extensions || !std::strstr(extensions, "EGL_ANDROID_get_frame_timestamps")) return false;
    get_next_frame_id_ =
        reinterpret_cast<PFNEGLGETNEXTFRAMEIDANDROIDPROC>(eglGetProcAddress("eglGetNextFrameIdANDROID"));
    get_timestamps_ =
        reinterpret_cast<PFNEGLGETFRAMETIMESTAMPSANDROIDPROC>(eglGetProcAddress("eglGetFrameTimestampsANDROID"));
    return get_next_frame_id_ && get_timestamps_ &&
           eglSurfaceAttrib(display, surface, EGL_TIMESTAMPS_ANDROID, EGL_TRUE) == EGL_TRUE;
}

bool FrameTiming::frame_drawn(std::int64_t vsync_ns) {
    const EGLDisplay display = eglGetCurrentDisplay();
    const EGLSurface surface = eglGetCurrentSurface(EGL_DRAW);
    if (surface != surface_) {
        supported_ = attach(display, surface);
        KHEL_LOGI("frame timing: %s", supported_ ? "on" : "not supported here");
    }
    if (!supported_) return false;

    if (vsync_ns > last_vsync_ns_ && last_vsync_ns_ != 0) {
        refresh_ns_ = std::min(refresh_ns_, vsync_ns - last_vsync_ns_);
    }
    last_vsync_ns_ = vsync_ns;

    Sent& slot = sent_[next_];  // the oldest one: read its result, then reuse it
    next_ = (next_ + 1) % kLookBack;
    if (slot.valid) {
        const EGLint what = EGL_DISPLAY_PRESENT_TIME_ANDROID;
        EGLnsecsANDROID shown = 0;
        if (get_timestamps_(display, surface, slot.id, 1, &what, &shown) == EGL_TRUE && shown > 0) {
            least_delay_ns_ = std::min<std::int64_t>(least_delay_ns_, shown - slot.vsync_ns);
            ++samples_;
        }
    }
    slot.vsync_ns = vsync_ns;
    slot.valid = get_next_frame_id_(display, surface, &slot.id) == EGL_TRUE;
    return samples_ >= kWindowSamples && window_finished();
}

bool FrameTiming::window_finished() {
    const bool queued = least_delay_ns_ > refresh_ns_ * 5 / 2;  // two refreshes is right, three is one too many
    const double delay_ms = static_cast<double>(least_delay_ns_) / 1e6;
    samples_ = 0;
    least_delay_ns_ = INT64_MAX;
    if (!queued) {
        if (++good_windows_ == kGoodWindowsToReset) wait_after_skip_ = 1;
        windows_to_wait_ = 0;
        return false;
    }
    good_windows_ = 0;
    if (windows_to_wait_ > 0) {
        --windows_to_wait_;
        return false;
    }
    KHEL_LOGI("frame timing: %.1f ms to the screen, leaving out one refresh", delay_ms);
    windows_to_wait_ = wait_after_skip_;
    wait_after_skip_ = std::min(wait_after_skip_ * 2, kMaxWaitWindows);
    return true;
}

}  // namespace khel::android
