#include "khel/emulator.h"
#include "khel/libretro_ext.h"
#include "khel/rom.h"
#include "test_harness.h"
#include "test_util.h"

#include <cmath>
#include <cstring>

using namespace khel;
using khel::test::TempDir;

namespace {

constexpr std::int64_t kTvFrame = 16'666'667;

EmulatorConfig config_for(const TempDir& dir) {
    khel::test::write_bytes(dir / "Games/Test Game.nes", khel::test::fake_nes_rom());
    EmulatorConfig c;
    c.core_path = KHEL_FAKE_CORE;
    c.game_path = dir / "Games/Test Game.nes";
    c.system_dir = dir / "system";
    c.save_dir = dir / "saves";
    c.cache_dir = dir / "cache";
    return c;
}

std::uint16_t pixel(const Emulator& emu, int index) {
    std::uint16_t value = 0;
    emu.with_frame([&](const FrameView& f) {
        if (f.data) std::memcpy(&value, f.data + 2 * index, 2);
    });
    return value;
}

void run(Emulator& emu, int tv_frames, std::int64_t& clock) {
    for (int i = 0; i < tv_frames; ++i) emu.run_display_frame(clock += kTvFrame);
}

}  // namespace

TEST(emulator_opens_and_identifies_game) {
    TempDir dir;
    std::string error;
    auto emu = Emulator::open(config_for(dir), error);
    CHECK(emu != nullptr);
    CHECK(emu->console() == Console::Nes);
    CHECK(emu->game_id() == "37954819");
    CHECK(emu->core_info().name == "Fake");
    CHECK(emu->stats().locked_to_display);
}

TEST(emulator_reports_errors) {
    TempDir dir;
    auto c = config_for(dir);
    std::string error;
    c.core_path = "/no/core.so";
    CHECK(Emulator::open(c, error) == nullptr);
    CHECK(!error.empty());
    c = config_for(dir);
    c.game_path = dir / "missing.nes";
    error.clear();
    CHECK(Emulator::open(c, error) == nullptr);
    CHECK(!error.empty());
}

TEST(emulator_runs_one_frame_per_tv_frame) {
    TempDir dir;
    std::string error;
    auto emu = Emulator::open(config_for(dir), error);
    std::int64_t clock = 0;
    run(*emu, 60, clock);
    CHECK_EQ(emu->stats().frames_emulated, std::uint64_t{60});
    CHECK_EQ(pixel(*emu, 0), std::uint16_t{60});
    emu->with_frame([](const FrameView& f) {
        CHECK_EQ(f.width, 160u);
        CHECK_EQ(f.pitch, std::size_t{320});
        CHECK(f.format == PixelFormat::RGB565);
    });
}

TEST(emulator_passes_both_players_buttons) {
    TempDir dir;
    std::string error;
    auto emu = Emulator::open(config_for(dir), error);
    emu->input().set(0, 1u << RETRO_DEVICE_ID_JOYPAD_RIGHT);
    emu->input().set(1, (1u << RETRO_DEVICE_ID_JOYPAD_B) | (1u << RETRO_DEVICE_ID_JOYPAD_UP));
    std::int64_t clock = 0;
    run(*emu, 3, clock);
    CHECK_EQ(pixel(*emu, 1), static_cast<std::uint16_t>(1u << RETRO_DEVICE_ID_JOYPAD_RIGHT));
    CHECK_EQ(pixel(*emu, 2),
             static_cast<std::uint16_t>((1u << RETRO_DEVICE_ID_JOYPAD_B) | (1u << RETRO_DEVICE_ID_JOYPAD_UP)));
    CHECK_EQ(pixel(*emu, 3), std::uint16_t{3});
}

TEST(emulator_audio_is_resampled_for_the_tv) {
    TempDir dir;
    std::string error;
    auto emu = Emulator::open(config_for(dir), error);
    std::int64_t clock = 0;
    run(*emu, 30, clock);
    // 44,100 Hz at 60.0988 fps, played at 60 fps on a 48,000 Hz device:
    const double expected = 48000.0 / (44100.0 * 60.0 / 60.0988);
    CHECK(std::abs(emu->stats().audio_ratio / expected - 1.0) <= 0.0051);
    std::vector<std::int16_t> out(2 * 256);
    emu->read_audio(out.data(), 256);
    bool any = false;
    for (auto s : out) any = any || s != 0;
    CHECK(any);
}

TEST(emulator_audio_underrun_gives_silence) {
    TempDir dir;
    std::string error;
    auto emu = Emulator::open(config_for(dir), error);
    std::vector<std::int16_t> out(2 * 64, 123);
    emu->read_audio(out.data(), 64);  // nothing produced yet
    for (auto s : out) CHECK_EQ(s, std::int16_t{0});
    CHECK_EQ(emu->stats().audio_underruns, std::uint64_t{0});  // not counted before the game starts
}

