#include "khel/ice_link.h"

#include "khel/log.h"

#include <juice/juice.h>

#include <algorithm>
#include <array>

namespace khel {
namespace {

constexpr std::size_t kMostWaiting = 512;  // packets nobody has picked up yet
constexpr int kUrgent = 46 << 2;           // "expedited forwarding", the class for calls
constexpr auto kLongEnough = std::chrono::seconds(4);  // for a server to answer

void log_juice(juice_log_level_t level, const char* message) {
    if (level >= JUICE_LOG_LEVEL_ERROR) KHEL_LOGE("ice: %s", message);
    else KHEL_LOGW("ice: %s", message);
}

}  // namespace

std::shared_ptr<IceLink> IceLink::open(const IceServers& servers, const std::string& their_description,
                                       std::string& error) {
    juice_set_log_level(JUICE_LOG_LEVEL_WARN);
    juice_set_log_handler(&log_juice);

    std::shared_ptr<IceLink> link(new IceLink());
    link->opened_ = std::chrono::steady_clock::now();
    link->has_stun_ = !servers.stun_host.empty();
    link->has_relay_ = !servers.relay_host.empty();
    juice_turn_server_t relay{};
    relay.host = servers.relay_host.c_str();
    relay.port = servers.relay_port;
    relay.username = servers.relay_user.c_str();
    relay.password = servers.relay_password.c_str();

    juice_config_t config{};
    if (!servers.stun_host.empty()) {
        config.stun_server_host = servers.stun_host.c_str();
        config.stun_server_port = servers.stun_port;
    }
    if (!servers.relay_host.empty()) {
        config.turn_servers = &relay;
        config.turn_servers_count = 1;
    }
    // All of these run on libjuice's thread.
    config.user_ptr = link.get();
    config.cb_state_changed = [](juice_agent_t*, juice_state_t state, void* self) {
        auto& to = *static_cast<IceLink*>(self);
        to.connected_ = state == JUICE_STATE_CONNECTED || state == JUICE_STATE_COMPLETED;
        to.failed_ = state == JUICE_STATE_FAILED;
    };
    config.cb_candidate = [](juice_agent_t*, const char* address, void* self) {
        auto& to = *static_cast<IceLink*>(self);
        const std::string text = address;
        if (text.find("typ srflx") != std::string::npos) to.stun_answered_ = true;
        if (text.find("typ relay") != std::string::npos) to.relay_answered_ = true;
    };
    config.cb_gathering_done = [](juice_agent_t*, void* self) { static_cast<IceLink*>(self)->complete_ = true; };
    config.cb_recv = [](juice_agent_t*, const char* data, std::size_t size, void* self) {
        auto& to = *static_cast<IceLink*>(self);
        const std::lock_guard<std::mutex> lock(to.mutex_);
        if (to.arrived_.size() == kMostWaiting) to.arrived_.pop_front();
        to.arrived_.emplace_back(data, data + size);
    };

    link->agent_ = juice_create(&config);
    if (!link->agent_) {
        error = "no network";
        return nullptr;
    }
    if (!their_description.empty() && !link->connect(their_description)) {
        error = "the other player's address can't be read";
        return nullptr;
    }
    if (juice_gather_candidates(link->agent_) != JUICE_ERR_SUCCESS) {
        error = "no network";
        return nullptr;
    }
    return link;
}

IceLink::~IceLink() {
    if (agent_) juice_destroy(agent_);  // after this, none of the functions above run
}

std::string IceLink::description() const {
    // One answer from each is enough. Servers have several addresses, and libjuice waits for all
    // of them: over 20 seconds, for example, if this home has no IPv6.
    const bool enough = complete_ || ((stun_answered_ || !has_stun_) && (relay_answered_ || !has_relay_)) ||
                        std::chrono::steady_clock::now() - opened_ > kLongEnough;
    std::array<char, JUICE_MAX_SDP_STRING_LEN> text{};
    if (!enough || juice_get_local_description(agent_, text.data(), text.size()) != JUICE_ERR_SUCCESS) return {};
    return text.data();
}

bool IceLink::connect(const std::string& their_description) {
    return juice_set_remote_description(agent_, their_description.c_str()) == JUICE_ERR_SUCCESS &&
           juice_set_remote_gathering_done(agent_) == JUICE_ERR_SUCCESS;
}

void IceLink::send(const std::uint8_t* data, std::size_t size) {
    if (!connected_) return;
    if (!logged_.exchange(true)) log_way();
    // An error here is a lost packet, and those happen anyway.
    juice_send_diffserv(agent_, reinterpret_cast<const char*>(data), size, kUrgent);
}

std::size_t IceLink::receive(std::uint8_t* out, std::size_t capacity) {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (arrived_.empty()) return 0;
    const std::size_t size = std::min(capacity, arrived_.front().size());
    std::copy_n(arrived_.front().begin(), size, out);
    arrived_.pop_front();
    return size;
}

void IceLink::log_way() {
    std::array<char, JUICE_MAX_CANDIDATE_SDP_STRING_LEN> mine{}, theirs{};
    if (juice_get_selected_candidates(agent_, mine.data(), mine.size(), theirs.data(), theirs.size()) !=
        JUICE_ERR_SUCCESS) {
        return;
    }
    // Only the kind: the addresses themselves are nobody else's business.
    const auto relayed = [](const char* candidate) { return std::string(candidate).find("typ relay") != std::string::npos; };
    KHEL_LOGI("online: connected %s", relayed(mine.data()) || relayed(theirs.data()) ? "through the relay" : "directly");
}

}  // namespace khel
