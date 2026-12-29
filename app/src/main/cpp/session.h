// session.h — everything that exists while one game is open on the TV.
#pragma once

#include "frame_timing.h"
#include "gl_renderer.h"
#include "oboe_audio.h"

#include "khel/emulator.h"
#include "khel/ice_link.h"
#include "khel/viewport.h"

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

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
    bool draw_frame(std::int64_t frame_time_ns);  // true: run_unseen() for the next refresh
    void run_unseen(std::int64_t frame_time_ns);  // the game goes on, but nothing is drawn

    // Any thread
    void set_screen(const ScreenSettings& s);

    // Online play, all from the UI thread. open_online() looks for this home's addresses;
    // online_description() has them once it isn't empty. A guest knows the host's
    // already and starts at once. A host starts with connect_online(), when a friend has come.
    bool open_online(OnlineRole role, std::uint64_t key, const IceServers& servers,
                     const std::string& friends_description, std::string& error);
    std::string online_description() const;
    bool connect_online(const std::string& friends_description);
    void stop_online();

private:
    // GL thread. Every few seconds: a log line if the sound had gaps, so
    // `adb logcat -s khel` shows audio trouble while someone plays.
    void log_audio_health(std::int64_t now_ns);

    std::unique_ptr<Emulator> emulator_;
    OboeAudio audio_;  // after emulator_: destroyed first
    GlRenderer renderer_;
    FrameTiming timing_;
    std::shared_ptr<IceLink> link_;
    OnlineRole online_role_ = OnlineRole::Host;
    std::uint64_t online_key_ = 0;
    std::mutex screen_mutex_;
    ScreenSettings screen_;
    std::int64_t next_health_log_ns_ = 0;
    std::uint64_t logged_underruns_ = 0;
    std::uint64_t logged_overruns_ = 0;
};

}  // namespace khel::android
