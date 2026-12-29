// core.h — hosts one libretro emulator core (FCEUmm, Gambatte, ...).
//
// A core is a shared library exporting C functions such as retro_init and
// retro_run. It talks back to us through callbacks: video frames, audio
// samples, input queries and "environment" requests (settings, folders, ...).
//
// libretro callbacks carry no "user data" pointer, so the static callbacks find
// the live Core through one global pointer. That is why only ONE Core may be
// loaded at a time — Core::load refuses a second one.
//
// Threading: every Core method, and every CoreHost callback, runs on the game
// thread.
#pragma once

#include "khel/dynamic_library.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace khel {

enum class PixelFormat { RGB1555 = 0, XRGB8888 = 1, RGB565 = 2 };

struct CoreInfo {
    std::string name;
    std::string version;
    std::string extensions;    // "nes|fds|unf"
    bool need_fullpath = false;  // core wants a file path, not bytes in memory
};

struct AvInfo {
    unsigned base_width = 0, base_height = 0;
    unsigned max_width = 0, max_height = 0;
    float aspect = 0.0f;        // display aspect ratio of the picture
    double fps = 60.0;          // the console's frame rate, e.g. 60.0988 for NES
    double sample_rate = 44100;  // audio samples per second, per channel

    float display_aspect() const {
        if (aspect > 0.0f) return aspect;
        return base_height ? static_cast<float>(base_width) / static_cast<float>(base_height) : 4.0f / 3.0f;
    }
};

// Implemented by whoever drives the core (the Emulator). Called on the game thread.
class CoreHost {
public:
    virtual ~CoreHost() = default;
    // data == nullptr means "same picture as last frame".
    virtual void on_video(const void* data, unsigned width, unsigned height, std::size_t pitch) = 0;
    // Interleaved stereo: left, right, left, right...
    virtual void on_audio(const std::int16_t* stereo, std::size_t frames) = 0;
    // Returns the full button mask for a port (libretro bit order).
    virtual std::uint32_t on_input_mask(unsigned port) = 0;
    virtual void on_av_changed() {}
};

struct CoreDirs {
    std::string system;  // BIOS files and core assets
    std::string save;    // where the core may write its own files
};

class Core {
public:
    // Loads the library and calls retro_init. Returns nullptr and fills `error`
    // on failure. `host` must outlive the Core.
    static std::unique_ptr<Core> load(const std::string& path, const CoreDirs& dirs,
                                      CoreHost& host, std::string& error);
    ~Core();

    Core(const Core&) = delete;
    Core& operator=(const Core&) = delete;

    const CoreInfo& info() const noexcept { return info_; }

    // Set options before load_game; cores read them while loading.
    void set_option(const std::string& key, const std::string& value);
    std::string option(const std::string& key) const;

    // `path` is always given; `data` is used when the core doesn't need a path.
    bool load_game(const std::string& path, std::vector<std::uint8_t> data, std::string& error);
    bool game_loaded() const noexcept { return game_loaded_; }

    const AvInfo& av() const noexcept { return av_; }
    PixelFormat pixel_format() const noexcept { return pixel_format_; }

    void run();
    void reset();

    // Save states: a snapshot of the whole console.
    std::size_t state_size() const;
    bool save_state(std::vector<std::uint8_t>& out) const;
    bool load_state(const std::vector<std::uint8_t>& state);

    // In-game save memory (battery-backed RAM). Empty if the game has none.
    std::uint8_t* save_ram(std::size_t& size) const;

    // The console's main memory. Empty if the core doesn't show it.
    const std::uint8_t* system_ram(std::size_t& size) const;

    // RETRO_DEVICE_JOYPAD for normal controllers; adapters come later.
    void set_controller(unsigned port, unsigned device);

    // Run-ahead throws away some output; telling the core lets it skip that work.
    void set_output_enabled(bool video, bool audio) noexcept {
        video_enabled_ = video;
        audio_enabled_ = audio;
    }
    bool video_enabled() const noexcept { return video_enabled_; }
    bool audio_enabled() const noexcept { return audio_enabled_; }

private:
    struct Api;  // the retro_* function pointers, defined in core.cpp

    Core(CoreHost& host, CoreDirs dirs);

    bool environment(unsigned cmd, void* data);
    void register_options(const void* variables);

    // Static trampolines passed to the C library.
    static bool env_cb(unsigned cmd, void* data);
    static void video_cb(const void* data, unsigned w, unsigned h, std::size_t pitch);
    static void audio_sample_cb(std::int16_t left, std::int16_t right);
    static std::size_t audio_batch_cb(const std::int16_t* data, std::size_t frames);
    static void input_poll_cb();
    static std::int16_t input_state_cb(unsigned port, unsigned device, unsigned index, unsigned id);

    CoreHost& host_;
    CoreDirs dirs_;
    DynamicLibrary library_;
    std::unique_ptr<Api> api_;
    CoreInfo info_;
    AvInfo av_;
    PixelFormat pixel_format_ = PixelFormat::RGB1555;  // libretro's default
    std::vector<std::uint8_t> game_data_;  // kept alive while the game is loaded
    std::string game_path_;

    // Core options. Values must stay at stable addresses: GET_VARIABLE hands
    // the core a pointer into this map.
    std::map<std::string, std::string> option_values_;
    std::map<std::string, std::string> user_options_;
    bool options_changed_ = false;

    bool initialized_ = false;
    bool game_loaded_ = false;
    bool video_enabled_ = true;
    bool audio_enabled_ = true;
};

}  // namespace khel
