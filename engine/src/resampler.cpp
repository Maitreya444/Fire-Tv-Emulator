#include "khel/resampler.h"

namespace khel {

std::size_t StereoResampler::process(const std::int16_t* in, std::size_t in_frames, std::int16_t* out,
                                     std::size_t out_capacity) noexcept {
    // Virtual input: index 0 is the previous call's last frame, 1..n are `in`.
    // pos_ is a position in that virtual input; we interpolate between floor and floor+1.
    std::size_t written = 0;
    while (written < out_capacity) {
        const auto i = static_cast<std::size_t>(pos_);
        if (i + 1 > in_frames) break;  // need frame i+1, which is in[i]
        const double t = pos_ - static_cast<double>(i);
        const double l0 = i == 0 ? prev_l_ : in[2 * (i - 1)];
        const double r0 = i == 0 ? prev_r_ : in[2 * (i - 1) + 1];
        const double l1 = in[2 * i];
        const double r1 = in[2 * i + 1];
        out[2 * written] = static_cast<std::int16_t>(l0 + (l1 - l0) * t);
        out[2 * written + 1] = static_cast<std::int16_t>(r0 + (r1 - r0) * t);
        ++written;
        pos_ += step_;
    }
    if (in_frames > 0) {
        prev_l_ = in[2 * (in_frames - 1)];
        prev_r_ = in[2 * (in_frames - 1) + 1];
        pos_ -= static_cast<double>(in_frames);
        if (pos_ < 0.0) pos_ = 0.0;
    }
    return written;
}

}  // namespace khel
