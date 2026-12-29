#include "khel/emulator.h"

#include "khel/bmp.h"
#include "khel/log.h"
#include "khel/rom.h"

#include <zlib.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <future>
#include <system_error>

namespace khel {
namespace {

// How far dynamic rate control may bend the audio speed: 0.5%, inaudible.
constexpr double kMaxRateAdjust = 0.005;

// Run-ahead switches itself off after this many TV frames that took more than
// 85% of the frame budget, with no quick redone frame in between.
constexpr int kSlowFramesBeforeDisable = 30;

// The audio cushion, in stereo frames (48 frames = 1 ms at 48 kHz). It starts at
// two device bursts. Some devices take several bursts at once, so each gap in the
// sound adds one step, at most once per second, until the gaps stop.
constexpr std::size_t kMinCushion = 768;
constexpr std::size_t kMaxCushion = 3000;
constexpr std::size_t kCushionStep = 256;
constexpr int kCushionCooldownFrames = 60;
// Online, a frame sometimes comes late and brings no sound. This has room for two of those.
constexpr std::size_t kOnlineCushion = 2200;

std::size_t initial_cushion(unsigned burst_frames) {
    return std::clamp<std::size_t>(2u * burst_frames, kMinCushion, kMaxCushion);
}

std::size_t bytes_per_pixel(PixelFormat f) { return f == PixelFormat::XRGB8888 ? 4 : 2; }

std::uint16_t rgb1555_to_565(std::uint16_t p) {
    // 0RRRRRGGGGGBBBBB -> RRRRRGGGGGGBBBBB (green gets one more bit)
    return static_cast<std::uint16_t>(((p & 0x7FE0) << 1) | ((p & 0x0200) >> 4) | (p & 0x001F));
}

}  // namespace

std::unique_ptr<Emulator> Emulator::open(const EmulatorConfig& config, std::string& error) {
    auto rom = load_rom(config.game_path, error);
    if (!rom) return nullptr;

    std::unique_ptr<Emulator> emu(new Emulator());
    emu->config_ = config;
    emu->console_ = rom->console;
    emu->game_crc_ = rom->crc32;
    emu->game_id_ = crc_hex(rom->crc32);

    std::error_code ec;
    for (const auto& dir : {config.system_dir, config.save_dir, config.cache_dir}) {
        if (!dir.empty()) fs::create_directories(dir, ec);
    }

    emu->core_ = Core::load(config.core_path, CoreDirs{config.system_dir, config.save_dir}, *emu, error);
    if (!emu->core_) return nullptr;
    for (const auto& [key, value] : config.core_options) emu->core_->set_option(key, value);

    // A core that insists on a file path can't read inside our zip: unpack it.
    std::string path = rom->path;
    if (rom->from_zip && emu->core_->info().need_fullpath) {
        const fs::path unpacked = fs::path(config.cache_dir.empty() ? config.save_dir : config.cache_dir) /
                                  fs::path(rom->inner_name).filename();
        if (!write_file_atomic(unpacked, rom->data.data(), rom->data.size(), &error)) return nullptr;
        path = unpacked.string();
    }
    if (!emu->core_->load_game(path, std::move(rom->data), error)) return nullptr;

    emu->store_ = std::make_unique<SaveStore>(config.save_dir, rom->crc32, emu->core_->info().name,
                                              emu->core_->info().version);
    emu->load_sram();
    emu->runahead_wanted_ = config.runahead;
    emu->runahead_active_ = config.runahead;
    emu->target_fill_frames_ = initial_cushion(config.audio_burst_frames);
    emu->update_timing();
    return emu;
}

Emulator::~Emulator() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (core_ && core_->game_loaded()) {
            check_sram(true);
            if (played_since_auto_save_) queue_auto_save();
        }
    }
    worker_.wait_idle();
    // Members are destroyed in reverse order: worker_ first, then the core.
}

// ---- timing ------------------------------------------------------------------

void Emulator::update_timing() {
    const AvInfo& av = core_->av();
    pacer_.configure(av.fps, config_.display_fps);
    // When locked to the TV, the console runs at the TV's rate, so it makes
    // its sound proportionally slower: account for that in the base ratio.
    const double input_rate = av.sample_rate * pacer_.effective_fps() / av.fps;
    base_ratio_ = config_.audio_rate / input_rate;
    ratio_ = base_ratio_;
    resampler_.set_ratio(ratio_);
    KHEL_LOGI("timing: console %.4f fps, TV %.2f fps, %s, audio ratio %.5f", av.fps, config_.display_fps,
              pacer_.locked() ? "locked" : "free-running", base_ratio_);
}

