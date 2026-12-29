// desktop_runner — runs a real libretro core on your PC, no window, and saves
// the last frame as a .ppm picture. Week 3 of the study plan, and a quick way
// to check a core and a game work before trying them on the Fire TV Stick.
//
//   desktop_runner <core.so> <game> [frames] [out.ppm]
//
// Example (core built for Linux/WSL, e.g. from cores/fceumm with `make`):
//   desktop_runner cores/fceumm/fceumm_libretro.so "Games/Moon Courier.nes" 600 shot.ppm
//
// It can also be a player in an online game, which presses buttons like someone
// who doesn't know the game. Start it twice, or once against a TV:
//   desktop_runner <core.so> <game> [frames] [out.ppm] --host 5600
//   desktop_runner <core.so> <game> [frames] [out.ppm] --join 192.168.1.20 5600
//
// Or against a TV anywhere, through the room server: see friend.sh. Then the descriptions of
// ice_link.h travel as files, host.txt and guest.txt in this folder:
//   desktop_runner <core.so> <game> [frames] [out.ppm] --invite <folder> --key <hex> --stun <host> <port>
//   desktop_runner <core.so> <game> [frames] [out.ppm] --accept <folder> --key <hex> --stun <host> <port>
//
//   --far <ms>    pretend that packets need this much longer to get here
//   --loss <%>    ... and that this many get lost
//   --fps <n>     the speed of this "TV", 60 if not given

#include "khel/emulator.h"
#include "khel/ice_link.h"
#include "khel/libretro_ext.h"
#include "khel/log.h"
#include "khel/udp_link.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

struct Arguments {
    std::string core, game;
    int frames = 600;
    std::string picture = "frame.ppm";
    std::optional<khel::OnlineRole> online;
    std::string address;
    std::uint16_t port = 0;
    std::string folder;  // set: meet the other player through files in it
    std::uint64_t key = 0x6B68656C;
    khel::IceServers servers;
    double far_ms = 0;
    double loss = 0;
    double fps = 60;
};

std::optional<Arguments> read_arguments(int argc, char** argv) {
    Arguments a;
    std::vector<std::string> plain;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const auto next = [&] { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
        const auto number = [&] { return std::atof(next().c_str()); };
        if (arg == "--host") {
            a.online = khel::OnlineRole::Host;
            a.port = static_cast<std::uint16_t>(number());
        } else if (arg == "--join") {
            a.online = khel::OnlineRole::Guest;
            a.address = next();
            a.port = static_cast<std::uint16_t>(number());
        } else if (arg == "--invite" || arg == "--accept") {
            a.online = arg == "--invite" ? khel::OnlineRole::Host : khel::OnlineRole::Guest;
            a.folder = next();
        } else if (arg == "--key") {
            a.key = std::strtoull(next().c_str(), nullptr, 16);
        } else if (arg == "--stun") {
            a.servers.stun_host = next();
            a.servers.stun_port = static_cast<std::uint16_t>(number());
        } else if (arg == "--far") {
            a.far_ms = number();
        } else if (arg == "--loss") {
            a.loss = number() / 100;
        } else if (arg == "--fps") {
            a.fps = std::max(1.0, number());
        } else {
            plain.push_back(arg);
        }
    }
    if (plain.size() < 2) return std::nullopt;
    a.core = plain[0];
    a.game = plain[1];
    if (plain.size() > 2) a.frames = std::atoi(plain[2].c_str());
    if (plain.size() > 3) a.picture = plain[3];
    return a;
}

// Makes a nearby player seem far away.
class FarLink final : public khel::NetLink {
public:
    FarLink(std::shared_ptr<khel::NetLink> near, double ms, double loss)
        : near_(std::move(near)), delay_(static_cast<std::int64_t>(ms * 1000)), loss_(loss) {}

