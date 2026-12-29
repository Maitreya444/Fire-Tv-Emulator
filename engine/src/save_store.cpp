#include "khel/save_store.h"

#include "khel/log.h"
#include "khel/rom.h"

#include <zlib.h>

#include <chrono>
#include <cstring>
#include <fstream>
#include <system_error>

#if !defined(_WIN32)
#include <fcntl.h>
#include <unistd.h>
#endif

namespace khel {
namespace {

constexpr char kMagic[8] = {'K', 'H', 'E', 'L', 'S', 'A', 'V', '1'};

void put_u32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}
void put_str(std::vector<std::uint8_t>& out, const std::string& s) {
    const auto len = static_cast<std::uint16_t>(s.size() > 0xFFFF ? 0xFFFF : s.size());
    out.push_back(static_cast<std::uint8_t>(len & 0xFF));
    out.push_back(static_cast<std::uint8_t>(len >> 8));
    out.insert(out.end(), s.begin(), s.begin() + len);
}

struct Reader {
    const std::vector<std::uint8_t>& d;
    std::size_t pos = 0;
    bool ok = true;
    std::uint32_t u32() {
        if (pos + 4 > d.size()) return ok = false, 0;
        std::uint32_t v = 0;
        for (int i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(d[pos + static_cast<std::size_t>(i)]) << (8 * i);
        pos += 4;
        return v;
    }
    std::string str() {
        if (pos + 2 > d.size()) return ok = false, std::string();
        const std::size_t len = d[pos] | (d[pos + 1] << 8);
        pos += 2;
        if (pos + len > d.size()) return ok = false, std::string();
        std::string s(reinterpret_cast<const char*>(d.data() + pos), len);
        pos += len;
        return s;
    }
};

std::int64_t file_time_ms(const fs::path& p) {
    std::error_code ec;
    const auto t = fs::last_write_time(p, ec);
    if (ec) return 0;
    // file_clock has no portable conversion in C++17; measure against "now" on both clocks.
    using namespace std::chrono;
    const auto now_file = fs::file_time_type::clock::now();
    const auto now_sys = system_clock::now();
    const auto sys = now_sys + duration_cast<system_clock::duration>(t - now_file);
    return duration_cast<milliseconds>(sys.time_since_epoch()).count();
}

// Waits until the file's data is really on the storage, not only in the system's memory.
bool flush_to_storage(const fs::path& path) {
#if defined(_WIN32)
    (void)path;  // only PCs run this, for development
    return true;
#else
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    const bool ok = ::fsync(fd) == 0;
    ::close(fd);
    return ok;
#endif
}

}  // namespace

bool write_file_atomic(const fs::path& path, const void* data, std::size_t size, std::string* error) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    fs::path tmp = path;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out || (size && !out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size)))) {
            if (error) *error = "cannot write " + tmp.string();
            return false;
        }
        out.flush();
        if (!out) {
            if (error) *error = "cannot write " + tmp.string();
            return false;
        }
    }
    // Without this, the new name can reach the storage before the data does. A power cut in
    // between leaves an empty file.
    if (!flush_to_storage(tmp)) {
        if (error) *error = "cannot write " + tmp.string();
        return false;
    }
    fs::rename(tmp, path, ec);  // atomic replace on Linux/Android
    if (ec) {
        if (error) *error = "cannot replace " + path.string() + ": " + ec.message();
        return false;
    }
    return true;
}

SaveStore::SaveStore(fs::path dir, std::uint32_t game_crc, std::string core_name, std::string core_version)
    : dir_(std::move(dir)),
      stem_(crc_hex(game_crc)),
      core_name_(std::move(core_name)),
      core_version_(std::move(core_version)) {}

fs::path SaveStore::sram_path() const { return dir_ / (stem_ + ".srm"); }

fs::path SaveStore::state_path(int slot) const {
    return dir_ / (slot == kAutoSlot ? stem_ + ".auto.state" : stem_ + ".slot" + std::to_string(slot) + ".state");
}

