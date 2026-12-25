#include "khel/bmp.h"

namespace khel {
namespace {

void put16(std::vector<std::uint8_t>& o, unsigned v) {
    o.push_back(static_cast<std::uint8_t>(v));
    o.push_back(static_cast<std::uint8_t>(v >> 8));
}
void put32(std::vector<std::uint8_t>& o, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) o.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}

}  // namespace

std::vector<std::uint8_t> encode_bmp(const std::uint8_t* pixels, unsigned width, unsigned height,
                                     std::size_t pitch, PixelFormat format) {
    const std::size_t row = (static_cast<std::size_t>(width) * 3 + 3) & ~static_cast<std::size_t>(3);
    const std::size_t image = row * height;
    std::vector<std::uint8_t> out;
    out.reserve(54 + image);
    out.push_back('B');
    out.push_back('M');
    put32(out, static_cast<std::uint32_t>(54 + image));
    put32(out, 0);
    put32(out, 54);
    put32(out, 40);  // BITMAPINFOHEADER
    put32(out, width);
    put32(out, height);  // positive height = rows stored bottom-up
    put16(out, 1);
    put16(out, 24);
    put32(out, 0);
    put32(out, static_cast<std::uint32_t>(image));
    put32(out, 2835);
    put32(out, 2835);
    put32(out, 0);
    put32(out, 0);

    for (unsigned yy = height; yy-- > 0;) {
        const std::uint8_t* src = pixels + yy * pitch;
        std::size_t written = 0;
        for (unsigned x = 0; x < width; ++x) {
            std::uint8_t r, g, b;
            if (format == PixelFormat::XRGB8888) {
                b = src[x * 4 + 0];
                g = src[x * 4 + 1];
                r = src[x * 4 + 2];
            } else {
                const unsigned p = src[x * 2] | (src[x * 2 + 1] << 8);
                if (format == PixelFormat::RGB565) {
                    r = static_cast<std::uint8_t>(((p >> 11) & 0x1F) * 255 / 31);
                    g = static_cast<std::uint8_t>(((p >> 5) & 0x3F) * 255 / 63);
                } else {  // 0RGB1555
                    r = static_cast<std::uint8_t>(((p >> 10) & 0x1F) * 255 / 31);
                    g = static_cast<std::uint8_t>(((p >> 5) & 0x1F) * 255 / 31);
                }
                b = static_cast<std::uint8_t>((p & 0x1F) * 255 / 31);
            }
            out.push_back(b);  // BMP stores blue, green, red
            out.push_back(g);
            out.push_back(r);
            written += 3;
        }
        for (; written < row; ++written) out.push_back(0);
    }
    return out;
}

}  // namespace khel