    void send(const std::uint8_t* data, std::size_t size) override { near_->send(data, size); }
    std::size_t receive(std::uint8_t* out, std::size_t capacity) override {
        const auto now = Clock::now();
        std::vector<std::uint8_t> packet(2048);
        while (const std::size_t size = near_->receive(packet.data(), packet.size())) {
            near_->trust_sender();  // both are on this desk
            if (std::bernoulli_distribution(loss_)(random_)) continue;
            waiting_.push_back({now + delay_, {packet.begin(), packet.begin() + static_cast<std::ptrdiff_t>(size)}});
        }
        if (waiting_.empty() || waiting_.front().arrives > now) return 0;
        const std::size_t size = std::min(capacity, waiting_.front().bytes.size());
        std::copy_n(waiting_.front().bytes.begin(), size, out);
        waiting_.pop_front();
        return size;
    }

private:
    struct Waiting {
        Clock::time_point arrives;
        std::vector<std::uint8_t> bytes;
    };
    std::shared_ptr<khel::NetLink> near_;
    std::chrono::microseconds delay_;
    double loss_;
    std::mt19937 random_{std::random_device{}()};
    std::deque<Waiting> waiting_;
};

// Chooses two players in the menu, then runs to the right, jumps and shoots.
class Fingers {
public:
    explicit Fingers(bool host) : host_(host), random_(host ? 1u : 2u) {}
    std::uint32_t press(int frame) {
        const auto button = [](unsigned id) { return 1u << id; };
        if (frame < 600) {
            if (!host_) return 0;
            if (frame > 300 && frame < 306) return button(RETRO_DEVICE_ID_JOYPAD_SELECT);
            return frame > 360 && frame % 60 < 6 ? button(RETRO_DEVICE_ID_JOYPAD_START) : 0;
        }
        if (frame % 8 == 0) {
            const unsigned way = random_() % 10;
            held_ = button(way < 7   ? RETRO_DEVICE_ID_JOYPAD_RIGHT
                           : way < 8 ? RETRO_DEVICE_ID_JOYPAD_LEFT
                           : way < 9 ? RETRO_DEVICE_ID_JOYPAD_UP
                                     : RETRO_DEVICE_ID_JOYPAD_DOWN);
            if (random_() % 3 == 0) held_ |= button(RETRO_DEVICE_ID_JOYPAD_A);
            if (random_() % 2 == 0) held_ |= button(RETRO_DEVICE_ID_JOYPAD_B);
        }
        return held_;
    }

private:
    bool host_;
    std::mt19937 random_;
    std::uint32_t held_ = 0;
};

const char* name(khel::OnlinePhase phase) {
    switch (phase) {
        case khel::OnlinePhase::Connecting: return "connecting";
        case khel::OnlinePhase::Starting: return "starting";
        case khel::OnlinePhase::Playing: return "playing";
        case khel::OnlinePhase::Ended: return "ended";
    }
    return "?";
}

