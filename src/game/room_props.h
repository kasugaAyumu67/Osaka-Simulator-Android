#pragma once

// Manages all 25 interactive room props from model00.bin and all 10 3D outfit meshes from model04.bin.
// Reversed from Osaka_LoadModels (VA 0x0042CD60).

#include "assets/bin_archive.h"
#include "game/item_catalog.h"
#include "game/osaka_fsm.h"
#include "render/gl_loader.h"
#include "render/hg_renderer.h"

#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace osaka::game {

struct PropAsset {
    std::string item_id;        // Logical item ID in tsu_han.dat (e.g. "chair", "kotatsu")
    std::string model_key;      // Key in model00.bin (e.g. "CHAIR", "KOTATSU")
    std::string init_node_name; // Authoritative <item>Init transform node name in model00.bin
    bool permanent_in_room = true; // Derived from <item>Init rest_visible in .hgm (18 permanent, 5 handheld)
    bool visible_now = false;
    osaka::render::HgSceneState scene;
    osaka::render::HgGpuModel gpu;
    osaka::render::Vec3 bound_center{0.0f, 0.0f, 0.0f};
    float bound_radius = 50.0f;

    // Populates a non-destructive preview HgSceneState with handheld root visibility forced ON
    // (keeping broken TV debris hidden) and world matrices updated to preview_mat.
    void build_preview_scene(osaka::render::HgSceneState& out_scene,
                             const osaka::render::Mat4& preview_mat) const;
};

struct OutfitMeshAsset {
    std::string model_key; // Key in model04.bin (e.g. "DYNAMICSCLOTHPINK", "MINISKIRT")
    osaka::render::HgSceneState scene;
    osaka::render::HgGpuModel gpu;
};

class RoomPropsManager {
public:
    // Parses all model00.bin room props and model04.bin outfit meshes (read-only).
    bool init(const osaka::assets::BinArchive& model00,
              const osaka::assets::BinArchive& model04,
              std::string* error_out = nullptr);

    // Uploads all prop & outfit geometry buffers to OpenGL (safe to re-call after GL context recreate).
    void upload_gpu(const osaka::gl::Functions& gl);
    void reset_gpu_handles();
    void destroy_gpu(const osaka::gl::Functions& gl);

    // Synchronizes room prop visibility with InventoryState and animates active props
    // in lockstep with OsakaController's current .hga animation clip.
    void update(const InventoryState& inventory, const OsakaController& osaka);

    // Renders all currently visible unlocked room furniture and active routine props.
    void draw_room_props(const osaka::gl::Functions& gl,
                         osaka::render::HgRenderer& renderer,
                         const osaka::render::Mat4& view_proj,
                         const osaka::render::LightParams& light) const;

    // Renders Osaka's currently equipped 3D outfit mesh (from model04.bin) skinned to osaka_scene.
    // Respects HirahiraMode (FUN_0044D510): when false, dynamic cloth dresses fall back to static CLOTH.
    void draw_osaka_outfit(const osaka::gl::Functions& gl,
                           osaka::render::HgRenderer& renderer,
                           const InventoryState& inventory,
                           const osaka::render::HgSceneState& osaka_scene,
                           const osaka::render::Mat4& view_proj,
                           const osaka::render::LightParams& light,
                           bool hirahira_mode = true);

    const PropAsset* find_prop(std::string_view item_id) const;
    PropAsset* find_prop(std::string_view item_id);
    const OutfitMeshAsset* find_outfit_mesh(std::string_view model_key) const;

    size_t loaded_prop_count() const { return props_.size(); }
    size_t loaded_outfit_mesh_count() const { return outfits_.size(); }
    size_t visible_prop_count() const;

private:
    std::vector<std::unique_ptr<PropAsset>> props_;
    std::unordered_map<std::string, PropAsset*> prop_by_item_;

    std::vector<std::unique_ptr<OutfitMeshAsset>> outfits_;
    std::unordered_map<std::string, OutfitMeshAsset*> outfit_by_key_;
};

} // namespace osaka::game
