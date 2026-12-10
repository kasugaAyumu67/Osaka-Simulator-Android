#include "assets/bin_archive.h"

#include <fstream>
#include <sstream>

namespace osaka::assets {

namespace {

char ascii_upper(char ch) {
    if (ch >= 'a' && ch <= 'z') {
        return static_cast<char>(ch - ('a' - 'A'));
    }
    return ch;
}

} // namespace

std::string normalize_key(std::string_view path) {
    // 1. Strip extension after last '.' (BinArchive_NormalizeKey, VA 0x00416840)
    const size_t last_dot = path.rfind('.');
    const std::string_view without_ext =
        (last_dot == std::string_view::npos) ? path : path.substr(0, last_dot);

    // 2. Strip directory prefix up to last '/' or '\\'
    const size_t last_sep = without_ext.find_last_of("/\\");
    const std::string_view stem =
        (last_sep == std::string_view::npos) ? without_ext : without_ext.substr(last_sep + 1);

    // 3. Uppercase ASCII and replace remaining '.' with '_'
    std::string result;
    result.reserve(stem.size());
    for (char ch : stem) {
        if (ch == '.') {
            result.push_back('_');
        } else {
            result.push_back(ascii_upper(ch));
        }
    }
    return result;
}

void xor_buffer_in_place(std::span<uint8_t> data, uint32_t xor_key) {
    const uint8_t key_bytes[4] = {
        static_cast<uint8_t>(xor_key & 0xFFu),
        static_cast<uint8_t>((xor_key >> 8) & 0xFFu),
        static_cast<uint8_t>((xor_key >> 16) & 0xFFu),
        static_cast<uint8_t>((xor_key >> 24) & 0xFFu),
    };

    // Exact match to BinArchive_XorBuffer (VA 0x00417CD0): only complete 4-byte words are XORed.
    const size_t xor_len = (data.size() / 4u) * 4u;
    for (size_t i = 0; i < xor_len; ++i) {
        data[i] ^= key_bytes[i & 3u];
    }
}

bool BinArchive::load(const std::filesystem::path& data_dir,
                      const ArchiveDescriptor& desc,
                      std::string* error_out) {
    descriptor_ = nullptr;
    data_.clear();
    key_to_index_.clear();

    const std::filesystem::path full_path = data_dir / desc.relative_path;
    std::ifstream file(full_path, std::ios::binary | std::ios::ate);
    if (!file) {
        if (error_out) {
            *error_out = "Failed to open archive: " + full_path.string();
        }
        return false;
    }

    const std::streampos end_pos = file.tellg();
    if (end_pos < 0) {
        if (error_out) {
            *error_out = "Failed to determine file size: " + full_path.string();
        }
        return false;
    }

    const size_t file_size = static_cast<size_t>(end_pos);
    std::vector<uint8_t> buffer(file_size);
    file.seekg(0, std::ios::beg);
    if (file_size > 0 && !file.read(reinterpret_cast<char*>(buffer.data()),
                                    static_cast<std::streamsize>(file_size))) {
        if (error_out) {
            *error_out = "Failed to read archive bytes: " + full_path.string();
        }
        return false;
    }

    // Validate all TOC bounds before publishing state.
    std::unordered_map<std::string, size_t> lookup;
    lookup.reserve(desc.entry_count);
    for (size_t i = 0; i < desc.entry_count; ++i) {
        const TocEntry& entry = desc.entries[i];
        const uint64_t end_offset =
            static_cast<uint64_t>(entry.offset) + static_cast<uint64_t>(entry.size);
        if (end_offset > file_size) {
            if (error_out) {
                std::ostringstream oss;
                oss << "TOC entry '" << entry.key << "' out of bounds in " << desc.relative_path
                    << " (offset=" << entry.offset << ", size=" << entry.size
                    << ", file_size=" << file_size << ")";
                *error_out = oss.str();
            }
            return false;
        }
        lookup.emplace(entry.key, i);
    }

    xor_buffer_in_place(buffer, desc.xor_key);

    descriptor_ = &desc;
    data_ = std::move(buffer);
    key_to_index_ = std::move(lookup);
    return true;
}

std::span<const uint8_t> BinArchive::find(std::string_view path_or_key) const {
    if (!descriptor_) {
        return {};
    }
    const std::string key = normalize_key(path_or_key);
    const auto it = key_to_index_.find(key);
    if (it == key_to_index_.end()) {
        return {};
    }
    return entry_bytes(it->second);
}

std::span<const uint8_t> BinArchive::entry_bytes(size_t index) const {
    if (!descriptor_ || index >= descriptor_->entry_count) {
        return {};
    }
    const TocEntry& entry = descriptor_->entries[index];
    return std::span<const uint8_t>(data_.data() + entry.offset, entry.size);
}

} // namespace osaka::assets
