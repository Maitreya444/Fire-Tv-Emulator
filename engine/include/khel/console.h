// console.h — which console a game file belongs to, and which core runs it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace khel {

enum class Console : std::uint8_t { Unknown = 0, Nes, Snes, GameBoy, MegaDrive, MasterSystem, GameGear };

struct ConsoleInfo {
    Console id;
    const char* key;      // stable id used in settings and save paths: "nes"
    const char* name;     // shown in the app: "NES"
    const char* core;     // core library stem: lib<core>_libretro.so
};

const ConsoleInfo& console_info(Console c) noexcept;
Console console_from_key(std::string_view key) noexcept;

// Lower-case extension without the dot: "Foo.SFC" -> "sfc".
std::string lower_extension(std::string_view filename);

// True for extensions we treat as games (including "zip").
bool is_game_extension(std::string_view ext) noexcept;

// Decides the console from the file's contents first, then its extension.
// The contents win because ".bin" could be anything.
Console detect_console(std::string_view ext, const std::uint8_t* data, std::size_t size) noexcept;

}  // namespace khel
