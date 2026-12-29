#include "khel/online_play.h"

#include "khel/log.h"

#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace khel {
namespace {

constexpr std::uint16_t kMagic = 0x4F4B;  // "KO"
constexpr std::uint8_t kProtocol = 1;     // raise it when packets change
constexpr std::size_t kMaxPacket = 1200;  // fits every internet connection
constexpr std::size_t kChunk = 1024;      // of the packed state, per packet
constexpr std::size_t kMaxState = 8u << 20;
constexpr std::uint16_t kNoEcho = 0xFFFF;
constexpr std::size_t kMostButtons = 64;  // frames in one packet

constexpr std::int64_t kMs = 1'000'000;
constexpr std::int64_t kHelloEvery = 100 * kMs;
constexpr std::int64_t kGiveUpPlaying = 10'000 * kMs;
constexpr std::int64_t kGiveUpConnecting = 40'000 * kMs;  // finding a way between two homes takes a while
constexpr std::int64_t kAway = 1'000 * kMs;       // no calls for this long: the app was away
constexpr std::int64_t kGuestGone = 2'000 * kMs;  // then a Hello means that the guest starts again
constexpr int kChunksPerTick = 8;
constexpr int kRoundTripsToStart = 20;

// The delay grows by a frame when frames come too late this often. A single one
// now and then is normal: no two TVs run at exactly the same speed, and the faster
// one has to wait for a frame every so often.
constexpr std::int64_t kManyWaitsWithin = 10'000 * kMs;
constexpr std::uint32_t kSettling = 60;  // frames at the start that don't count for this
constexpr int kMostDelay = 12;
// More than this above what the round trip needs doesn't help: then it isn't the
// connection that is slow, but the other TV.
constexpr int kMostExtraDelay = 3;
// After so long with only a few waits, a frame less may do. Twice as long each time it didn't.
constexpr std::int64_t kCalmPeriod = 30'000 * kMs;
constexpr std::int64_t kLongestCalmPeriod = 480'000 * kMs;
constexpr int kFewWaits = 3;

constexpr std::uint32_t kCheckEvery = 120;  // frames
constexpr int kMostRepairsInARow = 5;

constexpr std::int64_t kNotSent = std::numeric_limits<std::int64_t>::min();
constexpr std::int64_t kArrived = std::numeric_limits<std::int64_t>::max();

std::uint32_t crc(const void* data, std::size_t size) {
    return static_cast<std::uint32_t>(::crc32(0, static_cast<const Bytef*>(data), static_cast<uInt>(size)));
}

std::uint32_t clock_ms(std::int64_t now) { return static_cast<std::uint32_t>(now / kMs); }

std::size_t chunk_count(std::size_t size) { return (size + kChunk - 1) / kChunk; }

const char* name(OnlineEnd why) {
    switch (why) {
        case OnlineEnd::None: return "nothing";
        case OnlineEnd::FriendLeft: return "the other player left";
        case OnlineEnd::ConnectionLost: return "connection lost";
        case OnlineEnd::DifferentGame: return "different game files";
        case OnlineEnd::DifferentVersion: return "different versions";
        case OnlineEnd::Failed: return "this game can't be played online";
    }
    return "?";
}

}  // namespace

// ---- packets -----------------------------------------------------------------
//
// Numbers are little-endian. Every packet starts with a header:
//   magic 2, protocol 1, type 1, key 8       these four never change
//   epoch 1, clock 4, echo 4, echo held 2    for measuring the round trip

enum class OnlinePlay::Packet : std::uint8_t { Hello = 1, Refusal, State, StateAck, Input, Bye };

class OnlinePlay::Writer {
public:
    void u8(std::uint32_t v) { put(v, 1); }
    void u16(std::uint32_t v) { put(v, 2); }
    void u32(std::uint32_t v) { put(v, 4); }
    void u64(std::uint64_t v) { put(v, 8); }
    void bytes(const std::uint8_t* data, std::size_t size) {
        size = std::min(size, data_.size() - size_);
        std::copy_n(data, size, data_.begin() + static_cast<std::ptrdiff_t>(size_));
        size_ += size;
    }
    const std::uint8_t* data() const { return data_.data(); }
    std::size_t size() const { return size_; }

private:
    void put(std::uint64_t v, std::size_t count) {
        for (std::size_t i = 0; i < count && size_ < data_.size(); ++i, v >>= 8) {
            data_[size_++] = static_cast<std::uint8_t>(v);
        }
    }
    std::array<std::uint8_t, kMaxPacket> data_;
    std::size_t size_ = 0;
};