void Emulator::update_audio_ratio() {
    // Dynamic rate control: keep the buffer near target_fill_frames_. Fuller
    // than target -> produce slightly fewer samples, and the other way round.
    const std::size_t fill_frames = audio_ring_.size() / 2;
    if (fill_frames >= target_fill_frames_) audio_primed_.store(true, std::memory_order_release);
    const double fill = static_cast<double>(fill_frames);
    const double target = static_cast<double>(target_fill_frames_);
    const double deviation = std::clamp((fill - target) / target, -1.0, 1.0);
    ratio_ = base_ratio_ * (1.0 - kMaxRateAdjust * deviation);
    resampler_.set_ratio(ratio_);
}

void Emulator::grow_audio_cushion_after_gap() {
    if (cushion_cooldown_ > 0) --cushion_cooldown_;
    const std::uint64_t underruns = underruns_.load(std::memory_order_relaxed);
    if (underruns == handled_underruns_ || cushion_cooldown_ > 0) return;
    handled_underruns_ = underruns;
    if (target_fill_frames_ == kMaxCushion) return;
    target_fill_frames_ = std::min(target_fill_frames_ + kCushionStep, kMaxCushion);
    cushion_cooldown_ = kCushionCooldownFrames;
    KHEL_LOGI("audio: gap in the sound, cushion raised to %zu frames", target_fill_frames_);
}

// ---- the frame loop ------------------------------------------------------------

void Emulator::run_display_frame(std::int64_t now_ns) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (paused_) {
        if (online_) {
            online_->idle(now_ns, true);
            note_online_status();
        }
        return;
    }
    if (av_dirty_) {
        av_dirty_ = false;
        update_timing();
    }
    const int wanted = pacer_.frames_to_run(now_ns);
    const auto start = std::chrono::steady_clock::now();

    grow_audio_cushion_after_gap();
    update_audio_ratio();
    const int frames = run_frames(wanted, now_ns);

    const auto end = std::chrono::steady_clock::now();
    last_frame_ms_ = std::chrono::duration<float, std::milli>(end - start).count();

    if (runahead_active_ && frames > 0) {
        const float budget_ms = static_cast<float>(1000.0 / config_.display_fps);
        // Redone frames are the expensive ones, so only a quick one of those
        // proves that this game is fast enough.
        if (last_frame_ms_ > 0.85f * budget_ms) ++slow_frames_;
        else if (redid_frame_) slow_frames_ = 0;
        redid_frame_ = false;
        if (slow_frames_ >= kSlowFramesBeforeDisable) {
            runahead_active_ = false;
            KHEL_LOGW("run-ahead turned off: this game needs %.1f ms of a %.1f ms frame", last_frame_ms_,
                      budget_ms);
        }
    }

    const double fps = pacer_.effective_fps();
    frames_since_sram_check_ += static_cast<std::uint64_t>(frames);
    frames_since_auto_save_ += static_cast<std::uint64_t>(frames);
    if (frames > 0) played_since_auto_save_ = true;
    if (static_cast<double>(frames_since_sram_check_) >= fps * config_.sram_check_seconds) check_sram(false);
    if (config_.auto_save_seconds > 0 &&
        static_cast<double>(frames_since_auto_save_) >= fps * config_.auto_save_seconds) {
        queue_auto_save();
    }
}

int Emulator::run_frames(int frames, std::int64_t now_ns) {
    if (guest_ && !online_) return 0;
    if (online_ && frames == 0) online_->idle(now_ns, false);
    int ran = 0;
    for (; ran < frames; ++ran) {
        if (online_ && !next_online_frame(now_ns)) break;
        emulate_frame(ran == frames - 1);
    }
    if (online_) note_online_status();
    return ran;
}

void Emulator::note_online_status() {
    online_status_ = online_->status();
    if (online_->ended() && !guest_) go_on_alone();
}

