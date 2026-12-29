#include "khel/console.h"
#include "khel/rom.h"
#include "khel/zip_reader.h"
#include "test_harness.h"
#include "test_util.h"

#include <cstring>

using namespace khel;
using khel::test::TempDir;

namespace {
std::vector<std::uint8_t> blank(std::size_t n) { return std::vector<std::uint8_t>(n, 0); }
}  // namespace

TEST(detects_nes_by_header_even_with_wrong_extension) {
    const auto rom = khel::test::fake_nes_rom();
    CHECK(detect_console("bin", rom.data(), rom.size()) == Console::Nes);
}

TEST(detects_gameboy_by_logo) {
    auto rom = blank(0x8000);
    const std::uint8_t logo[] = {0xCE, 0xED, 0x66, 0x66, 0xCC, 0x0D, 0x00, 0x0B};
    std::memcpy(rom.data() + 0x104, logo, sizeof logo);
    CHECK(detect_console("bin", rom.data(), rom.size()) == Console::GameBoy);
}

TEST(detects_mega_drive_by_sega_header) {
    auto rom = blank(0x1000);
    std::memcpy(rom.data() + 0x100, "SEGA MEGA DRIVE", 15);
    CHECK(detect_console("bin", rom.data(), rom.size()) == Console::MegaDrive);
}

TEST(detects_snes_bin_by_checksum) {
    auto rom = blank(0x10000);
    // LoROM header: complement 0x1234 ^ 0xFFFF = 0xEDCB, checksum 0x1234
    rom[0x7FDC] = 0xCB; rom[0x7FDD] = 0xED; rom[0x7FDE] = 0x34; rom[0x7FDF] = 0x12;
    CHECK(detect_console("bin", rom.data(), rom.size()) == Console::Snes);
    CHECK(detect_console("bin", blank(0x10000).data(), 0x10000) == Console::Unknown);
}

TEST(falls_back_to_extension) {
    CHECK(detect_console("sfc", nullptr, 0) == Console::Snes);
    CHECK(detect_console("gbc", nullptr, 0) == Console::GameBoy);
    CHECK(detect_console("gen", nullptr, 0) == Console::MegaDrive);
    CHECK(detect_console("sms", nullptr, 0) == Console::MasterSystem);
    CHECK(detect_console("gg", nullptr, 0) == Console::GameGear);
    CHECK(detect_console("txt", nullptr, 0) == Console::Unknown);
}

TEST(extension_helpers) {
    CHECK(lower_extension("Game.SFC") == "sfc");
    CHECK(lower_extension("dir.v2/Game") == "");
    CHECK(is_game_extension("zip"));
    CHECK(!is_game_extension("png"));
}

TEST(loads_plain_rom) {
    TempDir dir;
    khel::test::write_bytes(dir / "Moon Courier.nes", khel::test::fake_nes_rom());
    std::string error;
    auto rom = load_rom(dir / "Moon Courier.nes", error);
    CHECK(rom.has_value());
    CHECK(rom->console == Console::Nes);
    CHECK(crc_hex(rom->crc32) == "37954819");
    CHECK(!rom->from_zip);
}

TEST(loads_deflated_zip_skipping_non_games) {
    std::string error;
    auto rom = load_rom(std::string(KHEL_FIXTURES) + "/deflated.zip", error);
    CHECK(rom.has_value());
    CHECK(rom->from_zip);
    CHECK(rom->inner_name == "Test Game (USA).nes");
    CHECK(rom->extension == "nes");
    CHECK(crc_hex(rom->crc32) == "37954819");
}

TEST(loads_stored_zip_in_subfolder) {
    std::string error;
    auto rom = load_rom(std::string(KHEL_FIXTURES) + "/stored.zip", error);
    CHECK(rom.has_value());
    CHECK(rom->inner_name == "folder/Test Game.nes");
    CHECK(rom->console == Console::Nes);
}

TEST(zip_without_game_is_an_error) {
    std::string error;
    CHECK(!load_rom(std::string(KHEL_FIXTURES) + "/no_game.zip", error).has_value());
    CHECK(error == "no game found in zip");
}

TEST(damaged_zip_is_rejected_not_crashed) {
    std::string error;
    auto bytes = read_whole_file(std::string(KHEL_FIXTURES) + "/deflated.zip", error);
    CHECK(bytes.has_value());
    for (std::size_t cut : {std::size_t{0}, std::size_t{10}, bytes->size() / 2, bytes->size() - 1}) {
        std::vector<std::uint8_t> broken(bytes->begin(), bytes->begin() + static_cast<long>(cut));
        CHECK(!read_zip_entry(broken, [](const std::string&) { return true; }, error).has_value());
    }
}

TEST(missing_file_reports_error) {
    std::string error;
    CHECK(!load_rom("/no/such/game.nes", error).has_value());
    CHECK(!error.empty());
}
