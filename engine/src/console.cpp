#include "khel/console.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace khel {
namespace {

constexpr ConsoleInfo kConsoles[] = {
    {Console::Unknown, "unknown", "Unknown", ""},
    {Console::Nes, "nes", "NES", "fceumm"},
    {Console::Snes, "snes", "SNES", "snes9x2010"},
    {Console::GameBoy, "gb", "Game Boy", "gambatte"},
    {Console::MegaDrive, "md", "Mega Drive", "genesis_plus_gx"},
    {Console::MasterSystem, "sms", "Master System", "genesis_plus_gx"},
    {Console::GameGear, "gg", "Game Gear", "genesis_plus_gx"},
};

bool has_ines_header(const std::uint8_t* d, std::size_t n) {
    return n >= 16 && std::memcmp(d, "NES\x1A", 4) == 0;
}

bool has_unif_header(const std::uint8_t* d, std::size_t n) {
    return n >= 32 && std::memcmp(d, "UNIF", 4) == 0;
}

// Every Game Boy cartridge carries the Nintendo logo at 0x104.
bool has_gameboy_logo(const std::uint8_t* d, std::size_t n) {
    static const std::uint8_t kLogoStart[] = {0xCE, 0xED, 0x66, 0x66, 0xCC, 0x0D, 0x00, 0x0B};
    return n >= 0x150 && std::memcmp(d + 0x104, kLogoStart, sizeof kLogoStart) == 0;
}

// Mega Drive cartridges start their header with "SEGA" at 0x100.
bool has_sega_header(const std::uint8_t* d, std::size_t n) {
    return n >= 0x200 && std::memcmp(d + 0x100, "SEGA", 4) == 0;
}

// SNES headers store a checksum and its complement; they always add up to 0xFFFF.
// Checked for LoROM (0x7FC0) and HiROM (0xFFC0), with and without a 512-byte copier header.
bool has_snes_header(const std::uint8_t* d, std::size_t n) {
    for (std::size_t copier : {std::size_t{0}, std::size_t{512}}) {
        for (std::size_t base : {std::size_t{0x7FC0}, std::size_t{0xFFC0}}) {
            const std::size_t at = copier + base + 0x1C;
            if (at + 4 > n) continue;
            const unsigned complement = d[at] | (d[at + 1] << 8);
            const unsigned checksum = d[at + 2] | (d[at + 3] << 8);
            if (checksum != 0 && (complement ^ checksum) == 0xFFFF) return true;
        }
    }
    return false;
}

}  // namespace

const ConsoleInfo& console_info(Console c) noexcept {
    for (const auto& info : kConsoles)
        if (info.id == c) return info;
    return kConsoles[0];
}

Console console_from_key(std::string_view key) noexcept {
    for (const auto& info : kConsoles)
        if (key == info.key) return info.id;
    return Console::Unknown;
}

std::string lower_extension(std::string_view filename) {
    const auto dot = filename.find_last_of('.');
    const auto slash = filename.find_last_of("/\\");
    if (dot == std::string_view::npos || (slash != std::string_view::npos && dot < slash)) return {};
    std::string ext(filename.substr(dot + 1));
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

bool is_game_extension(std::string_view ext) noexcept {
    static constexpr std::string_view kExts[] = {"nes", "unf", "sfc", "smc", "gb",  "gbc",
                                                 "md",  "gen", "sms", "gg",  "bin", "zip"};
    return std::find(std::begin(kExts), std::end(kExts), ext) != std::end(kExts);
}

Console detect_console(std::string_view ext, const std::uint8_t* d, std::size_t n) noexcept {
    if (d && n) {
        if (has_ines_header(d, n) || has_unif_header(d, n)) return Console::Nes;
        if (has_gameboy_logo(d, n)) return Console::GameBoy;
        if (has_sega_header(d, n)) return Console::MegaDrive;
    }
    if (ext == "nes" || ext == "unf") return Console::Nes;
    if (ext == "gb" || ext == "gbc") return Console::GameBoy;
    if (ext == "md" || ext == "gen") return Console::MegaDrive;
    if (ext == "sfc" || ext == "smc") return Console::Snes;
    if (ext == "sms") return Console::MasterSystem;
    if (ext == "gg") return Console::GameGear;
    if (d && has_snes_header(d, n)) return Console::Snes;  // e.g. a .bin SNES dump
    return Console::Unknown;
}

}  // namespace khel
