#pragma once

// Binary save file (tsu_han.dat) parser and serializer with byte-for-byte MFC CArchive parity.
// Reversed from Config_LoadDat (VA 0x0045A1E0), Config_SaveDat (VA 0x0045A2F0),
// App_System_SerializeDat (VA 0x004597B0), Camera_SerializeDat (VA 0x0040D410),
// Osaka_Money_SerializeDat (VA 0x00410DB0), and Inventory_SerializeDat (VA 0x00422990).

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace osaka::platform {

constexpr uint32_t kSaveDataVersion = 0x00010000u;

struct SaveItem {
    std::string name;
    int32_t count = 0;

    bool operator==(const SaveItem& other) const = default;
};

struct SaveData {
    uint32_t version = kSaveDataVersion;
    float camera_distance = 1200.0f;
    float camera_target[3] = {0.0f, 0.0f, 0.0f};
    int32_t money = 0;
    std::vector<SaveItem> items;

    const SaveItem* find_item(std::string_view name) const;
    SaveItem* find_item(std::string_view name);
    bool is_unlocked(std::string_view name) const;
    void set_item_count(std::string_view name, int32_t count);
};

bool parse_dat_bytes(std::span<const uint8_t> bytes,
                     SaveData& out_save,
                     std::string* error_out = nullptr);

bool load_dat_file(const std::filesystem::path& path,
                   SaveData& out_save,
                   std::string* error_out = nullptr);

bool serialize_dat_bytes(const SaveData& save,
                         std::vector<uint8_t>& out_bytes,
                         std::string* error_out = nullptr);

bool save_dat_file(const std::filesystem::path& path,
                   const SaveData& save,
                   std::string* error_out = nullptr);

} // namespace osaka::platform
