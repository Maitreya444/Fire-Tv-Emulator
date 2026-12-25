#include "khel/viewport.h"

#include <algorithm>
#include <cmath>

namespace khel {

Rect compute_viewport(const ViewportParams& p) noexcept {
    const float fit = std::clamp(p.fit_percent, 50.0f, 100.0f) / 100.0f;
    const float area_w = static_cast<float>(p.screen_width) * fit;
    const float area_h = static_cast<float>(p.screen_height) * fit;
    const float aspect = p.game_aspect > 0.0f ? p.game_aspect : 4.0f / 3.0f;

    // Largest picture with the correct shape that fits the area.
    float orig_w = area_w, orig_h = area_w / aspect;
    if (orig_h > area_h) {
        orig_h = area_h;
        orig_w = area_h * aspect;
    }

    float w = area_w, h = area_h, shift = 0.0f;
    switch (p.mode) {
        case ScreenMode::Original:
            w = orig_w;
            h = orig_h;
            break;
        case ScreenMode::Stretch:
            break;
        case ScreenMode::Wide:
            w = (orig_w + area_w) * 0.5f;
            h = area_h;
            break;
        case ScreenMode::Zoom:
            w = area_w;
            h = std::max(area_h, area_w / aspect);
            shift = std::clamp(p.zoom_shift, -1.0f, 1.0f) * (h - area_h) * 0.5f;
            break;
    }
    Rect r;
    r.width = static_cast<int>(std::lround(w));
    r.height = static_cast<int>(std::lround(h));
    r.x = static_cast<int>(std::lround((static_cast<float>(p.screen_width) - w) * 0.5f));
    r.y = static_cast<int>(std::lround((static_cast<float>(p.screen_height) - h) * 0.5f + shift));
    return r;
}

}  // namespace khel
