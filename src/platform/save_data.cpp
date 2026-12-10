#include "platform/save_data.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>

namespace osaka::platform {

namespace {

bool read_u8(std::span<const uint8_t> buf, size_t& off, uint8_t& out) {
    if (off + 1u > buf.size()) {
        return false;
    }
    out = buf[off++];
    return true;
}

bool read_u16_le(std::span<const uint8_t> buf, size_t& off, uint16_t& out) {
    if (off + 2u > buf.size()) {
        return false;
    }
    out = static_cast<uint16_t>(static_cast<uint16_t>(buf[off]) |
                                (static_cast<uint16_t>(buf[off + 1u]) << 8));
    off += 2u;
    return true;
}

bool read_u32_le(std::span<const uint8_t> buf, size_t& off, uint32_t& out) {
    if (off + 4u > buf.size()) {
        return false;
    }
    out = static_cast<uint32_t>(buf[off]) |
          (static_cast<uint32_t>(buf[off + 1u]) << 8) |
          (static_cast<uint32_t>(buf[off + 2u]) << 16) |
          (static_cast<uint32_t>(buf[off + 3u]) << 24);
    off += 4u;
    return true;
}

bool read_i32_le(std::span<const uint8_t> buf, size_t& off, int32_t& out) {
    uint32_t raw = 0;
    if (!read_u32_le(buf, off, raw)) {
        return false;
    }
    out = static_cast<int32_t>(raw);
    return true;
}

bool read_f32_le(std::span<const uint8_t> buf, size_t& off, float& out) {
    uint32_t raw = 0;
    if (!read_u32_le(buf, off, raw)) {
        return false;
    }
    std::memcpy(&out, &raw, sizeof(out));
    return true;
}

// MFC CArchive AfxReadStringLength (VA 0x004C92BE) for ANSI CString.
bool read_mfc_cstring(std::span<const uint8_t> buf, size_t& off, std::string& out) {
    uint8_t b0 = 0;
    if (!read_u8(buf, off, b0)) {
        return false;
    }
    uint32_t len = b0;
    if (b0 == 0xFFu) {
        uint16_t w = 0;
        if (!read_u16_le(buf, off, w)) {
            return false;
        }
        if (w == 0xFFFEu) {
            if (!read_u32_le(buf, off, len)) {
                return false;
            }
        } else {
            len = w;
        }
    }
    if (off + len > buf.size()) {
        return false;
    }
    out.assign(reinterpret_cast<const char*>(buf.data() + off), len);
    off += len;
    return true;
}

void write_u16_le(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
}

void write_u32_le(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
}

void write_i32_le(std::vector<uint8_t>& out, int32_t v) {
    write_u32_le(out, static_cast<uint32_t>(v));
}

void write_f32_le(std::vector<uint8_t>& out, float v) {
    uint32_t raw = 0;
    std::memcpy(&raw, &v, sizeof(raw));
    write_u32_le(out, raw);
}

// MFC CArchive AfxWriteStringLength (VA 0x004C91EE) for ANSI CString.
void write_mfc_cstring(std::vector<uint8_t>& out, std::string_view s) {
    const size_t len = s.size();
    if (len < 0xFFu) {
        out.push_back(static_cast<uint8_t>(len));
    } else if (len < 0xFFFEu) {
        out.push_back(0xFFu);
        write_u16_le(out, static_cast<uint16_t>(len));
    } else {
        out.push_back(0xFFu);
        write_u16_le(out, 0xFFFEu);
        write_u32_le(out, static_cast<uint32_t>(len));
    }
    for (char c : s) {
        out.push_back(static_cast<uint8_t>(c));
    }
}

} // namespace

const SaveItem* SaveData::find_item(std::string_view name) const {
    for (const auto& item : items) {
        if (item.name == name) {
            return &item;
        }
    }
    return nullptr;
}

SaveItem* SaveData::find_item(std::string_view name) {
    for (auto& item : items) {
        if (item.name == name) {
            return &item;
        }
    }
    return nullptr;
}

bool SaveData::is_unlocked(std::string_view name) const {
    const auto* item = find_item(name);
    return (item != nullptr) && (item->count > 0);
}

void SaveData::set_item_count(std::string_view name, int32_t count) {
    if (auto* item = find_item(name)) {
        item->count = count;
        return;
    }
    items.push_back(SaveItem{std::string(name), count});
    std::sort(items.begin(), items.end(), [](const SaveItem& a, const SaveItem& b) {
        return a.name < b.name;
    });
}

bool parse_dat_bytes(std::span<const uint8_t> bytes,
                     SaveData& out_save,
                     std::string* error_out) {
    SaveData parsed{};
    size_t off = 0;

    if (!read_u32_le(bytes, off, parsed.version)) {
        if (error_out) {
            *error_out = "Truncated tsu_han.dat header (missing version)";
        }
        return false;
    }
    // Config_LoadDat (VA 0x0045A1E0) rejects version > 0x00010000.
    if (parsed.version > kSaveDataVersion) {
        if (error_out) {
            *error_out = "Unsupported tsu_han.dat version: " + std::to_string(parsed.version);
        }
        return false;
    }

    // Camera_SerializeDat (VA 0x0040D410): distance, target_x, target_y, target_z.
    if (!read_f32_le(bytes, off, parsed.camera_distance) ||
        !read_f32_le(bytes, off, parsed.camera_target[0]) ||
        !read_f32_le(bytes, off, parsed.camera_target[1]) ||
        !read_f32_le(bytes, off, parsed.camera_target[2])) {
        if (error_out) {
            *error_out = "Truncated tsu_han.dat camera block";
        }
        return false;
    }
    if (!std::isfinite(parsed.camera_distance) ||
        !std::isfinite(parsed.camera_target[0]) ||
        !std::isfinite(parsed.camera_target[1]) ||
        !std::isfinite(parsed.camera_target[2])) {
        if (error_out) {
            *error_out = "Non-finite camera state in tsu_han.dat";
        }
        return false;
    }

    // Osaka_Money_SerializeDat (VA 0x00410DB0).
    if (!read_i32_le(bytes, off, parsed.money)) {
        if (error_out) {
            *error_out = "Truncated tsu_han.dat money field";
        }
        return false;
    }

    // Inventory_SerializeDat (VA 0x00422990): int32 count + (CString name, int32 value) * count.
    int32_t item_count = 0;
    if (!read_i32_le(bytes, off, item_count) || item_count < 0 || item_count > 10000) {
        if (error_out) {
            *error_out = "Invalid tsu_han.dat item count: " + std::to_string(item_count);
        }
        return false;
    }

    parsed.items.reserve(static_cast<size_t>(item_count));
    for (int32_t i = 0; i < item_count; ++i) {
        SaveItem item;
        if (!read_mfc_cstring(bytes, off, item.name) || !read_i32_le(bytes, off, item.count)) {
            if (error_out) {
                *error_out = "Truncated tsu_han.dat item entry #" + std::to_string(i);
            }
            return false;
        }
        parsed.items.push_back(std::move(item));
    }

    if (off != bytes.size()) {
        if (error_out) {
            *error_out = "Unexpected trailing bytes in tsu_han.dat (" +
                         std::to_string(bytes.size() - off) + " bytes)";
        }
        return false;
    }

    out_save = std::move(parsed);
    return true;
}

bool load_dat_file(const std::filesystem::path& path,
                   SaveData& out_save,
                   std::string* error_out) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        if (error_out) {
            *error_out = "Failed to open save file: " + path.string();
        }
        return false;
    }
    const std::vector<uint8_t> data((std::istreambuf_iterator<char>(ifs)),
                                    std::istreambuf_iterator<char>());
    return parse_dat_bytes(data, out_save, error_out);
}

