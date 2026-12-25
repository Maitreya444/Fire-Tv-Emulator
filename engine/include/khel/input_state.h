// input_state.h — button state for every controller port, shared lock-free
// between the UI thread (writes) and the game thread (reads).
//
// Each port's buttons are one 16-bit mask in libretro order:
//   bit 0 B, 1 Y, 2 SELECT, 3 START, 4 UP, 5 DOWN, 6 LEFT, 7 RIGHT,
//   8 A, 9 X, 10 L, 11 R, 12 L2, 13 R2, 14 L3, 15 R3
// (the RETRO_DEVICE_ID_JOYPAD_* values). The Kotlin side builds the mask.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace khel {

class InputState {
public:
    // Four ports so 4-player adapters can be added later; the app uses 2 today.
    static constexpr unsigned kPorts = 4;

    // Any thread. Out-of-range ports are ignored.
    void set(unsigned port, std::uint32_t mask) noexcept {
        if (port < kPorts) ports_[port].store(mask, std::memory_order_relaxed);
    }

    // Game thread, just before each emulated frame.
    std::uint32_t get(unsigned port) const noexcept {
        return port < kPorts ? ports_[port].load(std::memory_order_relaxed) : 0;
    }

    void clear() noexcept {
        for (auto& p : ports_) p.store(0, std::memory_order_relaxed);
    }

private:
    // Relaxed ordering is enough: each mask is one self-contained value and no
    // other data has to become visible together with it.
    std::array<std::atomic<std::uint32_t>, kPorts> ports_{};
};

}  // namespace khel
