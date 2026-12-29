#include "khel/emulator.h"
#include "khel/ice_link.h"
#include "khel/libretro_ext.h"
#include "khel/online_play.h"
#include "khel/udp_link.h"
#include "test_harness.h"
#include "test_util.h"

#include <juice/juice.h>
#include <zlib.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <functional>
#include <random>
#include <thread>

using namespace khel;
using khel::test::TempDir;

namespace {

constexpr std::int64_t kMs = 1'000'000;
constexpr std::int64_t kTvFrame = 16'666'667;

using Packet = std::vector<std::uint8_t>;

// An internet connection that can be as bad as a test wants it to be.
struct Network {
    double delay_ms = 0;   // one way
    double jitter_ms = 0;  // up to this much more; enough of it changes the order
    double loss = 0;       // 0..1
    double twice = 0;      // how many arrive twice
    bool cut = false;

    std::int64_t now = 0;
    std::mt19937 random{7};
    struct Travelling {
        std::int64_t arrives;
        Packet bytes;
    };
    std::array<std::vector<Travelling>, 2> to;  // to the host, to the guest

    double chance() { return std::uniform_real_distribution<double>(0, 1)(random); }
    void send(std::size_t whom, Packet bytes) {
        const int copies = chance() < twice ? 2 : 1;
        for (int i = 0; i < copies; ++i) {
            if (cut || chance() < loss) continue;
            const double ms = delay_ms + jitter_ms * chance();
            to[whom].push_back({now + static_cast<std::int64_t>(ms * 1e6), bytes});
        }
    }
};

class NetworkLink final : public NetLink {
public:
    NetworkLink(Network& net, OnlineRole role) : net_(net), here_(role == OnlineRole::Host ? 0 : 1) {}
    void send(const std::uint8_t* data, std::size_t size) override { net_.send(1 - here_, Packet(data, data + size)); }
    std::size_t receive(std::uint8_t* out, std::size_t capacity) override {
        auto& waiting = net_.to[here_];
        const auto next = std::min_element(waiting.begin(), waiting.end(),
                                           [](const auto& a, const auto& b) { return a.arrives < b.arrives; });
        if (next == waiting.end() || next->arrives > net_.now) return 0;
        const std::size_t size = std::min(capacity, next->bytes.size());
        std::copy_n(next->bytes.begin(), size, out);
        waiting.erase(next);
        return size;
    }

private:
    Network& net_;
    std::size_t here_;
};

// A console whose memory depends on every button of every frame since it was turned on.
struct TinyConsole final : OnlineConsole {
    std::uint64_t memory = 1;
    std::size_t extra = 0;  // makes the state larger
    int saves = 0, loads = 0;
    bool can_load = true;

    void run(const OnlinePlay::Buttons& b) { memory = (memory * 31 + b[0]) * 31 + b[1]; }
    bool save_console(std::vector<std::uint8_t>& out) override {
        ++saves;
        std::mt19937 noise(1);  // can't be packed smaller
        out.resize(8 + extra);
        std::memcpy(out.data(), &memory, 8);
        std::generate(out.begin() + 8, out.end(), [&] { return static_cast<std::uint8_t>(noise()); });
        return true;
    }
    bool load_console(const std::vector<std::uint8_t>& state) override {
        if (!can_load) return false;
        ++loads;
        std::memcpy(&memory, state.data(), 8);
        return true;
    }
    std::uint32_t console_checksum() override { return static_cast<std::uint32_t>(memory ^ (memory >> 32)) | 1u; }
};

struct Player {
    TinyConsole console;
    std::unique_ptr<OnlinePlay> online;
    std::vector<OnlinePlay::Buttons> played;
    std::mt19937 fingers;
    std::uint32_t buttons = 0;
    std::int64_t next_frame = 0;
    std::int64_t frame_time = kTvFrame;
    bool paused = false;

    void tv_frame(std::int64_t now) {
        if (paused) return online->idle(now, true);
        if (fingers() % 5 == 0) buttons = fingers() & 0xFFFF;
        OnlinePlay::Buttons both{};
        if (!online->advance(now, buttons, both)) return;
        console.run(both);
        played.push_back(both);
    }
    const OnlineStatus& status() const { return online->status(); }
};

struct Game {
    Network net;
    Player host, guest;

