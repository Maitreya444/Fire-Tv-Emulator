// resampler.h — changes the sample rate of stereo audio by any ratio.
//
// Cores make sound at their console's rate (e.g. 44,100 or 48,000 Hz); the TV
// plays at its own rate. On top of that, the Emulator nudges the ratio by up to
// half a percent to keep the audio buffer half full ("dynamic rate control").
// Linear interpolation is enough for 8- and 16-bit console sound.
#pragma once

#include <cstddef>
#include <cstdint>

namespace khel {

class StereoResampler {
public:
    // Output samples per input sample, e.g. 48000.0 / 44100.0.
    void set_ratio(double ratio) noexcept { step_ = ratio > 0 ? 1.0 / ratio : 1.0; }
    double ratio() const noexcept { return 1.0 / step_; }

    // Converts `in_frames` stereo frames. Writes at most `out_capacity` frames.
    // Returns frames written. Keeps its position between calls, so calling it
    // once per emulated frame gives a seamless stream.
    std::size_t process(const std::int16_t* in, std::size_t in_frames, std::int16_t* out,
                        std::size_t out_capacity) noexcept;

    void reset() noexcept {
        pos_ = 0.0;
        prev_l_ = prev_r_ = 0;
    }

private:
    double step_ = 1.0;      // input frames advanced per output frame
    double pos_ = 0.0;       // position between prev_ (0.0) and in[0] (1.0)...
    std::int16_t prev_l_ = 0, prev_r_ = 0;  // last input frame of the previous call
};

}  // namespace khel
