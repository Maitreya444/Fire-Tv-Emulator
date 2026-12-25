#include "session.h"

namespace khel::android {

Session::Session(std::unique_ptr<Emulator> emulator) : emulator_(std::move(emulator)), audio_(*emulator_) {}

Session::~Session() { audio_.stop(); }

void Session::surface_created() {
    renderer_.init();
    std::lock_guard<std::mutex> lock(screen_mutex_);
    renderer_.set_crisp(screen_.crisp);
}

void Session::surface_changed(int width, int height) { renderer_.resize(width, height); }

void Session::set_screen(const ScreenSettings& s) {
    std::lock_guard<std::mutex> lock(screen_mutex_);
    screen_ = s;
}

void Session::draw_frame(std::int64_t frame_time_ns) {
    emulator_->run_display_frame(frame_time_ns);

    ViewportParams params;
    {
        std::lock_guard<std::mutex> lock(screen_mutex_);
        params.mode = screen_.mode;
        params.fit_percent = screen_.fit_percent;
        params.zoom_shift = screen_.zoom_shift;
        renderer_.set_crisp(screen_.crisp);
    }
    params.game_aspect = emulator_->av().display_aspect();
    params.screen_width = renderer_.width();
    params.screen_height = renderer_.height();
    const Rect viewport = compute_viewport(params);
    emulator_->with_frame([&](const FrameView& frame) { renderer_.draw(frame, viewport); });
}

}  // namespace khel::android
