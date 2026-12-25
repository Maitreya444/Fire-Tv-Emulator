// zip_reader.h — reads one file out of a .zip archive (stored or deflated).
//
// Game zips normally hold a single ROM, so this is deliberately small: no
// ZIP64, no encryption, no multi-part archives.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace khel {

struct ZipEntry {
    std::string name;
    std::vector<std::uint8_t> data;
};

// Returns the first entry whose name `accept` returns true for.
// Refuses entries bigger than `max_size` bytes, to protect the stick's memory.
std::optional<ZipEntry> read_zip_entry(const std::vector<std::uint8_t>& zip,
                                       const std::function<bool(const std::string&)>& accept,
                                       std::string& error,
                                       std::size_t max_size = 64u * 1024u * 1024u);

}  // namespace khel