    explicit Game(const std::function<void(OnlineConfig&)>& change_guest = {}) {
        OnlineConfig config;
        config.key = 42;
        config.game_crc = 0x1234;
        config.core = "Tiny 1.0";
        host.online = std::make_unique<OnlinePlay>(config, std::make_unique<NetworkLink>(net, config.role), host.console);
        config.role = OnlineRole::Guest;
        if (change_guest) change_guest(config);
        guest.online =
            std::make_unique<OnlinePlay>(config, std::make_unique<NetworkLink>(net, OnlineRole::Guest), guest.console);
        host.fingers.seed(1);
        guest.fingers.seed(2);
        guest.next_frame = 7 * kMs;  // two TVs never refresh at the same moment
    }

    void run(double seconds) {
        const std::int64_t end = net.now + static_cast<std::int64_t>(seconds * 1e9);
        while (true) {
            Player& next = host.next_frame <= guest.next_frame ? host : guest;
            if (next.next_frame > end) break;
            net.now = next.next_frame;
            next.next_frame += next.frame_time;
            if (next.online) next.tv_frame(net.now);
        }
        net.now = end;
    }

    bool same_buttons() const {
        const std::size_t both = std::min(host.played.size(), guest.played.size());
        return both > 0 && std::equal(host.played.begin(), host.played.begin() + static_cast<std::ptrdiff_t>(both),
                                      guest.played.begin());
    }
    // Most of the time that passed, and about as far as each other.
    bool both_got_to(std::size_t frames) const {
        return host.played.size() >= frames && guest.played.size() >= frames &&
               std::max(host.played.size(), guest.played.size()) - std::min(host.played.size(), guest.played.size()) <= 12;
    }
};

}  // namespace

TEST(online_both_players_have_the_same_game) {
    Game game;
    game.host.console.memory = 99;  // the host was playing already
    game.run(30);
    CHECK(game.host.status().phase == OnlinePhase::Playing);
    CHECK(game.guest.status().phase == OnlinePhase::Playing);
    CHECK(game.both_got_to(1750));
    CHECK(game.same_buttons());
    CHECK_EQ(game.guest.console.loads, 1);
    CHECK_EQ(game.host.console.loads, 1);  // see OnlinePlay::on_state_ack
    CHECK(game.host.status().checks >= 13);
    CHECK_EQ(game.host.status().repairs, std::uint64_t{0});
    // And both players' buttons are really in it.
    CHECK(std::any_of(game.host.played.begin(), game.host.played.end(), [](const auto& b) { return b[0] != 0; }));
    CHECK(std::any_of(game.host.played.begin(), game.host.played.end(), [](const auto& b) { return b[1] != 0; }));
}

TEST(online_delay_fits_the_distance) {
    const auto delay_at = [](double one_way_ms) {
        Game game;
        game.net.delay_ms = one_way_ms;
        game.net.jitter_ms = 3;
        game.run(60);
        CHECK(game.same_buttons());
        CHECK(game.both_got_to(3400));
        CHECK(game.host.status().waits + game.guest.status().waits <= 4);
        CHECK_EQ(game.host.status().delay_frames, game.guest.status().delay_frames);
        return game.host.status().delay_frames;
    };
    CHECK(delay_at(0) <= 2);
    CHECK(delay_at(30) >= 2);
    CHECK(delay_at(30) <= 4);
    CHECK(delay_at(75) >= 5);
    CHECK(delay_at(75) <= 7);
}

TEST(online_survives_a_bad_connection) {
    Game game;
    game.net.delay_ms = 40;
    game.net.jitter_ms = 40;  // more than two frames, so the order changes too
    game.net.loss = 0.1;
    game.net.twice = 0.1;
    game.run(60);
    CHECK(game.same_buttons());
    CHECK(game.both_got_to(3300));
    CHECK_EQ(game.host.status().repairs, std::uint64_t{0});
    CHECK(game.host.status().phase == OnlinePhase::Playing);
}

TEST(online_delay_grows_when_the_connection_gets_worse) {
    Game game;
    game.net.delay_ms = 10;
    game.run(20);
    const int before = game.host.status().delay_frames;
    game.net.delay_ms = 90;
    game.run(60);
    CHECK(game.host.status().delay_frames > before);
    CHECK(game.host.status().delay_frames >= 6);
    CHECK(game.host.status().delay_frames <= 9);
    const auto waits = game.host.status().waits + game.guest.status().waits;
    game.run(30);
    CHECK(game.host.status().waits + game.guest.status().waits - waits <= 2);  // smooth again
    CHECK(game.same_buttons());
}

