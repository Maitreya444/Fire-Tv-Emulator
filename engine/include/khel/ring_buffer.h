// ring_buffer.h — single-producer, single-consumer (SPSC) lock-free ring buffer.
//
// ---------------------------------------------------------------------------
//  EXERCISE (week 2 of the study plan)
// ---------------------------------------------------------------------------
//  This class carries sound samples from the game thread (producer) to the
//  audio callback thread (consumer). The audio callback must never block, lock
//  or allocate, so this buffer must be lock-free.
//
//  Your job: replace every TODO below. Do not change the public interface —
//  engine/tests/ring_buffer_test.cpp checks it. Run the tests (see README.md)
//  until all pass, then again with -DKHEL_SANITIZE=thread.
//
//  Rules of the contract:
//   * Exactly ONE thread calls the producer functions (try_push, push).
//   * Exactly ONE thread calls the consumer functions (try_pop, pop).
//   * Capacity is a power of two, so "index % Capacity" can be "index & mask".
//   * The buffer holds up to Capacity items (not Capacity - 1).
//
//  Hints (read only when stuck):
//   1. Keep two counters that only ever increase: head_ (next slot to write,
//      owned by the producer) and tail_ (next slot to read, owned by the
//      consumer). Items stored = head_ - tail_. Unsigned wrap-around is fine.
//   2. Each side reads its OWN counter with memory_order_relaxed and the OTHER
//      side's counter with memory_order_acquire.
//   3. Write the data first, then publish the new counter with
//      memory_order_release. That release/acquire pair is what makes the data
//      visible to the other thread.
//   4. head_ and tail_ are written by different threads. Put them on separate
//      cache lines (alignas(64)) to avoid "false sharing".
//   5. Bulk push/pop may need two copies when the range wraps past the end.
// ---------------------------------------------------------------------------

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
        (void)value;
        // TODO
        return false;
    }

    // Adds up to `count` items from `data`, as many as fit.
    // Returns how many were added (0 .. count).
    std::size_t push(const T* data, std::size_t count) noexcept {
        (void)data;
        (void)count;
        // TODO
        return 0;
    }

    // ---- Consumer side ----------------------------------------------------

    // Removes the oldest item into `out`. Returns false if the buffer is empty.
    bool try_pop(T& out) noexcept {
        (void)out;
        // TODO
        return false;
    }

    // Removes up to `count` of the oldest items into `out`.
    // Returns how many were removed (0 .. count).
    std::size_t pop(T* out, std::size_t count) noexcept {
        (void)out;
        (void)count;
        // TODO
        return 0;
    }

    // ---- Either side --------------------------------------------------------

    // Number of items stored. Only a snapshot: the other thread may change it
    // immediately after this returns.
    std::size_t size() const noexcept {
        // TODO
        return 0;
    }

    bool empty() const noexcept { return size() == 0; }

private:
    static constexpr std::size_t kMask = Capacity - 1;

    // TODO: declare the storage and the two counters here, e.g.
    //   std::array<T, Capacity> buffer_{};
    //   alignas(64) std::atomic<std::size_t> head_{0};
    //   alignas(64) std::atomic<std::size_t> tail_{0};
};

}  // namespace khel
