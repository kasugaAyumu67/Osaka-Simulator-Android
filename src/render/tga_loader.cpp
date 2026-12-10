#include "render/tga_loader.h"

#include <algorithm>
#include <cstring>

namespace osaka::render {

namespace {

uint16_t read_le16(std::span<const uint8_t> s, size_t off) {
    return static_cast<uint16_t>(s[off]) | static_cast<uint16_t>(s[off + 1] << 8);
}

void decode_pixel(const uint8_t* src, uint8_t bpp, bool grayscale, uint8_t dst[4]) {
    if (grayscale && bpp == 8) {
        dst[0] = src[0];
        dst[1] = src[0];
        dst[2] = src[0];
        dst[3] = 255;
        return;
    }
    if (bpp == 16) {
        const uint16_t v =
            static_cast<uint16_t>(src[0]) | static_cast<uint16_t>(src[1] << 8);
        const uint8_t b = static_cast<uint8_t>((v & 0x1Fu) * 255u / 31u);
        const uint8_t g = static_cast<uint8_t>(((v >> 5) & 0x1Fu) * 255u / 31u);
        const uint8_t r = static_cast<uint8_t>(((v >> 10) & 0x1Fu) * 255u / 31u);
        const uint8_t a = ((v & 0x8000u) != 0u) ? 255u : 0u;
        dst[0] = r;
        dst[1] = g;
        dst[2] = b;
        dst[3] = a;
        return;
    }
    if (bpp == 24) {
        dst[0] = src[2];
        dst[1] = src[1];
        dst[2] = src[0];
        dst[3] = 255;
        return;
    }
    // 32-bit BGRA
    dst[0] = src[2];
    dst[1] = src[1];
    dst[2] = src[0];
    dst[3] = src[3];
}

} // namespace

bool decode_tga(std::span<const uint8_t> bytes, RgbaImage& out_image, std::string* error_out) {
    out_image = RgbaImage{};
    auto fail = [&](const std::string& msg) {
        if (error_out) {
            *error_out = msg;
        }
        return false;
    };

    if (bytes.size() < 18u) {
        return fail("TGA buffer smaller than 18-byte header");
    }

    const uint8_t id_len = bytes[0];
    const uint8_t color_map_type = bytes[1];
    const uint8_t image_type = bytes[2];
    const uint16_t cmap_len = read_le16(bytes, 5);
    const uint8_t cmap_entry_bits = bytes[7];
    const uint16_t width = read_le16(bytes, 12);
    const uint16_t height = read_le16(bytes, 14);
    const uint8_t bpp = bytes[16];
    const uint8_t descriptor = bytes[17];

    const bool is_rle = (image_type == 10u || image_type == 11u);
    const bool is_gray = (image_type == 3u || image_type == 11u);
    if (image_type != 2u && image_type != 3u && image_type != 10u && image_type != 11u) {
        return fail("Unsupported TGA image_type=" + std::to_string(image_type));
    }
    if (width == 0u || height == 0u || width > 8192u || height > 8192u) {
        return fail("Invalid TGA dimensions");
    }
    if (bpp != 8u && bpp != 16u && bpp != 24u && bpp != 32u) {
        return fail("Unsupported TGA bpp=" + std::to_string(bpp));
    }
    if (is_gray && bpp != 8u) {
        return fail("Unsupported grayscale TGA bpp=" + std::to_string(bpp));
    }

    const size_t cmap_bytes =
        (color_map_type != 0u) ? static_cast<size_t>(cmap_len) * ((cmap_entry_bits + 7u) / 8u) : 0u;
    size_t pos = 18u + id_len + cmap_bytes;
    if (pos > bytes.size()) {
        return fail("Truncated TGA header/ID/colormap");
    }

    const size_t bytes_per_pixel = bpp / 8u;
    const size_t pixel_count = static_cast<size_t>(width) * static_cast<size_t>(height);
    std::vector<uint8_t> rgba(pixel_count * 4u);

    if (!is_rle) {
        const size_t needed = pixel_count * bytes_per_pixel;
        if (bytes.size() - pos < needed) {
            return fail("Truncated uncompressed TGA pixel data");
        }
        for (size_t i = 0; i < pixel_count; ++i) {
            decode_pixel(bytes.data() + pos + i * bytes_per_pixel,
                         bpp,
                         is_gray,
                         rgba.data() + i * 4u);
        }
    } else {
        size_t decoded = 0;
        while (decoded < pixel_count) {
            if (pos >= bytes.size()) {
                return fail("Truncated RLE TGA packet header");
            }
            const uint8_t hdr = bytes[pos++];
            const size_t count = static_cast<size_t>(hdr & 0x7Fu) + 1u;
            if (decoded + count > pixel_count) {
                return fail("RLE TGA packet overflows pixel buffer");
            }
            if ((hdr & 0x80u) != 0u) {
                if (bytes.size() - pos < bytes_per_pixel) {
                    return fail("Truncated RLE TGA run pixel");
                }
                uint8_t px[4];
                decode_pixel(bytes.data() + pos, bpp, is_gray, px);
                pos += bytes_per_pixel;
                for (size_t k = 0; k < count; ++k) {
                    std::memcpy(rgba.data() + (decoded + k) * 4u, px, 4u);
                }
            } else {
                const size_t raw_bytes = count * bytes_per_pixel;
                if (bytes.size() - pos < raw_bytes) {
                    return fail("Truncated RLE TGA raw packet");
                }
                for (size_t k = 0; k < count; ++k) {
                    decode_pixel(bytes.data() + pos + k * bytes_per_pixel,
                                 bpp,
                                 is_gray,
                                 rgba.data() + (decoded + k) * 4u);
                }
                pos += raw_bytes;
            }
            decoded += count;
        }
    }

    // Flip vertically when origin is bottom-left (bit 5 == 0) so row 0 is always top-left (D3D8 UV).
    const bool origin_top = (descriptor & 0x20u) != 0u;
    if (!origin_top) {
        const size_t row_bytes = static_cast<size_t>(width) * 4u;
        std::vector<uint8_t> tmp(row_bytes);
        for (uint32_t y = 0; y < height / 2u; ++y) {
            uint8_t* top_row = rgba.data() + static_cast<size_t>(y) * row_bytes;
            uint8_t* bot_row = rgba.data() + static_cast<size_t>(height - 1u - y) * row_bytes;
            std::memcpy(tmp.data(), top_row, row_bytes);
            std::memcpy(top_row, bot_row, row_bytes);
            std::memcpy(bot_row, tmp.data(), row_bytes);
        }
    }

    bool any_transparent = false;
    if (bpp == 32u || bpp == 16u) {
        for (size_t i = 0; i < pixel_count; ++i) {
            if (rgba[i * 4u + 3u] < 255u) {
                any_transparent = true;
                break;
            }
        }
    }

    out_image.width = width;
    out_image.height = height;
    out_image.has_alpha_channel = any_transparent;
    out_image.pixels = std::move(rgba);
    return true;
}

} // namespace osaka::render
