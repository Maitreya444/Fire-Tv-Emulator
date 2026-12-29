// emulator.h — runs one game: core + input + audio + video + saves + run-ahead.
//
// This is the class the Android layer drives. Three threads touch it:
//
//   game thread   (the OpenGL thread on Android)
//       run_display_frame() once per TV refresh, then with_frame() to draw.
//       Control calls (save, load, reset...) may come from any thread; they
//       take the same mutex, so they simply wait for the current frame.
//   UI thread     input().set(port, mask) — lock-free.
//   audio thread  read_audio() — lock-free, never allocates or blocks.
#pragma once

#include "khel/console.h"
#include "khel/core.h"
#include "khel/input_state.h"
#include "khel/frame_pacer.h"
#include "khel/online_play.h"
#include "khel/resampler.h"
#include "khel/ring_buffer.h"
#include "khel/save_store.h"
#include "khel/save_worker.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace khel {

struct EmulatorConfig {
    std::string core_path;   // .../libfceumm_libretro.so
    std::string game_path;   // .../Games/Moon Courier.nes (or .zip)
    std::string system_dir;  // BIOS files
    std::string save_dir;    // saves for all games
    std::string cache_dir;   // scratch space, e.g. games unzipped for cores that need a path
    std::vector<std::pair<std::string, std::string>> core_options;
    double display_fps = 60.0;
    double audio_rate = 48000.0;      // output device sample rate
    unsigned audio_burst_frames = 192;  // frames the device asks for per callback
    bool runahead = false;
    int auto_save_seconds = 60;
    int sram_check_seconds = 3;
};

// One picture, always tightly packed (pitch == width * bytes per pixel) and
// always RGB565 or XRGB8888 (RGB1555 is converted on arrival).
struct FrameView {
    const std::uint8_t* data = nullptr;
    unsigned width = 0, height = 0;
    std::size_t pitch = 0;
    PixelFormat format = PixelFormat::RGB565;
    std::uint64_t serial = 0;  // increases when the picture changes
};

struct EmulatorStats {
    std::uint64_t frames_emulated = 0;
    std::uint64_t audio_underruns = 0;  // the TV wanted sound we didn't have
    std::uint64_t audio_overruns = 0;   // sound dropped because the buffer was full
    bool locked_to_display = true;
    bool runahead_on = false;
    float last_frame_ms = 0;  // time spent emulating the last TV frame
    float audio_fill = 0;     // 0..1 of the audio buffer
    double audio_ratio = 1.0;
};

class Emulator final : public CoreHost, private OnlineConsole {
public:
    static std::unique_ptr<Emulator> open(const EmulatorConfig& config, std::string& error);
    ~Emulator() override;  // writes the in-game save and an auto save, then unloads

    Emulator(const Emulator&) = delete;
    Emulator& operator=(const Emulator&) = delete;

    // ---- game thread ------------------------------------------------------
    void run_display_frame(std::int64_t now_ns);

    template <typename Fn>
    void with_frame(Fn&& fn) const {
        std::lock_guard<std::mutex> lock(mutex_);
        FrameView view{frame_.data(), frame_width_, frame_height_, frame_pitch_, frame_format_, frame_serial_};
        fn(view);
    }

    // ---- control (any thread) -----------------------------------------------
    void reset();
    bool save_slot(int slot, std::string* error);       // 1..4; waits until written
    bool load_slot(int slot, std::string* message);     // 0 = auto save; message = warning or error
    void request_auto_save();                           // returns at once
    void set_paused(bool paused);                       // pausing also auto-saves
    void set_runahead(bool enabled);
    void set_display_fps(double fps);
    void set_audio_output(double rate, unsigned burst_frames);
    void set_option(const std::string& key, const std::string& value);
    void flush();  // writes pending saves and waits

    // Online play: from now on this game runs in step with the one at the other end of
    // `link`. `key`: any number, the same on both sides.
    // The game that counts is the host's. A guest's own saves stay as they are, and a
    // guest can't save, load or restart. When it ends, the host's game goes on alone and
    // the guest's stands still.
    void start_online(OnlineRole role, std::uint64_t key, std::shared_ptr<NetLink> link);
    void stop_online();  // as if it had ended
    std::optional<OnlineStatus> online_status() const;  // nullopt: not started

