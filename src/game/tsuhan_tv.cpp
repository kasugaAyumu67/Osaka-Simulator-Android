#include "game/tsuhan_tv.h"

#include "hg/hg_loader.h"
#include "render/math3d.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace osaka::game {

namespace {

constexpr float kDialStepRad = 0.6283185307f; // 2*pi/10 (_DAT_004e5648 in VA 0x00425F10)
constexpr float kPreviewTiltX = 0.52359878f;  // 30 deg (0x3f060a8b in VA 0x00426090)

float compute_anim_duration(const osaka::hg::HgFile& anim) {
    float max_dur = 0.0f;
    for (const auto& c : anim.anim_curves) {
        max_dur = std::max(max_dur, c.total_duration());
    }
    return max_dur;
}

const char* category_label(ItemCategory cat) {
    switch (cat) {
        case ItemCategory::RoomItem:
            return "ITEM";
        case ItemCategory::Outfit:
            return "OUTFIT";
        case ItemCategory::Accessory:
            return "ACCE";
        case ItemCategory::Ending:
            return "SPECIAL";
    }
    return "ITEM";
}

} // namespace

bool TsuHanTVController::init(const osaka::assets::BinArchive& model01,
                              const osaka::assets::BinArchive& animation01,
                              std::string* error_out) {
    const auto tv_bytes = model01.find("TSU_HANTV");
    if (tv_bytes.empty()) {
        if (error_out) {
            *error_out = "TSU_HANTV model not found in model01.bin";
        }
        return false;
    }
    osaka::hg::HgFile tv_file;
    if (!osaka::hg::parse_hg_stream(tv_bytes, tv_file, 0xFFFFFFFFu, error_out)) {
        return false;
    }

    const auto anim_norm_bytes = animation01.find("TSU_HANTV");
    const auto anim_end_bytes = animation01.find("TSU_HANTVENDING");
    if (anim_norm_bytes.empty() || anim_end_bytes.empty()) {
        if (error_out) {
            *error_out = "TSU_HANTV / TSU_HANTVENDING animations not found in animation01.bin";
        }
        return false;
    }
    if (!osaka::hg::parse_hg_stream(anim_norm_bytes, anim_normal_, 0xFFFFFFFFu, error_out) ||
        !osaka::hg::parse_hg_stream(anim_end_bytes, anim_ending_, 0xFFFFFFFFu, error_out)) {
        return false;
    }

    anim_normal_dur_ = compute_anim_duration(anim_normal_);
    anim_ending_dur_ = compute_anim_duration(anim_ending_);

    scene_.init_from_file(std::move(tv_file));
    scene_.update_world_matrices();
    has_scene_ = true;

    // Optional companion 3D UI models in model01/animation01 (present in all original builds).
    has_tv_tex_ = false;
    const auto tv_tex_bytes = model01.find("TVANIMATETEXTURE");
    const auto tv_tex_anim_bytes = animation01.find("TVANIMATETEXTURE");
    if (!tv_tex_bytes.empty() && !tv_tex_anim_bytes.empty()) {
        osaka::hg::HgFile tv_tex_file;
        if (osaka::hg::parse_hg_stream(tv_tex_bytes, tv_tex_file, 0xFFFFFFFFu, nullptr) &&
            osaka::hg::parse_hg_stream(tv_tex_anim_bytes, anim_tv_tex_, 0xFFFFFFFFu, nullptr)) {
            tv_tex_scene_.init_from_file(std::move(tv_tex_file));
            tv_tex_scene_.update_world_matrices();
            anim_tv_tex_dur_ = compute_anim_duration(anim_tv_tex_);
            has_tv_tex_ = true;
        }
    }

    has_dial_ = false;
    const auto dial_bytes = model01.find("MONEYDIAL");
    if (!dial_bytes.empty()) {
        osaka::hg::HgFile dial_file;
        if (osaka::hg::parse_hg_stream(dial_bytes, dial_file, 0xFFFFFFFFu, nullptr)) {
            dial_scene_.init_from_file(std::move(dial_file));
            dial_scene_.update_world_matrices();
            has_dial_ = true;
        }
    }

    state_ = ShopState::Inactive;
    current_offer_ = nullptr;
    is_ending_offer_ = false;
    ending_requested_ = false;
    broadcast_timer_ = 0.0f;
    broadcast_elapsed_ = 0.0f;
    anim_frame_ = 0.0f;
    preview_spin_rad_ = 0.0f;
    close_timer_ = 0.0f;
    money_accum_ = 0.0f;
    return true;
}

