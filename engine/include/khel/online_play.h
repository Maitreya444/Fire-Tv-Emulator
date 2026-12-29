// online_play.h — two players, each at their own TV, in one game.
//
// Both devices run the whole game themselves and only send each other their
// buttons. A frame runs when both players' buttons for it are known, so both
// games stay exactly the same. A button counts a few frames after it was
// pressed (the "delay"), on both sides: that is the time it needs to travel.
//
//   guest: Hello ─────────────→ host: same game? then sends its console's state
//   guest: loads it, StateAck → host: loads it too, and starts
//   both:  Input, once per frame, until one leaves
//
// Every Input packet repeats all buttons the other side hasn't confirmed, so a
// lost packet costs nothing: the next one brings everything.
//
// Every two seconds both compare a checksum of the console's memory. If the
// games ever differ, the host sends its state again.
//
// Game thread only. Nothing here waits: advance() says no if a frame can't run yet.
#pragma once

#include "khel/net_link.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace khel {

// The console, as online play sees it. Called from inside advance() and idle().
class OnlineConsole {
public:
    virtual ~OnlineConsole() = default;
    virtual bool save_console(std::vector<std::uint8_t>& out) = 0;
    virtual bool load_console(const std::vector<std::uint8_t>& state) = 0;
    virtual std::uint32_t console_checksum() = 0;  // 0: can't tell
};

enum class OnlineRole { Host, Guest };  // the host is player 1, and the game is theirs

enum class OnlinePhase {
    Connecting,  // no sign of the other player yet
    Starting,    // the host's game is on its way to the guest
    Playing,
    Ended,
};

// Why it ended. The numbers are sent, so they never change.
enum class OnlineEnd : std::uint8_t {
    None = 0,
    FriendLeft = 1,
    ConnectionLost = 2,
    DifferentGame = 3,     // not the same game file
    DifferentVersion = 4,  // of the app or its cores
    Failed = 5,            // the game can't be played online
};

struct OnlineConfig {
    OnlineRole role = OnlineRole::Host;
    std::uint64_t key = 0;  // both players have the same; other packets are ignored
    std::uint32_t game_crc = 0;
    std::string core;  // name and version
    double fps = 60.0;
};

struct OnlineStatus {
    OnlinePhase phase = OnlinePhase::Connecting;
    OnlineEnd end = OnlineEnd::None;
    float round_trip_ms = 0;
    int delay_frames = 0;
    bool waiting = false;        // for the other player's buttons
    bool friend_paused = false;
    std::uint64_t waits = 0;     // how often a frame came too late
    std::uint64_t checks = 0;    // how often both games were compared
    std::uint64_t repairs = 0;   // ... and were different
};

class OnlinePlay {
public:
    using Buttons = std::array<std::uint32_t, 2>;  // host, guest

    // `console` must outlive this object.
    OnlinePlay(OnlineConfig config, std::shared_ptr<NetLink> link, OnlineConsole& console);
    ~OnlinePlay();  // tells the other player

    OnlinePlay(const OnlinePlay&) = delete;
    OnlinePlay& operator=(const OnlinePlay&) = delete;

    // Before every frame the game should run. `mine`: the buttons pressed here.
    // True: run one frame with `buttons`. False: run nothing, try again later.
    bool advance(std::int64_t now_ns, std::uint32_t mine, Buttons& buttons);

    // Instead, when no frame should run now: keeps the connection alive.
    void idle(std::int64_t now_ns, bool paused);

    // Host: the game jumped (a loaded save, a restart), so send it again.
    void resync() { resync_wanted_ = config_.role == OnlineRole::Host; }

    OnlineRole role() const noexcept { return config_.role; }
    bool ended() const noexcept { return status_.phase == OnlinePhase::Ended; }
    const OnlineStatus& status() const noexcept { return status_; }

private:
    class Writer;
    class Reader;
    enum class Packet : std::uint8_t;
    struct Check {
        std::uint32_t frame = 0;  // 0: none yet
        std::uint32_t sum = 0;
    };

    // More than the frames that can be on their way: see kMostDelay.
    static constexpr std::uint32_t kRing = 128;
    using Ring = std::array<std::uint16_t, kRing>;

    void tick(std::int64_t now);
    void handle(std::int64_t now, const std::uint8_t* data, std::size_t size);
    void on_hello(std::int64_t now, Reader& in);
    void on_state(std::uint8_t epoch, Reader& in);
    void on_state_ack(Reader& in);
    void on_input(std::int64_t now, Reader& in);

    Writer packet(Packet type, std::int64_t now) const;
    void send(const Writer& packet);
    void send_hello(std::int64_t now);
    void send_refusal(std::int64_t now, OnlineEnd why);
    void send_state(std::int64_t now);
    void send_state_ack(std::int64_t now);
    void send_input(std::int64_t now);
    void send_bye(std::int64_t now);
    void send_setup(std::int64_t now);  // whatever connecting and starting need

    void begin_sync(std::int64_t now);
    void take_state();
    void start_playing();
    void end(OnlineEnd why);
    void note_round_trip(double ms);
    void note_wait(std::int64_t now);
    void need_delay(int frames);
    void try_less_delay(std::int64_t now);
    int delay_for_connection() const;
    void compare_checks();

    OnlineConfig config_;
    std::shared_ptr<NetLink> link_;
    OnlineConsole& console_;
    OnlineStatus status_;

    // Connection
    bool ticked_ = false;
    std::int64_t last_tick_ = 0;
    std::int64_t last_heard_ = 0;
    std::int64_t last_input_heard_ = 0;
    std::int64_t last_hello_ = 0;
    bool heard_ = false;              // echo_ is set
    std::uint32_t echo_ = 0;          // their clock, in the newest packet from them
    std::int64_t echo_heard_ = 0;     // our clock when it came
    double round_trip_ = 0, jitter_ = 0;  // both smoothed
    int round_trips_ = 0;             // measured so far

    // Sending the host's state. A new epoch for each time.
    std::uint8_t epoch_ = 0;
    bool resync_wanted_ = false;
    std::vector<std::uint8_t> state_;   // host: what was sent, to load it here too
    std::vector<std::uint8_t> packed_;  // zlib
    std::uint32_t state_size_ = 0, state_crc_ = 0;
    std::vector<std::int64_t> chunk_sent_;  // host: when; kArrived when confirmed
    std::vector<bool> chunk_here_;          // guest
    std::size_t chunks_left_ = 0;
    bool state_loaded_ = false;  // guest

    // How long buttons need: the most that either side needs.
    int delay_ = 0;
    int my_delay_ = 1, their_delay_ = 1;
    bool trying_less_ = false;
    std::int64_t period_ = 0, period_start_ = 0;  // for try_less_delay()
    int period_waits_ = 0;

    // Playing. Buttons for frame n are at n % kRing.
    std::uint32_t frame_ = 0;  // the next one to run
    Ring mine_{}, theirs_{};
    std::uint32_t mine_end_ = 0;    // buttons known for all frames before this one
    std::uint32_t theirs_end_ = 0;
    std::uint32_t confirmed_ = 0;   // of mine, by the other side
    bool paused_ = false;
    std::array<std::int64_t, 4> wait_times_{};
    std::size_t wait_count_ = 0;
    Check my_check_, their_check_;
    std::uint32_t compared_ = 0;
    int repairs_in_a_row_ = 0;
};

}  // namespace khel
