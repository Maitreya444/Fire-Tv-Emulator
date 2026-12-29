#include "khel/udp_link.h"

#include <cstring>

#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace khel {

#ifdef _WIN32  // the engine runs on Windows only for tests, so far without this

std::unique_ptr<UdpLink> UdpLink::host(std::uint16_t, std::string& error) {
    error = "online play doesn't work on Windows yet";
    return nullptr;
}
std::unique_ptr<UdpLink> UdpLink::join(const std::string&, std::uint16_t port, std::string& error) {
    return host(port, error);
}
UdpLink::~UdpLink() = default;
std::uint16_t UdpLink::port() const { return 0; }
void UdpLink::send(const std::uint8_t*, std::size_t) {}
std::size_t UdpLink::receive(std::uint8_t*, std::size_t) { return 0; }

#else

namespace {

constexpr int kUrgent = 46 << 2;  // "expedited forwarding", the class for calls

int open_socket(int family, std::string& error) {
    const int s = ::socket(family, SOCK_DGRAM | SOCK_CLOEXEC, IPPROTO_UDP);
    if (s < 0 || ::fcntl(s, F_SETFL, O_NONBLOCK) != 0) {
        error = std::string("no network: ") + std::strerror(errno);
        if (s >= 0) ::close(s);
        return -1;
    }
    // Asks Wi-Fi to send these before downloads and video. It may say no.
    if (family == AF_INET6) {
        ::setsockopt(s, IPPROTO_IPV6, IPV6_TCLASS, &kUrgent, sizeof kUrgent);
        const int no = 0;  // take IPv4 as well
        ::setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, &no, sizeof no);
    } else {
        ::setsockopt(s, IPPROTO_IP, IP_TOS, &kUrgent, sizeof kUrgent);
    }
    return s;
}

}  // namespace

std::unique_ptr<UdpLink> UdpLink::host(std::uint16_t port, std::string& error) {
    for (const int family : {AF_INET6, AF_INET}) {  // some devices have no IPv6
        const int s = open_socket(family, error);
        if (s < 0) continue;
        std::unique_ptr<UdpLink> link(new UdpLink(s));  // closes s if this fails
        sockaddr_in6 v6{};
        v6.sin6_family = AF_INET6;
        v6.sin6_port = htons(port);
        sockaddr_in v4{};
        v4.sin_family = AF_INET;
        v4.sin_port = htons(port);
        const int bound = family == AF_INET6 ? ::bind(s, reinterpret_cast<const sockaddr*>(&v6), sizeof v6)
                                             : ::bind(s, reinterpret_cast<const sockaddr*>(&v4), sizeof v4);
        if (bound == 0) return link;
        error = std::string("can't use this port: ") + std::strerror(errno);
    }
    return nullptr;
}

std::unique_ptr<UdpLink> UdpLink::join(const std::string& address, std::uint16_t port, std::string& error) {
    addrinfo hints{};
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* found = nullptr;
    const int why = ::getaddrinfo(address.c_str(), std::to_string(port).c_str(), &hints, &found);
    if (why != 0 || !found) {
        error = "can't find " + address + ": " + ::gai_strerror(why);
        return nullptr;
    }
    const std::unique_ptr<addrinfo, decltype(&::freeaddrinfo)> owner(found, &::freeaddrinfo);
    const int s = open_socket(found->ai_family, error);
    if (s < 0) return nullptr;
    std::unique_ptr<UdpLink> link(new UdpLink(s));
    static_assert(sizeof link->peer_.bytes >= sizeof(sockaddr_storage));
    link->peer_.size = static_cast<std::size_t>(found->ai_addrlen);
    std::memcpy(link->peer_.bytes.data(), found->ai_addr, link->peer_.size);
    return link;
}

UdpLink::~UdpLink() { ::close(socket_); }

std::uint16_t UdpLink::port() const {
    sockaddr_storage own{};
    socklen_t size = sizeof own;
    if (::getsockname(socket_, reinterpret_cast<sockaddr*>(&own), &size) != 0) return 0;
    return ntohs(own.ss_family == AF_INET6 ? reinterpret_cast<const sockaddr_in6&>(own).sin6_port
                                           : reinterpret_cast<const sockaddr_in&>(own).sin_port);
}

void UdpLink::send(const std::uint8_t* data, std::size_t size) {
    if (peer_.size == 0) return;
    // An error here is a lost packet, and those happen anyway.
    (void)::sendto(socket_, data, size, MSG_NOSIGNAL, reinterpret_cast<const sockaddr*>(peer_.bytes.data()),
                   static_cast<socklen_t>(peer_.size));
}

std::size_t UdpLink::receive(std::uint8_t* out, std::size_t capacity) {
    socklen_t size = static_cast<socklen_t>(sender_.bytes.size());
    const ssize_t got =
        ::recvfrom(socket_, out, capacity, 0, reinterpret_cast<sockaddr*>(sender_.bytes.data()), &size);
    if (got <= 0) return 0;
    sender_.size = static_cast<std::size_t>(size);
    return static_cast<std::size_t>(got);
}

#endif

}  // namespace khel