void TsuHanTVController::init_headless() {
    has_scene_ = false;
    has_tv_tex_ = false;
    has_dial_ = false;
    anim_normal_dur_ = 1920.0f;
    anim_ending_dur_ = 120.0f;
    anim_tv_tex_dur_ = 120.0f;
    state_ = ShopState::Inactive;
    current_offer_ = nullptr;
    is_ending_offer_ = false;
    ending_requested_ = false;
    broadcast_timer_ = 0.0f;
    broadcast_elapsed_ = 0.0f;
    anim_frame_ = 0.0f;
    preview_spin_rad_ = 0.0f;
    close_timer_ = 0.0f;
    money_accum_ = 0.0f;
}

void TsuHanTVController::upload_gpu(const osaka::gl::Functions& gl) {
    gpu_.reset_gpu_handles();
    tv_tex_gpu_.reset_gpu_handles();
    dial_gpu_.reset_gpu_handles();
    if (has_scene_) {
        gpu_.upload(gl, scene_);
        apply_offer_visuals();
    }
    if (has_tv_tex_) {
        tv_tex_gpu_.upload(gl, tv_tex_scene_);
    }
    if (has_dial_) {
        dial_gpu_.upload(gl, dial_scene_);
    }
}

void TsuHanTVController::reset_gpu_handles() {
    gpu_.reset_gpu_handles();
    tv_tex_gpu_.reset_gpu_handles();
    dial_gpu_.reset_gpu_handles();
}

void TsuHanTVController::destroy_gpu(const osaka::gl::Functions& gl) {
    gpu_.destroy(gl);
    tv_tex_gpu_.destroy(gl);
    dial_gpu_.destroy(gl);
}

void TsuHanTVController::compute_tv_layout(int viewport_w,
                                           int viewport_h,
                                           float& out_tv_x,
                                           float& out_tv_y,
                                           float& out_tv_scale) {
    // Matches cameraIndi ortho(w*100, h*100) and TsuHanTV_StartBroadcast (VA 0x004257A0).
    // Scaled proportionally from the 640px baseline so the full TV + Chiyo-chichi + MoneyDial
    // fit cleanly inside both circular Clipper masks (640/800/1200) and rectangular windows.
    const float w = static_cast<float>(std::max(1, viewport_w));
    const float h = static_cast<float>(std::max(1, viewport_h));
    const float s = std::min(w / 640.0f, h / 480.0f);
    out_tv_scale = (s > 1e-4f) ? s : 1.0f;
    out_tv_x = 15000.0f * out_tv_scale;
    out_tv_y = -4000.0f * out_tv_scale;
}

void TsuHanTVController::apply_offer_visuals() {
    if (!has_scene_ || !current_offer_) {
        return;
    }

    gpu_.clear_texture_overrides();

    // Matches FUN_004264A0: swap itemNamePlate texture ("lambert10" / "tv_item01_kotatsu").
    if (current_offer_->tv_item_tex != nullptr) {
        gpu_.set_texture_override("tv_item01_kotatsu", current_offer_->tv_item_tex);
        gpu_.set_material_texture_override("lambert10", current_offer_->tv_item_tex);
        scene_.set_node_visible_override("itemNamePlate", true);
    } else {
        scene_.set_node_visible_override("itemNamePlate", false);
    }

    // Matches FUN_00426630: show clothSpriteImage + clothShadow1 for Outfit offers.
    const bool is_outfit = (current_offer_->category == ItemCategory::Outfit &&
                            current_offer_->cloth_sprite_tex != nullptr);
    scene_.set_node_visible_override("clothSpriteImage", is_outfit);
    scene_.set_node_visible_override("clothShadow1", is_outfit);
    if (is_outfit) {
        gpu_.set_texture_override("clothR_swimSchool", current_offer_->cloth_sprite_tex);
        gpu_.set_material_texture_override("clothSprite", current_offer_->cloth_sprite_tex);
    }
}

