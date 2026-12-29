// net_link.h — the road to the other player: small packets, there and back.
//
// Like the internet itself it promises nothing: packets may get lost, arrive
// twice or in another order. OnlinePlay deals with that.
#pragma once

#include <cstddef>
#include <cstdint>

namespace khel {

class NetLink {
public:
    virtual ~NetLink() = default;

    virtual void send(const std::uint8_t* data, std::size_t size) = 0;

    // Never waits. Returns the size of the next packet, or 0 if none has arrived.
    virtual std::size_t receive(std::uint8_t* out, std::size_t capacity) = 0;

    // The packet received last really came from the other player, so that is
    // where to send. For links that don't know this beforehand.
    virtual void trust_sender() {}

    // True: there is no way to the other player, and there won't be one.
    virtual bool failed() const { return false; }
};

}  // namespace khel