bool serialize_dat_bytes(const SaveData& save,
                         std::vector<uint8_t>& out_bytes,
                         std::string* error_out) {
    if (save.items.size() > static_cast<size_t>(std::numeric_limits<int32_t>::max())) {
        if (error_out) {
            *error_out = "Too many save items to serialize";
        }
        return false;
    }
    if (!std::isfinite(save.camera_distance) ||
        !std::isfinite(save.camera_target[0]) ||
        !std::isfinite(save.camera_target[1]) ||
        !std::isfinite(save.camera_target[2])) {
        if (error_out) {
            *error_out = "Refusing to serialize non-finite camera state";
        }
        return false;
    }

    out_bytes.clear();
    out_bytes.reserve(28u + save.items.size() * 16u);

    write_u32_le(out_bytes, save.version);
    write_f32_le(out_bytes, save.camera_distance);
    write_f32_le(out_bytes, save.camera_target[0]);
    write_f32_le(out_bytes, save.camera_target[1]);
    write_f32_le(out_bytes, save.camera_target[2]);
    write_i32_le(out_bytes, save.money);
    write_i32_le(out_bytes, static_cast<int32_t>(save.items.size()));

    for (const auto& item : save.items) {
        write_mfc_cstring(out_bytes, item.name);
        write_i32_le(out_bytes, item.count);
    }
    return true;
}

bool save_dat_file(const std::filesystem::path& path,
                   const SaveData& save,
                   std::string* error_out) {
    std::vector<uint8_t> bytes;
    if (!serialize_dat_bytes(save, bytes, error_out)) {
        return false;
    }
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs) {
        if (error_out) {
            *error_out = "Failed to open save file for writing: " + path.string();
        }
        return false;
    }
    ofs.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    if (!ofs.good()) {
        if (error_out) {
            *error_out = "Write failed for save file: " + path.string();
        }
        return false;
    }
    return true;
}

} // namespace osaka::platform
