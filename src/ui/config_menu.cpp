#include "ui/config_menu.h"

#include "hg/hg_loader.h"
#include "render/math3d.h"
#include "render/tga_loader.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace osaka::ui {

namespace {

constexpr float kHalfPi = 1.57079632679f; // 0x3fc90fda in ConfigMenu_Ctor VA 0x00428F60

// Exact star node names in order from ConfigMenu_Ctor (VA 0x00428F60 / 0x00508A24..0x00508A9C).
constexpr const char* kPresetStars[3] = {"star2", "star1", "star"};
constexpr const char* kModeStars[3] = {"star3", "star4", "star5"};
constexpr const char* kFixStars[2] = {"star6", "star7"};
constexpr const char* kTopmostStars[2] = {"star8", "star9"};
constexpr const char* kCameraStars[2] = {"star10", "star11"};
constexpr const char* kHirahiraStars[2] = {"star12", "star13"};
constexpr const char* kSoundStars[2] = {"star14", "star15"};

UiRect rect_from_node(const osaka::render::HgSceneState& scene,
                      const char* node_name,
                      float half_w,
                      float half_h) {
    const auto pos = scene.node_world_position(node_name);
    return {pos.x - half_w, pos.z - half_h, pos.x + half_w, pos.z + half_h};
}

std::string format_money_commas(int32_t money) {
    const int32_t clamped = std::clamp(money, 0, 100000000);
    std::string raw = std::to_string(clamped);
    std::string out;
    out.reserve(raw.size() + 3);
    int digits = 0;
    for (int i = static_cast<int>(raw.size()) - 1; i >= 0; --i) {
        if (digits > 0 && (digits % 3) == 0) {
            out.push_back(',');
        }
        out.push_back(raw[static_cast<size_t>(i)]);
        ++digits;
    }
    std::reverse(out.begin(), out.end());
    return out;
}

} // namespace

bool ConfigMenuController::init(const osaka::assets::BinArchive& model02, std::string* error_out) {
    const auto bytes = model02.find("CONFIGMENU");
    if (bytes.empty()) {
        if (error_out) {
            *error_out = "CONFIGMENU.hgm not found in model02.bin";
        }
        return false;
    }
    osaka::hg::HgFile file;
    if (!osaka::hg::parse_hg_stream(bytes, file, 0xFFFFFFFFu, error_out)) {
        return false;
    }
    scene_.init_from_file(std::move(file));
    scene_.reset_to_rest_pose();
    scene_.update_world_matrices();

    extract_node_hitboxes();

    open_ = false;
    dialog_ = ConfirmDialog::None;
    return true;
}

void ConfigMenuController::extract_node_hitboxes() {
    // Matches ConfigMenu_Ctor (VA 0x00428F60):
    // - Radio stars use half_size = 8.0f (expanded to 12.0f for comfortable clicking).
    // - Main buttons use half_w = 55.0f, half_h = 16.0f (FUN_00428890).
    // - Dialog buttons use half_w = 24.0f, half_h = 11.0f (FUN_00428D80).
    constexpr float kStarHalf = 11.0f;
    for (int i = 0; i < 3; ++i) {
        preset_rects_[i] = rect_from_node(scene_, kPresetStars[i], kStarHalf, kStarHalf);
        mode_rects_[i] = rect_from_node(scene_, kModeStars[i], kStarHalf, kStarHalf);
    }
    for (int i = 0; i < 2; ++i) {
        fix_rects_[i] = rect_from_node(scene_, kFixStars[i], kStarHalf, kStarHalf);
        topmost_rects_[i] = rect_from_node(scene_, kTopmostStars[i], kStarHalf, kStarHalf);
        camera_rects_[i] = rect_from_node(scene_, kCameraStars[i], kStarHalf, kStarHalf);
        hirahira_rects_[i] = rect_from_node(scene_, kHirahiraStars[i], kStarHalf, kStarHalf);
        sound_rects_[i] = rect_from_node(scene_, kSoundStars[i], kStarHalf, kStarHalf);
    }

    exit_rect_ = rect_from_node(scene_, "quit0", 55.0f, 16.0f);
    clear_rect_ = rect_from_node(scene_, "initialize0", 55.0f, 16.0f);
    close_rect_ = rect_from_node(scene_, "ok0", 55.0f, 16.0f);

    quit_cancel_rect_ = rect_from_node(scene_, "Quit_cancelOFF", 24.0f, 11.0f);
    quit_ok_rect_ = rect_from_node(scene_, "Quit_okOFF", 24.0f, 11.0f);
    init_cancel_rect_ = rect_from_node(scene_, "InitializecancelOFF", 24.0f, 11.0f);
    init_ok_rect_ = rect_from_node(scene_, "InitializeokOFF", 24.0f, 11.0f);
}

