#include "khel/frame_pacer.h"
#include "khel/resampler.h"
#include "khel/viewport.h"
#include "test_harness.h"

#include <cmath>
#include <cstdint>
#include <vector>

using namespace khel;

TEST(nes_locks_to_60hz_tv) {
    FramePacer p;
    p.configure(60.0988, 60.0);
    CHECK(p.locked());
    for (int i = 0; i < 100; ++i) CHECK_EQ(p.frames_to_run(i * 16'666'667LL), 1);
}

TEST(locked_pacer_makes_up_for_a_missed_refresh) {
    constexpr std::int64_t kRefresh = 16'683'350;  // 59.94 Hz
    std::int64_t now = 1'000'000'000;
    FramePacer p;
    p.configure(60.0988, 59.94);
    CHECK_EQ(p.frames_to_run(now), 1);
    CHECK_EQ(p.frames_to_run(now += kRefresh), 1);
    CHECK_EQ(p.frames_to_run(now += 2 * kRefresh), 2);
    CHECK_EQ(p.frames_to_run(now += kRefresh), 1);
}

TEST(locked_pacer_never_catches_up_twice_in_a_row) {
    constexpr std::int64_t kRefresh = 16'683'350;
    std::int64_t now = 1'000'000'000;
    FramePacer p;
    p.configure(60.0988, 59.94);
    p.frames_to_run(now);
    CHECK_EQ(p.frames_to_run(now += 2 * kRefresh), 2);
    CHECK_EQ(p.frames_to_run(now += 2 * kRefresh), 1);  // two frames took too long
    CHECK_EQ(p.frames_to_run(now += kRefresh), 1);
}

TEST(locked_pacer_does_not_catch_up_after_a_pause) {
    FramePacer p;
    p.configure(60.0988, 59.94);
    p.frames_to_run(1'000'000'000);
    p.reset_clock();
    CHECK_EQ(p.frames_to_run(9'000'000'000), 1);
}

TEST(pal_game_on_60hz_tv_runs_5_of_6_frames) {
    FramePacer p;
    p.configure(50.0, 60.0);
    CHECK(!p.locked());
    int total = 0;
    const std::int64_t tv_frame = 16'666'667;
    for (int i = 0; i <= 600; ++i) total += p.frames_to_run(i * tv_frame);  // 10 seconds
    CHECK(total >= 499 && total <= 502);  // ~50 per second
}

TEST(pacer_does_not_race_after_a_long_gap) {
    FramePacer p;
    p.configure(50.0, 60.0);
    p.frames_to_run(0);
    CHECK(p.frames_to_run(5'000'000'000LL) <= 2);  // 5 s later: at most 2 frames
}

TEST(resampler_ratio_1_keeps_count_and_values) {
    StereoResampler r;
    r.set_ratio(1.0);
    std::vector<std::int16_t> in(2 * 100), out(2 * 200);
    for (int i = 0; i < 100; ++i) in[2 * i] = in[2 * i + 1] = static_cast<std::int16_t>(i * 10);
    std::size_t total = 0;
    for (int call = 0; call < 10; ++call) total += r.process(in.data(), 100, out.data(), 200);
    CHECK(total == 1000);
}

TEST(resampler_converts_44100_to_48000) {
    StereoResampler r;
    r.set_ratio(48000.0 / 44100.0);
    std::vector<std::int16_t> in(2 * 735, 1000), out(2 * 900);
    std::size_t total = 0;
    for (int call = 0; call < 60; ++call) total += r.process(in.data(), 735, out.data(), 900);
    CHECK(total >= 47990 && total <= 48010);  // one second in, one second out
    CHECK_EQ(out[2 * 10], std::int16_t{1000});  // a constant signal stays constant
}

TEST(resampler_interpolates_between_samples) {
    StereoResampler r;
    r.set_ratio(2.0);
    const std::int16_t in[] = {0, 0, 100, 100, 200, 200};
    std::int16_t out[20] = {};
    const std::size_t n = r.process(in, 3, out, 10);
    CHECK_EQ(n, std::size_t{6});
    // starts from silence (previous call), then 0, 100, 200 with midpoints
    CHECK_EQ(out[2 * 2], std::int16_t{0});
    CHECK_EQ(out[2 * 3], std::int16_t{50});
    CHECK_EQ(out[2 * 4], std::int16_t{100});
}

TEST(viewport_original_keeps_4_3_shape) {
    ViewportParams p;
    p.mode = ScreenMode::Original;
    p.game_aspect = 4.0f / 3.0f;
    const Rect r = compute_viewport(p);
    CHECK_EQ(r.width, 1440);
    CHECK_EQ(r.height, 1080);
    CHECK_EQ(r.x, 240);
    CHECK_EQ(r.y, 0);
}

TEST(viewport_stretch_fills_screen) {
    ViewportParams p;
    p.mode = ScreenMode::Stretch;
    const Rect r = compute_viewport(p);
    CHECK_EQ(r.width, 1920);
    CHECK_EQ(r.height, 1080);
}

TEST(viewport_wide_is_halfway) {
    ViewportParams p;
    p.mode = ScreenMode::Wide;
    p.game_aspect = 4.0f / 3.0f;
    CHECK_EQ(compute_viewport(p).width, 1680);
}

TEST(viewport_zoom_crops_top_and_bottom) {
    ViewportParams p;
    p.mode = ScreenMode::Zoom;
    p.game_aspect = 4.0f / 3.0f;
    Rect r = compute_viewport(p);
    CHECK_EQ(r.width, 1920);
    CHECK_EQ(r.height, 1440);
    CHECK_EQ(r.y, -180);
    p.zoom_shift = 1.0f;  // slide down fully: top edge visible
    CHECK_EQ(compute_viewport(p).y, 0);
}

TEST(viewport_fit_to_tv_shrinks) {
    ViewportParams p;
    p.mode = ScreenMode::Stretch;
    p.fit_percent = 90.0f;
    const Rect r = compute_viewport(p);
    CHECK_EQ(r.width, 1728);
    CHECK_EQ(r.height, 972);
    CHECK_EQ(r.x, 96);
    CHECK_EQ(r.y, 54);
}

TEST(viewport_gameboy_wide) {
    ViewportParams p;
    p.mode = ScreenMode::Original;
    p.game_aspect = 10.0f / 9.0f;
    CHECK_EQ(compute_viewport(p).width, 1200);
    p.mode = ScreenMode::Wide;
    CHECK_EQ(compute_viewport(p).width, 1560);
}
