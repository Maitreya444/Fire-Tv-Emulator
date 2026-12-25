#include "khel/frame_pacer.h"

#include <algorithm>
#include <cmath>

namespace khel {

void FramePacer::configure(double console_fps, double display_fps) noexcept {
    console_fps_ = console_fps > 1.0 ? console_fps : 60.0;
    display_fps_ = display_fps > 1.0 ? display_fps : 60.0;
    locked_ = std::abs(console_fps_ - display_fps_) / console_fps_ < 0.01;
    reset_clock();
}

int FramePacer::locked_frames(std::int64_t now_ns) noexcept {
    const auto refresh_ns = static_cast<std::int64_t>(1e9 / display_fps_);
    const bool missed_one = last_ns_ != 0 && now_ns - last_ns_ > refresh_ns * 3 / 2;
    last_ns_ = now_ns;
    caught_up_ = missed_one && !caught_up_;
    return caught_up_ ? 2 : 1;
}

int FramePacer::frames_to_run(std::int64_t now_ns) noexcept {
    if (locked_) return locked_frames(now_ns);
    const auto frame_ns = static_cast<std::int64_t>(1e9 / console_fps_);
    if (last_ns_ == 0) {
        last_ns_ = now_ns;
        return 1;
    }
    // Clamp long gaps (a pause, a hiccup) so we don't race to catch up.
    const std::int64_t elapsed = std::clamp<std::int64_t>(now_ns - last_ns_, 0, 3 * frame_ns);
    last_ns_ = now_ns;
    debt_ns_ += elapsed;
    int frames = 0;
    while (debt_ns_ >= frame_ns && frames < 2) {
        debt_ns_ -= frame_ns;
        ++frames;
    }
    debt_ns_ = std::min(debt_ns_, frame_ns);  // never carry more than one frame of debt
    return frames;
}

}  // namespace khel