bool TsuHanTVController::start_broadcast(const ItemDef* offer,
                                         int32_t current_money,
                                         osaka::audio::SoundManager* audio) {
    if (!offer) {
        return false;
    }
    current_offer_ = offer;
    is_ending_offer_ = (offer->category == ItemCategory::Ending);
    state_ = ShopState::Broadcasting;
    broadcast_timer_ = 0.0f;
    broadcast_elapsed_ = 0.0f;
    anim_frame_ = 0.0f;
    preview_spin_rad_ = 0.0f;
    displayed_money_ = static_cast<float>(std::max<int32_t>(0, current_money));
    target_money_ = std::max<int32_t>(0, current_money);

    if (audio) {
        audio->play("tvJingle");
    }
    apply_offer_visuals();
    if (has_scene_) {
        scene_.reset_to_rest_pose();
        scene_.apply_animation(is_ending_offer_ ? anim_ending_ : anim_normal_, 0.0f, true);
        scene_.update_world_matrices();
    }
    return true;
}

PurchaseResult TsuHanTVController::purchase_current_offer(InventoryState& inventory,
                                                          osaka::audio::SoundManager* audio) {
    if (state_ != ShopState::Broadcasting || !current_offer_) {
        return PurchaseResult::NoActiveOffer;
    }
    if (inventory.is_owned(current_offer_->id)) {
        if (audio) {
            audio->play("cancel");
        }
        return PurchaseResult::AlreadyOwned;
    }
    if (inventory.money() < current_offer_->price) {
        if (audio) {
            audio->play("cancel");
        }
        return PurchaseResult::InsufficientFunds;
    }

    displayed_money_ = static_cast<float>(inventory.money());
    if (!inventory.spend_money(current_offer_->price)) {
        return PurchaseResult::InsufficientFunds;
    }
    inventory.unlock(current_offer_->id);
    target_money_ = inventory.money();
    state_ = ShopState::RollingMoney;

    if (audio) {
        audio->play("tvRegi");
    }

    if (current_offer_->category == ItemCategory::Ending) {
        ending_requested_ = true;
        return PurchaseResult::TriggeredEnding;
    }
    return PurchaseResult::Ok;
}

void TsuHanTVController::dismiss_broadcast(osaka::audio::SoundManager* audio) {
    if (state_ == ShopState::Inactive) {
        return;
    }
    if (audio) {
        audio->play("cancel");
    }
    state_ = ShopState::Inactive;
    current_offer_ = nullptr;
    is_ending_offer_ = false;
    broadcast_timer_ = 0.0f;
    broadcast_elapsed_ = 0.0f;
    close_timer_ = 0.0f;
}

