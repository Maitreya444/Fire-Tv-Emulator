#include "khel/bmp.h"
#include "khel/rom.h"
#include "khel/save_store.h"
#include "khel/save_worker.h"
#include "test_harness.h"
#include "test_util.h"

#include <atomic>

using namespace khel;
using khel::test::TempDir;

namespace {
std::vector<std::uint8_t> sample_state(std::uint8_t seed) {
    std::vector<std::uint8_t> s(50000);
    for (std::size_t i = 0; i < s.size(); ++i) s[i] = static_cast<std::uint8_t>((i * 7 + seed) % 256);
    return s;
}
}  // namespace

TEST(atomic_write_replaces_and_leaves_no_temp_file) {
    TempDir dir;
    const fs::path p = dir.path() / "sub" / "file.bin";
    const std::vector<std::uint8_t> a = {1, 2, 3}, b = {9, 9};
    CHECK(write_file_atomic(p, a.data(), a.size(), nullptr));
    CHECK(write_file_atomic(p, b.data(), b.size(), nullptr));
    std::string error;
    CHECK(*read_whole_file(p.string(), error) == b);
    CHECK(!fs::exists(p.string() + ".tmp"));
}

TEST(state_encode_decode_round_trip) {
    TempDir dir;
    SaveStore store(dir.path(), 0x37954819, "FCEUmm", "1.0");
    const auto raw = sample_state(1);
    const auto encoded = store.encode_state(raw);
    CHECK(encoded.size() < raw.size());  // compressed
    std::string warning;
    auto back = store.decode_state(encoded, warning);
    CHECK(back.has_value());
    CHECK(*back == raw);
    CHECK(warning.empty());
}

TEST(state_from_other_core_version_warns) {
    TempDir dir;
    SaveStore old_store(dir.path(), 1, "FCEUmm", "1.0");
    SaveStore new_store(dir.path(), 1, "FCEUmm", "2.0");
    std::string warning;
    CHECK(new_store.decode_state(old_store.encode_state(sample_state(2)), warning).has_value());
    CHECK(!warning.empty());
}

TEST(damaged_state_is_rejected) {
    TempDir dir;
    SaveStore store(dir.path(), 1, "Fake", "1.0");
    auto encoded = store.encode_state(sample_state(3));
    encoded[encoded.size() / 2] ^= 0xFF;
    std::string warning;
    CHECK(!store.decode_state(encoded, warning).has_value());
    CHECK(!store.decode_state({1, 2, 3}, warning).has_value());
}

TEST(auto_slot_keeps_previous_save_as_backup) {
    TempDir dir;
    SaveStore store(dir.path(), 0xABCDEF01, "Fake", "1.0");
    CHECK(store.write_state(kAutoSlot, sample_state(4), nullptr));
    CHECK(store.write_state(kAutoSlot, sample_state(5), nullptr));
    CHECK(fs::exists(store.state_path(kAutoSlot).string() + ".bak"));
    CHECK(store.state_path(kAutoSlot).filename() == "abcdef01.auto.state");

    // Damage the newest file: reading falls back to the backup.
    khel::test::write_bytes(store.state_path(kAutoSlot).string(), {0, 1, 2});
    std::string warning;
    auto raw = store.read_state(kAutoSlot, warning);
    CHECK(raw.has_value());
    CHECK(*raw == sample_state(4));

    // The same for an empty one, which a power cut once left behind.
    fs::resize_file(store.state_path(kAutoSlot), 0);
    raw = store.read_state(kAutoSlot, warning);
    CHECK(raw.has_value());
    CHECK(*raw == sample_state(4));
}

TEST(slots_are_listed) {
    TempDir dir;
    SaveStore store(dir.path(), 1, "Fake", "1.0");
    CHECK(store.write_state(2, sample_state(6), nullptr));
    const auto slots = store.list_slots();
    CHECK_EQ(slots.size(), std::size_t{5});
    CHECK(!slots[1].exists);
    CHECK(slots[2].exists);
    CHECK(slots[2].saved_at_ms > 1'700'000'000'000LL);  // a plausible date (after 2023)
}

TEST(worker_runs_jobs_in_order_and_waits) {
    std::vector<int> order;
    {
        SaveWorker worker;
        for (int i = 0; i < 50; ++i) worker.post([&order, i] { order.push_back(i); });
        worker.wait_idle();
        CHECK_EQ(order.size(), std::size_t{50});
        worker.post([&order] { order.push_back(99); });
    }  // destructor finishes the queue
    CHECK_EQ(order.back(), 99);
    for (int i = 0; i < 50; ++i) CHECK_EQ(order[static_cast<std::size_t>(i)], i);
}

TEST(bmp_header_and_size) {
    std::vector<std::uint16_t> px(3 * 2, 0xF800);  // red, RGB565
    const auto bmp = encode_bmp(reinterpret_cast<const std::uint8_t*>(px.data()), 3, 2, 6, PixelFormat::RGB565);
    CHECK(bmp[0] == 'B' && bmp[1] == 'M');
    CHECK_EQ(bmp.size(), std::size_t{54 + 12 * 2});  // rows padded to 4 bytes
    CHECK_EQ(int{bmp[54 + 2]}, 255);  // first pixel: blue 0, green 0, red 255
    CHECK_EQ(int{bmp[54 + 0]}, 0);
}
