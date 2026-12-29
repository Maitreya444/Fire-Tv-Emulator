// save_store.h — where a game's saves live and how they're written safely.
//
// Files for one game, named by the game's CRC32 so renaming the ROM keeps them:
//   <crc>.srm            in-game save (the cartridge's battery RAM)
//   <crc>.auto.state     automatic snapshot     (+ .bak: the previous one)
//   <crc>.slot1.state    manual slots 1..4      (+ .bmp: screenshot)
//
// Every write goes to "<file>.tmp" first, is flushed to the storage, and is then renamed
// over the real file. A rename is atomic, so a power cut leaves either the old file or the
// new one, never half of each.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace khel {

namespace fs = std::filesystem;

bool write_file_atomic(const fs::path& path, const void* data, std::size_t size, std::string* error);

// Slot 0 is the automatic save; 1..kManualSlots are the manual ones.
constexpr int kAutoSlot = 0;
constexpr int kManualSlots = 4;

struct SlotInfo {
    int slot = 0;
    bool exists = false;
    std::int64_t saved_at_ms = 0;  // milliseconds since 1970 (file time)
};

class SaveStore {
public:
    SaveStore(fs::path dir, std::uint32_t game_crc, std::string core_name, std::string core_version);

    fs::path sram_path() const;
    fs::path state_path(int slot) const;
    fs::path thumbnail_path(int slot) const;

    // Wraps a raw core snapshot: header (magic, sizes, checksum, core name and
    // version) followed by the zlib-compressed snapshot.
    std::vector<std::uint8_t> encode_state(const std::vector<std::uint8_t>& raw) const;

    // Returns the raw snapshot, or nullopt if the file is damaged.
    // Sets `warning` when the state came from a different core version, which
    // may not load correctly.
    std::optional<std::vector<std::uint8_t>> decode_state(const std::vector<std::uint8_t>& file,
                                                          std::string& warning) const;

    // For the auto slot, the previous file is kept as ".bak" first.
    bool write_state(int slot, const std::vector<std::uint8_t>& raw, std::string* error) const;

    // For the auto slot, falls back to ".bak" if the newest file is damaged.
    std::optional<std::vector<std::uint8_t>> read_state(int slot, std::string& warning) const;

    std::vector<SlotInfo> list_slots() const;

    const fs::path& dir() const noexcept { return dir_; }

private:
    std::optional<std::vector<std::uint8_t>> read_state_file(const fs::path& path,
                                                             std::string& warning) const;
    fs::path dir_;
    std::string stem_;
    std::string core_name_;
    std::string core_version_;
};

}  // namespace khel