void ConfigMenuController::upload_gpu(
    const osaka::gl::Functions& gl,
    osaka::render::HgRenderer* renderer,
    const std::vector<osaka::assets::BinArchive>* texture_archives) {
    gpu_.reset_gpu_handles();
    gpu_.clear_texture_overrides();
    if (!scene_.nodes().empty()) {
        gpu_.upload(gl, scene_);
    }

    has_en_atlas_ = false;
    if (language_ == UiLanguage::English && renderer != nullptr && texture_archives != nullptr) {
        const std::string key = osaka::assets::normalize_key("config.tga");
        for (const auto& arch : *texture_archives) {
            const auto bytes = arch.find(key);
            if (!bytes.empty()) {
                osaka::render::RgbaImage jp_img;
                osaka::render::RgbaImage en_off;
                osaka::render::RgbaImage en_on;
                if (osaka::render::decode_tga(bytes, jp_img, nullptr) &&
                    build_english_config_texture(jp_img, en_off, false) &&
                    build_english_config_texture(jp_img, en_on, true)) {
                    // Both FREE VIEW states are registered once; draw() picks one per frame.
                    renderer->register_rgba_texture(
                        gl, "config_en_off", en_off.width, en_off.height, en_off.pixels.data(), true);
                    renderer->register_rgba_texture(
                        gl, "config_en_on", en_on.width, en_on.height, en_on.pixels.data(), true);
                    gpu_.set_texture_override("config", "config_en_off");
                    has_en_atlas_ = true;
                }
                break;
            }
        }
    }
}

void ConfigMenuController::reset_gpu_handles() {
    gpu_.reset_gpu_handles();
}

void ConfigMenuController::destroy_gpu(const osaka::gl::Functions& gl) {
    gpu_.destroy(gl);
}

void ConfigMenuController::open(osaka::audio::SoundManager* audio) {
    open_ = true;
    dialog_ = ConfirmDialog::None;
    if (audio != nullptr) {
        audio->play("open");
    }
}

void ConfigMenuController::close(osaka::audio::SoundManager* audio) {
    open_ = false;
    dialog_ = ConfirmDialog::None;
    if (audio != nullptr) {
        audio->play("kettei");
    }
}

float ConfigMenuController::compute_ui_scale(int viewport_w, int viewport_h) {
    const float w = static_cast<float>(std::max(1, viewport_w));
    const float h = static_cast<float>(std::max(1, viewport_h));
    const float s = std::min(w / 640.0f, h / 480.0f);
    return (s > 1e-4f) ? s : 1.0f;
}

osaka::render::Mat4 ConfigMenuController::compute_root_matrix(int viewport_w, int viewport_h) {
    // Matches ConfigMenu_Ctor (VA 0x00428F60): rot_x = +pi/2, scale = ui_scale*100, z = 20000.
    const float menu_scale = compute_ui_scale(viewport_w, viewport_h) * 100.0f;
    const float t[3] = {0.0f, 0.0f, 20000.0f};
    const float r[3] = {kHalfPi, 0.0f, 0.0f};
    const float s[3] = {menu_scale, menu_scale, menu_scale};
    return osaka::render::mat4_hg_trs(t, r, s);
}

