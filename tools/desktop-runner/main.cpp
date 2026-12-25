// desktop_runner — runs a real libretro core on your PC, no window, and saves
// the last frame as a .ppm picture. Week 3 of the study plan, and a quick way
// to check a core and a game work before trying them on the Fire TV Stick.
//
//   desktop_runner <core.so> <game> [frames] [out.ppm]
//
// Example (core built for Linux/WSL, e.g. from cores/fceumm with `make`):
//   desktop_runner cores/fceumm/fceumm_libretro.so "Games/Moon Courier.nes" 600 shot.ppm

#include "khel/emulator.h"
#include "khel/log.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <core> <game> [frames=600] [out.ppm]\n", argv[0]);
        return 2;
    }
    const int frames = argc > 3 ? std::atoi(argv[3]) : 600;
    const std::string out_path = argc > 4 ? argv[4] : "frame.ppm";
    const auto base = std::filesystem::temp_directory_path() / "khel_runner";

    khel::EmulatorConfig config;
    config.core_path = argv[1];
    config.game_path = argv[2];
    config.system_dir = (base / "system").string();
    config.save_dir = (base / "saves").string();
    config.cache_dir = (base / "cache").string();

    std::string error;
    auto emu = khel::Emulator::open(config, error);
    if (!emu) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    std::int64_t clock = 0;
    for (int i = 0; i < frames; ++i) emu->run_display_frame(clock += 16'666'667);

    bool saved = false;
    emu->with_frame([&](const khel::FrameView& f) {
        if (!f.data) return;
        std::ofstream out(out_path, std::ios::binary);
        out << "P6\n" << f.width << ' ' << f.height << "\n255\n";
        for (unsigned y = 0; y < f.height; ++y) {
            for (unsigned x = 0; x < f.width; ++x) {
                const std::uint8_t* p = f.data + y * f.pitch;
                unsigned char rgb[3];
                if (f.format == khel::PixelFormat::XRGB8888) {
                    rgb[0] = p[x * 4 + 2];
                    rgb[1] = p[x * 4 + 1];
                    rgb[2] = p[x * 4 + 0];
                } else {
                    const unsigned v = p[x * 2] | (p[x * 2 + 1] << 8);
                    rgb[0] = static_cast<unsigned char>(((v >> 11) & 31) * 255 / 31);
                    rgb[1] = static_cast<unsigned char>(((v >> 5) & 63) * 255 / 63);
                    rgb[2] = static_cast<unsigned char>((v & 31) * 255 / 31);
                }
                out.write(reinterpret_cast<const char*>(rgb), 3);
            }
        }
        saved = true;
    });
    const auto s = emu->stats();
    std::printf("%s %s: %llu frames, last frame took %.2f ms, %s\n", emu->core_info().name.c_str(),
                emu->core_info().version.c_str(), static_cast<unsigned long long>(s.frames_emulated),
                s.last_frame_ms, saved ? ("saved " + out_path).c_str() : "no picture");
    return 0;
}