    std::vector<SlotInfo> slots() const;
    AvInfo av() const;
    Console console() const noexcept { return console_; }
    const std::string& game_id() const noexcept { return game_id_; }  // CRC32 as hex
    const CoreInfo& core_info() const noexcept { return core_->info(); }
    EmulatorStats stats() const;

    // ---- UI thread ----------------------------------------------------------
    InputState& input() noexcept { return input_; }

    // ---- audio thread ---------------------------------------------------------
    // Fills `frames` stereo frames; silence if the game hasn't produced enough.
    void read_audio(std::int16_t* out, std::size_t frames) noexcept;

private:
    Emulator() = default;

    // CoreHost
    void on_video(const void* data, unsigned width, unsigned height, std::size_t pitch) override;
    void on_audio(const std::int16_t* stereo, std::size_t frames) override;
    std::uint32_t on_input_mask(unsigned port) override;
    void on_av_changed() override { av_dirty_ = true; }

    // OnlineConsole (game thread, inside run_display_frame)
    bool save_console(std::vector<std::uint8_t>& out) override { return core_->save_state(out); }
    bool load_console(const std::vector<std::uint8_t>& state) override { return core_->load_state(state); }
    std::uint32_t console_checksum() override;

    using FrameInput = std::array<std::uint32_t, InputState::kPorts>;
    FrameInput read_buttons() const noexcept;
    int run_frames(int frames, std::int64_t now_ns);  // returns how many really ran
    bool next_online_frame(std::int64_t now_ns);
    void note_online_status();
    void go_on_alone();
    void emulate_frame(bool show);
    void update_timing();
    void update_audio_ratio();
    void grow_audio_cushion_after_gap();
    void check_sram(bool force);
    void queue_auto_save();
    void load_sram();

    EmulatorConfig config_;
    std::unique_ptr<Core> core_;
    std::unique_ptr<SaveStore> store_;
    Console console_ = Console::Unknown;
    std::uint32_t game_crc_ = 0;
    std::string game_id_;

    mutable std::mutex mutex_;
    InputState input_;
    FramePacer pacer_;

    // Video (game thread, under mutex_)
    std::vector<std::uint8_t> frame_;
    unsigned frame_width_ = 0, frame_height_ = 0;
    std::size_t frame_pitch_ = 0;
    PixelFormat frame_format_ = PixelFormat::RGB565;
    std::uint64_t frame_serial_ = 0;

    // Audio: game thread resamples into audio_ring_; audio thread drains it.
    static constexpr std::size_t kAudioRingSamples = 8192;  // 4096 stereo frames
    RingBuffer<std::int16_t, kAudioRingSamples> audio_ring_;
    StereoResampler resampler_;
    std::vector<std::int16_t> resample_buffer_;
    double base_ratio_ = 1.0;
    double ratio_ = 1.0;
    std::size_t target_fill_frames_ = 1024;  // the cushion; grows if the device needs more
    // False until the cushion is full: at the start, after a pause and after a
    // gap. Meanwhile the audio thread plays silence and leaves the ring alone.
    std::atomic<bool> audio_primed_{false};
    std::uint64_t handled_underruns_ = 0;
    int cushion_cooldown_ = 0;  // TV frames until the cushion may grow again
    std::atomic<std::uint64_t> underruns_{0};
    std::uint64_t overruns_ = 0;

    // Run-ahead
    bool runahead_wanted_ = false;
    bool runahead_active_ = false;
    int slow_frames_ = 0;
    std::vector<std::uint8_t> runahead_state_;  // the console before its last frame
    bool snapshot_valid_ = false;
    bool redid_frame_ = false;
    FrameInput frame_input_{};  // the buttons the last frame ran with

    // Online play
    std::unique_ptr<OnlinePlay> online_;
    std::optional<OnlineStatus> online_status_;
    bool guest_ = false;  // the game in here is the other player's: save nothing

    // Saves
    std::vector<std::uint8_t> sram_copy_;
    std::uint64_t frames_since_sram_check_ = 0;
    std::uint64_t frames_since_auto_save_ = 0;
    bool played_since_auto_save_ = false;

    bool paused_ = false;
    bool av_dirty_ = false;
    std::uint64_t frames_emulated_ = 0;
    float last_frame_ms_ = 0;

    SaveWorker worker_;  // last: destroyed first, after finishing its queue
};

}  // namespace khel
