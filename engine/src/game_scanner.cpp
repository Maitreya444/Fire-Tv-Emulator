#include "khel/game_scanner.h"

#include "khel/log.h"
#include "khel/rom.h"
#include "khel/save_store.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <system_error>

namespace khel {
namespace {

namespace fs = std::filesystem;

struct Cached {
    std::uint64_t size;
    std::int64_t modified;
    std::string crc;
    Console console;
};

std::map<std::string, Cached> read_cache(const std::string& path) {
    std::map<std::string, Cached> cache;
    if (path.empty()) return cache;
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        // path \t size \t modified \t crc \t console-key
        std::istringstream fields(line);
        std::string file, size, modified, crc, console;
        if (std::getline(fields, file, '\t') && std::getline(fields, size, '\t') &&
            std::getline(fields, modified, '\t') && std::getline(fields, crc, '\t') &&
            std::getline(fields, console, '\t')) {
            try {
                cache[file] = {std::stoull(size), std::stoll(modified), crc, console_from_key(console)};
            } catch (...) {
                // a damaged line is simply re-scanned
            }
        }
    }
    return cache;
}

void write_cache(const std::string& path, const std::vector<GameEntry>& games) {
    if (path.empty()) return;
    std::ostringstream out;
    for (const auto& g : games) {
        out << g.path << '\t' << g.size << '\t' << g.modified << '\t' << g.crc << '\t'
            << console_info(g.console).key << '\n';
    }
    const std::string text = out.str();
    write_file_atomic(path, text.data(), text.size(), nullptr);
}

std::string find_cover(const fs::path& game) {
    // Next to the game, or in images/ as EmulationStation-style collections do.
    for (const fs::path& folder : {game.parent_path(), game.parent_path() / "images"}) {
        for (const char* ext : {".png", ".jpg", ".jpeg", ".webp"}) {
            fs::path cover = folder / game.filename();
            cover.replace_extension(ext);
            std::error_code ec;
            if (fs::exists(cover, ec)) return cover.string();
        }
    }
    return {};
}

// Game collections write "The Knight's Tale - Part 2" as "Knight's Tale, The - Part 2".
std::string article_first(const std::string& title) {
    for (const std::string article : {"The", "An", "A"}) {
        const std::string moved = ", " + article;
        const auto at = title.find(moved);
        if (at == std::string::npos || at == 0) continue;
        const std::string rest = title.substr(at + moved.size());
        if (rest.empty() || rest.rfind(" - ", 0) == 0 || rest.rfind(" ~ ", 0) == 0)
            return article + " " + title.substr(0, at) + rest;
    }
    return title;
}

// What to sort by: no leading article, and "a" equal to "A".
std::string sort_key(const std::string& title) {
    std::string key = title;
    for (const std::string article : {"The ", "An ", "A "}) {
        if (key.rfind(article, 0) == 0) {
            key.erase(0, article.size());
            break;
        }
    }
    std::transform(key.begin(), key.end(), key.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return key;
}

}  // namespace

std::string clean_title(const std::string& filename) {
    const std::string stem = fs::path(filename).stem().string();
    // "Tin_Knight" uses _ for spaces. "Knight_s Tale" has spaces, so there it stands for
    // the apostrophe that the file name wasn't allowed to have.
    const char underscore = stem.find(' ') == std::string::npos ? ' ' : '\'';
    std::string out;
    int depth = 0;
    for (char c : stem) {
        if (c == '(' || c == '[') ++depth;
        else if ((c == ')' || c == ']') && depth > 0) --depth;
        else if (depth == 0) out += (c == '_' ? underscore : c);
    }
    // collapse spaces left behind by removed tags
    std::string tidy;
    for (char c : out) {
        if (c == ' ' && (tidy.empty() || tidy.back() == ' ')) continue;
        tidy += c;
    }
    while (!tidy.empty() && tidy.back() == ' ') tidy.pop_back();
    return tidy.empty() ? stem : article_first(tidy);
}

std::vector<GameEntry> scan_games(const std::vector<std::string>& roots, const std::string& cache_path) {
    const auto cache = read_cache(cache_path);
    std::vector<GameEntry> games;
    std::set<std::string> seen_crc;

    for (const auto& root : roots) {
        std::error_code ec;
        if (!fs::is_directory(root, ec)) continue;
        std::vector<fs::directory_entry> files;
        for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
             it != end; it.increment(ec)) {
            if (ec) break;
            if (!it->is_regular_file(ec)) continue;
            if (is_game_extension(lower_extension(it->path().filename().string()))) files.push_back(*it);
        }
        // Disks list files in any order. Sorting means that of two copies of a
        // game, the same one is kept on every device.
        std::sort(files.begin(), files.end());

        for (const auto& file : files) {
            const fs::path& p = file.path();
            GameEntry g;
            g.path = p.string();
            g.title = clean_title(p.filename().string());
            g.size = file.file_size(ec);
            g.modified = static_cast<std::int64_t>(file.last_write_time(ec).time_since_epoch().count());

            auto hit = cache.find(g.path);
            if (hit != cache.end() && hit->second.size == g.size && hit->second.modified == g.modified) {
                g.crc = hit->second.crc;
                g.console = hit->second.console;
            } else {
                std::string error;
                auto rom = load_rom(g.path, error);
                if (!rom) {
                    KHEL_LOGW("skipping %s: %s", g.path.c_str(), error.c_str());
                    continue;
                }
                g.crc = crc_hex(rom->crc32);
                g.console = rom->console;
            }
            if (g.console == Console::Unknown) continue;
            if (!seen_crc.insert(g.crc).second) continue;  // same game under another name
            g.cover_path = find_cover(p);
            games.push_back(std::move(g));
        }
    }
    std::stable_sort(games.begin(), games.end(), [](const GameEntry& a, const GameEntry& b) {
        return sort_key(a.title) < sort_key(b.title);
    });
    write_cache(cache_path, games);
    return games;
}

}  // namespace khel
