#pragma once

// Unified Hg chunk stream parser for .hgm (models) and .hga (animations).
// Reversed from Hg_ParseChunkStream (VA 0x0045EDE0), Hg_ReadPackedFields (VA 0x00475180),
// and Hg_CalcVertexStride (VA 0x00475130).

#include "hg/hg_types.h"

#include <cstdint>
#include <span>
#include <string>

namespace osaka::hg {

// Replicates Hg_CalcVertexStride (VA 0x00475130) using g_HgVertexBitStrides (VA 0x004E6524).
uint32_t calc_vertex_stride(uint32_t fvf_mask);

// Parses a complete .hgm or .hga chunk stream into out_file.
// Returns false on malformed chunks, bounds violations, unknown chunk types, or leftover payload bytes.
bool parse_hg_stream(std::span<const uint8_t> bytes,
                     HgFile& out_file,
                     uint32_t chunk_mask = 0xFFFFFFFFu,
                     std::string* error_out = nullptr);

// Verifies that all floats are finite (no NaN/Inf) and all geometry indices are in bounds.
bool validate_hg_file(const HgFile& file, std::string* error_out = nullptr);

} // namespace osaka::hg
