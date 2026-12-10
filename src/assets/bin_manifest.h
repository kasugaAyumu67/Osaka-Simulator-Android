#pragma once

// Static TOC and XOR key manifest for the 17 Osaka Simulator .bin archives.
// Reversed from tsu_han.exe (.rdata 0x004E3720..0x004E528F and .text 0x00408220).
// Contains only structural index metadata (offsets, sizes, normalized keys, XOR keys).

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace osaka::assets {

enum class ArchiveKind : uint8_t {
    Model,
    Animation,
    Clipper,
    Sound,
    Texture,
};

struct TocEntry {
    uint32_t offset;
    uint32_t size;
    const char* key;
};

struct ArchiveDescriptor {
    const char* id;                // Short name, e.g. "model00"
    const char* relative_path;     // Relative path in data dir, e.g. "model/model00.bin"
    const char* default_extension; // Logical payload extension, e.g. ".hgm", ".tga", ".wav"
    ArchiveKind kind;
    uint32_t xor_key;              // 32-bit little-endian XOR key (VA 0x00417CD0)
    const TocEntry* entries;
    size_t entry_count;
};

std::span<const ArchiveDescriptor> all_archives();
const ArchiveDescriptor* find_archive(std::string_view id_or_path);
const char* archive_kind_name(ArchiveKind kind);

} // namespace osaka::assets