osaka::render::Mat4 ConfigMenuController::compute_ui_view_proj(int viewport_w, int viewport_h) {
    const float w = static_cast<float>(std::max(1, viewport_w));
    const float h = static_cast<float>(std::max(1, viewport_h));
    return osaka::render::mat4_ortho_ui_gl(w * 100.0f, h * 100.0f);
}

void ConfigMenuController::screen_to_ui(float screen_x,
                                        float screen_y,
                                        int viewport_w,
                                        int viewport_h,
                                        float& out_ui_x,
                                        float& out_ui_y) {
    // Matches ConfigMenu_ScreenToUi (VA 0x0042A8E0): centered around viewport midpoint.
    const float w = static_cast<float>(std::max(1, viewport_w));
    const float h = static_cast<float>(std::max(1, viewport_h));
    const float scale = compute_ui_scale(viewport_w, viewport_h);
    out_ui_x = (screen_x - w * 0.5f) / scale;
    out_ui_y = (screen_y - h * 0.5f) / scale;
}

bool ConfigMenuController::hit_test_panel(float screen_x,
                                          float screen_y,
                                          int viewport_w,
                                          int viewport_h) const {
    if (!open_) {
        return false;
    }
    float ux = 0.0f;
    float uy = 0.0f;
    screen_to_ui(screen_x, screen_y, viewport_w, viewport_h, ux, uy);
    return panel_rect_.contains(ux, uy);
}

ConfigMenuAction ConfigMenuController::handle_click(float screen_x,
                                                    float screen_y,
                                                    int viewport_w,
                                                    int viewport_h,
                                                    bool left_clicked,
                                                    bool right_clicked,
                                                    osaka::platform::AppConfig& cfg,
                                                    osaka::audio::SoundManager* audio) {
    if (!open_) {
        return ConfigMenuAction::None;
    }

    float ux = 0.0f;
    float uy = 0.0f;
    screen_to_ui(screen_x, screen_y, viewport_w, viewport_h, ux, uy);

    auto play_sfx = [&](const char* id) {
        if (audio != nullptr) {
            audio->play(id);
        }
    };

    // Confirmation modals (Exit / ClearData) take precedence (VA 0x0042A950).
    if (dialog_ == ConfirmDialog::ExitConfirm) {
        if (right_clicked || (left_clicked && quit_cancel_rect_.contains(ux, uy))) {
            dialog_ = ConfirmDialog::None;
            play_sfx("cancel");
            return ConfigMenuAction::None;
        }
        if (left_clicked && quit_ok_rect_.contains(ux, uy)) {
            dialog_ = ConfirmDialog::None;
            open_ = false;
            play_sfx("kettei");
            return ConfigMenuAction::RequestExit;
        }
        return ConfigMenuAction::None;
    }

    if (dialog_ == ConfirmDialog::ClearDataConfirm) {
        if (right_clicked || (left_clicked && init_cancel_rect_.contains(ux, uy))) {
            dialog_ = ConfirmDialog::None;
            play_sfx("cancel");
            return ConfigMenuAction::None;
        }
        if (left_clicked && init_ok_rect_.contains(ux, uy)) {
            dialog_ = ConfirmDialog::None;
            cfg.clear_mode = 1;
            play_sfx("kettei");
            return ConfigMenuAction::RequestClearSave;
        }
        return ConfigMenuAction::None;
    }

    if (right_clicked) {
        open_ = false;
        play_sfx("cancel");
        return ConfigMenuAction::Closed;
    }
    if (!left_clicked) {
        return ConfigMenuAction::None;
    }

    for (int i = 0; i < 3; ++i) {
        if (preset_rects_[i].contains(ux, uy)) {
            cfg.window_config = i;
            play_sfx("kettei");
            return ConfigMenuAction::ConfigChanged;
        }
        if (mode_rects_[i].contains(ux, uy)) {
            cfg.window_mode = i;
            play_sfx("kettei");
            return ConfigMenuAction::ConfigChanged;
        }
    }
    for (int i = 0; i < 2; ++i) {
        if (fix_rects_[i].contains(ux, uy)) {
            cfg.fix_mode = i;
            play_sfx("kettei");
            return ConfigMenuAction::ConfigChanged;
        }
        if (topmost_rects_[i].contains(ux, uy)) {
            cfg.topmost_mode = i;
            play_sfx("kettei");
            return ConfigMenuAction::ConfigChanged;
        }
        if (camera_rects_[i].contains(ux, uy)) {
            cfg.camera_mode = i;
            play_sfx("kettei");
            return ConfigMenuAction::ConfigChanged;
        }
        if (hirahira_rects_[i].contains(ux, uy)) {
            cfg.hirahira_mode = i;
            play_sfx("kettei");
            return ConfigMenuAction::ConfigChanged;
        }
        if (sound_rects_[i].contains(ux, uy)) {
            cfg.sound_mode = i;
            if (audio != nullptr) {
                audio->set_enabled(i != 0);
                if (i != 0) {
                    audio->play("kettei");
                }
            }
            return ConfigMenuAction::ConfigChanged;
        }
    }

    if (free_view_rect_.contains(ux, uy)) {
        cfg.free_view_mode = cfg.free_view_mode ? 0 : 1;
        play_sfx("kettei");
        return ConfigMenuAction::ConfigChanged;
    }

    if (exit_rect_.contains(ux, uy)) {
        dialog_ = ConfirmDialog::ExitConfirm;
        play_sfx("kettei");
        return ConfigMenuAction::None;
    }
    if (clear_rect_.contains(ux, uy)) {
        dialog_ = ConfirmDialog::ClearDataConfirm;
        play_sfx("kettei");
        return ConfigMenuAction::None;
    }
    if (close_rect_.contains(ux, uy)) {
        open_ = false;
        play_sfx("kettei");
        return ConfigMenuAction::Closed;
    }

    return ConfigMenuAction::None;
}

