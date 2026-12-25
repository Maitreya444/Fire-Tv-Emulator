#include "khel/rom.h"

#include "khel/zip_reader.h"

#include <zlib.h>

#include <cstdio>
#include <fstream>

namespace khel {

std::optional<std::vector<std::uint8_t>> read_whole_file(const std::string& path, std::string& error) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        error = "cannot open " + path;
        return std::nullopt;
    }
    const std::streamoff size = in.tellg();
    if (size < 0) {
        error = "cannot read " + path;
        return std::nullopt;
    }
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    in.seekg(0);
    if (size > 0 && !in.read(reinterpret_cast<char*>(data.data()), size)) {
        error = "cannot read " + path;
        return std::nullopt;
    }
    return data;
}

std::uint32_t crc32_of(const std::uint8_t* data, std::size_t size) noexcept {
    return static_cast<std::uint32_t>(::crc32(0L, data, static_cast<uInt>(size)));
}

std::string crc_hex(std::uint32_t crc) {
    char text[9];
    std::snprintf(text, sizeof text, "%08x", crc);
    return text;
}

std::optional<Rom> load_rom(const std::string& path, std::string& error) {
    auto bytes = read_whole_file(path, error);
    if (!bytes) return std::nullopt;

    Rom rom;
    rom.path = path;
    const auto slash = path.find_last_of("/\\");
    rom.inner_name = slash == std::string::npos ? path : path.substr(slash + 1);
    rom.extension = lower_extension(rom.inner_name);

    if (rom.extension == "zip") {
        auto entry = read_zip_entry(
            *bytes,
            [](const std::string& name) {
                const auto ext = lower_extension(name);
                return ext != "zip" && is_game_extension(ext);
            },
            error);
        if (!entry) return std::nullopt;
        rom.inner_name = entry->name;
        rom.extension = lower_extension(entry->name);
        rom.data = std::move(entry->data);
        rom.from_zip = true;
    } else {
        rom.data = std::move(*bytes);
    }

    rom.crc32 = crc32_of(rom.data.data(), rom.data.size());
    rom.console = detect_console(rom.extension, rom.data.data(), rom.data.size());
    return rom;
}

}  // namespace khel
