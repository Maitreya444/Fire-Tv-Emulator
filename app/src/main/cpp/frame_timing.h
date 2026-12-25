// frame_timing.h — notices when finished pictures queue up for the TV.
//
// A picture drawn in time is on screen two refreshes after the vsync it belongs
// to. After one hiccup a picture can stay in line, and from then on every
// picture waits behind it: the game still runs at 60 fps, but each button press
// shows one refresh later, for good. Android records when each picture reached
// the screen (EGL_ANDROID_get_frame_timestamps), so we can see this happen.
// The cure is to leave out one picture, which lets the line drain.
//
// GL thread only. Does nothing on devices without the extension.
#pragma once

#include <EGL/egl.h>
#include <EGL/eglext.h>

#include <array>
#include <cstddef>
#include <cstdint>

namespace khel::android {

class FrameTiming {
public:
    // Call after drawing, before the buffer swap. Returns true if the next
    // refresh should get no picture.
    bool frame_drawn(std::int64_t vsync_ns);

private:
    struct Sent {
        EGLuint64KHR id = 0;
        std::int64_t vsync_ns = 0;
        bool valid = false;
    };

    bool attach(EGLDisplay display, EGLSurface surface);
    bool window_finished();

    // Present times arrive a few frames late, so look back this far.
    static constexpr std::size_t kLookBack = 8;
    std::array<Sent, kLookBack> sent_{};
    std::size_t next_ = 0;

    PFNEGLGETNEXTFRAMEIDANDROIDPROC get_next_frame_id_ = nullptr;
    PFNEGLGETFRAMETIMESTAMPSANDROIDPROC get_timestamps_ = nullptr;
    EGLSurface surface_ = EGL_NO_SURFACE;
    bool supported_ = false;

    // One measuring window
    int samples_ = 0;
    std::int64_t least_delay_ns_ = INT64_MAX;
    std::int64_t refresh_ns_ = INT64_MAX;
    std::int64_t last_vsync_ns_ = 0;

    // Each one left out is a tiny stutter, so try less often if it doesn't help.
    int windows_to_wait_ = 0;
    int wait_after_skip_ = 1;
    int good_windows_ = 0;
};

}  // namespace khel::android
