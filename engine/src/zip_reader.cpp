#include "khel/zip_reader.h"

#include <zlib.h>

#include <algorithm>
#include <cstring>

namespace khel {
namespace {

std::uint16_t u16(const std::uint8_t* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }
std::uint32_t u32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

constexpr std::uint32_t kEndOfDirectory = 0x06054b50;
constexpr std::uint32_t kDirectoryEntry = 0x02014b50;
constexpr std::uint32_t kLocalHeader = 0x04034b50;

bool inflate_raw(const std::uint8_t* in, std::size_t in_size, std::vector<std::uint8_t>& out) {
    z_stream zs{};
    if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) return false;  // negative = raw deflate, no zlib header
    zs.next_in = const_cast<Bytef*>(in);
    zs.avail_in = static_cast<uInt>(in_size);
    zs.next_out = out.data();
    zs.avail_out = static_cast<uInt>(out.size());
    const int rc = inflate(&zs, Z_FINISH);
    const bool ok = rc == Z_STREAM_END && zs.total_out == out.size();
    inflateEnd(&zs);
    return ok;
}

}  // namespace

std::optional<ZipEntry> read_zip_entry(const std::vector<std::uint8_t>& zip,
                                       const std::function<bool(const std::string&)>& accept,
                                       std::string& error, std::size_t max_size) {
    const std::size_t n = zip.size();
    const std::uint8_t* d = zip.data();
    if (n < 22) {
        error = "not a zip file";
        return std::nullopt;
    }
    // The end-of-directory record is in the last 64 KB + 22 bytes (it may have a comment).
    std::size_t eocd = n - 22;
    const std::size_t lowest = n > 22 + 65535 ? n - 22 - 65535 : 0;
    while (u32(d + eocd) != kEndOfDirectory) {
        if (eocd == lowest) {
            error = "zip directory not found";
            return std::nullopt;
        }
        --eocd;
    }
    const std::size_t entries = u16(d + eocd + 10);
    std::size_t pos = u32(d + eocd + 16);

    for (std::size_t i = 0; i < entries; ++i) {
        if (pos + 46 > n || u32(d + pos) != kDirectoryEntry) break;
        const unsigned flags = u16(d + pos + 8);
        const unsigned method = u16(d + pos + 10);
        const std::uint32_t crc = u32(d + pos + 16);
        const std::size_t packed = u32(d + pos + 20);
        const std::size_t size = u32(d + pos + 24);
        const std::size_t name_len = u16(d + pos + 28);
        const std::size_t extra_len = u16(d + pos + 30);
        const std::size_t comment_len = u16(d + pos + 32);
        const std::size_t local = u32(d + pos + 42);
        if (pos + 46 + name_len > n) break;
        std::string name(reinterpret_cast<const char*>(d + pos + 46), name_len);
        pos += 46 + name_len + extra_len + comment_len;

        const bool is_dir = !name.empty() && name.back() == '/';
        if (is_dir || !accept(name)) continue;
        if (flags & 1u) {
            error = "encrypted zips are not supported";
            return std::nullopt;
        }
        if (size > max_size) {
            error = "file in zip is too large";
            return std::nullopt;
        }
        if (local + 30 > n || u32(d + local) != kLocalHeader) {
            error = "damaged zip";
            return std::nullopt;
        }
        const std::size_t data_at = local + 30 + u16(d + local + 26) + u16(d + local + 28);
        if (data_at + packed > n) {
            error = "damaged zip";
            return std::nullopt;
        }

        ZipEntry entry{std::move(name), std::vector<std::uint8_t>(size)};
        if (method == 0 && packed == size) {
            std::copy_n(d + data_at, size, entry.data.begin());
        } else if (method == 8) {
            if (!inflate_raw(d + data_at, packed, entry.data)) {
                error = "could not decompress zip";
                return std::nullopt;
            }
        } else {
            error = "unsupported zip compression";
            return std::nullopt;
        }
        if (::crc32(0L, entry.data.data(), static_cast<uInt>(entry.data.size())) != crc) {
            error = "zip checksum mismatch";
            return std::nullopt;
        }
        return entry;
    }
    error = "no game found in zip";
    return std::nullopt;
}

}  // namespace khel