TEST(emulator_audio_waits_for_a_cushion) {
    TempDir dir;
    std::string error;
    auto emu = Emulator::open(config_for(dir), error);  // burst 192: the cushion is 768 frames
    std::int64_t clock = 0;
    std::vector<std::int16_t> out(2 * 192);
    int played = 0;
    for (int i = 0; i < 120; ++i) {
        run(*emu, 1, clock);
        for (int r = 0; r < (i % 6 == 0 ? 5 : 4); ++r) {  // 4.17 bursts per TV frame = 48 kHz
            emu->read_audio(out.data(), 192);
            for (auto v : out) played += v != 0;
        }
    }
    CHECK(played > 0);
    CHECK_EQ(emu->stats().audio_underruns, std::uint64_t{0});
}

TEST(emulator_pause_is_not_an_audio_underrun) {
    TempDir dir;
    std::string error;
    auto emu = Emulator::open(config_for(dir), error);
    std::int64_t clock = 0;
    run(*emu, 5, clock);
    std::vector<std::int16_t> out(2 * 192, 99);
    emu->set_paused(true);
    for (int i = 0; i < 500; ++i) emu->read_audio(out.data(), 192);
    for (auto v : out) CHECK_EQ(v, std::int16_t{0});
    CHECK_EQ(emu->stats().audio_underruns, std::uint64_t{0});
}

TEST(emulator_audio_cushion_grows_for_bursty_devices) {
    // Like the Fire TV Stick: it says "192 frames" but takes 1920 at once.
    TempDir dir;
    std::string error;
    auto emu = Emulator::open(config_for(dir), error);
    std::int64_t clock = 0;
    std::vector<std::int16_t> out(2 * 192);
    int owed = 0;
    auto play_seconds = [&](int seconds) {
        for (int i = 0; i < seconds * 60; ++i) {
            run(*emu, 1, clock);
            owed += 800;
            if (owed < 1920) continue;
            owed -= 1920;
            for (int r = 0; r < 10; ++r) emu->read_audio(out.data(), 192);
        }
    };
    play_seconds(15);
    const auto while_learning = emu->stats().audio_underruns;
    CHECK(while_learning > 0);
    CHECK(while_learning <= 10);
    play_seconds(60);
    CHECK_EQ(emu->stats().audio_underruns, while_learning);  // no gaps any more
    CHECK_EQ(emu->stats().audio_overruns, std::uint64_t{0});

    // Leaving the app and coming back keeps what was learned.
    emu->set_paused(true);
    emu->set_audio_output(48000.0, 192);
    emu->set_paused(false);
    play_seconds(20);
    CHECK_EQ(emu->stats().audio_underruns, while_learning);
}

TEST(emulator_save_and_load_slot) {
    TempDir dir;
    std::string error;
    auto emu = Emulator::open(config_for(dir), error);
    std::int64_t clock = 0;
    run(*emu, 10, clock);
    CHECK(emu->save_slot(1, &error));
    run(*emu, 50, clock);
    CHECK_EQ(pixel(*emu, 0), std::uint16_t{60});
    std::string message;
    CHECK(emu->load_slot(1, &message));
    run(*emu, 1, clock);
    CHECK_EQ(pixel(*emu, 0), std::uint16_t{11});

    const auto slots = emu->slots();
    CHECK(slots[1].exists);
    CHECK(!slots[2].exists);
    CHECK(fs::exists(dir.path() / "saves" / "37954819.slot1.bmp"));
    CHECK(!emu->save_slot(9, &error));
    CHECK(!emu->load_slot(3, &message));
}

TEST(emulator_runahead_applies_buttons_one_frame_earlier) {
    // The fake core counts frames in pixel 0 and frames with RIGHT held in pixel 3.
    TempDir dir;
    std::string error;
    auto c = config_for(dir);
    c.runahead = true;
    auto emu = Emulator::open(c, error);
    std::int64_t clock = 0;
    run(*emu, 10, clock);
    CHECK_EQ(pixel(*emu, 3), std::uint16_t{0});

    emu->input().set(0, 1u << RETRO_DEVICE_ID_JOYPAD_RIGHT);
    run(*emu, 1, clock);
    CHECK_EQ(pixel(*emu, 3), std::uint16_t{2});   // frame 10 was redone with RIGHT held
    CHECK_EQ(pixel(*emu, 0), std::uint16_t{11});  // but no extra frame was played
    run(*emu, 4, clock);
    CHECK_EQ(pixel(*emu, 3), std::uint16_t{6});  // no change, no redoing

    emu->input().set(0, 0);
    run(*emu, 1, clock);
    CHECK_EQ(pixel(*emu, 3), std::uint16_t{5});  // letting go is a frame earlier too
    CHECK_EQ(pixel(*emu, 0), std::uint16_t{16});
    CHECK_EQ(emu->stats().frames_emulated, std::uint64_t{16});
    CHECK(emu->stats().runahead_on);
}