void ConfigMenuController::sync_menu_nodes(const osaka::platform::AppConfig& cfg,
                                           float hover_ux,
                                           float hover_uy) {
    // 1. Radio stars (FUN_0042A7C0 / FUN_00428B80).
    for (int i = 0; i < 3; ++i) {
        scene_.set_node_visible_override(kPresetStars[i], cfg.window_config == i);
        scene_.set_node_visible_override(kModeStars[i], cfg.window_mode == i);
    }
    for (int i = 0; i < 2; ++i) {
        scene_.set_node_visible_override(kFixStars[i], (cfg.fix_mode != 0) == (i != 0));
        scene_.set_node_visible_override(kTopmostStars[i], (cfg.topmost_mode != 0) == (i != 0));
        scene_.set_node_visible_override(kCameraStars[i], (cfg.camera_mode != 0) == (i != 0));
        scene_.set_node_visible_override(kHirahiraStars[i], (cfg.hirahira_mode != 0) == (i != 0));
        scene_.set_node_visible_override(kSoundStars[i], (cfg.sound_mode != 0) == (i != 0));
    }

    // 2. Action buttons hover states (FUN_004289B0).
    const bool no_dialog = (dialog_ == ConfirmDialog::None);
    const bool hover_exit = no_dialog && exit_rect_.contains(hover_ux, hover_uy);
    const bool hover_clear = no_dialog && clear_rect_.contains(hover_ux, hover_uy);
    const bool hover_close = no_dialog && close_rect_.contains(hover_ux, hover_uy);
    scene_.set_node_visible_override("quit0", !hover_exit);
    scene_.set_node_visible_override("quit1", hover_exit);
    scene_.set_node_visible_override("initialize0", !hover_clear);
    scene_.set_node_visible_override("initialize1", hover_clear);
    scene_.set_node_visible_override("ok0", !hover_close);
    scene_.set_node_visible_override("ok1", hover_close);

    // 3. Confirmation dialogs & hover states.
    const bool show_quit = (dialog_ == ConfirmDialog::ExitConfirm);
    const bool show_init = (dialog_ == ConfirmDialog::ClearDataConfirm);
    scene_.set_node_visible_override("dialogQuit", show_quit);
    scene_.set_node_visible_override("dialogInitialize", show_init);

    if (show_quit) {
        const bool hc = quit_cancel_rect_.contains(hover_ux, hover_uy);
        const bool ho = quit_ok_rect_.contains(hover_ux, hover_uy);
        scene_.set_node_visible_override("Quit_cancelOFF", !hc);
        scene_.set_node_visible_override("Quit_cancelOVER", hc);
        scene_.set_node_visible_override("Quit_okOFF", !ho);
        scene_.set_node_visible_override("Quit_okOVER", ho);
    }
    if (show_init) {
        const bool hc = init_cancel_rect_.contains(hover_ux, hover_uy);
        const bool ho = init_ok_rect_.contains(hover_ux, hover_uy);
        scene_.set_node_visible_override("InitializecancelOFF", !hc);
        scene_.set_node_visible_override("InitializecancelOVER", hc);
        scene_.set_node_visible_override("InitializeokOFF", !ho);
        scene_.set_node_visible_override("InitializeokOVER", ho);
    }

    // 4. Static unit glyphs nYen (92, 75) & nPercent (92, 95); hide n0..n9/commas during main pass.
    for (int d = 0; d < 10; ++d) {
        char nm[8]{};
        std::snprintf(nm, sizeof(nm), "n%d", d);
        scene_.set_node_visible_override(nm, false);
    }
    scene_.set_node_visible_override("nKanma", false);
    scene_.set_node_visible_override("nConma", false);
    scene_.set_node_visible_override("nYen", true);
    scene_.set_node_visible_override("nPercent", true);

    scene_.reset_to_rest_pose();
    const auto yen_rest = scene_.node_rest_translation("nYen");
    scene_.set_node_current_translation("nYen", 92.0f, yen_rest.y, 75.0f);
    const auto pct_rest = scene_.node_rest_translation("nPercent");
    scene_.set_node_current_translation("nPercent", 92.0f, pct_rest.y, 95.0f);
}