// Reading past the end gives zeros, and ok() is false from then on.
class OnlinePlay::Reader {
public:
    Reader(const std::uint8_t* data, std::size_t size) : data_(data), left_(size) {}
    std::uint8_t u8() { return static_cast<std::uint8_t>(take(1)); }
    std::uint16_t u16() { return static_cast<std::uint16_t>(take(2)); }
    std::uint32_t u32() { return static_cast<std::uint32_t>(take(4)); }
    std::uint64_t u64() { return take(8); }
    const std::uint8_t* rest() const { return data_; }
    std::size_t left() const { return left_; }
    bool ok() const { return ok_; }

private:
    std::uint64_t take(std::size_t count) {
        if (count > left_) {
            ok_ = false;
            left_ = 0;
            return 0;
        }
        std::uint64_t v = 0;
        for (std::size_t i = 0; i < count; ++i) v |= static_cast<std::uint64_t>(data_[i]) << (8 * i);
        data_ += count;
        left_ -= count;
        return v;
    }
    const std::uint8_t* data_;
    std::size_t left_;
    bool ok_ = true;
};

OnlinePlay::Writer OnlinePlay::packet(Packet type, std::int64_t now) const {
    Writer out;
    out.u16(kMagic);
    out.u8(kProtocol);
    out.u8(static_cast<std::uint8_t>(type));
    out.u64(config_.key);
    out.u8(epoch_);
    out.u32(clock_ms(now));
    out.u32(echo_);
    out.u16(heard_ ? static_cast<std::uint32_t>(std::min<std::int64_t>((now - echo_heard_) / kMs, kNoEcho - 1))
                   : kNoEcho);
    return out;
}

void OnlinePlay::send(const Writer& packet) { link_->send(packet.data(), packet.size()); }

void OnlinePlay::handle(std::int64_t now, const std::uint8_t* data, std::size_t size) {
    Reader in(data, size);
    if (in.u16() != kMagic) return;
    const std::uint8_t protocol = in.u8();
    const auto type = static_cast<Packet>(in.u8());
    if (in.u64() != config_.key || !in.ok()) return;

    link_->trust_sender();
    last_heard_ = now;
    const bool host = config_.role == OnlineRole::Host;
    if (protocol != kProtocol) {
        if (host && type == Packet::Hello) send_refusal(now, OnlineEnd::DifferentVersion);
        if (!host && type == Packet::Refusal) end(OnlineEnd::DifferentVersion);
        return;
    }

    const std::uint8_t epoch = in.u8();
    const std::uint32_t sent = in.u32();
    const std::uint32_t echo = in.u32();
    const std::uint16_t held = in.u16();
    if (!in.ok()) return;
    if (!heard_ || static_cast<std::int32_t>(sent - echo_) > 0) {
        heard_ = true;
        echo_ = sent;
        echo_heard_ = now;
        if (held != kNoEcho) note_round_trip(static_cast<double>(static_cast<std::int32_t>(clock_ms(now) - echo)) - held);
    }

    switch (type) {
        case Packet::Hello:
            if (host) on_hello(now, in);
            break;
        case Packet::Refusal:
            if (!host && status_.phase == OnlinePhase::Connecting) {
                end(in.u8() == static_cast<std::uint8_t>(OnlineEnd::DifferentGame) ? OnlineEnd::DifferentGame
                                                                                  : OnlineEnd::DifferentVersion);
            }
            break;
        case Packet::State:
            if (!host) on_state(epoch, in);
            break;
        case Packet::StateAck:
            if (host && epoch == epoch_) on_state_ack(in);
            break;
        case Packet::Input:
            if (epoch == epoch_) on_input(now, in);
            break;
        case Packet::Bye:
            if (status_.phase == OnlinePhase::Connecting) break;  // from an earlier try
            status_.phase = OnlinePhase::Ended;
            status_.end = in.u8() == static_cast<std::uint8_t>(OnlineEnd::Failed) ? OnlineEnd::Failed
                                                                                 : OnlineEnd::FriendLeft;
            KHEL_LOGI("online: ended, %s", name(status_.end));
            break;
    }
}

