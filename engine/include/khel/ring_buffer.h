// ring_buffer.h — single-producer, single-consumer (SPSC) lock-free ring buffer.
//
// Carries sound samples from the game thread (producer) to the audio callback
// thread (consumer). The audio callback must never block, lock or allocate, so
// this buffer uses two atomic counters instead of a mutex.
//
// Contract:
//  * Exactly ONE thread calls the producer functions (try_push, push).
//  * Exactly ONE thread calls the consumer functions (try_pop, pop).
//  * Capacity is a power of two, so "index % Capacity" becomes "index & kMask".
//  * The buffer holds up to Capacity items.
//
// How it works:
//  * head_ = total items ever written (only the producer changes it).
//    tail_ = total items ever read    (only the consumer changes it).
//    Items stored = head_ - tail_. The counters only grow; unsigned wrap-around
//    after 2^64 items is harmless because the subtraction still works.
//  * Each side reads its OWN counter relaxed (nobody else writes it) and the
//    OTHER side's counter with acquire.
//  * Data is written first, then the counter is published with release. The
//    release/acquire pair guarantees the other thread sees the data before it
//    sees the new counter value.
//  * head_ and tail_ sit on separate 64-byte cache lines so the two threads
//    don't keep stealing the same cache line from each other ("false sharing").
//
// Practice idea: delete the bodies below and rewrite them yourself; the tests in
// engine/tests/ring_buffer_test.cpp tell you when you're right.

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <type_traits>

namespace khel {

template <typename T, std::size_t Capacity>
class RingBuffer {
    static_assert(Capacity >= 2 && (Capacity & (Capacity - 1)) == 0,
                  "Capacity must be a power of two");
    static_assert(std::is_trivially_copyable_v<T>,
                  "T must be trivially copyable (e.g. int16_t audio samples)");

public:
    RingBuffer() = default;

    // Shared between threads, so it must never be copied or moved.
    RingBuffer(const RingBuffer&) = delete;
    RingBuffer& operator=(const RingBuffer&) = delete;

    static constexpr std::size_t capacity() noexcept { return Capacity; }

    // ---- Producer side ----------------------------------------------------

    // Adds one item. Returns false, changing nothing, if the buffer is full.
    bool try_push(const T& value) noexcept {
        const auto head = head_.load(std::memory_order_relaxed);
        if (head - tail_.load(std::memory_order_acquire) == Capacity) return false;
        buffer_[head & kMask] = value;
        head_.store(head + 1, std::memory_order_release);
        return true;
    }

    // Adds up to `count` items from `data`, as many as fit.
    // Returns how many were added (0 .. count).
    std::size_t push(const T* data, std::size_t count) noexcept {
        const auto head = head_.load(std::memory_order_relaxed);
        const auto space = Capacity - (head - tail_.load(std::memory_order_acquire));
        const std::size_t n = count < space ? count : space;
        for (std::size_t i = 0; i < n; ++i) buffer_[(head + i) & kMask] = data[i];
        head_.store(head + n, std::memory_order_release);
        return n;
    }

    // ---- Consumer side ----------------------------------------------------

    // Removes the oldest item into `out`. Returns false if the buffer is empty.
    bool try_pop(T& out) noexcept {
        const auto tail = tail_.load(std::memory_order_relaxed);
        if (head_.load(std::memory_order_acquire) == tail) return false;
        out = buffer_[tail & kMask];
        tail_.store(tail + 1, std::memory_order_release);
        return true;
    }

    // Removes up to `count` of the oldest items into `out`.
    // Returns how many were removed (0 .. count).
    std::size_t pop(T* out, std::size_t count) noexcept {
        const auto tail = tail_.load(std::memory_order_relaxed);
        const auto avail = head_.load(std::memory_order_acquire) - tail;
        const std::size_t n = count < avail ? count : avail;
        for (std::size_t i = 0; i < n; ++i) out[i] = buffer_[(tail + i) & kMask];
        tail_.store(tail + n, std::memory_order_release);
        return n;
    }

    // ---- Either side --------------------------------------------------------

    // Number of items stored. Call it only from the producer or the consumer
    // thread. It's a snapshot: the other thread may change it right after.
    std::size_t size() const noexcept {
        return head_.load(std::memory_order_acquire) - tail_.load(std::memory_order_acquire);
    }

    bool empty() const noexcept { return size() == 0; }

private:
    static constexpr std::size_t kMask = Capacity - 1;

    std::array<T, Capacity> buffer_{};
    alignas(64) std::atomic<std::size_t> head_{0};
    alignas(64) std::atomic<std::size_t> tail_{0};
};

}  // namespace khel
