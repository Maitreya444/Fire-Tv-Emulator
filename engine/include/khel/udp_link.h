// udp_link.h — a NetLink straight to the other device's address: at home, or
// between homes joined by a private network such as Tailscale.
#pragma once

#include "khel/net_link.h"

#include <array>
#include <memory>
#include <string>

namespace khel {

class UdpLink final : public NetLink {
public:
    // Waits for the other player on `port` (0: any free one). Returns nullptr
    // and fills `error` on failure, like join().
    static std::unique_ptr<UdpLink> host(std::uint16_t port, std::string& error);
    static std::unique_ptr<UdpLink> join(const std::string& address, std::uint16_t port, std::string& error);
    ~UdpLink() override;

    UdpLink(const UdpLink&) = delete;
    UdpLink& operator=(const UdpLink&) = delete;

    std::uint16_t port() const;  // the one used on this device

    void send(const std::uint8_t* data, std::size_t size) override;
    std::size_t receive(std::uint8_t* out, std::size_t capacity) override;
    void trust_sender() override { peer_ = sender_; }

private:
    explicit UdpLink(int socket) : socket_(socket) {}

    struct Address {
        alignas(8) std::array<unsigned char, 128> bytes{};  // a sockaddr_storage
        std::size_t size = 0;                               // 0: not known yet
    };

    int socket_;
    Address peer_;
    Address sender_;  // of the last packet received
};

}  // namespace khel