void TsuHanTVController::update(float dt_seconds,
                                InventoryState& inventory,
                                std::mt19937& rng,
                                osaka::audio::SoundManager* audio) {
    if (dt_seconds <= 0.0f) {
        return;
    }

    if (state_ == ShopState::Inactive) {
        if (yen_per_second_ > 0.0f) {
            money_accum_ += dt_seconds * yen_per_second_;
            if (money_accum_ >= 1.0f) {
                const auto whole_yen = static_cast<int32_t>(std::floor(money_accum_));
                money_accum_ -= static_cast<float>(whole_yen);
                inventory.add_money(whole_yen);
            }
        }
        displayed_money_ = static_cast<float>(inventory.money());
        target_money_ = inventory.money();

        if (auto_broadcast_enabled_ && broadcast_interval_sec_ > 0.0f) {
            broadcast_timer_ += dt_seconds;
            if (broadcast_timer_ >= broadcast_interval_sec_) {
                broadcast_timer_ = 0.0f;
                const ItemDef* offer = inventory.pick_next_shop_offer(rng);
                if (offer) {
                    start_broadcast(offer, inventory.money(), audio);
                }
            }
        }
        return;
    }

    broadcast_elapsed_ += dt_seconds;
    // Matches TsuHanTV_Update (VA 0x00425AD0) + MotionPlayer (VA 0x00402170): 60 fps (1920f = 32s).
    anim_frame_ += dt_seconds * 60.0f;
    preview_spin_rad_ += dt_seconds * 1.2f;

    const float dur = is_ending_offer_ ? anim_ending_dur_ : anim_normal_dur_;
    if (state_ == ShopState::Broadcasting && !is_ending_offer_ && dur > 0.0f &&
        anim_frame_ >= dur) {
        // Matches TsuHanTV_Update (VA 0x00425AD0): normal broadcast closes naturally when finished.
        state_ = ShopState::Closing;
        close_timer_ = 0.5f;
        anim_frame_ = dur;
    } else if (dur > 0.0f && anim_frame_ >= dur) {
        anim_frame_ = std::fmod(anim_frame_, dur);
    }

    if (has_scene_) {
        scene_.reset_to_rest_pose();
        scene_.apply_animation(is_ending_offer_ ? anim_ending_ : anim_normal_, anim_frame_,
                               is_ending_offer_);
        scene_.update_world_matrices();
    }
    if (has_tv_tex_) {
        const float tv_tex_frame = (anim_tv_tex_dur_ > 0.0f)
                                       ? std::fmod(broadcast_elapsed_ * 60.0f, anim_tv_tex_dur_)
                                       : 0.0f;
        tv_tex_scene_.reset_to_rest_pose();
        tv_tex_scene_.apply_animation(anim_tv_tex_, tv_tex_frame, true);
        tv_tex_scene_.update_world_matrices();
    }

    if (state_ == ShopState::Broadcasting) {
        displayed_money_ = static_cast<float>(inventory.money());
        target_money_ = inventory.money();
    } else if (state_ == ShopState::RollingMoney) {
        const float target_f = static_cast<float>(target_money_);
        const float diff = target_f - displayed_money_;
        const float step = std::max(500.0f, std::fabs(diff) * 4.0f) * dt_seconds;
        if (std::fabs(diff) <= step || std::fabs(diff) < 1.0f) {
            displayed_money_ = target_f;
            state_ = ShopState::Closing;
            close_timer_ = 1.2f;
        } else {
            displayed_money_ += (diff > 0.0f ? step : -step);
        }
    } else if (state_ == ShopState::Closing) {
        close_timer_ -= dt_seconds;
        if (close_timer_ <= 0.0f) {
            state_ = ShopState::Inactive;
            current_offer_ = nullptr;
            is_ending_offer_ = false;
            broadcast_timer_ = 0.0f;
            broadcast_elapsed_ = 0.0f;
            close_timer_ = 0.0f;
        }
    }
}

bool TsuHanTVController::hit_test_buy_button(float screen_x,
                                             float screen_y,
                                             int viewport_w,
                                             int viewport_h) const {
    if (state_ != ShopState::Broadcasting || !current_offer_) {
        return false;
    }
    const float w = static_cast<float>(std::max(1, viewport_w));
    const float h = static_cast<float>(std::max(1, viewport_h));
    float tv_x = 0.0f;
    float tv_y = 0.0f;
    float tv_scale = 1.0f;
    compute_tv_layout(viewport_w, viewport_h, tv_x, tv_y, tv_scale);

    // Matches FUN_004267E0 / FUN_00426820 / TsuHanTV_HitTestBuyButton (VA 0x00426860):
    // local_x = ((screen_x - w/2)*100 - tv_x) / tv_scale
    // local_y = ((h/2 - screen_y)*100 - tv_y) / tv_scale
    // Hit when -32000 <= local_x < 0 and 0 <= local_y < +24000.
    const float local_x = ((screen_x - w * 0.5f) * 100.0f - tv_x) / tv_scale;
    const float local_y = ((h * 0.5f - screen_y) * 100.0f - tv_y) / tv_scale;
    return local_x >= -32000.0f && local_x < 0.0f && local_y >= 0.0f && local_y < 24000.0f;
}

