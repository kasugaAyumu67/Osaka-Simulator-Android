#pragma once

// Clipper BMP window-mask decoder (color key RGB(0,255,0) = 0x00FF00).
// Reversed from Clipper_LoadMask (VA 0x00427920), ClipperBmp_Ctor (VA 0x00456980),
// ClipperBmp_BuildRegion (VA 0x00456A60), and App_System_HitTestCursor (VA 0x00459BF0).

#include "assets/bin_archive.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace osaka::platform {

struct ClipperMask {
    uint32_t width = 0;
    uint32_t height = 0;
    // Row-major top-to-bottom alpha mask: 255 = opaque interior, 0 = transparent (green key).
    std::vector<uint8_t> alpha;

    bool is_opaque(uint32_t x, uint32_t y) const {
        if (x >= width || y >= height) {
            return false;
        }
        return alpha[static_cast<size_t>(y) * width + x] != 0u;
    }

    size_t opaque_pixel_count() const;
};

// Decodes an uncompressed Windows BMP (8-bit paletted, 24-bit BGR, or 32-bit BGRA)
// into a binary ClipperMask using the original pure-green color key (0, 255, 0).
bool decode_clipper_bmp(std::span<const uint8_t> bmp_bytes,
                        ClipperMask& out_mask,
                        std::string* error_out = nullptr);

// Loads CLIPPER_<width>_<height>.bmp from clipper00.bin.
bool load_clipper_mask(const osaka::assets::BinArchive& clipper_archive,
                       uint32_t width,
                       uint32_t height,
                       ClipperMask& out_mask,
                       std::string* error_out = nullptr);

// Matches App_System_HitTestCursor (VA 0x00459BF0): returns true when (x, y) lies outside
// the inner circle (radius = min(w, h) * inner_ratio) so clicking drags the frameless window.
bool clipper_is_drag_border(int32_t x,
                            int32_t y,
                            int32_t width,
                            int32_t height,
                            float inner_ratio = 0.35f);

} // namespace osaka::platform
