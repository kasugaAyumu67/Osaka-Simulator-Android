#pragma once

// Portable, bounds-checked TGA decoder for Osaka Simulator textures (texture00..04.bin).
// Supports uncompressed (types 2, 3) and RLE (types 10, 11) in 8, 16, 24, and 32 bpp.
// Outputs tightly packed RGBA8 pixels in top-to-bottom order (matching Direct3D 8 UV origin).

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace osaka::render {

struct RgbaImage {
    uint32_t width = 0;
    uint32_t height = 0;
    bool has_alpha_channel = false;
    std::vector<uint8_t> pixels; // RGBA8, size == width * height * 4, row 0 = top
};

bool decode_tga(std::span<const uint8_t> bytes, RgbaImage& out_image, std::string* error_out = nullptr);

} // namespace osaka::render
