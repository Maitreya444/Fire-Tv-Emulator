// bmp.h — writes a picture as a 24-bit .bmp file (Android's BitmapFactory reads it).
// Used for save-slot screenshots; BMP needs no extra library.
#pragma once

#include "khel/core.h"

#include <cstdint>
#include <vector>

namespace khel {

// Converts a frame in the core's pixel format into BMP file bytes.
std::vector<std::uint8_t> encode_bmp(const std::uint8_t* pixels, unsigned width, unsigned height,
                                     std::size_t pitch, PixelFormat format);

}  // namespace khel