osaka::render::Mat4 TsuHanTVController::compute_ui_view_proj(int viewport_w, int viewport_h) {
    const float w = static_cast<float>(std::max(1, viewport_w));
    const float h = static_cast<float>(std::max(1, viewport_h));
    return osaka::render::mat4_ortho_ui_gl(w * 100.0f, h * 100.0f);
}

osaka::render::Mat4 TsuHanTVController::compute_tv_root_matrix(int viewport_w, int viewport_h) {
    float tv_x = 0.0f;
    float tv_y = 0.0f;
    float tv_scale = 1.0f;
    compute_tv_layout(viewport_w, viewport_h, tv_x, tv_y, tv_scale);
    const float tv_t[3] = {tv_x, tv_y, 0.0f};
    const float tv_r[3] = {0.0f, 0.0f, 0.0f};
    const float tv_s[3] = {tv_scale, tv_scale, tv_scale};
    return osaka::render::mat4_hg_trs(tv_t, tv_r, tv_s);
}

osaka::render::Mat4 TsuHanTVController::compute_item_preview_matrix(
    const osaka::render::Vec3& bound_center,
    float bound_radius,
    float spin_rad,
    int viewport_w,
    int viewport_h) {
    float tv_x = 0.0f;
    float tv_y = 0.0f;
    float tv_scale = 1.0f;
    compute_tv_layout(viewport_w, viewport_h, tv_x, tv_y, tv_scale);

    // Matches TsuHanTV_RenderItemPreview (VA 0x00426090):
    // Center in world space, scale to fit 6500 units, spin around Y + 30 deg X tilt,
    // and place in the right-hand TV showcase window at (tv_x - 10500, tv_y + 14000, +15000).
    const float fit_scale = (6500.0f / std::max(1.0f, bound_radius)) * tv_scale;
    const auto center_shift =
        osaka::render::mat4_translate(-bound_center.x, -bound_center.y, -bound_center.z);
    const auto scale_m = osaka::render::mat4_scale(fit_scale, fit_scale, fit_scale);
    const auto rot_y = osaka::render::mat4_rot_y_lh(spin_rad);
    const auto rot_x = osaka::render::mat4_rot_x_lh(kPreviewTiltX);
    const auto place_m = osaka::render::mat4_translate(
        tv_x - 10500.0f * tv_scale, tv_y + 14000.0f * tv_scale, 15000.0f);
    return osaka::render::mat4_mul(
        osaka::render::mat4_mul(osaka::render::mat4_mul(center_shift, scale_m),
                                osaka::render::mat4_mul(rot_y, rot_x)),
        place_m);
}

