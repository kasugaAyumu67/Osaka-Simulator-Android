#include "platform/clipper.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace osaka::platform {

namespace {

uint16_t read_u16(const uint8_t* p) {
    return static_cast<uint16_t>(static_cast<uint16_t>(p[0]) |
                                 (static_cast<uint16_t>(p[1]) << 8));
}

uint32_t read_u32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

int32_t read_i32(const uint8_t* p) {
    return static_cast<int32_t>(read_u32(p));
}

bool is_green_key(uint8_t r, uint8_t g, uint8_t b) {
    return (r == 0u) && (g == 255u) && (b == 0u);
}

} // namespace

size_t ClipperMask::opaque_pixel_count() const {
    size_t count = 0;
    for (uint8_t a : alpha) {
        if (a != 0u) {
            ++count;
        }
    }
    return count;
}

bool decode_clipper_bmp(std::span<const uint8_t> bmp_bytes,
                        ClipperMask& out_mask,
                        std::string* error_out) {
    if (bmp_bytes.size() < 54u || bmp_bytes[0] != 'B' || bmp_bytes[1] != 'M') {
        if (error_out) {
            *error_out = "Invalid BMP signature or truncated header";
        }
        return false;
    }

    const uint32_t pixel_offset = read_u32(bmp_bytes.data() + 10);
    const uint32_t dib_size = read_u32(bmp_bytes.data() + 14);
    if (dib_size < 40u || 14u + dib_size > bmp_bytes.size()) {
        if (error_out) {
            *error_out = "Unsupported BMP DIB header size: " + std::to_string(dib_size);
        }
        return false;
    }

    const int32_t raw_w = read_i32(bmp_bytes.data() + 18);
    const int32_t raw_h = read_i32(bmp_bytes.data() + 22);
    const uint16_t bpp = read_u16(bmp_bytes.data() + 28);
    const uint32_t compression = read_u32(bmp_bytes.data() + 30);
    const uint32_t colors_used = read_u32(bmp_bytes.data() + 46);

    if (raw_w <= 0 || raw_h == 0 || raw_w > 8192 || std::abs(raw_h) > 8192) {
        if (error_out) {
            *error_out = "Invalid BMP dimensions";
        }
        return false;
    }
    if (compression != 0u) {
        if (error_out) {
            *error_out = "Unsupported compressed BMP (compression=" +
                         std::to_string(compression) + ")";
        }
        return false;
    }
    if (bpp != 8u && bpp != 24u && bpp != 32u) {
        if (error_out) {
            *error_out = "Unsupported BMP bit depth: " + std::to_string(bpp);
        }
        return false;
    }

    const uint32_t width = static_cast<uint32_t>(raw_w);
    const uint32_t height = static_cast<uint32_t>(std::abs(raw_h));
    const bool top_down = (raw_h < 0);

    const uint32_t bytes_per_pixel = bpp / 8u;
    const size_t row_stride = ((static_cast<size_t>(width) * bytes_per_pixel) + 3u) & ~size_t{3u};
    if (pixel_offset > bmp_bytes.size() ||
        row_stride * height > bmp_bytes.size() - pixel_offset) {
        if (error_out) {
            *error_out = "Truncated BMP pixel payload";
        }
        return false;
    }

    // Palette table for 8-bit paletted BMPs (BGR0 quads immediately following DIB header).
    const size_t palette_offset = 14u + dib_size;
    const uint32_t palette_entries = (bpp == 8u) ? ((colors_used == 0u) ? 256u : colors_used) : 0u;
    if (bpp == 8u && palette_offset + static_cast<size_t>(palette_entries) * 4u > bmp_bytes.size()) {
        if (error_out) {
            *error_out = "Truncated 8-bit BMP color palette";
        }
        return false;
    }

    ClipperMask mask;
    mask.width = width;
    mask.height = height;
    mask.alpha.resize(static_cast<size_t>(width) * height, 255u);

    for (uint32_t y = 0; y < height; ++y) {
        const uint32_t src_row = top_down ? y : (height - 1u - y);
        const uint8_t* row_ptr = bmp_bytes.data() + pixel_offset + src_row * row_stride;
        uint8_t* dst_row = mask.alpha.data() + static_cast<size_t>(y) * width;

        if (bpp == 8u) {
            for (uint32_t x = 0; x < width; ++x) {
                const uint8_t idx = row_ptr[x];
                if (idx >= palette_entries) {
                    dst_row[x] = 255u;
                    continue;
                }
                const uint8_t* entry = bmp_bytes.data() + palette_offset + static_cast<size_t>(idx) * 4u;
                const uint8_t b = entry[0];
                const uint8_t g = entry[1];
                const uint8_t r = entry[2];
                dst_row[x] = is_green_key(r, g, b) ? 0u : 255u;
            }
        } else {
            for (uint32_t x = 0; x < width; ++x) {
                const uint8_t* px = row_ptr + static_cast<size_t>(x) * bytes_per_pixel;
                const uint8_t b = px[0];
                const uint8_t g = px[1];
                const uint8_t r = px[2];
                dst_row[x] = is_green_key(r, g, b) ? 0u : 255u;
            }
        }
    }

    out_mask = std::move(mask);
    return true;
}

bool load_clipper_mask(const osaka::assets::BinArchive& clipper_archive,
                       uint32_t width,
                       uint32_t height,
                       ClipperMask& out_mask,
                       std::string* error_out) {
    const std::string key = "clipper/clipper_" + std::to_string(width) + "_" +
                            std::to_string(height) + ".bmp";
    const auto bytes = clipper_archive.find(key);
    if (bytes.empty()) {
        if (error_out) {
            *error_out = "Clipper mask not found in archive: " + key;
        }
        return false;
    }
    return decode_clipper_bmp(bytes, out_mask, error_out);
}

bool clipper_is_drag_border(int32_t x,
                            int32_t y,
                            int32_t width,
                            int32_t height,
                            float inner_ratio) {
    const float min_dim = static_cast<float>(std::min(width, height));
    const float radius = min_dim * inner_ratio;
    const float dx = static_cast<float>(x) - static_cast<float>(width) * 0.5f;
    const float dy = static_cast<float>(y) - static_cast<float>(height) * 0.5f;
    return (dx * dx + dy * dy) >= (radius * radius);
}

} // namespace osaka::platform