fs::path SaveStore::thumbnail_path(int slot) const {
    fs::path p = state_path(slot);
    p.replace_extension(".bmp");
    return p;
}

std::vector<std::uint8_t> SaveStore::encode_state(const std::vector<std::uint8_t>& raw) const {
    std::vector<std::uint8_t> out(kMagic, kMagic + sizeof kMagic);
    put_u32(out, 1);  // header version
    put_u32(out, static_cast<std::uint32_t>(raw.size()));
    put_u32(out, crc32_of(raw.data(), raw.size()));
    put_str(out, core_name_);
    put_str(out, core_version_);

    uLongf packed = compressBound(static_cast<uLong>(raw.size()));
    const std::size_t header = out.size();
    out.resize(header + packed);
    // Level 1: fast. Saves happen during play, and speed matters more than size.
    if (compress2(out.data() + header, &packed, raw.data(), static_cast<uLong>(raw.size()), 1) != Z_OK) {
        return {};
    }
    out.resize(header + packed);
    return out;
}

std::optional<std::vector<std::uint8_t>> SaveStore::decode_state(const std::vector<std::uint8_t>& file,
                                                                 std::string& warning) const {
    if (file.size() < sizeof kMagic || std::memcmp(file.data(), kMagic, sizeof kMagic) != 0) return std::nullopt;
    Reader r{file, sizeof kMagic};
    const std::uint32_t version = r.u32();
    const std::uint32_t raw_size = r.u32();
    const std::uint32_t crc = r.u32();
    const std::string core = r.str();
    const std::string core_version = r.str();
    if (!r.ok || version != 1 || raw_size > 256u * 1024u * 1024u) return std::nullopt;

    std::vector<std::uint8_t> raw(raw_size);
    uLongf out_size = raw_size;
    if (uncompress(raw.data(), &out_size, file.data() + r.pos, static_cast<uLong>(file.size() - r.pos)) != Z_OK ||
        out_size != raw_size || crc32_of(raw.data(), raw.size()) != crc) {
        return std::nullopt;
    }
    if (core != core_name_ || core_version != core_version_) {
        warning = "This save was made with " + core + " " + core_version + " and may not load correctly.";
    }
    return raw;
}

bool SaveStore::write_state(int slot, const std::vector<std::uint8_t>& raw, std::string* error) const {
    const auto encoded = encode_state(raw);
    if (encoded.empty()) {
        if (error) *error = "could not compress save state";
        return false;
    }
    const fs::path path = state_path(slot);
    if (slot == kAutoSlot) {
        std::error_code ec;
        if (fs::exists(path, ec)) {
            fs::path bak = path;
            bak += ".bak";
            fs::rename(path, bak, ec);
        }
    }
    return write_file_atomic(path, encoded.data(), encoded.size(), error);
}

std::optional<std::vector<std::uint8_t>> SaveStore::read_state_file(const fs::path& path,
                                                                    std::string& warning) const {
    std::string error;
    auto file = read_whole_file(path.string(), error);
    if (!file) return std::nullopt;
    return decode_state(*file, warning);
}

std::optional<std::vector<std::uint8_t>> SaveStore::read_state(int slot, std::string& warning) const {
    const fs::path path = state_path(slot);
    if (auto raw = read_state_file(path, warning)) return raw;
    if (slot == kAutoSlot) {
        fs::path bak = path;
        bak += ".bak";
        if (auto raw = read_state_file(bak, warning)) {
            KHEL_LOGW("newest auto save unreadable, using the previous one");
            return raw;
        }
    }
    return std::nullopt;
}

std::vector<SlotInfo> SaveStore::list_slots() const {
    std::vector<SlotInfo> slots;
    for (int slot = kAutoSlot; slot <= kManualSlots; ++slot) {
        SlotInfo info;
        info.slot = slot;
        std::error_code ec;
        const fs::path p = state_path(slot);
        info.exists = fs::exists(p, ec);
        if (info.exists) info.saved_at_ms = file_time_ms(p);
        slots.push_back(info);
    }
    return slots;
}

}  // namespace khel
