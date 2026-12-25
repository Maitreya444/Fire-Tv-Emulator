// frame_pacer.h — decides how many console frames to emulate per TV frame.
//
// Most consoles run within 1% of the TV's 60 Hz (NES: 60.0988 Hz). Then we
// "lock" to the TV: exactly one emulated frame per TV refresh. The game runs
// 0.16% slow, nobody can see it, and the audio is stretched to match. This
// gives the smoothest picture and the lowest lag. When the app was too late for a
// refresh, the next one runs two frames, so the sound that belongs to the missed
// one isn't lost.
//
// When the rates are far apart (a 50 Hz European game on a 60 Hz TV), we keep
// real time instead: some TV frames show no new game frame, which is the small
// stutter the spec warns about.
#pragma once

#include <cstdint>

namespace khel {

class FramePacer {
public:
    void configure(double console_fps, double display_fps) noexcept;

    bool locked() const noexcept { return locked_; }

    // The rate the console actually runs at: the display rate when locked.
    double effective_fps() const noexcept { return locked_ ? display_fps_ : console_fps_; }

    // Call once per TV frame with a steady timestamp in nanoseconds.
    // Returns 0, 1 or 2.
    int frames_to_run(std::int64_t now_ns) noexcept;

    // After a pause, forget the time that passed.
    void reset_clock() noexcept { last_ns_ = 0; debt_ns_ = 0; caught_up_ = false; }

private:
    int locked_frames(std::int64_t now_ns) noexcept;

    double console_fps_ = 60.0;
    double display_fps_ = 60.0;
    bool locked_ = true;
    std::int64_t last_ns_ = 0;
    std::int64_t debt_ns_ = 0;  // real time not yet covered by emulated frames
    // Locked: the last call ran two frames. Never twice in a row: if two frames are
    // too much work for one refresh, that would make us late for every single one.
    bool caught_up_ = false;
};

}  // namespace khel