bool Emulator::next_online_frame(std::int64_t now_ns) {
    // Whoever plays here is one player, whichever controller they use.
    OnlinePlay::Buttons both{};
    if (!online_->advance(now_ns, input_.get(0) | input_.get(1), both)) return false;
    frame_input_ = {both[0], both[1]};
    return true;
}

void Emulator::go_on_alone() {
    online_.reset();
    runahead_active_ = runahead_wanted_;
    snapshot_valid_ = false;
}

void Emulator::emulate_frame(bool show) {
    ++frames_emulated_;
    if (!runahead_active_) {
        // Online, always with a picture: a core may do things differently without one.
        core_->set_output_enabled(show || online_, true);
        core_->run();
        core_->set_output_enabled(true, true);
        return;
    }
    // Run-ahead: games need a frame or more before a button press shows. We hide
    // one of those frames by pretending the press came one frame earlier:
    //  1. Did any button change? Rewind to before the last frame and redo it,
    //     unseen and unheard, with the buttons as they are now.
    //  2. Snapshot the console, for the next time.
    //  3. Run this frame as usual.
    // Most frames have no change and cost no more than without run-ahead.
    const FrameInput buttons = read_buttons();
    const bool redo = snapshot_valid_ && buttons != frame_input_;
    frame_input_ = buttons;  // what the core sees until the next frame
    if (redo) {
        core_->load_state(runahead_state_);
        core_->set_output_enabled(false, false);
        core_->run();
        redid_frame_ = true;
    }
    snapshot_valid_ = core_->save_state(runahead_state_);
    if (!snapshot_valid_) {
        runahead_active_ = false;
        KHEL_LOGW("run-ahead turned off: this core can't make save states");
    }
    core_->set_output_enabled(show, true);
    core_->run();
    core_->set_output_enabled(true, true);
}

Emulator::FrameInput Emulator::read_buttons() const noexcept {
    FrameInput buttons{};
    for (unsigned port = 0; port < InputState::kPorts; ++port) buttons[port] = input_.get(port);
    return buttons;
}

std::uint32_t Emulator::on_input_mask(unsigned port) {
    if (!runahead_active_ && !online_) return input_.get(port);  // the very latest
    return port < InputState::kPorts ? frame_input_[port] : 0;
}

// ---- core callbacks (game thread, inside run_display_frame) ---------------------

void Emulator::on_video(const void* data, unsigned width, unsigned height, std::size_t pitch) {
    if (!data || width == 0 || height == 0) return;  // "same as last frame"
    const PixelFormat in_format = core_->pixel_format();
    const PixelFormat out_format = in_format == PixelFormat::XRGB8888 ? PixelFormat::XRGB8888 : PixelFormat::RGB565;
    const std::size_t bpp = bytes_per_pixel(out_format);
    const std::size_t row = width * bpp;
    frame_.resize(row * height);  // no reallocation once the size is stable
    const auto* src = static_cast<const std::uint8_t*>(data);

    for (unsigned y = 0; y < height; ++y) {
        std::uint8_t* dst = frame_.data() + y * row;
        if (in_format == PixelFormat::RGB1555) {
            const auto* s = reinterpret_cast<const std::uint16_t*>(src + y * pitch);
            auto* d = reinterpret_cast<std::uint16_t*>(dst);
            for (unsigned x = 0; x < width; ++x) d[x] = rgb1555_to_565(s[x]);
        } else {
            std::memcpy(dst, src + y * pitch, row);
        }
    }
    frame_width_ = width;
    frame_height_ = height;
    frame_pitch_ = row;
    frame_format_ = out_format;
    ++frame_serial_;
}

void Emulator::on_audio(const std::int16_t* stereo, std::size_t frames) {
    const std::size_t capacity = static_cast<std::size_t>(static_cast<double>(frames) * ratio_) + 16;
    if (resample_buffer_.size() < capacity * 2) resample_buffer_.resize(capacity * 2);
    const std::size_t out = resampler_.process(stereo, frames, resample_buffer_.data(), capacity);
    const std::size_t pushed = audio_ring_.push(resample_buffer_.data(), out * 2);
    if (pushed < out * 2) ++overruns_;
}

// ---- audio thread -------------------------------------------------------------