// ---- life ----------------------------------------------------------------------

OnlinePlay::OnlinePlay(OnlineConfig config, std::shared_ptr<NetLink> link, OnlineConsole& console)
    : config_(std::move(config)), link_(std::move(link)), console_(console) {}

OnlinePlay::~OnlinePlay() {
    if (!ended()) send_bye(last_tick_);
}

void OnlinePlay::tick(std::int64_t now) {
    if (!ticked_) last_heard_ = now;
    else if (now - last_tick_ > kAway) last_heard_ += now - last_tick_;  // not the connection's fault
    ticked_ = true;
    last_tick_ = now;

    std::array<std::uint8_t, kMaxPacket> buffer;
    for (int i = 0; i < 256 && !ended(); ++i) {  // never stuck here, however many come in
        const std::size_t size = link_->receive(buffer.data(), buffer.size());
        if (size == 0) break;
        handle(now, buffer.data(), size);
    }
    if (ended()) return;
    if (link_->failed()) return end(OnlineEnd::ConnectionLost);

    if (resync_wanted_) {
        resync_wanted_ = false;
        if (status_.phase != OnlinePhase::Connecting) begin_sync(now);
    }
    const bool connecting = status_.phase == OnlinePhase::Connecting;
    if (connecting && config_.role == OnlineRole::Host) return;  // waits as long as it takes
    if (now - last_heard_ > (connecting ? kGiveUpConnecting : kGiveUpPlaying)) end(OnlineEnd::ConnectionLost);
}

void OnlinePlay::end(OnlineEnd why) {
    if (ended()) return;
    status_.end = why;
    if (status_.phase != OnlinePhase::Connecting) send_bye(last_tick_);
    status_.phase = OnlinePhase::Ended;
    KHEL_LOGI("online: ended, %s", name(why));
}

void OnlinePlay::send_bye(std::int64_t now) {
    Writer out = packet(Packet::Bye, now);
    out.u8(static_cast<std::uint8_t>(status_.end == OnlineEnd::None ? OnlineEnd::FriendLeft : status_.end));
    for (int i = 0; i < 3; ++i) send(out);  // one of them should arrive
}

// ---- connecting ------------------------------------------------------------------

void OnlinePlay::send_setup(std::int64_t now) {
    const bool host = config_.role == OnlineRole::Host;
    if (status_.phase == OnlinePhase::Connecting && !host) send_hello(now);
    if (status_.phase == OnlinePhase::Starting) host ? send_state(now) : send_state_ack(now);
}

void OnlinePlay::send_hello(std::int64_t now) {
    if (last_hello_ != 0 && now - last_hello_ < kHelloEvery) return;
    last_hello_ = now;
    Writer out = packet(Packet::Hello, now);
    out.u32(config_.game_crc);
    out.u32(crc(config_.core.data(), config_.core.size()));
    send(out);
}

void OnlinePlay::on_hello(std::int64_t now, Reader& in) {
    const std::uint32_t game = in.u32();
    const std::uint32_t core = in.u32();
    if (!in.ok()) return;
    if (game != config_.game_crc) return send_refusal(now, OnlineEnd::DifferentGame);
    if (core != crc(config_.core.data(), config_.core.size())) return send_refusal(now, OnlineEnd::DifferentVersion);
    // Later ones come from a guest that started again, or were slow on their way.
    const bool begin = status_.phase == OnlinePhase::Connecting ||
                       (status_.phase == OnlinePhase::Starting && chunks_left_ < chunk_sent_.size()) ||
                       (status_.phase == OnlinePhase::Playing && now - last_input_heard_ > kGuestGone);
    if (begin) begin_sync(now);
}

void OnlinePlay::send_refusal(std::int64_t now, OnlineEnd why) {
    Writer out = packet(Packet::Refusal, now);
    out.u8(static_cast<std::uint8_t>(why));
    send(out);
}

// ---- the host's state --------------------------------------------------------------

