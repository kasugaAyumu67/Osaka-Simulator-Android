#pragma once

// Complete 85-item catalog and inventory state matching tsu_han.dat 1-to-1.
// Reversed from Inventory_SerializeDat (VA 0x00422990) and Osaka_PickNextShopOffer (VA 0x004452F0).

#include "platform/save_data.h"
#include "render/hg_renderer.h"

#include <cstdint>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace osaka::game {

enum class ItemCategory : uint8_t {
    RoomItem = 0,  // Interactive furniture / toys (4x shop weight in VA 0x004452F0)
    Outfit = 1,    // Uniforms & swimwear (1x shop weight)
    Accessory = 2, // Hats, ears, glasses, wings, tails in OSAKA.hgm (1x shop weight)
    Ending = 3,    // Special "ending" item offered once all 84 other items are owned
};

struct ItemDef {
    const char* id;
    const char* display_name;
    ItemCategory category;
    int32_t price;
    // Optional texture overrides for Outfit items (nullptr if default/not applicable).
    const char* skin_body;
    const char* skin_arm;
    const char* skin_leg;
    const char* skin_neck;
    // Exact OSAKA.hgm scene node name for Accessory visibility toggling (verified via hgm_inspect).
    const char* accessory_node;
    // Exact model04.bin outfit mesh key (e.g. "DYNAMICSCLOTHPINK", "MINISKIRT") and texture override.
    const char* outfit_model;
    const char* outfit_tex;
    // Exact model00.bin room prop key (e.g. "CHAIR", "KOTATSU", "TV") for RoomItem props.
    const char* room_model;
    // Exact texture01.bin TV showcase image ("tv_item*.tga") and outfit preview ("clothR_*.tga").
    const char* tv_item_tex;
    const char* cloth_sprite_tex;
};

// Returns the exact 85-item catalog in alphabetical order matching tsu_han.dat.
std::span<const ItemDef> item_catalog();

const ItemDef* find_item_def(std::string_view id);

// Hides all 36 OSAKA.hgm accessory nodes (headAcce, muneAcce, koshiAcce, etonaBraceletL/R,
// capNeneko, and osageChiyoR/L) matching Osaka_HideAllAccessories (VA 0x0044CA50).
void hide_all_accessory_nodes(osaka::render::HgSceneState& osaka_scene);

// Returns true if the outfit uses a Hirahira dynamic cloth mesh (DYNAMICSCLOTHPINK/BLUE).
bool is_dynamic_cloth_outfit(const ItemDef* outfit);

class InventoryState {
public:
    InventoryState();

    // Resets to a fresh New Game state (starter items unlocked, ClearMode=1).
    void reset_new_game();

    // Loads ownership counts and money from tsu_han.dat SaveData.
    void load_from_save(const osaka::platform::SaveData& save);

    // Writes all 85 items (in exact alphabetical order) and money back into SaveData.
    void store_to_save(osaka::platform::SaveData& save) const;

    bool is_owned(std::string_view id) const;
    int32_t item_count(std::string_view id) const;
    bool unlock(std::string_view id);
    void set_owned(std::string_view id, bool owned);

    int32_t money() const { return money_; }
    void set_money(int32_t yen);
    void add_money(int32_t delta_yen);
    bool spend_money(int32_t price);

    size_t total_items() const { return counts_.size(); }
    size_t unlocked_count() const;
    float collection_ratio() const;

    // Matches Osaka_PickNextShopOffer (VA 0x004452F0):
    // - If only "ending" remains unowned, returns "ending" regardless of price.
    // - Otherwise picks among affordable unowned items with 4x weight for RoomItem.
    const ItemDef* pick_next_shop_offer(std::mt19937& rng) const;

    // Equipped outfit / accessory helpers.
    const ItemDef* equipped_outfit() const;
    const ItemDef* equipped_accessory() const;
    bool equip_outfit(std::string_view id);
    bool equip_accessory(std::string_view id); // empty string removes accessory
    const ItemDef* cycle_owned_outfit();
    const ItemDef* cycle_owned_accessory();

    // Applies equipped outfit textures and accessory node visibility to OSAKA.hgm scene/GPU model.
    void apply_equipment_visuals(osaka::render::HgSceneState& osaka_scene,
                                 osaka::render::HgGpuModel* osaka_gpu,
                                 int face_index = 1) const;

private:
    int find_index(std::string_view id) const;

    int32_t money_ = 0;
    std::vector<int32_t> counts_; // Indexed identically to item_catalog() (85 items)
    int equipped_outfit_idx_ = -1;
    int equipped_accessory_idx_ = -1;
};

} // namespace osaka::game
