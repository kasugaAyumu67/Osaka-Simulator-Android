#pragma once

// In-game 3D ConfigMenu controller (model02/CONFIGMENU.hgm, texture03/CONFIG.tga).
// Reversed from ConfigMenu_Ctor (VA 0x00428F60), ConfigMenu_ScreenToUi (VA 0x0042A8E0),
// ConfigMenu_Update (VA 0x0042A950), ConfigMenu_DrawNumber (VA 0x0042B460),
// and ConfigMenu_HitTestPanel (VA 0x0042B820).

#include "assets/bin_archive.h"
#include "audio/sound_manager.h"
#include "platform/config.h"
#include "render/gl_loader.h"
#include "render/hg_renderer.h"
#include "ui/config_menu_en.h"

#include <cstdint>
#include <string>
#include <vector>

namespace osaka::ui {

struct UiRect {
    float x0 = 0.0f;
    float y0 = 0.0f;
    float x1 = 0.0f;
    float y1 = 0.0f;

    bool contains(float x, float y) const {
        return x >= x0 && x < x1 && y >= y0 && y < y1;
    }
};

enum class ConfigMenuAction : uint8_t {
    None = 0,
    ConfigChanged = 1,
    RequestExit = 2,
    RequestClearSave = 3,
    Closed = 4,
};

enum class ConfirmDialog : uint8_t {
    None = 0,
    ExitConfirm = 1,
    ClearDataConfirm = 2,
};

class ConfigMenuController {
public:
    // Loads model02/CONFIGMENU.hgm and extracts exact button hitboxes from its transform nodes.
    bool init(const osaka::assets::BinArchive& model02, std::string* error_out = nullptr);

    void set_language(UiLanguage lang) { language_ = lang; }
    UiLanguage language() const { return language_; }

    void upload_gpu(const osaka::gl::Functions& gl,
                    osaka::render::HgRenderer* renderer = nullptr,
                    const std::vector<osaka::assets::BinArchive>* texture_archives = nullptr);
    void reset_gpu_handles();
    void destroy_gpu(const osaka::gl::Functions& gl);

    void open(osaka::audio::SoundManager* audio = nullptr);
    void close(osaka::audio::SoundManager* audio = nullptr);
    bool is_open() const { return open_; }

    ConfirmDialog active_dialog() const { return dialog_; }

    // Maps window pixel coords to centered Menu UI coords matching ConfigMenu_ScreenToUi (VA 0x0042A8E0).
    static float compute_ui_scale(int viewport_w, int viewport_h);
    static osaka::render::Mat4 compute_root_matrix(int viewport_w, int viewport_h);
    static osaka::render::Mat4 compute_ui_view_proj(int viewport_w, int viewport_h);
    static void screen_to_ui(float screen_x,
                             float screen_y,
                             int viewport_w,
                             int viewport_h,
                             float& out_ui_x,
                             float& out_ui_y);

    // Hit-tests the menu panel bounds (ConfigMenu_HitTestPanel VA 0x0042B820: [-192..+192] x [-160..+160]).
    bool hit_test_panel(float screen_x, float screen_y, int viewport_w, int viewport_h) const;

    // Processes pointer hover/click, updates CONFIGMENU.hgm hover/star states, AppConfig,
    // and confirmation dialogs (VA 0x0042A950).
    ConfigMenuAction handle_click(float screen_x,
                                  float screen_y,
                                  int viewport_w,
                                  int viewport_h,
                                  bool left_clicked,
                                  bool right_clicked,
                                  osaka::platform::AppConfig& cfg,
                                  osaka::audio::SoundManager* audio = nullptr);

    // Renders the real textured 3D CONFIGMENU.hgm panel, radio stars, hover buttons,
    // confirmation dialogs, and 3D Yen/Collection% digits in cameraIndi orthographic projection.
    void draw(const osaka::gl::Functions& gl,
              osaka::render::HgRenderer& renderer,
              const osaka::platform::AppConfig& cfg,
              float mouse_x,
              float mouse_y,
              int viewport_w,
              int viewport_h);

    void set_status(int32_t money, float collection_ratio);
    int32_t display_money() const { return display_money_; }
    float collection_percent() const { return collection_percent_; }

    // Compact debug text summary (used only when --debug / F3 overlay is enabled or in tests).
    std::string build_overlay_text(const osaka::platform::AppConfig& cfg) const;

    const osaka::render::HgSceneState& scene_state() const { return scene_; }
    osaka::render::HgSceneState& scene_state() { return scene_; }

    // Exact UI-space hitboxes extracted from CONFIGMENU.hgm nodes (exposed for tests).
    const UiRect& panel_rect() const { return panel_rect_; }
    const UiRect& close_button_rect() const { return close_rect_; }
    const UiRect& exit_button_rect() const { return exit_rect_; }
    const UiRect& clear_button_rect() const { return clear_rect_; }
    const UiRect& camera_toggle_rect(int idx) const { return camera_rects_[idx & 1]; }
    const UiRect& hirahira_toggle_rect(int idx) const { return hirahira_rects_[idx & 1]; }
    const UiRect& sound_toggle_rect(int idx) const { return sound_rects_[idx & 1]; }
    const UiRect& free_view_rect() const { return free_view_rect_; }

private:
    void extract_node_hitboxes();
    void sync_menu_nodes(const osaka::platform::AppConfig& cfg, float hover_ux, float hover_uy);
    // Picks the FREE VIEW atlas variant that matches cfg (English menu only).
    void select_atlas_variant(const osaka::platform::AppConfig& cfg);
    void draw_number_string(const osaka::gl::Functions& gl,
                            osaka::render::HgRenderer& renderer,
                            const osaka::render::Mat4& ui_vp,
                            const osaka::render::LightParams& ui_light,
                            const osaka::render::Mat4& menu_root_mat,
                            const std::string& text,
                            float start_x,
                            float pos_z);

    osaka::render::HgSceneState scene_;
    osaka::render::HgGpuModel gpu_;
    UiLanguage language_ = UiLanguage::English;
    bool open_ = false;
    bool has_en_atlas_ = false; // true once config_en_off / config_en_on are registered
    ConfirmDialog dialog_ = ConfirmDialog::None;
    int32_t display_money_ = 0;
    float collection_percent_ = 0.0f;

    // Exact panel rect from ConfigMenu_Ctor VA 0x00428F60: (-192, -160) .. (+192, +160).
    UiRect panel_rect_{-192.0f, -160.0f, 192.0f, 160.0f};
    UiRect preset_rects_[3]{};
    UiRect mode_rects_[3]{};
    UiRect fix_rects_[2]{};
    UiRect topmost_rects_[2]{};
    UiRect camera_rects_[2]{};
    // FREE VIEW pill: painted in the English atlas, so it has no 3D star node to read from.
    UiRect free_view_rect_{kFreeViewPillX0, kFreeViewPillY0, kFreeViewPillX1, kFreeViewPillY1};
    UiRect hirahira_rects_[2]{};
    UiRect sound_rects_[2]{};
    UiRect exit_rect_{};
    UiRect clear_rect_{};
    UiRect close_rect_{};
    UiRect quit_cancel_rect_{};
    UiRect quit_ok_rect_{};
    UiRect init_cancel_rect_{};
    UiRect init_ok_rect_{};
};

} // namespace osaka::ui
