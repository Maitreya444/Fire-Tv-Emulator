#include "khel/core.h"
#include "khel/libretro_ext.h"
#include "test_harness.h"
#include "test_util.h"

#include <cstring>

using namespace khel;

namespace {

struct RecordingHost : CoreHost {
    int frames = 0;
    std::size_t audio_frames = 0;
    std::uint16_t first_pixels[5] = {};
    std::uint32_t masks[4] = {};

    void on_video(const void* data, unsigned w, unsigned h, std::size_t pitch) override {
        ++frames;
        CHECK(w == 160 && h == 144 && pitch == 320);
        std::memcpy(first_pixels, data, sizeof first_pixels);
    }
    void on_audio(const std::int16_t*, std::size_t n) override { audio_frames += n; }
    std::uint32_t on_input_mask(unsigned port) override { return port < 4 ? masks[port] : 0; }
};

std::unique_ptr<Core> load_fake(RecordingHost& host) {
    std::string error;
    auto core = Core::load(KHEL_FAKE_CORE, CoreDirs{"/tmp", "/tmp"}, host, error);
    if (!core) std::printf("    load error: %s\n", error.c_str());
    return core;
}

}  // namespace

TEST(core_loads_and_reports_info) {
    RecordingHost host;
    auto core = load_fake(host);
    CHECK(core != nullptr);
    CHECK(core->info().name == "Fake");
    CHECK(core->info().version == "1.0");
    CHECK(!core->info().need_fullpath);
}

TEST(only_one_core_at_a_time) {
    RecordingHost a, b;
    auto first = load_fake(a);
    CHECK(first != nullptr);
    std::string error;
    CHECK(Core::load(KHEL_FAKE_CORE, CoreDirs{}, b, error) == nullptr);
    CHECK(error == "another core is already loaded");
    first.reset();
    CHECK(load_fake(b) != nullptr);  // allowed again once the first is gone
}

TEST(bad_core_path_fails_cleanly) {
    RecordingHost host;
    std::string error;
    CHECK(Core::load("/no/such/core.so", CoreDirs{}, host, error) == nullptr);
    CHECK(!error.empty());
}

TEST(core_runs_frames_with_video_audio_and_input) {
    RecordingHost host;
    auto core = load_fake(host);
    std::string error;
    CHECK(core->load_game("game.nes", khel::test::fake_nes_rom(), error));
    CHECK(core->pixel_format() == PixelFormat::RGB565);
    CHECK(std::abs(core->av().fps - 60.0988) < 1e-6);
    CHECK(std::abs(core->av().display_aspect() - 10.0f / 9.0f) < 1e-5f);

    host.masks[0] = 1u << RETRO_DEVICE_ID_JOYPAD_RIGHT;
    host.masks[1] = 1u << RETRO_DEVICE_ID_JOYPAD_A;
    for (int i = 0; i < 10; ++i) core->run();
    CHECK_EQ(host.frames, 10);
    CHECK_EQ(host.audio_frames, std::size_t{7340});
    CHECK_EQ(host.first_pixels[0], std::uint16_t{10});                                     // frame counter
    CHECK_EQ(host.first_pixels[2], static_cast<std::uint16_t>(1u << RETRO_DEVICE_ID_JOYPAD_A));  // port 1
    CHECK_EQ(host.first_pixels[3], std::uint16_t{10});                                     // moved right 10 times
}

TEST(core_state_round_trip) {
    RecordingHost host;
    auto core = load_fake(host);
    std::string error;
    CHECK(core->load_game("game.nes", khel::test::fake_nes_rom(), error));
    for (int i = 0; i < 5; ++i) core->run();
    std::vector<std::uint8_t> state;
    CHECK(core->save_state(state));
    for (int i = 0; i < 20; ++i) core->run();
    CHECK(core->load_state(state));
    core->run();
    CHECK_EQ(host.first_pixels[0], std::uint16_t{6});
}

TEST(core_options_default_and_override) {
    RecordingHost host;
    auto core = load_fake(host);
    CHECK(core->option("fake_speed") == "normal");  // first choice is the default
    core->set_option("fake_speed", "fast");
    CHECK(core->option("fake_speed") == "fast");
    std::string error;
    CHECK(core->load_game("game.nes", khel::test::fake_nes_rom(), error));
    core->run();
    CHECK_EQ(host.first_pixels[4], std::uint16_t{1});
}

TEST(disabled_output_is_not_delivered) {
    RecordingHost host;
    auto core = load_fake(host);
    std::string error;
    CHECK(core->load_game("game.nes", khel::test::fake_nes_rom(), error));
    core->set_output_enabled(false, false);
    core->run();
    CHECK_EQ(host.frames, 0);
    CHECK_EQ(host.audio_frames, std::size_t{0});
}