void OnlinePlay::begin_sync(std::int64_t now) {
    state_.clear();
    if (!console_.save_console(state_) || state_.empty() || state_.size() > kMaxState) return end(OnlineEnd::Failed);
    uLongf packed_size = ::compressBound(static_cast<uLong>(state_.size()));
    packed_.resize(packed_size);
    if (::compress2(packed_.data(), &packed_size, state_.data(), static_cast<uLong>(state_.size()), 1) != Z_OK) {
        return end(OnlineEnd::Failed);
    }
    packed_.resize(packed_size);
    state_size_ = static_cast<std::uint32_t>(state_.size());
    state_crc_ = crc(state_.data(), state_.size());
    chunk_sent_.assign(chunk_count(packed_.size()), kNotSent);
    chunks_left_ = chunk_sent_.size();
    if (++epoch_ == 0) ++epoch_;  // 0 means none yet
    heard_ = false;               // maybe another device, with another clock
    last_heard_ = now;
    status_.phase = OnlinePhase::Starting;
    KHEL_LOGI("online: sending the game, %zu bytes", packed_.size());
}

void OnlinePlay::send_state(std::int64_t now) {
    const auto again = std::max<std::int64_t>(100 * kMs, static_cast<std::int64_t>(2.0 * round_trip_) * kMs);
    const auto send_chunk = [&](std::size_t i) {
        Writer out = packet(Packet::State, now);
        out.u32(state_size_);
        out.u32(state_crc_);
        out.u32(static_cast<std::uint32_t>(packed_.size()));
        out.u16(static_cast<std::uint32_t>(i));
        out.bytes(packed_.data() + i * kChunk, std::min(kChunk, packed_.size() - i * kChunk));
        send(out);
    };
    int sent = 0;
    for (std::size_t i = 0; i < chunk_sent_.size() && sent < kChunksPerTick; ++i) {
        std::int64_t& at = chunk_sent_[i];
        if (at == kArrived || (at != kNotSent && now - at < again)) continue;
        at = now;
        send_chunk(i);
        ++sent;
    }
    if (sent == 0) send_chunk(0);  // something to measure the round trip with
}

void OnlinePlay::on_state(std::uint8_t epoch, Reader& in) {
    const std::uint32_t size = in.u32();
    const std::uint32_t sum = in.u32();
    const std::uint32_t packed_size = in.u32();
    const std::size_t i = in.u16();
    if (!in.ok() || epoch == 0 || size == 0 || size > kMaxState || packed_size == 0 || packed_size > kMaxState) return;

    const bool newer = epoch_ == 0 || static_cast<std::int8_t>(epoch - epoch_) > 0;
    if (newer) {
        epoch_ = epoch;
        state_size_ = size;
        state_crc_ = sum;
        packed_.assign(packed_size, 0);
        chunk_here_.assign(chunk_count(packed_size), false);
        chunks_left_ = chunk_here_.size();
        state_loaded_ = false;
        status_.phase = OnlinePhase::Starting;
    } else if (epoch != epoch_ || status_.phase != OnlinePhase::Starting) {
        return;
    }
    if (size != state_size_ || sum != state_crc_ || packed_size != packed_.size() || i >= chunk_here_.size()) return;
    if (chunk_here_[i] || in.left() != std::min(kChunk, packed_.size() - i * kChunk)) return;
    std::copy_n(in.rest(), in.left(), packed_.begin() + static_cast<std::ptrdiff_t>(i * kChunk));
    chunk_here_[i] = true;
    if (--chunks_left_ == 0) take_state();
}

void OnlinePlay::take_state() {
    std::vector<std::uint8_t> state(state_size_);
    uLongf size = state_size_;
    const bool good = ::uncompress(state.data(), &size, packed_.data(), static_cast<uLong>(packed_.size())) == Z_OK &&
                      size == state_size_ && crc(state.data(), state.size()) == state_crc_;
    if (!good || !console_.load_console(state)) return end(OnlineEnd::Failed);
    state_loaded_ = true;
}

void OnlinePlay::send_state_ack(std::int64_t now) {
    const auto missing = std::find(chunk_here_.begin(), chunk_here_.end(), false);
    const auto next = static_cast<std::size_t>(missing - chunk_here_.begin());
    std::uint32_t after = 0;  // which of the 32 after `next` are here
    for (std::size_t bit = 0; bit < 32 && next + 1 + bit < chunk_here_.size(); ++bit) {
        if (chunk_here_[next + 1 + bit]) after |= 1u << bit;
    }
    Writer out = packet(Packet::StateAck, now);
    out.u16(static_cast<std::uint32_t>(next));
    out.u32(after);
    send(out);
}

