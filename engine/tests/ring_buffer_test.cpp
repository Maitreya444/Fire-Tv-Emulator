// Tests for khel::RingBuffer. They all fail until you finish the exercise in
// engine/include/khel/ring_buffer.h.

#include "khel/ring_buffer.h"
#include "test_harness.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>
#include <vector>

using khel::RingBuffer;

TEST(starts_empty) {
    RingBuffer<int, 8> rb;
    CHECK(rb.empty());
    CHECK_EQ(rb.size(), std::size_t{0});
    int out = -1;
    CHECK(!rb.try_pop(out));
    CHECK_EQ(out, -1);  // a failed pop must not touch `out`
}

TEST(push_then_pop_one) {
    RingBuffer<int, 8> rb;
    CHECK(rb.try_push(42));
    CHECK_EQ(rb.size(), std::size_t{1});
    int out = 0;
    CHECK(rb.try_pop(out));
    CHECK_EQ(out, 42);
    CHECK(rb.empty());
}

TEST(keeps_fifo_order) {
    RingBuffer<int, 8> rb;
    for (int i = 0; i < 5; ++i) CHECK(rb.try_push(i));
    for (int i = 0; i < 5; ++i) {
        int out = -1;
        CHECK(rb.try_pop(out));
        CHECK_EQ(out, i);
    }
}

TEST(holds_exactly_capacity_items) {
    RingBuffer<int, 8> rb;
    for (int i = 0; i < 8; ++i) CHECK(rb.try_push(i));
    CHECK_EQ(rb.size(), std::size_t{8});
    CHECK(!rb.try_push(99));  // full
    int out = -1;
    CHECK(rb.try_pop(out));
    CHECK_EQ(out, 0);  // the rejected 99 did not overwrite anything
    CHECK(rb.try_push(99));
}

TEST(wraps_around_many_times) {
    RingBuffer<int, 4> rb;
    int next_in = 0, next_out = 0;
    for (int round = 0; round < 1000; ++round) {
        for (int k = 0; k < 3; ++k) CHECK(rb.try_push(next_in++));
        for (int k = 0; k < 3; ++k) {
            int out = -1;
            CHECK(rb.try_pop(out));
            CHECK_EQ(out, next_out++);
        }
    }
    CHECK(rb.empty());
}

TEST(bulk_push_takes_only_what_fits) {
    RingBuffer<std::int16_t, 8> rb;
    std::int16_t in[12];
    for (int i = 0; i < 12; ++i) in[i] = static_cast<std::int16_t>(i);
    CHECK_EQ(rb.push(in, 12), std::size_t{8});
    CHECK_EQ(rb.push(in, 1), std::size_t{0});
    CHECK_EQ(rb.size(), std::size_t{8});
}

TEST(bulk_pop_returns_what_is_there) {
    RingBuffer<std::int16_t, 8> rb;
    const std::int16_t in[3] = {7, 8, 9};
    CHECK_EQ(rb.push(in, 3), std::size_t{3});
    std::int16_t out[8] = {};
    CHECK_EQ(rb.pop(out, 8), std::size_t{3});
    CHECK_EQ(out[0], std::int16_t{7});
    CHECK_EQ(out[2], std::int16_t{9});
    CHECK_EQ(rb.pop(out, 8), std::size_t{0});
}

TEST(bulk_copy_across_the_end) {
    // Move the indices near the end so the next bulk copy has to wrap.
    RingBuffer<std::int16_t, 8> rb;
    std::int16_t tmp[8] = {};
    for (int i = 0; i < 6; ++i) CHECK(rb.try_push(0));
    CHECK_EQ(rb.pop(tmp, 6), std::size_t{6});

    std::int16_t in[7];
    for (int i = 0; i < 7; ++i) in[i] = static_cast<std::int16_t>(100 + i);
    CHECK_EQ(rb.push(in, 7), std::size_t{7});
    std::int16_t out[7] = {};
    CHECK_EQ(rb.pop(out, 7), std::size_t{7});
    for (int i = 0; i < 7; ++i) CHECK_EQ(out[i], in[i]);
}

TEST(one_producer_one_consumer_thread) {
    // The real use: one thread writes, another reads, at the same time.
    // Every number must arrive exactly once and in order.
    // Gives up after 10 seconds, so an unfinished buffer fails instead of hanging.
    constexpr std::uint32_t kCount = 2'000'000;
    RingBuffer<std::uint32_t, 1024> rb;
    bool ok = true;
    std::atomic<bool> timed_out{false};
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    auto too_late = [&] {
        if (std::chrono::steady_clock::now() > deadline) timed_out = true;
        return timed_out.load();
    };

    std::thread consumer([&] {
        std::uint32_t expected = 0, chunk[64];
        while (expected < kCount && !too_late()) {
            const std::size_t n = rb.pop(chunk, 64);
            for (std::size_t i = 0; i < n; ++i) {
                if (chunk[i] != expected++) ok = false;
            }
            if (n == 0) std::this_thread::yield();
        }
    });

    std::uint32_t next = 0;
    while (next < kCount && !too_late()) {
        if (next % 3 == 0) {  // mix single and bulk pushes
            if (rb.try_push(next)) ++next;
            else std::this_thread::yield();
        } else {
            std::uint32_t chunk[37];
            std::size_t want = 0;
            while (want < 37 && next + want < kCount) {
                chunk[want] = next + static_cast<std::uint32_t>(want);
                ++want;
            }
            const std::size_t n = rb.push(chunk, want);
            next += static_cast<std::uint32_t>(n);
            if (n == 0) std::this_thread::yield();
        }
    }
    consumer.join();
    CHECK(!timed_out);
    CHECK(ok);
    CHECK(rb.empty());
}