// Waits up to ten minutes for a file that somebody else writes.
std::string wait_for_file(const std::filesystem::path& path) {
    for (int i = 0; i < 6000; ++i) {
        if (std::filesystem::exists(path)) {
            std::ifstream in(path, std::ios::binary);
            return {std::istreambuf_iterator<char>(in), {}};
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return {};
}

// Under another name first, so nobody reads half of it.
void write_file(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::path unfinished = path;
    unfinished += ".part";
    std::ofstream(unfinished, std::ios::binary) << text;
    std::filesystem::rename(unfinished, path);
}

std::shared_ptr<khel::NetLink> meet(const Arguments& a, std::string& error) {
    const std::filesystem::path folder = a.folder;
    const bool host = *a.online == khel::OnlineRole::Host;
    auto link = khel::IceLink::open(a.servers, host ? "" : wait_for_file(folder / "host.txt"), error);
    if (!link) return nullptr;
    std::string mine;
    while ((mine = link->description()).empty()) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    write_file(folder / (host ? "host.txt" : "guest.txt"), mine);
    if (host && !link->connect(wait_for_file(folder / "guest.txt"))) {
        error = "nobody came";
        return nullptr;
    }
    return link;
}

std::shared_ptr<khel::NetLink> open_link(const Arguments& a, std::string& error) {
    if (!a.folder.empty()) return meet(a, error);
    if (*a.online == khel::OnlineRole::Host) return khel::UdpLink::host(a.port, error);
    return khel::UdpLink::join(a.address, a.port, error);
}

// Plays in real time until `frames` have run online. False: it ended too early.
bool play_online(khel::Emulator& emu, const Arguments& a) {
    std::string error;
    std::shared_ptr<khel::NetLink> link = open_link(a, error);
    if (!link) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return false;
    }
    if (a.far_ms > 0 || a.loss > 0) link = std::make_shared<FarLink>(std::move(link), a.far_ms, a.loss);
    emu.start_online(*a.online, a.key, std::move(link));

    Fingers fingers(*a.online == khel::OnlineRole::Host);
    const auto frame_time = std::chrono::nanoseconds(static_cast<std::int64_t>(1e9 / a.fps));
    auto next = Clock::now();
    int played = 0, ticks = 0, still = 0, longest_still = 0;
    while (played < a.frames) {
        std::this_thread::sleep_until(next += frame_time);
        const auto before = emu.stats().frames_emulated;
        emu.input().set(0, fingers.press(played));
        emu.run_display_frame(std::chrono::duration_cast<std::chrono::nanoseconds>(next.time_since_epoch()).count());
        const auto status = *emu.online_status();
        if (status.phase == khel::OnlinePhase::Ended) break;
        if (status.phase != khel::OnlinePhase::Playing) continue;
        const auto ran = static_cast<int>(emu.stats().frames_emulated - before);
        played += ran;
        ++ticks;
        still = ran > 0 ? 0 : still + 1;
        longest_still = std::max(longest_still, still);
    }
    const auto s = *emu.online_status();
    std::printf("online: %s (%d), %d frames in %d TV frames, round trip %.0f ms, delay %d frames, "
                "%llu waits (longest %d frames), %llu checks, %llu repairs\n",
                name(s.phase), static_cast<int>(s.end), played, ticks, static_cast<double>(s.round_trip_ms),
                s.delay_frames, static_cast<unsigned long long>(s.waits), longest_still,
                static_cast<unsigned long long>(s.checks), static_cast<unsigned long long>(s.repairs));
    return played >= a.frames;
}

bool save_picture(const khel::Emulator& emu, const std::string& path) {
    bool saved = false;
    emu.with_frame([&](const khel::FrameView& f) {
        if (!f.data) return;
        std::ofstream out(path, std::ios::binary);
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
    return saved;
}

}  // namespace

int main(int argc, char** argv) {
    const auto arguments = read_arguments(argc, argv);
    if (!arguments) {
        std::fprintf(stderr, "usage: %s <core> <game> [frames=600] [out.ppm] [--host port | --join address port]\n",
                     argv[0]);
        return 2;
    }
    // Two players on one PC mustn't share their saves.
    const bool guest = arguments->online == khel::OnlineRole::Guest;
    const auto base = std::filesystem::temp_directory_path() / (guest ? "khel_runner_guest" : "khel_runner");

    khel::EmulatorConfig config;
    config.core_path = arguments->core;
    config.game_path = arguments->game;
    config.system_dir = (base / "system").string();
    config.save_dir = (base / "saves").string();
    config.cache_dir = (base / "cache").string();
    config.display_fps = arguments->fps;

    std::string error;
    auto emu = khel::Emulator::open(config, error);
    if (!emu) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    bool good = true;
    if (arguments->online) {
        good = play_online(*emu, *arguments);
    } else {
        std::int64_t clock = 0;
        for (int i = 0; i < arguments->frames; ++i) emu->run_display_frame(clock += 16'666'667);
    }

    const bool saved = save_picture(*emu, arguments->picture);
    const auto s = emu->stats();
    std::printf("%s %s, game %s: %llu frames, last frame took %.2f ms, %s\n", emu->core_info().name.c_str(),
                emu->core_info().version.c_str(), emu->game_id().c_str(),
                static_cast<unsigned long long>(s.frames_emulated),
                static_cast<double>(s.last_frame_ms), saved ? ("saved " + arguments->picture).c_str() : "no picture");
    return good ? 0 : 1;
}