void OnlinePlay::on_state_ack(Reader& in) {
    if (status_.phase != OnlinePhase::Starting) return;
    const std::size_t next = in.u16();
    const std::uint32_t after = in.u32();
    if (!in.ok()) return;
    const auto arrived = [&](std::size_t i) {
        if (i >= chunk_sent_.size() || chunk_sent_[i] == kArrived) return;
        chunk_sent_[i] = kArrived;
        --chunks_left_;
    };
    for (std::size_t i = 0; i < std::min(next, chunk_sent_.size()); ++i) arrived(i);
    for (std::size_t bit = 0; bit < 32; ++bit) {
        if (after & (1u << bit)) arrived(next + 1 + bit);
    }
    if (chunks_left_ > 0 || round_trips_ < kRoundTripsToStart) return;
    // Also here: a state may leave out small things, and both must miss the same ones.
    if (!console_.load_console(state_)) return end(OnlineEnd::Failed);
    start_playing();
}

void OnlinePlay::start_playing() {
    frame_ = mine_end_ = theirs_end_ = confirmed_ = 0;
    my_check_ = their_check_ = Check{};
    compared_ = 0;
    wait_count_ = 0;
    status_.waiting = false;
    last_input_heard_ = last_tick_;
    need_delay(std::max(my_delay_, delay_for_connection()));
    period_ = std::max(period_, kCalmPeriod);
    period_start_ = last_tick_;
    period_waits_ = 0;
    status_.phase = OnlinePhase::Playing;
    KHEL_LOGI("online: playing, round trip %.0f ms (+-%.0f), delay %d frames", round_trip_, jitter_, delay_);
}

// ---- playing -----------------------------------------------------------------------

bool OnlinePlay::advance(std::int64_t now, std::uint32_t mine, Buttons& buttons) {
    paused_ = false;
    tick(now);
    if (ended()) return false;
    if (status_.phase != OnlinePhase::Playing) {
        send_setup(now);
        return false;
    }

    while (mine_end_ <= frame_ + static_cast<std::uint32_t>(delay_)) {
        mine_[mine_end_++ % kRing] = static_cast<std::uint16_t>(mine);
    }
    const bool ready = frame_ < theirs_end_;
    if (ready && frame_ > 0 && frame_ % kCheckEvery == 0) {
        my_check_ = {frame_, console_.console_checksum()};
        compare_checks();
        if (status_.phase != OnlinePhase::Playing) return false;
    }
    send_input(now);  // before the frame runs, so it leaves as early as possible

    if (!ready) {
        note_wait(now);
        return false;
    }
    status_.waiting = false;
    try_less_delay(now);
    const std::uint32_t here = mine_[frame_ % kRing];
    const std::uint32_t there = theirs_[frame_ % kRing];
    buttons = config_.role == OnlineRole::Host ? Buttons{here, there} : Buttons{there, here};
    ++frame_;
    return true;
}

void OnlinePlay::idle(std::int64_t now, bool paused) {
    paused_ = paused;
    tick(now);
    if (ended()) return;
    if (status_.phase == OnlinePhase::Playing) send_input(now);
    else send_setup(now);
}

void OnlinePlay::send_input(std::int64_t now) {
    const std::uint32_t count = std::min<std::uint32_t>(mine_end_ - confirmed_, kMostButtons);
    Writer out = packet(Packet::Input, now);
    out.u32(theirs_end_);
    out.u8(static_cast<std::uint32_t>(my_delay_));
    out.u8(paused_ ? 1 : 0);
    out.u32(my_check_.frame);
    out.u32(my_check_.sum);
    out.u32(confirmed_);
    out.u8(count);
    for (std::uint32_t i = 0; i < count; ++i) out.u16(mine_[(confirmed_ + i) % kRing]);
    send(out);
}