void Emulator::read_audio(std::int16_t* out, std::size_t frames) noexcept {
    if (!audio_primed_.load(std::memory_order_acquire)) {
        std::fill(out, out + frames * 2, std::int16_t{0});
        return;
    }
    const std::size_t got = audio_ring_.pop(out, frames * 2);
    if (got < frames * 2) {
        std::fill(out + got, out + frames * 2, std::int16_t{0});
        // Refill the cushion before playing on: one short gap instead of many.
        audio_primed_.store(false, std::memory_order_release);
        underruns_.fetch_add(1, std::memory_order_relaxed);
    }
}

// ---- saves --------------------------------------------------------------------

void Emulator::load_sram() {
    std::size_t size = 0;
    std::uint8_t* ram = core_->save_ram(size);
    if (!ram) return;
    std::string error;
    if (auto file = read_whole_file(store_->sram_path().string(), error)) {
        std::memcpy(ram, file->data(), std::min(size, file->size()));
        KHEL_LOGI("loaded in-game save (%zu bytes)", file->size());
    }
    sram_copy_.assign(ram, ram + size);
}

void Emulator::check_sram(bool force) {
    frames_since_sram_check_ = 0;
    if (guest_) return;
    std::size_t size = 0;
    const std::uint8_t* ram = core_->save_ram(size);
    if (!ram) return;
    const bool changed = sram_copy_.size() != size || std::memcmp(sram_copy_.data(), ram, size) != 0;
    if (!changed && !force) return;
    if (!changed && !fs::exists(store_->sram_path())) return;  // nothing ever saved
    sram_copy_.assign(ram, ram + size);
    worker_.post([path = store_->sram_path(), data = sram_copy_] {
        std::string error;
        if (!write_file_atomic(path, data.data(), data.size(), &error)) KHEL_LOGE("%s", error.c_str());
    });
}

void Emulator::queue_auto_save() {
    frames_since_auto_save_ = 0;
    played_since_auto_save_ = false;
    if (guest_) return;
    std::vector<std::uint8_t> state;
    if (!core_->save_state(state)) return;
    std::vector<std::uint8_t> picture = frame_;  // encode on the worker, not here
    worker_.post([store = store_.get(), state = std::move(state), picture = std::move(picture),
                  w = frame_width_, h = frame_height_, pitch = frame_pitch_, fmt = frame_format_] {
        std::string error;
        if (!store->write_state(kAutoSlot, state, &error)) KHEL_LOGE("auto save: %s", error.c_str());
        if (!picture.empty()) {
            const auto bmp = encode_bmp(picture.data(), w, h, pitch, fmt);
            write_file_atomic(store->thumbnail_path(kAutoSlot), bmp.data(), bmp.size(), nullptr);
        }
    });
}

void Emulator::request_auto_save() {
    std::lock_guard<std::mutex> lock(mutex_);
    check_sram(false);
    queue_auto_save();
}

bool Emulator::save_slot(int slot, std::string* error) {
    if (slot < 1 || slot > kManualSlots) {
        if (error) *error = "no such slot";
        return false;
    }
    auto done = std::make_shared<std::promise<std::pair<bool, std::string>>>();
    auto result = done->get_future();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (guest_) {
            if (error) *error = "Only the player who started the game can save it.";
            return false;
        }
        std::vector<std::uint8_t> state;
        if (!core_->save_state(state)) {
            if (error) *error = "this game can't be saved here";
            return false;
        }
        worker_.post([store = store_.get(), slot, done, state = std::move(state), picture = frame_,
                      w = frame_width_, h = frame_height_, pitch = frame_pitch_, fmt = frame_format_] {
            std::string why;
            const bool ok = store->write_state(slot, state, &why);
            if (ok && !picture.empty()) {
                const auto bmp = encode_bmp(picture.data(), w, h, pitch, fmt);
                write_file_atomic(store->thumbnail_path(slot), bmp.data(), bmp.size(), nullptr);
            }
            done->set_value({ok, why});
        });
    }
    // Wait without holding the mutex, so the game keeps running meanwhile.
    auto [ok, why] = result.get();
    if (!ok && error) *error = why;
    return ok;
}