void TsuHanTVController::draw(const osaka::gl::Functions& gl,
                              osaka::render::HgRenderer& renderer,
                              const RoomPropsManager* props,
                              const osaka::render::HgSceneState* osaka_scene,
                              const osaka::render::HgGpuModel* osaka_gpu,
                              int viewport_w,
                              int viewport_h) {
    if (!is_active() || !has_scene_ || gpu_.geometries().empty()) {
        return;
    }

    float tv_x = 0.0f;
    float tv_y = 0.0f;
    float tv_scale = 1.0f;
    compute_tv_layout(viewport_w, viewport_h, tv_x, tv_y, tv_scale);

    const auto ui_vp = compute_ui_view_proj(viewport_w, viewport_h);
    const auto tv_root_mat = compute_tv_root_matrix(viewport_w, viewport_h);

    osaka::render::LightParams ui_light;
    ui_light.mode = osaka::render::LightMode::Directional;
    ui_light.direction = {0.35f, 0.5f, 0.8f};
    ui_light.ambient = {0.60f, 0.60f, 0.60f};
    ui_light.diffuse = {0.60f, 0.60f, 0.60f};

    const float tv_r[3] = {0.0f, 0.0f, 0.0f};
    const float tv_s[3] = {tv_scale, tv_scale, tv_scale};

    // Pass 1: Animated TV backdrop planes (TVANIMATETEXTURE.hgm: shopping_table/arrows/bubble).
    glClear(GL_DEPTH_BUFFER_BIT);
    if (has_tv_tex_ && !tv_tex_gpu_.geometries().empty()) {
        const float bg_t[3] = {tv_x, tv_y, -2000.0f};
        const auto bg_mat = osaka::render::mat4_hg_trs(bg_t, tv_r, tv_s);
        tv_tex_scene_.update_world_matrices(bg_mat);
        renderer.draw_scene(gl, tv_tex_scene_, tv_tex_gpu_, ui_vp, ui_light, false, nullptr, true);
    }

    // Pass 2: Main TSU_HANTV overlay (Chiyo-chichi, TV frame, MoneyBox, itemNamePlate, clothSprite).
    // Clear depth after TVANIMATETEXTURE so itemNamePlate (+400) and clothSpriteImage (+600)
    // always composite cleanly above the TV screen backdrop.
    glClear(GL_DEPTH_BUFFER_BIT);
    scene_.update_world_matrices(tv_root_mat);
    renderer.draw_scene(gl, scene_, gpu_, ui_vp, ui_light, false, nullptr, true);

    // Pass 3: Rotating 3D showcase preview (RoomItem prop OR OSAKA.hgm Accessory) + 8 MoneyDials.
    glClear(GL_DEPTH_BUFFER_BIT);
    if (props != nullptr && current_offer_ != nullptr &&
        current_offer_->category == ItemCategory::RoomItem) {
        const PropAsset* prop = props->find_prop(current_offer_->id);
        if (prop != nullptr && !prop->gpu.geometries().empty()) {
            const auto preview_mat = compute_item_preview_matrix(
                prop->bound_center, prop->bound_radius, preview_spin_rad_, viewport_w, viewport_h);

            osaka::render::HgSceneState preview_scene;
            prop->build_preview_scene(preview_scene, preview_mat);
            renderer.draw_scene(
                gl, preview_scene, prop->gpu, ui_vp, ui_light, false, nullptr, true);
        }
    } else if (osaka_scene != nullptr && osaka_gpu != nullptr && current_offer_ != nullptr &&
               current_offer_->category == ItemCategory::Accessory &&
               current_offer_->accessory_node != nullptr) {
        const int target_idx = osaka_scene->find_node(current_offer_->accessory_node);
        if (target_idx >= 0) {
            osaka::render::HgSceneState acce_scene = *osaka_scene;
            acce_scene.clear_visible_overrides();
            acce_scene.reset_to_rest_pose();
            // Hide every node with a mesh except descendants of the offered accessory node.
            const auto& nodes = acce_scene.nodes();
            auto is_descendant_of = [&](int idx, int anc) -> bool {
                int cur = idx;
                while (cur >= 0) {
                    if (cur == anc) {
                        return true;
                    }
                    cur = nodes[static_cast<size_t>(cur)].parent_index;
                }
                return false;
            };
            // Ensure target accessory, all its ancestors, AND all its descendants (including
            // hidden-at-rest sub-transforms like osageChiyoR/osageChiyoL) are visible; hide all other meshes.
            for (int cur = target_idx; cur >= 0; cur = nodes[static_cast<size_t>(cur)].parent_index) {
                acce_scene.set_node_visible_override(nodes[static_cast<size_t>(cur)].name, true);
            }
            for (size_t i = 0; i < nodes.size(); ++i) {
                const bool is_desc = is_descendant_of(static_cast<int>(i), target_idx);
                if (is_desc) {
                    acce_scene.set_node_visible_override(nodes[i].name, true);
                } else if (nodes[i].mesh_index >= 0) {
                    acce_scene.set_node_visible_override(nodes[i].name, false);
                }
            }
            acce_scene.update_world_matrices();

            // Compute world-space bounds of the isolated accessory node.
            float min_x = 1e9f, min_y = 1e9f, min_z = 1e9f;
            float max_x = -1e9f, max_y = -1e9f, max_z = -1e9f;
            bool any = false;
            for (const auto& n : acce_scene.nodes()) {
                if (!n.effective_visible || n.mesh_index < 0) {
                    continue;
                }
                const auto& mesh = acce_scene.file().meshes[static_cast<size_t>(n.mesh_index)];
                for (const auto& sub : mesh.submeshes) {
                    const int gi = acce_scene.find_geometry(sub.geometry_name);
                    if (gi < 0) continue;
                    for (const auto& v :
                         acce_scene.file().geometries[static_cast<size_t>(gi)].vertices) {
                        const float wx = v.pos[0] * n.world.m[0][0] + v.pos[1] * n.world.m[1][0] +
                                         v.pos[2] * n.world.m[2][0] + n.world.m[3][0];
                        const float wy = v.pos[0] * n.world.m[0][1] + v.pos[1] * n.world.m[1][1] +
                                         v.pos[2] * n.world.m[2][1] + n.world.m[3][1];
                        const float wz = v.pos[0] * n.world.m[0][2] + v.pos[1] * n.world.m[1][2] +
                                         v.pos[2] * n.world.m[2][2] + n.world.m[3][2];
                        min_x = std::min(min_x, wx);
                        min_y = std::min(min_y, wy);
                        min_z = std::min(min_z, wz);
                        max_x = std::max(max_x, wx);
                        max_y = std::max(max_y, wy);
                        max_z = std::max(max_z, wz);
                        any = true;
                    }
                }
            }
            if (any) {
                const osaka::render::Vec3 c{
                    (min_x + max_x) * 0.5f, (min_y + max_y) * 0.5f, (min_z + max_z) * 0.5f};
                const float dx = max_x - min_x;
                const float dy = max_y - min_y;
                const float dz = max_z - min_z;
                const float rad = std::max(0.5f, 0.5f * std::sqrt(dx * dx + dy * dy + dz * dz));
                const auto preview_mat = compute_item_preview_matrix(
                    c, rad, preview_spin_rad_, viewport_w, viewport_h);
                acce_scene.update_world_matrices(preview_mat);
                renderer.draw_scene(
                    gl, acce_scene, *osaka_gpu, ui_vp, ui_light, false, &acce_scene, true);
            }
        }
    }

    // 4. 8-digit rotating MoneyDial drums (FUN_00425F10: start (-14500, -4000), step -1500 per digit).
    if (has_dial_ && !dial_gpu_.geometries().empty()) {
        float val = std::max(0.0f, displayed_money_);
        for (int d = 0; d < 8; ++d) {
            const float digit_val = std::fmod(val, 10.0f);
            val = std::floor(val * 0.1f);

            const float dt[3] = {
                tv_x - (14500.0f + static_cast<float>(d) * 1500.0f) * tv_scale,
                tv_y - 4000.0f * tv_scale,
                2500.0f,
            };
            const float dr[3] = {digit_val * kDialStepRad, 0.0f, 0.0f};
            const auto dial_mat = osaka::render::mat4_hg_trs(dt, dr, tv_s);

            dial_scene_.reset_to_rest_pose();
            dial_scene_.update_world_matrices(dial_mat);
            renderer.draw_scene(gl, dial_scene_, dial_gpu_, ui_vp, ui_light, false, nullptr, true);
        }
    }
}

bool TsuHanTVController::consume_ending_requested() {
    if (!ending_requested_) {
        return false;
    }
    ending_requested_ = false;
    return true;
}

std::string TsuHanTVController::build_hud_text(const InventoryState& inventory) const {
    if (!is_active() || !current_offer_) {
        return {};
    }
    char buf[384]{};
    if (state_ == ShopState::RollingMoney || state_ == ShopState::Closing) {
        std::snprintf(buf,
                      sizeof(buf),
                      "TSU_HANTV  PURCHASED: %s  YEN: %d  (%zu/%zu)",
                      current_offer_->display_name,
                      displayed_money(),
                      inventory.unlocked_count(),
                      inventory.total_items());
    } else {
        std::snprintf(buf,
                      sizeof(buf),
                      "TSU_HANTV [%s] %s  PRICE:%d  YEN:%d  (CLICK TV TO BUY)",
                      category_label(current_offer_->category),
                      current_offer_->display_name,
                      current_offer_->price,
                      inventory.money());
    }
    return buf;
}

} // namespace osaka::game
