// game_scanner.h — finds games in folders and identifies them.
//
// Identifying a game means reading the whole file for its CRC32. That's quick
// for one game but slow for hundreds on a Fire TV Stick, so results are kept
// in a cache file and reused while a file's size and date are unchanged.
#pragma once

#include "khel/console.h"

#include <cstdint>
#include <string>
#include <vector>

namespace khel {

struct GameEntry {
    std::string path;
    std::string title;       // file name without extension and tags: "Moon Courier"
    Console console = Console::Unknown;
    std::string crc;         // hex CRC32 of the game data (inside the zip, if zipped)
    std::uint64_t size = 0;
    std::int64_t modified = 0;
    std::string cover_path;  // same-name .png/.jpg next to the game or in images/, if any
};

// Scans `roots` and their subfolders. Duplicates (same CRC) appear once.
// Sorted by title; "The Knight's Tale" comes under K.
// `cache_path` may be empty to disable caching.
std::vector<GameEntry> scan_games(const std::vector<std::string>& roots, const std::string& cache_path);

// "Moon Courier (USA) [!].nes" -> "Moon Courier"
// "Knight_s Tale, The - Part 2.sfc" -> "The Knight's Tale - Part 2"
std::string clean_title(const std::string& filename);

}  // namespace khel