bool Emulator::load_slot(int slot, std::string* message) {
    worker_.wait_idle();  // a save to this slot may still be on its way to disk
    std::lock_guard<std::mutex> lock(mutex_);
    if (guest_) {
        if (message) *message = "Only the player who started the game can load a save.";
        return false;
    }
    std::string warning;
    auto state = store_->read_state(slot, warning);
    if (!state) {
        if (message) *message = "No save in this slot, or it is damaged.";
        return false;
    }
    if (!core_->load_state(*state)) {
        if (message) *message = warning.empty() ? "This save could not be loaded." : warning;
        return false;
    }
    if (message) *message = warning;
    snapshot_valid_ = false;  // never rewind to before the load
    if (online_) online_->resync();
    pacer_.reset_clock();
    return true;
}

void Emulator::flush() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        check_sram(false);
    }
    worker_.wait_idle();
}

// ---- control --------------------------------------------------------------------

void Emulator::reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (guest_) return;
    core_->reset();
    snapshot_valid_ = false;  // never rewind to before the restart
    if (online_) online_->resync();
}

void Emulator::set_paused(bool paused) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (paused == paused_) return;
    paused_ = paused;
    if (paused) {
        audio_primed_.store(false, std::memory_order_release);  // silence on purpose, not a gap
        check_sram(false);
        if (played_since_auto_save_) queue_auto_save();
    } else {
        pacer_.reset_clock();
    }
}

void Emulator::set_runahead(bool enabled) {
    std::lock_guard<std::mutex> lock(mutex_);
    runahead_wanted_ = enabled;
    runahead_active_ = enabled && !online_;
    snapshot_valid_ = false;
    slow_frames_ = 0;
}

void Emulator::start_online(OnlineRole role, std::uint64_t key, std::shared_ptr<NetLink> link) {
    std::lock_guard<std::mutex> lock(mutex_);
    check_sram(false);  // the last chance for a guest's own game
    if (played_since_auto_save_) queue_auto_save();
    OnlineConfig config;
    config.role = role;
    config.key = key;
    config.game_crc = game_crc_;
    config.core = core_->info().name + " " + core_->info().version;
    config.fps = pacer_.effective_fps();
    OnlineConsole& console = *this;
    online_ = std::make_unique<OnlinePlay>(std::move(config), std::move(link), console);
    online_status_ = online_->status();
    guest_ = role == OnlineRole::Guest;
    runahead_active_ = false;
    target_fill_frames_ = std::max(target_fill_frames_, kOnlineCushion);
}

void Emulator::stop_online() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (online_ && guest_) online_.reset();
    else if (online_) go_on_alone();
    online_status_.reset();
}

std::optional<OnlineStatus> Emulator::online_status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return online_status_;
}

std::uint32_t Emulator::console_checksum() {
    std::size_t size = 0;
    const std::uint8_t* ram = core_->system_ram(size);
    return ram ? static_cast<std::uint32_t>(::crc32(0, ram, static_cast<uInt>(size))) : 0;
}

void Emulator::set_display_fps(double fps) {
    std::lock_guard<std::mutex> lock(mutex_);
    config_.display_fps = fps;
    update_timing();
}

void Emulator::set_audio_output(double rate, unsigned burst_frames) {
    std::lock_guard<std::mutex> lock(mutex_);
    config_.audio_rate = rate;
    config_.audio_burst_frames = burst_frames;
    // Keep a cushion that already grew: this also runs when the app comes back.
    target_fill_frames_ = std::max(target_fill_frames_, initial_cushion(burst_frames));
    update_timing();
}

void Emulator::set_option(const std::string& key, const std::string& value) {
    std::lock_guard<std::mutex> lock(mutex_);
    core_->set_option(key, value);
}

std::vector<SlotInfo> Emulator::slots() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return store_->list_slots();
}

AvInfo Emulator::av() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return core_->av();
}

EmulatorStats Emulator::stats() const {
    std::lock_guard<std::mutex> lock(mutex_);
    EmulatorStats s;
    s.frames_emulated = frames_emulated_;
    s.audio_underruns = underruns_.load(std::memory_order_relaxed);
    s.audio_overruns = overruns_;
    s.locked_to_display = pacer_.locked();
    s.runahead_on = runahead_active_;
    s.last_frame_ms = last_frame_ms_;
    s.audio_fill = static_cast<float>(audio_ring_.size()) / static_cast<float>(kAudioRingSamples);
    s.audio_ratio = ratio_;
    return s;
}

}  // namespace khel