void OnlinePlay::on_input(std::int64_t now, Reader& in) {
    const std::uint32_t confirmed = in.u32();
    const int delay = in.u8();
    const bool paused = (in.u8() & 1) != 0;
    const std::uint32_t check_frame = in.u32();
    const std::uint32_t check_sum = in.u32();
    const std::uint32_t first = in.u32();
    const std::uint32_t count = in.u8();
    if (!in.ok() || count > kMostButtons || in.left() < 2 * std::size_t{count}) return;

    // The host's first one is the guest's sign to start.
    if (status_.phase == OnlinePhase::Starting && config_.role == OnlineRole::Guest && state_loaded_) start_playing();
    if (status_.phase != OnlinePhase::Playing) return;

    last_input_heard_ = now;
    status_.friend_paused = paused;
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint16_t buttons = in.u16();
        if (first + i != theirs_end_ || theirs_end_ - frame_ >= kRing) continue;  // known already, or nonsense
        theirs_[theirs_end_++ % kRing] = buttons;
    }
    if (confirmed - confirmed_ <= mine_end_ - confirmed_) confirmed_ = confirmed;  // not from an older packet
    their_delay_ = delay;
    need_delay(my_delay_);
    if (check_frame != 0) {
        their_check_ = {check_frame, check_sum};
        compare_checks();
    }
}

void OnlinePlay::compare_checks() {
    if (my_check_.frame != their_check_.frame || my_check_.frame == compared_) return;
    compared_ = my_check_.frame;
    if (my_check_.sum == 0 || their_check_.sum == 0) return;
    ++status_.checks;
    if (my_check_.sum == their_check_.sum) {
        repairs_in_a_row_ = 0;
        return;
    }
    ++status_.repairs;
    KHEL_LOGW("online: the games differ at frame %u", compared_);
    if (++repairs_in_a_row_ > kMostRepairsInARow) return end(OnlineEnd::Failed);
    if (config_.role == OnlineRole::Host) begin_sync(last_tick_);
}

// ---- how long buttons need ------------------------------------------------------------

void OnlinePlay::note_round_trip(double ms) {
    ms = std::clamp(ms, 0.0, 5000.0);
    if (round_trips_++ == 0) {
        round_trip_ = ms;
        jitter_ = 4.0;
    } else {
        jitter_ += (std::abs(ms - round_trip_) - jitter_) / 16.0;
        round_trip_ += (ms - round_trip_) / 16.0;
    }
    status_.round_trip_ms = static_cast<float>(round_trip_);
}

int OnlinePlay::delay_for_connection() const {
    // Both players hide half of the round trip, so each needs half of it.
    const double frame_ms = 1000.0 / config_.fps;
    const double frames = std::ceil((round_trip_ + 2.0 * jitter_) / (2.0 * frame_ms));
    return static_cast<int>(std::clamp(frames, 1.0, static_cast<double>(kMostDelay)));
}

// If frames come too late here, the other player's buttons need a longer delay. So each
// side says with every packet what it needs, and both use the longer one.
void OnlinePlay::need_delay(int frames) {
    my_delay_ = std::clamp(frames, 1, kMostDelay);
    delay_ = std::min(std::max(my_delay_, their_delay_), kMostDelay);
    status_.delay_frames = delay_;
}

// Up at once, but down only slowly: a delay that changes all the time is worse to play
// with than a long one.
void OnlinePlay::try_less_delay(std::int64_t now) {
    if (now - period_start_ < period_) return;
    const bool calm = period_waits_ <= kFewWaits;
    period_start_ = now;
    period_waits_ = 0;
    if (!calm) return;
    trying_less_ = my_delay_ > delay_for_connection();
    if (trying_less_) need_delay(my_delay_ - 1);
}

void OnlinePlay::note_wait(std::int64_t now) {
    if (status_.waiting) return;
    status_.waiting = true;
    if (status_.friend_paused || frame_ < kSettling) return;
    ++status_.waits;
    ++period_waits_;
    const std::size_t oldest = wait_count_++ % wait_times_.size();
    const std::int64_t before = wait_times_[oldest];
    wait_times_[oldest] = now;
    if (wait_count_ <= wait_times_.size() || now - before > kManyWaitsWithin) return;
    wait_count_ = 0;
    const int enough = delay_for_connection();
    if (delay_ >= std::min(enough + kMostExtraDelay, kMostDelay)) return;
    if (trying_less_) period_ = std::min(period_ * 2, kLongestCalmPeriod);
    trying_less_ = false;
    period_start_ = now;
    period_waits_ = 0;
    need_delay(std::max(delay_ + 1, enough));
    KHEL_LOGI("online: slow connection, delay now %d frames (round trip %.0f ms)", delay_, round_trip_);
}

}  // namespace khel
