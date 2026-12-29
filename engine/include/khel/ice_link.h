// ice_link.h — a NetLink between two homes, made with libjuice.
//
// Most homes can't be reached from outside. So each side first finds out its
// own addresses, with the help of a STUN server, and writes them in a short text:
// the description. Something else (our room server) brings each description to the
// other side. Then both try all addresses at once (ICE), and use the
// first pair that works. If none does, a relay in between passes everything on (TURN).
#pragma once

#include "khel/net_link.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct juice_agent;

namespace khel {

// Without any of them, only devices in the same home find each other.
struct IceServers {
    std::string stun_host;
    std::uint16_t stun_port = 0;
    std::string relay_host;
    std::uint16_t relay_port = 0;
    std::string relay_user;
    std::string relay_password;
};

// Any thread may call any of this.
class IceLink final : public NetLink {
public:
    // Starts looking for this device's addresses. The one who was invited knows the
    // other's description already. Returns nullptr and fills `error` on failure.
    static std::shared_ptr<IceLink> open(const IceServers& servers, const std::string& their_description,
                                         std::string& error);
    ~IceLink() override;

    IceLink(const IceLink&) = delete;
    IceLink& operator=(const IceLink&) = delete;

    std::string description() const;  // empty until it has what the other side needs: a few seconds at most
    bool connect(const std::string& their_description);

    void send(const std::uint8_t* data, std::size_t size) override;
    std::size_t receive(std::uint8_t* out, std::size_t capacity) override;
    bool failed() const override { return failed_; }

private:
    IceLink() = default;
    void log_way();

    juice_agent* agent_ = nullptr;
    std::chrono::steady_clock::time_point opened_;
    bool has_stun_ = false, has_relay_ = false;  // asked for
    std::atomic<bool> stun_answered_{false}, relay_answered_{false};
    std::atomic<bool> complete_{false};  // no more addresses will be found
    std::atomic<bool> connected_{false};
    std::atomic<bool> failed_{false};
    std::atomic<bool> logged_{false};
    std::mutex mutex_;
    std::deque<std::vector<std::uint8_t>> arrived_;
};

}  // namespace khel