void ConfigMenuController::draw_number_string(const osaka::gl::Functions& gl,
                                              osaka::render::HgRenderer& renderer,
                                              const osaka::render::Mat4& ui_vp,
                                              const osaka::render::LightParams& ui_light,
                                              const osaka::render::Mat4& menu_root_mat,
                                              const std::string& text,
                                              float start_x,
                                              float pos_z) {
    // Matches ConfigMenu_DrawNumber (VA 0x0042B460): right-to-left glyph submission.
    // Temporarily hide non-number subtrees so each digit renders cleanly on top of background.
    scene_.set_node_visible_override("background", false);
    scene_.set_node_visible_override("normal", false);
    scene_.set_node_visible_override("over", false);
    scene_.set_node_visible_override("stars", false);
    scene_.set_node_visible_override("dialogQuit", false);
    scene_.set_node_visible_override("dialogInitialize", false);
    scene_.set_node_visible_override("nYen", false);
    scene_.set_node_visible_override("nPercent", false);

    float cursor_x = start_x;
    for (int i = static_cast<int>(text.size()) - 1; i >= 0; --i) {
        const char ch = text[static_cast<size_t>(i)];
        const char* node_name = nullptr;
        float glyph_w = 12.0f;
        char digit_buf[8]{};
        if (ch >= '0' && ch <= '9') {
            std::snprintf(digit_buf, sizeof(digit_buf), "n%c", ch);
            node_name = digit_buf;
            glyph_w = 12.0f;
        } else if (ch == ',') {
            node_name = "nKanma";
            glyph_w = 6.0f;
        } else if (ch == '.') {
            node_name = "nConma";
            glyph_w = 6.0f;
        } else {
            continue;
        }

        const float half = glyph_w * 0.5f;
        const float cx = cursor_x - half;
        cursor_x = cx - half;

        const auto rest = scene_.node_rest_translation(node_name);
        scene_.set_node_current_translation(node_name, cx, rest.y, pos_z);
        scene_.set_node_visible_override(node_name, true);
        scene_.update_world_matrices(menu_root_mat);
        renderer.draw_scene(gl, scene_, gpu_, ui_vp, ui_light, false, nullptr, true);
        scene_.set_node_visible_override(node_name, false);
    }

    // Restore container visibility.
    scene_.set_node_visible_override("background", true);
    scene_.set_node_visible_override("normal", true);
    scene_.set_node_visible_override("over", true);
    scene_.set_node_visible_override("stars", true);
}

