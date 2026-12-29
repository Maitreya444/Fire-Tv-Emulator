// fake_core.cpp — a stand-in libretro core with predictable behaviour.
//
// It "emulates" nothing, but it uses the libretro API the way real cores do,
// so the engine can be tested on a PC without real emulators:
//   * 160x144 RGB565 picture; pixel 0 = frame counter, 1 = port 0 buttons,
//     2 = port 1 buttons, 3 = x position
//   * 44,100 Hz audio at 60.0988 fps (like the NES): 734 frames of sound per frame
//   * RIGHT on port 0 moves x; START on port 0 changes the in-game save
//   * the console's memory and save states hold the frame counter, x and the in-game save

#include "khel/libretro_ext.h"

#include <cstdint>
#include <cstring>
#include <vector>

namespace {

retro_environment_t env;
retro_video_refresh_t video;
retro_audio_sample_batch_t audio;
retro_input_poll_t poll;
retro_input_state_t input;

struct State {
    std::uint32_t frame;
    std::int32_t x;
    std::uint8_t sram[64];
} state;

std::uint16_t pixels[160 * 144];
std::int16_t sound[2 * 800];
bool game_loaded = false;

}  // namespace

extern "C" {

RETRO_API unsigned retro_api_version(void) { return RETRO_API_VERSION; }

RETRO_API void retro_set_environment(retro_environment_t cb) {
    env = cb;
    static const retro_variable vars[] = {{"fake_speed", "Speed; normal|fast"}, {nullptr, nullptr}};
    env(RETRO_ENVIRONMENT_SET_VARIABLES, const_cast<retro_variable*>(vars));
}
RETRO_API void retro_set_video_refresh(retro_video_refresh_t cb) { video = cb; }
RETRO_API void retro_set_audio_sample(retro_audio_sample_t) {}
RETRO_API void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { audio = cb; }
RETRO_API void retro_set_input_poll(retro_input_poll_t cb) { poll = cb; }
RETRO_API void retro_set_input_state(retro_input_state_t cb) { input = cb; }

RETRO_API void retro_init(void) { std::memset(&state, 0, sizeof state); }
RETRO_API void retro_deinit(void) {}

RETRO_API void retro_get_system_info(retro_system_info* info) {
    info->library_name = "Fake";
    info->library_version = "1.0";
    info->valid_extensions = "nes|bin";
    info->need_fullpath = false;
    info->block_extract = false;
}

RETRO_API void retro_get_system_av_info(retro_system_av_info* info) {
    info->geometry = {160, 144, 160, 144, 10.0f / 9.0f};
    info->timing = {60.0988, 44100.0};
}

RETRO_API void retro_set_controller_port_device(unsigned, unsigned) {}

RETRO_API void retro_reset(void) {
    state.frame = 0;
    state.x = 0;
}

RETRO_API void retro_run(void) {
    poll();
    const auto p0 = static_cast<std::uint16_t>(input(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_MASK));
    const auto p1 = static_cast<std::uint16_t>(input(1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_MASK));
    ++state.frame;
    if (input(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT)) ++state.x;
    if (p0 & (1u << RETRO_DEVICE_ID_JOYPAD_START)) ++state.sram[0];

    pixels[0] = static_cast<std::uint16_t>(state.frame);
    pixels[1] = p0;
    pixels[2] = p1;
    pixels[3] = static_cast<std::uint16_t>(state.x);
    retro_variable var{"fake_speed", nullptr};
    const bool fast = env(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value && std::strcmp(var.value, "fast") == 0;
    pixels[4] = fast ? 1 : 0;  // pixel 4 = 1 when the "fast" option is set
    video(pixels, 160, 144, 160 * sizeof(std::uint16_t));

    const std::size_t frames = 734;
    for (std::size_t i = 0; i < frames; ++i) {
        sound[2 * i] = static_cast<std::int16_t>(state.frame);
        sound[2 * i + 1] = static_cast<std::int16_t>(-static_cast<int>(state.frame));
    }
    audio(sound, frames);
}

RETRO_API size_t retro_serialize_size(void) { return sizeof state; }
RETRO_API bool retro_serialize(void* data, size_t size) {
    if (size < sizeof state) return false;
    std::memcpy(data, &state, sizeof state);
    return true;
}
RETRO_API bool retro_unserialize(const void* data, size_t size) {
    if (size < sizeof state) return false;
    std::memcpy(&state, data, sizeof state);
    return true;
}

RETRO_API void retro_cheat_reset(void) {}
RETRO_API void retro_cheat_set(unsigned, bool, const char*) {}

RETRO_API bool retro_load_game(const retro_game_info* game) {
    retro_pixel_format fmt = RETRO_PIXEL_FORMAT_RGB565;
    if (!env(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &fmt)) return false;
    if (!game || !game->data || game->size < 16) return false;
    game_loaded = true;
    return true;
}
RETRO_API bool retro_load_game_special(unsigned, const retro_game_info*, size_t) { return false; }
RETRO_API void retro_unload_game(void) { game_loaded = false; }
RETRO_API unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }

RETRO_API void* retro_get_memory_data(unsigned id) {
    if (id == RETRO_MEMORY_SYSTEM_RAM) return &state;
    return id == RETRO_MEMORY_SAVE_RAM ? state.sram : nullptr;
}
RETRO_API size_t retro_get_memory_size(unsigned id) {
    if (id == RETRO_MEMORY_SYSTEM_RAM) return sizeof state;
    return id == RETRO_MEMORY_SAVE_RAM ? sizeof state.sram : 0;
}

}  // extern "C"
