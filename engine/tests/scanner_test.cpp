#include "khel/game_scanner.h"
#include "test_harness.h"
#include "test_util.h"

#include <cstring>

using namespace khel;
using khel::test::TempDir;
namespace fs = std::filesystem;

TEST(clean_title_removes_tags) {
    CHECK(clean_title("Moon Courier (USA) [!].nes") == "Moon Courier");
    CHECK(clean_title("Tin_Knight.sfc") == "Tin Knight");
    CHECK(clean_title("(Prototype).nes") == "(Prototype)");  // nothing left: keep the name
}

TEST(clean_title_restores_apostrophes) {
    CHECK(clean_title("Knight_s Tale (USA).sfc") == "Knight's Tale");
    CHECK(clean_title("Racer _95.sfc") == "Racer '95");
    CHECK(clean_title("Moon_Courier_2.nes") == "Moon Courier 2");  // here _ means a space
}

TEST(clean_title_moves_the_article_to_the_front) {
    CHECK(clean_title("Tin Knight, The (USA).nes") == "The Tin Knight");
    CHECK(clean_title("Tin Knight, The - Second Quest (USA).nes") == "The Tin Knight - Second Quest");
    CHECK(clean_title("Dark Night, A.nes") == "A Dark Night");
    CHECK(clean_title("Red, Blue, Theatre.nes") == "Red, Blue, Theatre");
}

TEST(scanner_finds_identifies_and_dedupes) {
    TempDir dir;
    const auto nes = khel::test::fake_nes_rom();
    khel::test::write_bytes(dir / "Games/Moon Courier (USA).nes", nes);
    khel::test::write_bytes(dir / "Games/Moon Courier (USA).png", {1, 2, 3});
    khel::test::write_bytes(dir / "Games/sub/Duplicate.nes", nes);  // same game
    std::vector<std::uint8_t> md(0x1000, 0);
    std::memcpy(md.data() + 0x100, "SEGA GENESIS", 12);
    khel::test::write_bytes(dir / "Games/Sky Racer.bin", md);
    khel::test::write_bytes(dir / "Games/notes.txt", {'h', 'i'});
    khel::test::write_bytes(dir / "Games/unknown.bin", std::vector<std::uint8_t>(64, 0));

    const auto games = scan_games({dir / "Games", dir / "does-not-exist"}, dir / "cache.tsv");
    CHECK_EQ(games.size(), std::size_t{2});
    CHECK(games[0].title == "Moon Courier");
    CHECK(games[0].console == Console::Nes);
    CHECK(games[0].crc == "37954819");
    CHECK(!games[0].cover_path.empty());
    CHECK(games[1].title == "Sky Racer");
    CHECK(games[1].console == Console::MegaDrive);
    CHECK(fs::exists(dir.path() / "cache.tsv"));

    // Second scan reads the cache and gives the same answer.
    const auto again = scan_games({dir / "Games"}, dir / "cache.tsv");
    CHECK_EQ(again.size(), std::size_t{2});
    CHECK(again[1].crc == games[1].crc);
}

TEST(scanner_sorts_without_the_article) {
    TempDir dir;
    auto rom = khel::test::fake_nes_rom();
    for (const char* name : {"Zebra.nes", "Moon, The.nes", "apple.nes"}) {
        rom.back() ^= static_cast<std::uint8_t>(name[0]);  // three different games
        khel::test::write_bytes(dir / (std::string("Games/") + name), rom);
    }
    const auto games = scan_games({dir / "Games"}, "");
    CHECK_EQ(games.size(), std::size_t{3});
    CHECK(games[0].title == "apple");
    CHECK(games[1].title == "The Moon");
    CHECK(games[2].title == "Zebra");
}

TEST(scanner_finds_covers_in_images_folder) {
    TempDir dir;
    khel::test::write_bytes(dir / "Games/Moon Courier (USA) (Rev 1.1).nes", khel::test::fake_nes_rom());
    khel::test::write_bytes(dir / "Games/images/Moon Courier (USA) (Rev 1.1).png", {1, 2, 3});
    const auto games = scan_games({dir / "Games"}, "");
    CHECK_EQ(games.size(), std::size_t{1});
    CHECK(games[0].cover_path == dir / "Games/images/Moon Courier (USA) (Rev 1.1).png");
}

TEST(scanner_reads_inside_zips) {
    TempDir dir;
    fs::create_directories(dir.path() / "Games");
    fs::copy_file(std::string(KHEL_FIXTURES) + "/deflated.zip", dir / "Games/Zipped.zip");
    const auto games = scan_games({dir / "Games"}, "");
    CHECK_EQ(games.size(), std::size_t{1});
    CHECK(games[0].console == Console::Nes);
    CHECK(games[0].title == "Zipped");
}