TEST(online_delay_shrinks_when_the_connection_gets_better) {
    Game game;
    game.net.delay_ms = 90;
    game.run(20);
    CHECK(game.host.status().delay_frames >= 6);
    game.net.delay_ms = 10;
    game.run(300);
    CHECK(game.host.status().delay_frames <= 2);
    CHECK_EQ(game.host.status().delay_frames, game.guest.status().delay_frames);
    CHECK(game.host.status().waits + game.guest.status().waits <= 12);
    CHECK(game.same_buttons());
}

TEST(online_trying_a_shorter_delay_is_rare_when_it_does_not_work) {
    Game game;
    game.net.delay_ms = 25;
    game.net.loss = 0.08;  // needs more than the round trip alone
    game.run(120);
    const auto waits = game.host.status().waits + game.guest.status().waits;
    game.run(600);
    // At most one short trouble a minute.
    CHECK(game.host.status().waits + game.guest.status().waits - waits <= 100);
    CHECK(game.both_got_to(42'000));
    CHECK(game.same_buttons());
}

TEST(online_a_slow_tv_does_not_make_the_delay_long) {
    Game game;
    game.net.delay_ms = 10;
    game.guest.frame_time = 25 * kMs;  // 40 frames per second
    game.run(60);
    CHECK(game.host.status().delay_frames <= 5);
    CHECK(game.both_got_to(2300));
    CHECK(game.same_buttons());
}

TEST(online_two_tvs_of_different_speed) {
    Game game;
    game.net.delay_ms = 20;
    game.guest.frame_time = 16'683'350;  // 59.94 Hz
    game.run(120);
    CHECK(game.same_buttons());
    CHECK(game.both_got_to(7000));
    // The faster TV waits about once in 17 seconds. That mustn't raise the delay.
    CHECK(game.host.status().waits + game.guest.status().waits <= 12);
    CHECK(game.host.status().delay_frames <= 3);
}

TEST(online_sends_a_large_state_over_a_bad_connection) {
    Game game;
    game.host.console.memory = 5;
    game.host.console.extra = 300'000;
    game.net.delay_ms = 50;
    game.net.loss = 0.2;
    game.run(15);
    CHECK(game.guest.status().phase == OnlinePhase::Playing);
    CHECK(game.same_buttons());
    CHECK(game.both_got_to(500));
}

TEST(online_repairs_games_that_differ) {
    Game game;
    game.net.delay_ms = 30;
    game.run(5);
    game.guest.console.memory ^= 0x100;  // a cosmic ray
    game.run(10);
    CHECK_EQ(game.host.status().repairs, std::uint64_t{1});
    CHECK_EQ(game.guest.status().repairs, std::uint64_t{1});
    CHECK(game.host.status().phase == OnlinePhase::Playing);
    CHECK_EQ(game.guest.console.loads, 2);
    CHECK(game.host.status().checks >= 5);
}

TEST(online_gives_up_on_a_game_that_always_differs) {
    Game game;
    for (int i = 0; i < 60 && game.host.status().phase != OnlinePhase::Ended; ++i) {
        game.run(1);
        game.guest.console.memory += 2;
    }
    CHECK(game.host.status().end == OnlineEnd::Failed);
    CHECK(game.guest.status().end == OnlineEnd::Failed);
}

TEST(online_host_can_load_or_restart) {
    Game game;
    game.run(5);
    game.host.console.memory = 777;
    game.host.online->resync();
    game.guest.online->resync();  // not the guest's business
    game.run(5);
    CHECK_EQ(game.host.status().repairs, std::uint64_t{0});
    CHECK_EQ(game.guest.console.loads, 2);
    CHECK(game.host.status().checks >= 3);
    CHECK(game.host.status().phase == OnlinePhase::Playing);
}

TEST(online_needs_the_same_game_and_version) {
    Game other_game([](OnlineConfig& c) { c.game_crc = 1; });
    other_game.run(2);
    CHECK(other_game.guest.status().end == OnlineEnd::DifferentGame);
    CHECK(other_game.host.status().phase == OnlinePhase::Connecting);  // still waiting for the right one

    Game other_core([](OnlineConfig& c) { c.core = "Tiny 1.1"; });
    other_core.run(2);
    CHECK(other_core.guest.status().end == OnlineEnd::DifferentVersion);

    Game other_key([](OnlineConfig& c) { c.key = 43; });
    other_key.run(39);
    CHECK(other_key.guest.status().phase == OnlinePhase::Connecting);
    other_key.run(3);
    CHECK(other_key.guest.status().end == OnlineEnd::ConnectionLost);
    CHECK(other_key.host.status().phase == OnlinePhase::Connecting);
}

TEST(online_says_so_when_a_game_cannot_be_loaded) {
    Game game;
    game.guest.console.can_load = false;
    game.run(3);
    CHECK(game.guest.status().end == OnlineEnd::Failed);
    CHECK(game.host.status().end == OnlineEnd::Failed);
}

TEST(online_ends_when_a_player_leaves) {
    Game game;
    game.net.delay_ms = 20;
    game.run(3);
    game.guest.online.reset();
    game.run(1);
    CHECK(game.host.status().phase == OnlinePhase::Ended);
    CHECK(game.host.status().end == OnlineEnd::FriendLeft);
}

TEST(online_ends_when_the_connection_is_lost) {
    Game game;
    game.run(3);
    const auto frames = game.host.played.size();
    game.net.cut = true;
    game.run(5);
    CHECK(game.host.status().phase == OnlinePhase::Playing);
    CHECK(game.host.status().waiting);
    CHECK(game.host.played.size() <= frames + 3);
    game.net.cut = false;  // back in time
    game.run(5);
    CHECK(game.host.played.size() > frames + 250);
    CHECK(game.same_buttons());
    game.net.cut = true;
    game.run(11);
    CHECK(game.host.status().end == OnlineEnd::ConnectionLost);
    CHECK(game.guest.status().end == OnlineEnd::ConnectionLost);
}

TEST(online_guest_can_come_back) {
    Game game;
    game.run(4);
    // The guest's app crashes, so there is no goodbye.
    game.net.cut = true;
    game.guest.online.reset();
    game.guest.played.clear();
    game.run(3);
    game.net.cut = false;
    OnlineConfig config;
    config.role = OnlineRole::Guest;
    config.key = 42;
    config.game_crc = 0x1234;
    config.core = "Tiny 1.0";
    game.guest.online =
        std::make_unique<OnlinePlay>(config, std::make_unique<NetworkLink>(game.net, config.role), game.guest.console);
    game.run(6);
    CHECK(game.host.status().phase == OnlinePhase::Playing);
    CHECK(game.guest.status().phase == OnlinePhase::Playing);
    CHECK(game.guest.played.size() > 250);
    CHECK(game.guest.status().checks >= 1);
    CHECK_EQ(game.host.status().repairs, std::uint64_t{0});
}

TEST(online_pause) {
    Game game;
    game.net.delay_ms = 20;
    game.run(3);
    game.guest.paused = true;
    game.run(60);
    CHECK(game.host.status().phase == OnlinePhase::Playing);
    CHECK(game.host.status().friend_paused);
    CHECK(game.host.status().waiting);
    game.guest.paused = false;
    const auto frames = game.host.played.size();
    game.run(5);
    CHECK(!game.host.status().friend_paused);
    CHECK(game.host.played.size() > frames + 280);
    CHECK(game.same_buttons());
}

TEST(online_ignores_nonsense) {
    Game game;
    std::mt19937 random(3);
    // Real packets, cut short or with changed bytes, and pure noise.
    for (int round = 0; round < 200; ++round) {
        game.run(0.1);
        for (std::size_t whom : {std::size_t{0}, std::size_t{1}}) {
            for (int i = 0; i < 5; ++i) {
                Packet p;
                if (!game.net.to[whom].empty()) p = game.net.to[whom].back().bytes;
                if (i == 0 || p.empty()) p.assign(random() % 1300, 0);
                if (i < 3) for (auto& b : p) b = random() % (i == 0 ? 1 : 12) == 0 ? static_cast<std::uint8_t>(random()) : b;
                else p.resize(random() % (p.size() + 1));
                game.net.to[whom].push_back({game.net.now, p});
            }
        }
    }
    // What such packets do to the game doesn't matter here (a real key keeps strangers
    // out), only that nothing crashes: the address sanitizer watches.
    CHECK(true);
}

TEST(online_strangers_change_nothing) {
    Game game;
    game.run(2);
    std::mt19937 random(4);
    for (int round = 0; round < 100; ++round) {
        game.run(0.1);
        for (std::size_t whom : {std::size_t{0}, std::size_t{1}}) {
            Packet p(20 + random() % 100);
            for (auto& b : p) b = static_cast<std::uint8_t>(random());
            const std::uint8_t head[] = {0x4B, 0x4F, 1, static_cast<std::uint8_t>(1 + random() % 6)};
            std::copy(std::begin(head), std::end(head), p.begin());  // right, except for the key
            game.net.to[whom].push_back({game.net.now, p});
        }
    }
    CHECK(game.same_buttons());
    CHECK(game.both_got_to(680));
    CHECK_EQ(game.host.status().repairs, std::uint64_t{0});
}

// ---- with the emulator ---------------------------------------------------------------

namespace {

constexpr std::uint32_t kRight = 1u << RETRO_DEVICE_ID_JOYPAD_RIGHT;
constexpr std::uint32_t kStart = 1u << RETRO_DEVICE_ID_JOYPAD_START;

// Does what fake_core does, because only one core can be loaded at a time.
struct FakeCoreCopy final : OnlineConsole {
    struct {
        std::uint32_t frame = 0;
        std::int32_t x = 0;
        std::uint8_t sram[64] = {};
    } state;
    void run(const OnlinePlay::Buttons& b) {
        ++state.frame;
        if (b[0] & kRight) ++state.x;
        if (b[0] & kStart) ++state.sram[0];
    }
    bool save_console(std::vector<std::uint8_t>& out) override {
        out.resize(sizeof state);
        std::memcpy(out.data(), &state, sizeof state);
        return true;
    }
    bool load_console(const std::vector<std::uint8_t>& in) override {
        std::memcpy(&state, in.data(), sizeof state);
        return true;
    }
    std::uint32_t console_checksum() override {
        return static_cast<std::uint32_t>(::crc32(0, reinterpret_cast<const Bytef*>(&state), sizeof state));
    }
};

// The emulator here, and a friend at the other end.
struct EmulatorGame {
    TempDir dir;
    Network net;
    std::unique_ptr<Emulator> emu;
    FakeCoreCopy friend_console;
    std::unique_ptr<OnlinePlay> friend_online;
    std::uint32_t friend_buttons = 0;

    EmulatorGame() {
        khel::test::write_bytes(dir / "Test Game.nes", khel::test::fake_nes_rom());
        EmulatorConfig c;
        c.core_path = KHEL_FAKE_CORE;
        c.game_path = dir / "Test Game.nes";
        c.save_dir = dir / "saves";
        c.runahead = true;
        std::string error;
        emu = Emulator::open(c, error);
        CHECK(emu != nullptr);
    }
    void go_online(OnlineRole role) {
        emu->start_online(role, 42, std::make_unique<NetworkLink>(net, role));
        OnlineConfig config;
        config.role = role == OnlineRole::Host ? OnlineRole::Guest : OnlineRole::Host;
        config.key = 42;
        config.game_crc = 0x37954819;
        config.core = "Fake 1.0";
        friend_online = std::make_unique<OnlinePlay>(config, std::make_unique<NetworkLink>(net, config.role), friend_console);
    }
    void run(int tv_frames) {
        for (int i = 0; i < tv_frames; ++i) {
            net.now += kTvFrame;
            emu->run_display_frame(net.now);
            OnlinePlay::Buttons both{};
            if (friend_online && friend_online->advance(net.now, friend_buttons, both)) friend_console.run(both);
        }
    }
    std::uint16_t pixel(std::size_t index) const {
        std::uint16_t value = 0;
        emu->with_frame([&](const FrameView& f) {
            if (f.data) std::memcpy(&value, f.data + 2 * index, 2);
        });
        return value;
    }
};

}  // namespace

TEST(online_emulator_as_host) {
    EmulatorGame game;
    game.run(100);
    game.go_online(OnlineRole::Host);
    game.friend_buttons = kStart;
    // The host plays with the second controller, and is player 1 all the same.
    game.emu->input().set(1, kRight);
    game.run(400);
    CHECK(game.emu->online_status()->phase == OnlinePhase::Playing);
    CHECK(!game.emu->stats().runahead_on);
    CHECK_EQ(game.pixel(1), static_cast<std::uint16_t>(kRight));
    CHECK_EQ(game.pixel(2), static_cast<std::uint16_t>(kStart));
    CHECK(game.pixel(0) > 450);                    // went on from frame 100
    CHECK(game.friend_console.state.frame > 450);  // for both
    CHECK(game.friend_console.state.x > 300);
    CHECK(game.emu->online_status()->checks >= 2);
    CHECK_EQ(game.emu->online_status()->repairs, std::uint64_t{0});

    // A restart takes the friend along.
    game.emu->reset();
    game.run(100);
    CHECK(game.pixel(0) < 100);
    CHECK(game.friend_console.state.frame < 100);

    // Stopping it on purpose is the same as an end.
    game.emu->stop_online();
    CHECK(!game.emu->online_status().has_value());
    game.friend_online.reset();
    game.net.to = {};
    game.friend_buttons = kStart;
    game.go_online(OnlineRole::Host);
    game.run(100);
    CHECK(game.emu->online_status()->phase == OnlinePhase::Playing);

    // When the friend leaves, the host knows it even while paused, and then plays on, with both
    // controllers and run-ahead again.
    game.emu->set_paused(true);
    game.run(10);
    CHECK(game.emu->online_status()->phase == OnlinePhase::Playing);
    game.friend_online.reset();
    game.run(10);
    CHECK(game.emu->online_status()->end == OnlineEnd::FriendLeft);
    game.emu->set_paused(false);
    game.run(10);
    const auto frames = game.emu->stats().frames_emulated;
    game.run(50);
    CHECK_EQ(game.emu->stats().frames_emulated, frames + 50);
    CHECK_EQ(game.pixel(2), static_cast<std::uint16_t>(kRight));
    CHECK(game.emu->stats().runahead_on);
}

TEST(online_emulator_as_guest_keeps_its_own_saves) {
    EmulatorGame game;
    const auto saves = [&] {
        std::vector<std::pair<std::string, std::string>> all;
        for (const auto& f : test::fs::directory_iterator(game.dir / "saves")) {
            std::ifstream in(f.path(), std::ios::binary);
            all.emplace_back(f.path().filename().string(), std::string(std::istreambuf_iterator<char>(in), {}));
        }
        std::sort(all.begin(), all.end());
        return all;
    };
    game.emu->input().set(0, kStart);  // changes the in-game save
    game.run(200);
    game.emu->input().set(0, 0);
    CHECK(game.emu->save_slot(1, nullptr));
    game.go_online(OnlineRole::Guest);
    game.emu->flush();
    const auto before = saves();
    CHECK(before.size() >= 3);  // the in-game save, the auto save and slot 1

    game.friend_console.state.sram[0] = 200;
    game.friend_console.state.frame = 5000;
    game.friend_buttons = kStart;
    game.run(400);
    CHECK(game.emu->online_status()->phase == OnlinePhase::Playing);
    CHECK(game.pixel(0) > 5300);
    CHECK_EQ(game.pixel(1), static_cast<std::uint16_t>(kStart));
    CHECK(!game.emu->save_slot(1, nullptr));
    CHECK(!game.emu->load_slot(1, nullptr));
    game.emu->reset();
    game.emu->request_auto_save();
    game.emu->set_paused(true);
    game.run(10);
    CHECK(game.friend_online->status().friend_paused);
    game.emu->set_paused(false);
    game.run(10);
    CHECK(!game.friend_online->status().friend_paused);
    CHECK(game.pixel(0) > 5300);  // the restart did nothing

    game.friend_online.reset();
    game.run(5);
    const auto frames = game.emu->stats().frames_emulated;
    game.run(50);
    CHECK_EQ(game.emu->stats().frames_emulated, frames);  // stands still
    game.emu.reset();
    CHECK(saves() == before);
}

#ifndef _WIN32
TEST(online_udp_link_finds_its_way_back) {
    std::string error;
    const auto host = UdpLink::host(0, error);
    CHECK(host != nullptr);
    CHECK(host->port() != 0);
    const auto guest = UdpLink::join("127.0.0.1", host->port(), error);
    CHECK(guest != nullptr);
    const auto receive = [](UdpLink& link) {
        std::array<std::uint8_t, 100> buffer{};
        std::size_t size = 0;
        for (int i = 0; i < 200 && size == 0; ++i) {
            size = link.receive(buffer.data(), buffer.size());
            if (size == 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return std::string(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(size));
    };
    const auto send = [](UdpLink& link, const std::string& text) {
        link.send(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
    };
    send(*host, "nobody there yet");
    send(*guest, "hello");
    CHECK(receive(*host) == "hello");
    host->trust_sender();
    send(*host, "welcome");
    CHECK(receive(*guest) == "welcome");

    // A stranger's packet doesn't change where the host sends to.
    const auto stranger = UdpLink::join("127.0.0.1", host->port(), error);
    send(*stranger, "psst");
    CHECK(receive(*host) == "psst");
    send(*host, "still you");
    CHECK(receive(*guest) == "still you");
    CHECK(UdpLink::join("not an address", 1, error) == nullptr);
    CHECK(!error.empty());
}
#endif

// ---- between two homes ---------------------------------------------------------------

namespace {

std::string wait_for_description(const IceLink& link) {
    for (int i = 0; i < 1000; ++i) {
        const std::string text = link.description();
        if (!text.empty()) return text;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return {};
}

// Sends until something arrives at the other end, like the game does.
bool gets_through(IceLink& from, IceLink& to) {
    const std::uint8_t hello[] = {1, 2, 3};
    std::array<std::uint8_t, 100> buffer{};
    for (int i = 0; i < 1000; ++i) {
        from.send(hello, sizeof hello);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        if (to.receive(buffer.data(), buffer.size()) == sizeof hello) return buffer[2] == 3;
    }
    return false;
}

// Only the lines with addresses of this kind, and everything that isn't an address.
std::string only(const std::string& description, const std::string& kind) {
    std::string out;
    std::size_t at = 0;
    while (at < description.size()) {
        const std::size_t end = std::min(description.find('\n', at), description.size() - 1);
        const std::string line = description.substr(at, end + 1 - at);
        if (line.find("a=candidate") == std::string::npos || line.find("typ " + kind) != std::string::npos) out += line;
        at = end + 1;
    }
    return out;
}

}  // namespace

TEST(online_ice_link_connects) {
    std::string error;
    const auto host = IceLink::open({}, "", error);
    CHECK(host != nullptr);
    const std::string invitation = wait_for_description(*host);
    CHECK(!invitation.empty());
    const auto guest = IceLink::open({}, invitation, error);
    CHECK(guest != nullptr);
    const std::string answer = wait_for_description(*guest);
    CHECK(host->connect(answer));
    CHECK(gets_through(*host, *guest));
    CHECK(gets_through(*guest, *host));
    CHECK(!host->failed());
    CHECK(IceLink::open({}, "nonsense", error) == nullptr);
    CHECK(!error.empty());
}

#ifndef _WIN32  // UdpLink
TEST(online_ice_link_does_not_wait_long_for_a_server) {
    std::string error;
    const auto silent = UdpLink::host(0, error);
    CHECK(silent != nullptr);
    IceServers servers;
    servers.stun_host = "127.0.0.1";
    servers.stun_port = silent->port();
    const auto start = std::chrono::steady_clock::now();
    const auto link = IceLink::open(servers, "", error);
    CHECK(link != nullptr);
    CHECK(link->description().empty());
    CHECK(!wait_for_description(*link).empty());
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(8));
}
#endif

TEST(online_ice_link_connects_through_a_relay) {
    juice_server_credentials_t who{};
    who.username = "khel";
    who.password = "secret";
    juice_server_config_t config{};
    config.credentials = &who;
    config.credentials_count = 1;
    config.max_allocations = 10;
    config.realm = "khel";
    config.bind_address = "127.0.0.1";
    const std::unique_ptr<juice_server_t, decltype(&juice_server_destroy)> server(juice_server_create(&config),
                                                                                  &juice_server_destroy);
    CHECK(server != nullptr);
    IceServers servers;
    servers.relay_host = "127.0.0.1";
    servers.relay_port = juice_server_get_port(server.get());
    servers.relay_user = who.username;
    servers.relay_password = who.password;

    // As if neither could reach the other: each hears only of the other's relay.
    std::string error;
    const auto host = IceLink::open(servers, "", error);
    CHECK(host != nullptr);
    const std::string invitation = only(wait_for_description(*host), "relay");
    CHECK(invitation.find("typ relay") != std::string::npos);
    const auto guest = IceLink::open(servers, invitation, error);
    CHECK(guest != nullptr);
    CHECK(host->connect(only(wait_for_description(*guest), "relay")));
    CHECK(gets_through(*host, *guest));
    CHECK(gets_through(*guest, *host));
}
