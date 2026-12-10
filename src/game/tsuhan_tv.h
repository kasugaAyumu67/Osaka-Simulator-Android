#pragma once

// TSU_HANTV 3D shopping channel controller, TVAnimateTexture, 8-digit MoneyDial, and yen economy.
// Reversed from TsuHanTV_LoadAnimations (VA 0x00424660), TsuHanTV_StartBroadcast (VA 0x004257A0),
// TsuHanTV_Update (VA 0x00425AD0), TsuHanTV_RenderMoneyDial (VA 0x00425F10),
// TsuHanTV_RenderItemPreview (VA 0x00426090), and TsuHanTV_HitTestBuyButton (VA 0x00426860).

#include "assets/bin_archive.h"
#include "audio/sound_manager.h"
#include "game/item_catalog.h"
#include "game/room_props.h"
#include "hg/hg_types.h"
#include "render/gl_loader.h"
#include "render/hg_renderer.h"

#include <cstdint>
#include <random>
#include <string>

namespace osaka::game {

enum class ShopState : uint8_t {
    Inactive = 0,
    Broadcasting = 1,
    RollingMoney = 2,
    Closing = 3,
};

enum class PurchaseResult : uint8_t {
    Ok = 0,
    NoActiveOffer = 1,
    InsufficientFunds = 2,
    AlreadyOwned = 3,
    TriggeredEnding = 4,
};

class TsuHanTVController {
public:
    // Loads model01/{TSU_HANTV,TVANIMATETEXTURE,MONEYDIAL} and
    // animation01/{TSU_HANTV,TSU_HANTVENDING,TVANIMATETEXTURE}.
    bool init(const osaka::assets::BinArchive& model01,
              const osaka::assets::BinArchive& animation01,
              std::string* error_out = nullptr);

    // Lightweight initialization for offline unit tests without .bin archives.
    void init_headless();

    void upload_gpu(const osaka::gl::Functions& gl);
    void reset_gpu_handles();
    void destroy_gpu(const osaka::gl::Functions& gl);

    // Starts a TSU_HANTV broadcast for the specified offer (VA 0x004257A0).
    // Plays "tvJingle" if audio is provided.
    bool start_broadcast(const ItemDef* offer,
                         int32_t current_money,
                         osaka::audio::SoundManager* audio = nullptr);

    // Attempts to purchase the active offer (VA 0x00425AD0 / 0x00426860).
    // Deducts yen, unlocks item, plays "tvRegi", and begins rolling the 8-digit MoneyDial.
    PurchaseResult purchase_current_offer(InventoryState& inventory,
                                          osaka::audio::SoundManager* audio = nullptr);

    // Cancels / closes the current broadcast (plays "cancel").
    void dismiss_broadcast(osaka::audio::SoundManager* audio = nullptr);

    // Advances passive yen accrual, periodic broadcast scheduling, broadcast animation,
    // and smooth money-dial roll animation.
    void update(float dt_seconds,
                InventoryState& inventory,
                std::mt19937& rng,
                osaka::audio::SoundManager* audio = nullptr);

    // Exact buy-button hit-test matching TsuHanTV_HitTestBuyButton (VA 0x00426860):
    // local_x in [-32000, 0) and local_y in [0, +24000) in TvRoot space.
    bool hit_test_buy_button(float screen_x,
                             float screen_y,
                             int viewport_w,
                             int viewport_h) const;

    // Projection & transform helpers exposed for deterministic NDC frustum verification in CTest.
    static osaka::render::Mat4 compute_ui_view_proj(int viewport_w, int viewport_h);
    static osaka::render::Mat4 compute_tv_root_matrix(int viewport_w, int viewport_h);
    static osaka::render::Mat4 compute_item_preview_matrix(const osaka::render::Vec3& bound_center,
                                                           float bound_radius,
                                                           float spin_rad,
                                                           int viewport_w,
                                                           int viewport_h);

    // Renders the full 3D TSU_HANTV overlay in cameraIndi orthographic projection:
    // TVAnimateTexture screen backdrop, TSU_HANTV frame + Chiyo-chichi + itemNamePlate +
    // clothSpriteImage (for outfits) OR rotating 3D prop/accessory preview,
    // and 8 rotating MoneyDial digit drums.
    void draw(const osaka::gl::Functions& gl,
              osaka::render::HgRenderer& renderer,
              const RoomPropsManager* props,
              const osaka::render::HgSceneState* osaka_scene,
              const osaka::render::HgGpuModel* osaka_gpu,
              int viewport_w,
              int viewport_h);

    // Returns true once after the player purchases the special "ending" item.
    bool consume_ending_requested();

    // Builds an ASCII debug summary (only shown when --debug / F3 overlay is active).
    std::string build_hud_text(const InventoryState& inventory) const;

    ShopState state() const { return state_; }
    bool is_active() const { return state_ != ShopState::Inactive; }
    bool is_ending_offer() const { return is_ending_offer_; }
    const ItemDef* current_offer() const { return current_offer_; }
    int32_t displayed_money() const { return static_cast<int32_t>(displayed_money_ + 0.5f); }
    float broadcast_elapsed() const { return broadcast_elapsed_; }

    void set_auto_broadcast(bool enabled) { auto_broadcast_enabled_ = enabled; }
    bool auto_broadcast() const { return auto_broadcast_enabled_; }
    void set_broadcast_interval(float seconds) { broadcast_interval_sec_ = seconds; }
    void set_yen_per_second(float yen_per_sec) { yen_per_second_ = yen_per_sec; }

    bool has_scene() const { return has_scene_; }
    const osaka::render::HgSceneState& scene_state() const { return scene_; }
    osaka::render::HgSceneState& scene_state() { return scene_; }

private:
    static void compute_tv_layout(int viewport_w,
                                  int viewport_h,
                                  float& out_tv_x,
                                  float& out_tv_y,
                                  float& out_tv_scale);
    void apply_offer_visuals();

    osaka::render::HgSceneState scene_;
    osaka::render::HgGpuModel gpu_;
    osaka::render::HgSceneState tv_tex_scene_;
    osaka::render::HgGpuModel tv_tex_gpu_;
    osaka::render::HgSceneState dial_scene_;
    osaka::render::HgGpuModel dial_gpu_;

    osaka::hg::HgFile anim_normal_;
    osaka::hg::HgFile anim_ending_;
    osaka::hg::HgFile anim_tv_tex_;
    float anim_normal_dur_ = 0.0f;
    float anim_ending_dur_ = 0.0f;
    float anim_tv_tex_dur_ = 0.0f;
    bool has_scene_ = false;
    bool has_tv_tex_ = false;
    bool has_dial_ = false;

    ShopState state_ = ShopState::Inactive;
    const ItemDef* current_offer_ = nullptr;
    bool is_ending_offer_ = false;
    bool ending_requested_ = false;

    bool auto_broadcast_enabled_ = true;
    float broadcast_interval_sec_ = 45.0f;
    float broadcast_timer_ = 0.0f;
    float broadcast_elapsed_ = 0.0f;
    float anim_frame_ = 0.0f;
    float preview_spin_rad_ = 0.0f;
    float close_timer_ = 0.0f;

    float yen_per_second_ = 25.0f;
    float money_accum_ = 0.0f;
    float displayed_money_ = 0.0f;
    int32_t target_money_ = 0;
};

} // namespace osaka::game
