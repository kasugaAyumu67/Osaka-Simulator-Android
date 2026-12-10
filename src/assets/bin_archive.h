#pragma once

// Read-only loader for Osaka Simulator's XOR-obfuscated .bin archives.
// Original implementation in tsu_han.exe:
//   - BinArchive_Ctor         (VA 0x00415F50)
//   - BinArchive_ReadFile     (VA 0x00417D10)
//   - BinArchive_XorBuffer    (VA 0x00417CD0)
//   - BinArchive_FindEntry    (VA 0x00416530)
//   - BinArchive_NormalizeKey (VA 0x00416840)

#include "assets/bin_manifest.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace osaka::assets {

// Replicates BinArchive_NormalizeKey (VA 0x00416840):
// 1. Strip extension from last '.'
// 2. Strip directory prefix up to last '/' or '\\'
// 3. Uppercase ASCII letters
// 4. Replace remaining '.' characters with '_'
std::string normalize_key(std::string_view path);

// Replicates BinArchive_XorBuffer (VA 0x00417CD0):
// XORs only floor(size / 4) complete 32-bit little-endian words; trailing 0..3 bytes remain untouched.
void xor_buffer_in_place(std::span<uint8_t> data, uint32_t xor_key);

class BinArchive {
public:
    BinArchive() = default;

    // Loads and decodes a .bin file strictly read-only from data_dir / desc.relative_path.
    bool load(const std::filesystem::path& data_dir,
              const ArchiveDescriptor& desc,
              std::string* error_out = nullptr);

    bool is_loaded() const { return descriptor_ != nullptr; }
    const ArchiveDescriptor* descriptor() const { return descriptor_; }
    size_t raw_size() const { return data_.size(); }
    size_t entry_count() const { return descriptor_ ? descriptor_->entry_count : 0; }

    // Finds payload by raw key or full path (normalized via normalize_key).
    // Returns empty span if not found.
    std::span<const uint8_t> find(std::string_view path_or_key) const;

    // Returns payload slice for the i-th TOC entry (bounds-checked at load time).
    std::span<const uint8_t> entry_bytes(size_t index) const;

private:
    const ArchiveDescriptor* descriptor_ = nullptr;
    std::vector<uint8_t> data_;
    std::unordered_map<std::string, size_t> key_to_index_;
};

} // namespace osaka::assets
