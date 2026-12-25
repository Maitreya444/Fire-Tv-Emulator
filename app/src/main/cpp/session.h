// session.h — everything that exists while one game is open on the TV.
#pragma once

#include "gl_renderer.h"
#include "oboe_audio.h"

#include "khel/emulator.h"
#include "khel/viewport.h"

#include <atomic>
#include <memory>
#include <mutex>

namespace khel::android {

struct ScreenSettings {
    ScreenMode mode = ScreenMode::Stretch;
    bool crisp = true;
    float fit_percent = 100.0f;
    float zoom_shift = 0.0f;
};

class Session {
public:
    explicit Session(std::unique_ptr<Emulator> emulator);
    ~Session();  // stops audio first, then closes the game (which saves)

    Emulator& emulator() noexcept { return *emulator_; }
    OboeAudio& audio() noexcept { return audio_; }

    // GL thread
    void surface_created();
    void surface_changed(int width, int height);
    void draw_frame(std::int64_t frame_time_ns);

    // Any thread
    void set_screen(const ScreenSettings& s);

private:
    std::unique_ptr<Emulator> emulator_;
    OboeAudio audio_;  // after emulator_: destroyed first
    GlRenderer renderer_;
    std::mutex screen_mutex_;
    ScreenSettings screen_;
};

}  // namespace khel::android