void ConfigMenuController::draw(const osaka::gl::Functions& gl,
                                osaka::render::HgRenderer& renderer,
                                const osaka::platform::AppConfig& cfg,
                                float mouse_x,
                                float mouse_y,
                                int viewport_w,
                                int viewport_h) {
    if (!open_ || gpu_.geometries().empty()) {
        return;
    }

    float hover_ux = 0.0f;
    float hover_uy = 0.0f;
    screen_to_ui(mouse_x, mouse_y, viewport_w, viewport_h, hover_ux, hover_uy);

    sync_menu_nodes(cfg, hover_ux, hover_uy);
    select_atlas_variant(cfg);

    const auto menu_root_mat = compute_root_matrix(viewport_w, viewport_h);
    const auto ui_vp = compute_ui_view_proj(viewport_w, viewport_h);

    osaka::render::LightParams ui_light;
    ui_light.mode = osaka::render::LightMode::Directional;
    ui_light.direction = {0.0f, 0.0f, 1.0f};
    ui_light.ambient = {1.0f, 1.0f, 1.0f};
    ui_light.diffuse = {0.0f, 0.0f, 0.0f};

    glClear(GL_DEPTH_BUFFER_BIT);
    scene_.update_world_matrices(menu_root_mat);
    renderer.draw_scene(gl, scene_, gpu_, ui_vp, ui_light, false, nullptr, true);

    // Draw dynamic Yen & Collection % numbers when no confirmation dialog covers them (VA 0x0042B580).
    if (dialog_ == ConfirmDialog::None) {
        const std::string yen_str = format_money_commas(display_money_);
        draw_number_string(gl, renderer, ui_vp, ui_light, menu_root_mat, yen_str, 80.0f, 75.0f);

        char pct_buf[32]{};
        std::snprintf(pct_buf, sizeof(pct_buf), "%.2f", collection_percent_);
        draw_number_string(gl, renderer, ui_vp, ui_light, menu_root_mat, pct_buf, 80.0f, 95.0f);
    }
}

void ConfigMenuController::select_atlas_variant(const osaka::platform::AppConfig& cfg) {
    if (!has_en_atlas_) {
        return;
    }
    gpu_.set_texture_override("config", cfg.is_free_view() ? "config_en_on" : "config_en_off");
}

void ConfigMenuController::set_status(int32_t money, float collection_ratio) {
    // Matches ConfigMenu_Update (VA 0x0042A950): money capped at 100,000,000.
    display_money_ = std::clamp(money, 0, 100000000);
    collection_percent_ = std::clamp(collection_ratio * 100.0f, 0.0f, 100.0f);
}

std::string ConfigMenuController::build_overlay_text(const osaka::platform::AppConfig& cfg) const {
    char buf[512]{};
    std::snprintf(buf,
                  sizeof(buf),
                  "CONFIG MENU\n"
                  "PRESET:%d MODE:%d FIX:%d TOP:%d\n"
                  "CAMERA:%s HIRAHIRA:%s SOUND:%s\n"
                  "MONEY:%d YEN  COLL:%.1f%%",
                  cfg.window_config,
                  cfg.window_mode,
                  cfg.fix_mode,
                  cfg.topmost_mode,
                  cfg.camera_mode ? "AUTO" : "MANUAL",
                  cfg.hirahira_mode ? "ON" : "OFF",
                  cfg.sound_mode ? "ON" : "OFF",
                  display_money_,
                  collection_percent_);
    return std::string(buf);
}

} // namespace osaka::ui
