// rom.h — loads a game file (plain or zipped) into memory and identifies it.
#pragma once

#include "khel/console.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace khel {

struct Rom {
    std::string path;         // the file the user chose (may be a .zip)
    std::string inner_name;   // file name inside the zip, or the file's own name
    std::string extension;    // of the actual game data: "nes", not "zip"
    std::vector<std::uint8_t> data;
    std::uint32_t crc32 = 0;  // of the game data; identifies the game for saves
    Console console = Console::Unknown;
    bool from_zip = false;
};

std::optional<std::vector<std::uint8_t>> read_whole_file(const std::string& path, std::string& error);

std::optional<Rom> load_rom(const std::string& path, std::string& error);

// "0a1b2c3d"
std::string crc_hex(std::uint32_t crc);

std::uint32_t crc32_of(const std::uint8_t* data, std::size_t size) noexcept;

}  // namespace khel
