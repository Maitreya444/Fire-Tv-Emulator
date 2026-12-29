#include "session.h"

#include "khel/log.h"

namespace khel::android {
namespace {

constexpr std::int64_t kHealthLogIntervalNs = 5'000'000'000;

}  // namespace

Session::Session(std::unique_ptr<Emulator> emulator) : emulator_(std::move(emulator)), audio_(*emulator_) {}

Session::~Session() {
    audio_.stop();
    const EmulatorStats s = emulator_->stats();
    KHEL_LOGI("closing: %llu frames, audio underruns %llu, overruns %llu",
              static_cast<unsigned long long>(s.frames_emulated), static_cast<unsigned long long>(s.audio_underruns),
              static_cast<unsigned long long>(s.audio_overruns));
}

void Session::log_audio_health(std::int64_t now_ns) {
    if (now_ns < next_health_log_ns_) return;
    next_health_log_ns_ = now_ns + kHealthLogIntervalNs;
    const EmulatorStats s = emulator_->stats();
    if (s.audio_underruns == logged_underruns_ && s.audio_overruns == logged_overruns_) return;
    KHEL_LOGW("audio: +%llu underruns, +%llu overruns (buffer %.0f%% full, last frame %.1f ms)",
              static_cast<unsigned long long>(s.audio_underruns - logged_underruns_),
              static_cast<unsigned long long>(s.audio_overruns - logged_overruns_),
              static_cast<double>(s.audio_fill) * 100.0, static_cast<double>(s.last_frame_ms));
    logged_underruns_ = s.audio_underruns;
    logged_overruns_ = s.audio_overruns;
}

void Session::surface_created() {
    renderer_.init();
    std::lock_guard<std::mutex> lock(screen_mutex_);
    renderer_.set_crisp(screen_.crisp);
}

void Session::surface_changed(int width, int height) { renderer_.resize(width, height); }

void Session::set_screen(const ScreenSettings& s) {
    std::lock_guard<std::mutex> lock(screen_mutex_);
    screen_ = s;
}

bool Session::open_online(OnlineRole role, std::uint64_t key, const IceServers& servers,
                          const std::string& friends_description, std::string& error) {
    stop_online();
    link_ = IceLink::open(servers, friends_description, error);
    if (!link_) return false;
    online_role_ = role;
    online_key_ = key;
    if (!friends_description.empty()) emulator_->start_online(role, key, link_);
    return true;
}

std::string Session::online_description() const { return link_ ? link_->description() : std::string(); }

bool Session::connect_online(const std::string& friends_description) {
    if (!link_ || !link_->connect(friends_description)) return false;
    emulator_->start_online(online_role_, online_key_, link_);
    return true;
}

void Session::stop_online() {
    emulator_->stop_online();  // first: it says goodbye over the link
    link_.reset();
}

void Session::run_unseen(std::int64_t frame_time_ns) {
    emulator_->run_display_frame(frame_time_ns);
    log_audio_health(frame_time_ns);
}

bool Session::draw_frame(std::int64_t frame_time_ns) {
    run_unseen(frame_time_ns);

    ViewportParams params;
    {
        std::lock_guard<std::mutex> lock(screen_mutex_);
        params.mode = screen_.mode;
        params.fit_percent = screen_.fit_percent;
        params.zoom_shift = screen_.zoom_shift;
        renderer_.set_crisp(screen_.crisp);
    }
    params.game_aspect = emulator_->av().display_aspect();
    params.screen_width = renderer_.width();
    params.screen_height = renderer_.height();
    const Rect viewport = compute_viewport(params);
    emulator_->with_frame([&](const FrameView& frame) { renderer_.draw(frame, viewport); });
    return timing_.frame_drawn(frame_time_ns);
}

}  // namespace khel::android
