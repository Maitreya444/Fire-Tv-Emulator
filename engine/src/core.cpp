#include "khel/core.h"

#include "khel/libretro_ext.h"
#include "khel/log.h"

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace khel {

// The retro_* functions every core exports.
struct Core::Api {
    void (*init)();
    void (*deinit)();
    unsigned (*api_version)();
    void (*get_system_info)(retro_system_info*);
    void (*get_system_av_info)(retro_system_av_info*);
    void (*set_environment)(retro_environment_t);
    void (*set_video_refresh)(retro_video_refresh_t);
    void (*set_audio_sample)(retro_audio_sample_t);
    void (*set_audio_sample_batch)(retro_audio_sample_batch_t);
    void (*set_input_poll)(retro_input_poll_t);
    void (*set_input_state)(retro_input_state_t);
    void (*set_controller_port_device)(unsigned, unsigned);
    void (*reset)();
    void (*run)();
    std::size_t (*serialize_size)();
    bool (*serialize)(void*, std::size_t);
    bool (*unserialize)(const void*, std::size_t);
    bool (*load_game)(const retro_game_info*);
    void (*unload_game)();
    void* (*get_memory_data)(unsigned);
    std::size_t (*get_memory_size)(unsigned);
};

namespace {

// The one live core (see the note in core.h).
Core* g_active = nullptr;

// Single-sample audio is collected here and handed over in batches.
std::vector<std::int16_t> g_sample_buffer;

void RETRO_CALLCONV core_log(enum retro_log_level level, const char* fmt, ...) {
    char text[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    std::size_t len = std::strlen(text);
    while (len > 0 && (text[len - 1] == '\n' || text[len - 1] == '\r')) text[--len] = '\0';
    const LogLevel ours = level >= RETRO_LOG_ERROR ? LogLevel::Error
                          : level == RETRO_LOG_WARN ? LogLevel::Warn
                          : level == RETRO_LOG_INFO ? LogLevel::Info
                                                    : LogLevel::Debug;
    log(ours, "core: %s", text);
}

// Some cores call the performance interface without checking it exists.
retro_time_t RETRO_CALLCONV perf_time_usec() {
    using namespace std::chrono;
    return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}
uint64_t RETRO_CALLCONV perf_cpu_features() { return 0; }
retro_perf_tick_t RETRO_CALLCONV perf_counter() {
    return static_cast<retro_perf_tick_t>(perf_time_usec());
}
void RETRO_CALLCONV perf_noop(retro_perf_counter*) {}
void RETRO_CALLCONV perf_log() {}

template <typename Fn>
bool bind(const DynamicLibrary& lib, Fn& fn, const char* name, std::string& error) {
    fn = lib.symbol<Fn>(name);
    if (!fn) error = std::string("core is missing ") + name;
    return fn != nullptr;
}

void flush_samples(CoreHost& host, bool enabled) {
    if (g_sample_buffer.empty()) return;
    if (enabled) host.on_audio(g_sample_buffer.data(), g_sample_buffer.size() / 2);
    g_sample_buffer.clear();
}

}  // namespace

Core::Core(CoreHost& host, CoreDirs dirs) : host_(host), dirs_(std::move(dirs)) {}

std::unique_ptr<Core> Core::load(const std::string& path, const CoreDirs& dirs, CoreHost& host,
                                 std::string& error) {
    if (g_active) {
        error = "another core is already loaded";
        return nullptr;
    }
    std::unique_ptr<Core> core(new Core(host, dirs));
    if (!core->library_.open(path, error)) return nullptr;

    auto api = std::make_unique<Api>();
    const DynamicLibrary& lib = core->library_;
    const bool ok =
        bind(lib, api->init, "retro_init", error) && bind(lib, api->deinit, "retro_deinit", error) &&
        bind(lib, api->api_version, "retro_api_version", error) &&
        bind(lib, api->get_system_info, "retro_get_system_info", error) &&
        bind(lib, api->get_system_av_info, "retro_get_system_av_info", error) &&
        bind(lib, api->set_environment, "retro_set_environment", error) &&
        bind(lib, api->set_video_refresh, "retro_set_video_refresh", error) &&
        bind(lib, api->set_audio_sample, "retro_set_audio_sample", error) &&
        bind(lib, api->set_audio_sample_batch, "retro_set_audio_sample_batch", error) &&
        bind(lib, api->set_input_poll, "retro_set_input_poll", error) &&
        bind(lib, api->set_input_state, "retro_set_input_state", error) &&
        bind(lib, api->set_controller_port_device, "retro_set_controller_port_device", error) &&
        bind(lib, api->reset, "retro_reset", error) && bind(lib, api->run, "retro_run", error) &&
        bind(lib, api->serialize_size, "retro_serialize_size", error) &&
        bind(lib, api->serialize, "retro_serialize", error) &&
        bind(lib, api->unserialize, "retro_unserialize", error) &&
        bind(lib, api->load_game, "retro_load_game", error) &&
        bind(lib, api->unload_game, "retro_unload_game", error) &&
        bind(lib, api->get_memory_data, "retro_get_memory_data", error) &&
        bind(lib, api->get_memory_size, "retro_get_memory_size", error);
    if (!ok) return nullptr;

    if (api->api_version() != RETRO_API_VERSION) {
        error = "core uses an incompatible libretro API version";
        return nullptr;
    }
    core->api_ = std::move(api);

    g_active = core.get();
    // Order matters: the environment comes first, then init, then the rest.
    core->api_->set_environment(&Core::env_cb);
    core->api_->init();
    core->initialized_ = true;
    core->api_->set_video_refresh(&Core::video_cb);
    core->api_->set_audio_sample(&Core::audio_sample_cb);
    core->api_->set_audio_sample_batch(&Core::audio_batch_cb);
    core->api_->set_input_poll(&Core::input_poll_cb);
    core->api_->set_input_state(&Core::input_state_cb);

    retro_system_info sys{};
    core->api_->get_system_info(&sys);
    core->info_.name = sys.library_name ? sys.library_name : "";
    core->info_.version = sys.library_version ? sys.library_version : "";
    core->info_.extensions = sys.valid_extensions ? sys.valid_extensions : "";
    core->info_.need_fullpath = sys.need_fullpath;
    KHEL_LOGI("loaded core %s %s", core->info_.name.c_str(), core->info_.version.c_str());
    return core;
}

Core::~Core() {
    if (api_) {
        if (game_loaded_) api_->unload_game();
        if (initialized_) api_->deinit();
    }
    g_sample_buffer.clear();
    if (g_active == this) g_active = nullptr;
    // library_ is a member, so the .so is closed after this body finishes.
}

void Core::set_option(const std::string& key, const std::string& value) {
    user_options_[key] = value;
    auto it = option_values_.find(key);
    if (it != option_values_.end() && it->second != value) {
        it->second = value;
        options_changed_ = true;
    }
}

std::string Core::option(const std::string& key) const {
    auto it = option_values_.find(key);
    return it == option_values_.end() ? std::string() : it->second;
}

bool Core::load_game(const std::string& path, std::vector<std::uint8_t> data, std::string& error) {
    game_path_ = path;
    game_data_ = std::move(data);
    retro_game_info game{};
    game.path = game_path_.c_str();
    if (!info_.need_fullpath) {
        game.data = game_data_.data();
        game.size = game_data_.size();
    }
    if (!api_->load_game(&game)) {
        error = "the core could not load this game";
        return false;
    }
    game_loaded_ = true;

    retro_system_av_info av{};
    api_->get_system_av_info(&av);
    av_.base_width = av.geometry.base_width;
    av_.base_height = av.geometry.base_height;
    av_.max_width = av.geometry.max_width;
    av_.max_height = av.geometry.max_height;
    av_.aspect = av.geometry.aspect_ratio;
    av_.fps = av.timing.fps > 0 ? av.timing.fps : 60.0;
    av_.sample_rate = av.timing.sample_rate > 0 ? av.timing.sample_rate : 44100.0;
    for (unsigned port = 0; port < 2; ++port) api_->set_controller_port_device(port, RETRO_DEVICE_JOYPAD);
    KHEL_LOGI("game: %ux%u, %.4f fps, %.0f Hz audio", av_.base_width, av_.base_height, av_.fps,
              av_.sample_rate);
    return true;
}

void Core::run() {
    api_->run();
    flush_samples(host_, audio_enabled_);
}

void Core::reset() { api_->reset(); }

std::size_t Core::state_size() const { return api_->serialize_size(); }

bool Core::save_state(std::vector<std::uint8_t>& out) const {
    const std::size_t size = api_->serialize_size();
    if (size == 0) return false;
    out.resize(size);
    return api_->serialize(out.data(), size);
}

bool Core::load_state(const std::vector<std::uint8_t>& state) {
    return !state.empty() && api_->unserialize(state.data(), state.size());
}

std::uint8_t* Core::save_ram(std::size_t& size) const {
    size = api_->get_memory_size(RETRO_MEMORY_SAVE_RAM);
    auto* data = static_cast<std::uint8_t*>(api_->get_memory_data(RETRO_MEMORY_SAVE_RAM));
    if (!data) size = 0;
    return size ? data : nullptr;
}

const std::uint8_t* Core::system_ram(std::size_t& size) const {
    size = api_->get_memory_size(RETRO_MEMORY_SYSTEM_RAM);
    const auto* data = static_cast<const std::uint8_t*>(api_->get_memory_data(RETRO_MEMORY_SYSTEM_RAM));
    if (!data) size = 0;
    return size ? data : nullptr;
}

void Core::set_controller(unsigned port, unsigned device) { api_->set_controller_port_device(port, device); }

void Core::register_options(const void* raw) {
    // Each entry: key = "fceumm_region", value = "Region; Auto|NTSC|PAL".
    // The first choice is the default.
    for (auto* v = static_cast<const retro_variable*>(raw); v && v->key; ++v) {
        std::string value;
        if (auto user = user_options_.find(v->key); user != user_options_.end()) {
            value = user->second;
        } else if (v->value) {
            const char* choices = std::strstr(v->value, "; ");
            if (choices) {
                choices += 2;
                const char* bar = std::strchr(choices, '|');
                value.assign(choices, bar ? static_cast<std::size_t>(bar - choices) : std::strlen(choices));
            }
        }
        option_values_[v->key] = value;
    }
}

bool Core::environment(unsigned cmd, void* data) {
    switch (cmd) {
        case RETRO_ENVIRONMENT_GET_CAN_DUPE:
            *static_cast<bool*>(data) = true;
            return true;
        case RETRO_ENVIRONMENT_GET_OVERSCAN:
            *static_cast<bool*>(data) = false;  // we crop nothing; screen modes handle sizing
            return true;
        case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: {
            const auto fmt = *static_cast<const retro_pixel_format*>(data);
            if (fmt > RETRO_PIXEL_FORMAT_RGB565) return false;
            pixel_format_ = static_cast<PixelFormat>(fmt);
            return true;
        }
        case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        case RETRO_ENVIRONMENT_GET_CORE_ASSETS_DIRECTORY:
            *static_cast<const char**>(data) = dirs_.system.c_str();
            return true;
        case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
            *static_cast<const char**>(data) = dirs_.save.c_str();
            return true;
        case RETRO_ENVIRONMENT_SET_VARIABLES:
            register_options(data);
            return true;
        case RETRO_ENVIRONMENT_GET_VARIABLE: {
            auto* var = static_cast<retro_variable*>(data);
            auto it = var->key ? option_values_.find(var->key) : option_values_.end();
            var->value = it == option_values_.end() ? nullptr : it->second.c_str();
            return var->value != nullptr;
        }
        case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
            *static_cast<bool*>(data) = options_changed_;
            options_changed_ = false;
            return true;
        case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
            *static_cast<unsigned*>(data) = 0;
            return true;
        case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
            static_cast<retro_log_callback*>(data)->log = &core_log;
            return true;
        case RETRO_ENVIRONMENT_GET_PERF_INTERFACE: {
            auto* perf = static_cast<retro_perf_callback*>(data);
            perf->get_time_usec = &perf_time_usec;
            perf->get_cpu_features = &perf_cpu_features;
            perf->get_perf_counter = &perf_counter;
            perf->perf_register = &perf_noop;
            perf->perf_start = &perf_noop;
            perf->perf_stop = &perf_noop;
            perf->perf_log = &perf_log;
            return true;
        }
        case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
            return true;
        case RETRO_ENVIRONMENT_GET_INPUT_DEVICE_CAPABILITIES:
            *static_cast<std::uint64_t*>(data) = 1u << RETRO_DEVICE_JOYPAD;
            return true;
        case RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE:
            *static_cast<int*>(data) = (video_enabled_ ? 1 : 0) | (audio_enabled_ ? 2 : 0);
            return true;
        case RETRO_ENVIRONMENT_GET_LANGUAGE:
            *static_cast<unsigned*>(data) = RETRO_LANGUAGE_ENGLISH;
            return true;
        case RETRO_ENVIRONMENT_SET_GEOMETRY: {
            const auto* g = static_cast<const retro_game_geometry*>(data);
            av_.base_width = g->base_width;
            av_.base_height = g->base_height;
            av_.aspect = g->aspect_ratio;
            host_.on_av_changed();
            return true;
        }
        case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO: {
            const auto* av = static_cast<const retro_system_av_info*>(data);
            av_.base_width = av->geometry.base_width;
            av_.base_height = av->geometry.base_height;
            av_.max_width = av->geometry.max_width;
            av_.max_height = av->geometry.max_height;
            av_.aspect = av->geometry.aspect_ratio;
            if (av->timing.fps > 0) av_.fps = av->timing.fps;
            if (av->timing.sample_rate > 0) av_.sample_rate = av->timing.sample_rate;
            host_.on_av_changed();
            return true;
        }
        case RETRO_ENVIRONMENT_SET_MESSAGE: {
            const auto* msg = static_cast<const retro_message*>(data);
            if (msg && msg->msg) KHEL_LOGI("core message: %s", msg->msg);
            return true;
        }
        case RETRO_ENVIRONMENT_SHUTDOWN:
            KHEL_LOGI("core asked to shut down");
            return true;
        // Accepted, nothing to do:
        case RETRO_ENVIRONMENT_SET_PERFORMANCE_LEVEL:
        case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
        case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
        case RETRO_ENVIRONMENT_SET_SUBSYSTEM_INFO:
        case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME:
        case RETRO_ENVIRONMENT_SET_MEMORY_MAPS:
            return true;
        default:
            return false;  // "not supported" — cores fall back on their own
    }
}

// ---- C callbacks -------------------------------------------------------------

bool Core::env_cb(unsigned cmd, void* data) { return g_active && g_active->environment(cmd, data); }

void Core::video_cb(const void* data, unsigned w, unsigned h, std::size_t pitch) {
    if (g_active && g_active->video_enabled_) g_active->host_.on_video(data, w, h, pitch);
}

void Core::audio_sample_cb(std::int16_t left, std::int16_t right) {
    g_sample_buffer.push_back(left);
    g_sample_buffer.push_back(right);
}

std::size_t Core::audio_batch_cb(const std::int16_t* data, std::size_t frames) {
    if (!g_active) return frames;
    flush_samples(g_active->host_, g_active->audio_enabled_);  // keep order if a core mixes both kinds
    if (g_active->audio_enabled_) g_active->host_.on_audio(data, frames);
    return frames;
}

void Core::input_poll_cb() {
    // Nothing to do: InputState is always current, and the Emulator reads it
    // just before calling retro_run.
}

std::int16_t Core::input_state_cb(unsigned port, unsigned device, unsigned /*index*/, unsigned id) {
    if (!g_active || (device & RETRO_DEVICE_MASK) != RETRO_DEVICE_JOYPAD) return 0;
    const std::uint32_t mask = g_active->host_.on_input_mask(port);
    if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return static_cast<std::int16_t>(mask & 0xFFFF);
    return id < 16 ? static_cast<std::int16_t>((mask >> id) & 1u) : 0;
}

}  // namespace khel