TEST(emulator_runahead_never_rewinds_past_a_load_or_restart) {
    TempDir dir;
    std::string error, message;
    auto c = config_for(dir);
    c.runahead = true;
    auto emu = Emulator::open(c, error);
    std::int64_t clock = 0;
    run(*emu, 10, clock);
    CHECK(emu->save_slot(1, &error));
    run(*emu, 20, clock);

    CHECK(emu->load_slot(1, &message));
    emu->input().set(0, 1u << RETRO_DEVICE_ID_JOYPAD_RIGHT);
    run(*emu, 1, clock);
    CHECK_EQ(pixel(*emu, 0), std::uint16_t{11});
    CHECK_EQ(pixel(*emu, 3), std::uint16_t{1});

    emu->reset();
    emu->input().set(0, 0);
    run(*emu, 1, clock);
    CHECK_EQ(pixel(*emu, 0), std::uint16_t{1});
}

TEST(emulator_writes_in_game_save_and_reloads_it) {
    TempDir dir;
    std::string error;
    const auto c = config_for(dir);
    const fs::path srm = dir.path() / "saves" / "37954819.srm";
    {
        auto emu = Emulator::open(c, error);
        std::int64_t clock = 0;
        emu->input().set(0, 1u << RETRO_DEVICE_ID_JOYPAD_START);
        run(*emu, 1, clock);
        emu->input().set(0, 0);
        run(*emu, 1, clock);
        emu->flush();
        CHECK(fs::exists(srm));
        auto file = read_whole_file(srm.string(), error);
        CHECK_EQ(int{(*file)[0]}, 1);
    }
    {
        auto emu = Emulator::open(c, error);  // loads the .srm back into the core
        std::int64_t clock = 0;
        emu->input().set(0, 1u << RETRO_DEVICE_ID_JOYPAD_START);
        run(*emu, 1, clock);
    }  // closing writes it
    auto file = read_whole_file(srm.string(), error);
    CHECK_EQ(int{(*file)[0]}, 2);
}

TEST(emulator_pause_and_close_make_auto_saves) {
    TempDir dir;
    std::string error;
    const auto c = config_for(dir);
    const fs::path auto_state = dir.path() / "saves" / "37954819.auto.state";
    {
        auto emu = Emulator::open(c, error);
        std::int64_t clock = 0;
        run(*emu, 5, clock);
        emu->set_paused(true);
        emu->flush();
        CHECK(fs::exists(auto_state));
        CHECK(fs::exists(dir.path() / "saves" / "37954819.auto.bmp"));
        run(*emu, 5, clock);  // paused: nothing runs
        CHECK_EQ(emu->stats().frames_emulated, std::uint64_t{5});
        emu->set_paused(false);
        run(*emu, 5, clock);
    }
    CHECK(fs::exists(auto_state.string() + ".bak"));  // closing saved again
    auto emu = Emulator::open(c, error);
    std::string message;
    CHECK(emu->load_slot(kAutoSlot, &message));
    std::int64_t clock = 0;
    run(*emu, 1, clock);
    CHECK_EQ(pixel(*emu, 0), std::uint16_t{11});  // continues after frame 10
}

TEST(emulator_periodic_auto_save) {
    TempDir dir;
    std::string error;
    auto c = config_for(dir);
    c.auto_save_seconds = 1;
    auto emu = Emulator::open(c, error);
    std::int64_t clock = 0;
    run(*emu, 70, clock);
    emu->flush();
    CHECK(fs::exists(dir.path() / "saves" / "37954819.auto.state"));
}

TEST(emulator_applies_core_options) {
    TempDir dir;
    std::string error;
    auto c = config_for(dir);
    c.core_options = {{"fake_speed", "fast"}};
    auto emu = Emulator::open(c, error);
    std::int64_t clock = 0;
    run(*emu, 1, clock);
    CHECK_EQ(pixel(*emu, 4), std::uint16_t{1});
}

TEST(emulator_loads_zipped_game) {
    TempDir dir;
    std::string error;
    auto c = config_for(dir);
    c.game_path = std::string(KHEL_FIXTURES) + "/deflated.zip";
    auto emu = Emulator::open(c, error);
    CHECK(emu != nullptr);
    CHECK(emu->game_id() == "37954819");
}

TEST(emulator_audio_thread_and_ui_thread_at_once) {
    // Game, UI and audio threads all running together; run under ThreadSanitizer.
    TempDir dir;
    std::string error;
    auto emu = Emulator::open(config_for(dir), error);
    std::atomic<bool> stop{false};
    std::thread audio([&] {
        std::vector<std::int16_t> buf(2 * 192);
        while (!stop) emu->read_audio(buf.data(), 192);
    });
    std::thread ui([&] {
        std::uint32_t m = 0;
        while (!stop) {
            emu->input().set(m % 2, m);
            ++m;
        }
    });
    std::int64_t clock = 0;
    run(*emu, 300, clock);
    CHECK(emu->save_slot(2, &error));
    stop = true;
    audio.join();
    ui.join();
    CHECK_EQ(emu->stats().frames_emulated, std::uint64_t{300});
}
