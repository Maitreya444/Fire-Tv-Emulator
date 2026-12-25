// viewport.h — where on the TV the game picture goes, for each screen size.
#pragma once

namespace khel {

enum class ScreenMode : int {
    Original = 0,  // correct shape, bars at the sides
    Stretch = 1,   // fills the whole screen
    Wide = 2,      // halfway between Original and Stretch
    Zoom = 3,      // fills the width, keeps the shape, crops top and bottom
};

struct Rect {
    int x = 0, y = 0, width = 0, height = 0;  // y measured from the top
};

struct ViewportParams {
    ScreenMode mode = ScreenMode::Stretch;
    float game_aspect = 4.0f / 3.0f;  // from the core
    int screen_width = 1920;
    int screen_height = 1080;
    float fit_percent = 100.0f;  // 90..100: shrinks everything for TVs that cut the edges
    float zoom_shift = 0.0f;     // -1..1: moves the Zoom picture up or down
};

Rect compute_viewport(const ViewportParams& p) noexcept;

}  // namespace khel
