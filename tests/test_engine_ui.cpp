// Automated unit + integration tests for Phase 6 (Hirahira cloth dynamics stability,
// RoomCamera Manual/Auto & limiter bounds, LH 3D raycast/picking, BitmapFont quad generation,
// ConfigMenuController, ScreenSaverController, and TvHudController).
// Reads strictly read-only from --data-dir.

#include "assets/bin_archive.h"
#include "assets/bin_manifest.h"
#include "audio/sound_manager.h"
#include "engine/camera.h"
#include "engine/cloth_dynamics.h"
#include "engine/raycast.h"
#include "hg/hg_loader.h"
#include "platform/config.h"
#include "platform/save_data.h"
#include "platform/window.h"
#include "render/hg_renderer.h"
#include "ui/bitmap_font.h"
#include "ui/config_menu.h"
#include "ui/debug_panel.h"
#include "ui/screen_saver.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

namespace {

int g_failures = 0;

void fail(const std::string& msg) {
    std::fprintf(stderr, "[FAIL] %s\n", msg.c_str());
    ++g_failures;
}

void test_cloth_unit() {
    using namespace osaka::engine;

    // 4-vertex synthetic cloth strip: v0/v1 pinned (weight=0), v2/v3 free (weight=1), plus UV seam v3==v4.
    osaka::hg::HgGeometry geom;
    geom.name = "testCloth";
    auto make_v = [](float x, float y, float z, float dyn_w) {
        osaka::hg::HgVertex v{};
        v.pos[0] = x;
        v.pos[1] = y;
        v.pos[2] = z;
        v.normal[0] = 0.0f;
        v.normal[1] = 0.0f;
        v.normal[2] = -1.0f;
        v.weight_count = 1;
        v.bone_indices[0] = 0;
        v.weights[0] = dyn_w;
        return v;
    };
    geom.vertices = {
        make_v(0.0f, 10.0f, 0.0f, 0.0f), // pinned
        make_v(2.0f, 10.0f, 0.0f, 0.0f), // pinned
        make_v(0.0f, 8.0f,  1.0f, 1.0f), // free
        make_v(2.0f, 8.0f,  1.0f, 1.0f), // free
        make_v(2.0f, 8.0f,  1.0f, 1.0f), // UV-seam duplicate of v3
    };

    osaka::hg::HgMaterial mat;
    mat.dynamics_bone_index = 0;
    mat.springs = {
        {0, 2, 1.0f},
        {1, 3, 1.0f},
        {2, 3, 1.0f},
        {0, 3, 0.8f},
        {4, 3, 1.0f}, // zero-length seam weld
    };

    ClothSimulator sim;
    if (!sim.init(geom, mat) || sim.particle_count() != 5u || sim.spring_count() != 5u ||
        sim.pinned_count() != 2u || sim.seam_weld_count() != 1u) {
        fail("ClothSimulator synthetic init counts mismatch");
        return;
    }

    for (int i = 0; i < 300; ++i) {
        sim.step_unskinned(1.0f / 30.0f, true);
        if (!sim.is_numerically_stable(500.0f)) {
            fail("ClothSimulator became unstable at step " + std::to_string(i));
            return;
        }
    }

    // Pinned vertices must stay fixed; free vertices must hang below rest pose; seam v4 == v3.
    const auto& pos = sim.positions();
    if (std::fabs(pos[0].y - 10.0f) > 1e-4f || std::fabs(pos[1].y - 10.0f) > 1e-4f) {
        fail("ClothSimulator moved pinned vertices");
    }
    if (pos[2].y >= 8.0f || pos[3].y >= 8.0f) {
        fail("ClothSimulator free cloth did not sag under gravity");
    }
    if (std::fabs(pos[4].x - pos[3].x) > 1e-5f || std::fabs(pos[4].y - pos[3].y) > 1e-5f ||
        std::fabs(pos[4].z - pos[3].z) > 1e-5f) {
        fail("ClothSimulator zero-length seam weld failed (v4 != v3)");
    }

    // HirahiraMode == false must snap back to rigid rest pose.
    sim.step_unskinned(1.0f / 30.0f, false);
    if (std::fabs(sim.positions()[2].y - 8.0f) > 1e-4f) {
        fail("ClothSimulator did not snap to rigid pose with hirahira_enabled=false");
    }
}

void test_camera_and_raycast_unit() {
    using namespace osaka::engine;

    RoomCamera cam;
    cam.reset();

    // Limiter clamping checks (VA 0x0040A200).
    cam.set_target({-9999.0f, 9999.0f, 9999.0f});
    cam.set_zoom(50.0f);
    if (std::fabs(cam.target().x - (-500.0f)) > 1e-4f ||
        std::fabs(cam.target().y - 300.0f) > 1e-4f ||
        std::fabs(cam.target().z - 350.0f) > 1e-4f ||
        std::fabs(cam.zoom() - 800.0f) > 1e-4f) {
        fail("RoomCamera limiter lower/upper clamping mismatch");
    }

    // Exact eye height equation (VA 0x00409D60).
    cam.set_target({0.0f, 80.0f, 0.0f});
    cam.set_zoom(1200.0f);
    const auto eye = cam.eye_position();
    const float expected_horiz = std::sqrt(950.0f * 950.0f + 850.0f * 850.0f);
    const float expected_eye_y = 650000.0f / expected_horiz - 50.0f;
    if (std::fabs(eye.x - 950.0f) > 1e-3f || std::fabs(eye.z - 850.0f) > 1e-3f ||
        std::fabs(eye.y - expected_eye_y) > 1e-2f) {
        fail("RoomCamera eye position equation mismatch");
    }

    // Manual pan & zoom.
    cam.set_mode(CameraMode::Manual);
    const float z_before = cam.zoom();
    cam.apply_manual_input(40.0f, -20.0f, 1.0f);
    if (cam.zoom() >= z_before) {
        fail("RoomCamera manual wheel zoom-in did not decrease zoom");
    }

    // Auto convergence.
    cam.set_mode(CameraMode::Auto);
    for (int i = 0; i < 60; ++i) {
        cam.update_auto({100.0f, 70.0f, -50.0f}, 1500.0f, 1.0f / 30.0f);
    }
    if (std::fabs(cam.target().x - 100.0f) > 1.0f || std::fabs(cam.zoom() - 1500.0f) > 5.0f) {
        fail("RoomCamera auto tracking failed to converge");
    }

    // SaveData round-trip.
    osaka::platform::SaveData sd{};
    cam.store_to_save(sd);
    RoomCamera cam2;
    cam2.load_from_save(sd);
    if (std::fabs(cam2.zoom() - cam.zoom()) > 1e-4f ||
        std::fabs(cam2.target().x - cam.target().x) > 1e-4f) {
        fail("RoomCamera SaveData round-trip mismatch");
    }

    // Raycast matrix inverse & center-screen ray hitting camera target.
    const auto vp = cam.view_proj_matrix(1.0f);
    osaka::render::Mat4 inv_vp{};
    if (!mat4_inverse(vp, inv_vp)) {
        fail("mat4_inverse failed on valid view_proj matrix");
        return;
    }
    const auto prod = osaka::render::mat4_mul(vp, inv_vp);
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            const float expected = (r == c) ? 1.0f : 0.0f;
            if (std::fabs(prod.m[r][c] - expected) > 1e-3f) {
                fail("mat4_inverse * M != Identity");
                return;
            }
        }
    }

    Ray center_ray{};
    if (!screen_to_world_ray(320.0f, 320.0f, 640.0f, 640.0f, vp, center_ray)) {
        fail("screen_to_world_ray failed");
        return;
    }
    float hit_t = 0.0f;
    if (!intersect_ray_sphere(center_ray, cam.target(), 10.0f, &hit_t) || hit_t <= 0.0f) {
        fail("Center-screen ray missed camera target sphere");
    }
    if (!intersect_ray_aabb(center_ray,
                            {cam.target().x - 5.0f, cam.target().y - 5.0f, cam.target().z - 5.0f},
                            {cam.target().x + 5.0f, cam.target().y + 5.0f, cam.target().z + 5.0f})) {
        fail("Center-screen ray missed camera target AABB");
    }
    Ray tri_ray{{0.0f, 0.0f, -5.0f}, {0.0f, 0.0f, 1.0f}};
    if (!intersect_ray_triangle(tri_ray, {-1.0f, -1.0f, 0.0f}, {1.0f, -1.0f, 0.0f},
                                {0.0f, 1.0f, 0.0f}, &hit_t) ||
        std::fabs(hit_t - 5.0f) > 1e-4f) {
        fail("intersect_ray_triangle hit mismatch");
    }
}

void test_font_and_ui_unit() {
    osaka::ui::BitmapFont font;
    std::vector<osaka::ui::FontVertex> verts;
    font.build_quads("AB\nCD", 10.0f, 20.0f, 1.0f, verts);
    if (verts.size() != 4u * 6u) {
        fail("BitmapFont::build_quads expected 24 vertices for 4 glyphs, got " +
             std::to_string(verts.size()));
    }
    for (const auto& v : verts) {
        if (v.u < 0.0f || v.u > 1.0f || v.v < 0.0f || v.v > 1.0f) {
            fail("BitmapFont UV out of [0, 1]");
            break;
        }
    }
    const auto metrics = font.measure("AB\nCD", 1.0f);
    if (metrics.glyph_count != 4u || metrics.width <= 0.0f || metrics.height < 32.0f) {
        fail("BitmapFont::measure mismatch");
    }

    // Verify exact 16x16 grid UV mapping for FONTTABLE.tga (starts at ASCII 0x20 in cell 0,0):
    // ' ' (0x20) -> (col=0, row=0), '0' (0x30) -> (col=0, row=1), ':' (0x3A) -> (col=10, row=1),
    // 'A' (0x41) -> (col=1, row=2), 'a' (0x61) -> (col=1, row=4).
    struct GlyphExpect {
        char ch;
        uint32_t col;
        uint32_t row;
    };
    constexpr GlyphExpect kGlyphChecks[] = {
        {' ', 0u,  0u},
        {'0', 0u,  1u},
        {':', 10u, 1u},
        {'A', 1u,  2u},
        {'a', 1u,  4u},
    };
    for (const auto& g : kGlyphChecks) {
        std::string s(1, g.ch);
        font.build_quads(s, 0.0f, 0.0f, 1.0f, verts);
        if (verts.size() != 6u) {
            fail("BitmapFont expected 6 vertices for single glyph");
            continue;
        }
        const float exp_u0 = static_cast<float>(g.col) / 16.0f;
        const float exp_v0 = static_cast<float>(g.row) / 16.0f;
        const float exp_u1 = exp_u0 + 1.0f / 16.0f;
        const float exp_v1 = exp_v0 + 1.0f / 16.0f;
        if (std::fabs(verts[0].u - exp_u0) > 1e-5f || std::fabs(verts[0].v - exp_v0) > 1e-5f ||
            std::fabs(verts[2].u - exp_u1) > 1e-5f || std::fabs(verts[2].v - exp_v1) > 1e-5f) {
            fail(std::string("BitmapFont UV mismatch for glyph '") + g.ch + "'");
        }
    }

    // ConfigMenu screen_to_ui centering test.
    float ux = 0.0f;
    float uy = 0.0f;
    osaka::ui::ConfigMenuController::screen_to_ui(320.0f, 240.0f, 640, 480, ux, uy);
    if (std::fabs(ux) > 1e-4f || std::fabs(uy) > 1e-4f) {
        fail("ConfigMenuController::screen_to_ui center did not map to (0, 0)");
    }

    // Procedural English ConfigMenu texture generator unit test.
    osaka::render::RgbaImage src_cfg;
    src_cfg.width = 512u;
    src_cfg.height = 512u;
    src_cfg.has_alpha_channel = true;
    src_cfg.pixels.assign(512u * 512u * 4u, 0x33u);
    // Mark a sentinel pixel inside the preserved star icon (x=15, y=335) and digit '0' (x=8, y=504).
    const size_t star_off = (335u * 512u + 15u) * 4u;
    const size_t dig_off = (504u * 512u + 8u) * 4u;
    src_cfg.pixels[star_off] = 0xAAu;
    src_cfg.pixels[dig_off] = 0xBBu;

    osaka::render::RgbaImage en_cfg;
    if (!osaka::ui::build_english_config_texture(src_cfg, en_cfg) ||
        en_cfg.width != 512u || en_cfg.height != 512u) {
        fail("build_english_config_texture failed on valid 512x512 RGBA input");
    } else {
        if (en_cfg.pixels[star_off] != 0xAAu || en_cfg.pixels[dig_off] != 0xBBu) {
            fail("build_english_config_texture overwrote preserved star/digit regions");
        }
        if (en_cfg.pixels == src_cfg.pixels) {
            fail("build_english_config_texture produced unchanged pixels");
        }
    }
}

// Regression: after switching to bordered Window mode (window_mode=1) via
// PlatformWindow::reconfigure(), the ClipperBorder hit-test fell back to SDL_HITTEST_DRAGGABLE
// for the whole client area, so the WM swallowed every left click and CONFIGMENU options
// could not be clicked (right-click still opened the menu).
void test_window_mode_config_menu_input_unit() {
    using osaka::platform::WindowDragMode;
    using osaka::platform::WindowHitTestResult;
    using osaka::platform::WindowHitTestState;
    using osaka::platform::resolve_window_hit_test;

    osaka::platform::AppConfig cfg = osaka::platform::AppConfig::defaults();
    cfg.window_mode = static_cast<int32_t>(osaka::platform::WindowMode::Window);
    for (int32_t preset = 0; preset < 3; ++preset) {
        cfg.window_config = preset;
        const int32_t w = cfg.window_width();
        const int32_t h = cfg.window_height();

        // State produced by main.cpp: ClipperBorder drag mode, no shaped window in Window mode.
        WindowHitTestState st;
        st.drag_mode = WindowDragMode::ClipperBorder;
        st.clipper_active = false;
        st.fullscreen = false;
        st.fix_mode = false;

        // Every client-area point (center, corners, panel edge) must reach the application.
        const int32_t pts[][2] = {{w / 2, h / 2}, {2, 2}, {w - 3, h - 3}, {w / 2 + 150, h / 2}};
        for (const auto& p : pts) {
            st.ui_modal_active = false;
            if (resolve_window_hit_test(st, p[0], p[1], w, h) != WindowHitTestResult::Normal) {
                fail("Window mode preset " + std::to_string(preset) +
                     ": client area hit-test is Draggable (left click swallowed by WM)");
            }
            st.ui_modal_active = true;
            if (resolve_window_hit_test(st, p[0], p[1], w, h) != WindowHitTestResult::Normal) {
                fail("Window mode preset " + std::to_string(preset) +
                     ": hit-test Draggable while CONFIGMENU modal is open");
            }
        }

        // Panel center must still map to UI origin in the reconfigured viewport.
        float ux = 1.0f;
        float uy = 1.0f;
        osaka::ui::ConfigMenuController::screen_to_ui(
            static_cast<float>(w) * 0.5f, static_cast<float>(h) * 0.5f, w, h, ux, uy);
        if (std::fabs(ux) > 1e-3f || std::fabs(uy) > 1e-3f) {
            fail("screen_to_ui center mismatch after Window reconfigure preset " +
                 std::to_string(preset));
        }
    }

    // Shaped Clipper window keeps border dragging, but a modal CONFIGMENU overrides it.
    WindowHitTestState clip;
    clip.drag_mode = WindowDragMode::ClipperBorder;
    clip.clipper_active = true;
    if (resolve_window_hit_test(clip, 20, 320, 640, 640) != WindowHitTestResult::Draggable ||
        resolve_window_hit_test(clip, 320, 320, 640, 640) != WindowHitTestResult::Normal) {
        fail("Clipper border hit-test regression");
    }
    clip.ui_modal_active = true;
    if (resolve_window_hit_test(clip, 20, 320, 640, 640) != WindowHitTestResult::Normal) {
        fail("Clipper border still draggable while CONFIGMENU modal is open");
    }

    // Fullscreen / FixMode never drag; FullWindow drags only without a modal.
    WindowHitTestState fw;
    fw.drag_mode = WindowDragMode::FullWindow;
    if (resolve_window_hit_test(fw, 10, 10, 640, 480) != WindowHitTestResult::Draggable) {
        fail("FullWindow drag mode should be Draggable");
    }
    fw.ui_modal_active = true;
    if (resolve_window_hit_test(fw, 10, 10, 640, 480) != WindowHitTestResult::Normal) {
        fail("FullWindow drag mode must yield to modal UI");
    }
    fw.ui_modal_active = false;
    fw.fix_mode = true;
    if (resolve_window_hit_test(fw, 10, 10, 640, 480) != WindowHitTestResult::Normal) {
        fail("FixMode must disable window dragging");
    }

    // HiDPI: window points -> drawable pixels.
    float dx = 0.0f;
    float dy = 0.0f;
    osaka::platform::map_window_point_to_drawable(320.0f, 240.0f, 640, 480, 1280, 960, dx, dy);
    if (std::fabs(dx - 640.0f) > 1e-3f || std::fabs(dy - 480.0f) > 1e-3f) {
        fail("map_window_point_to_drawable HiDPI scaling mismatch");
    }
    osaka::platform::map_window_point_to_drawable(100.0f, 50.0f, 640, 480, 640, 480, dx, dy);
    if (std::fabs(dx - 100.0f) > 1e-3f || std::fabs(dy - 50.0f) > 1e-3f) {
        fail("map_window_point_to_drawable identity mismatch");
    }
}

void test_real_cloth_font_and_ui_assets(const fs::path& data_dir) {
    std::string err;
    osaka::assets::BinArchive model01;
    osaka::assets::BinArchive model02;
    osaka::assets::BinArchive model04;
    osaka::assets::BinArchive anim00;
    osaka::assets::BinArchive anim01;
    osaka::assets::BinArchive anim02;
    osaka::assets::BinArchive tex00;

    if (!model01.load(data_dir, *osaka::assets::find_archive("model01"), &err) ||
        !model02.load(data_dir, *osaka::assets::find_archive("model02"), &err) ||
        !model04.load(data_dir, *osaka::assets::find_archive("model04"), &err) ||
        !anim00.load(data_dir, *osaka::assets::find_archive("animation00"), &err) ||
        !anim01.load(data_dir, *osaka::assets::find_archive("animation01"), &err) ||
        !anim02.load(data_dir, *osaka::assets::find_archive("animation02"), &err) ||
        !tex00.load(data_dir, *osaka::assets::find_archive("texture00"), &err)) {
        fail("Failed to load archives for Phase 6 test: " + err);
        return;
    }

    // 1. Validate Hirahira cloth simulation on BOTH DYNAMICSCLOTHPINK and DYNAMICSCLOTHBLUE
    //    driven by OSAKA.hgm + OSAKACHAIRRIDE00.hga for 300 frames (10 seconds).
    osaka::hg::HgFile osaka_file;
    osaka::hg::HgFile anim_file;
    if (!osaka::hg::parse_hg_stream(model04.find("OSAKA"), osaka_file, 0xFFFFFFFFu, &err) ||
        !osaka::hg::parse_hg_stream(anim00.find("OSAKACHAIRRIDE00"), anim_file, 0xFFFFFFFFu, &err)) {
        fail("Failed to parse OSAKA/OSAKACHAIRRIDE00: " + err);
        return;
    }
    osaka::render::HgSceneState osaka_state;
    osaka_state.init_from_file(std::move(osaka_file));
    osaka_state.set_node_rest_scale("osakaRoot", 16.66f, 16.66f, 16.66f);

    size_t total_springs_verified = 0;
    for (const char* cloth_key : {"DYNAMICSCLOTHPINK", "DYNAMICSCLOTHBLUE"}) {
        osaka::hg::HgFile cloth_file;
        if (!osaka::hg::parse_hg_stream(model04.find(cloth_key), cloth_file, 0xFFFFFFFFu, &err)) {
            fail(std::string(cloth_key) + ": parse failed: " + err);
            continue;
        }
        for (size_t gi = 0; gi < cloth_file.geometries.size() && gi < cloth_file.materials.size();
             ++gi) {
            osaka::engine::ClothSimulator sim;
            if (!sim.init(cloth_file.geometries[gi], cloth_file.materials[gi])) {
                fail(std::string(cloth_key) + ": ClothSimulator::init failed");
                continue;
            }
            total_springs_verified += sim.spring_count();
            std::vector<osaka::render::Mat4> palette;
            for (int f = 0; f < 300; ++f) {
                osaka_state.reset_to_rest_pose();
                osaka_state.apply_animation(anim_file, static_cast<float>(f), true);
                osaka_state.update_world_matrices();
                osaka_state.compute_bone_palette(cloth_file.materials[gi], palette);
                sim.step(1.0f / 30.0f, palette, true);
                if (!sim.is_numerically_stable(5000.0f)) {
                    fail(std::string(cloth_key) + ": numerical instability at frame " +
                         std::to_string(f));
                    break;
                }
            }
        }
    }
    if (total_springs_verified < 1400u) {
        fail("Expected >= 1400 springs verified across Pink+Blue cloth, got " +
             std::to_string(total_springs_verified));
    }

    // 2. Validate BitmapFont with real texture00/FONTTABLE.tga (256x256).
    osaka::ui::BitmapFont font;
    if (!font.load_from_archive(tex00, &err) || font.atlas_width() != 256u ||
        font.atlas_height() != 256u) {
        fail("BitmapFont FONTTABLE.tga validation failed: " + err);
    }

    // 3. Validate ConfigMenuController with real model02/CONFIGMENU.hgm + SoundManager Null backend.
    osaka::platform::AppConfig cfg = osaka::platform::AppConfig::defaults();
    osaka::audio::SoundManager audio;
    audio.init(data_dir, cfg, osaka::audio::AudioBackend::Null, nullptr);

    osaka::ui::ConfigMenuController menu;
    if (!menu.init(model02, &err) || menu.scene_state().file().meshes.size() != 47u) {
        fail("ConfigMenuController init failed: " + err);
    } else {
        menu.open(&audio);
        if (!menu.is_open() || !menu.hit_test_panel(320.0f, 240.0f, 640, 480)) {
            fail("ConfigMenuController open/hit_test failed");
        }
        // Click CameraMode Manual button (idx 0) in 640x480 viewport.
        const auto& r_cam = menu.camera_toggle_rect(0);
        const float click_x = 320.0f + (r_cam.x0 + r_cam.x1) * 0.5f;
        const float click_y = 240.0f + (r_cam.y0 + r_cam.y1) * 0.5f;
        const auto act = menu.handle_click(click_x, click_y, 640, 480, true, false, cfg, &audio);
        if (act != osaka::ui::ConfigMenuAction::ConfigChanged || cfg.camera_mode != 0) {
            fail("ConfigMenuController camera toggle click did not set camera_mode=0");
        }
        // Click Close button.
        const auto& r_close = menu.close_button_rect();
        const auto close_act = menu.handle_click(320.0f + (r_close.x0 + r_close.x1) * 0.5f,
                                                 240.0f + (r_close.y0 + r_close.y1) * 0.5f,
                                                 640,
                                                 480,
                                                 true,
                                                 false,
                                                 cfg,
                                                 &audio);
        if (close_act != osaka::ui::ConfigMenuAction::Closed || menu.is_open()) {
            fail("ConfigMenuController close click failed");
        }

        // Regression: reopen after switching to Window mode + each preset (reconfigure) and
        // click options through the same window->drawable mapping used by main.cpp.
        cfg.window_mode = static_cast<int32_t>(osaka::platform::WindowMode::Window);
        for (int32_t preset = 0; preset < 3; ++preset) {
            cfg.window_config = preset;
            const int w = cfg.window_width();
            const int h = cfg.window_height();
            osaka::platform::WindowHitTestState st;
            st.drag_mode = osaka::platform::WindowDragMode::ClipperBorder;
            st.ui_modal_active = true;
            menu.open(&audio);
            for (int idx = 0; idx < 2; ++idx) {
                const auto& r = menu.sound_toggle_rect(idx);
                const float scale = osaka::ui::ConfigMenuController::compute_ui_scale(w, h);
                const float sx = static_cast<float>(w) * 0.5f + (r.x0 + r.x1) * 0.5f * scale;
                const float sy = static_cast<float>(h) * 0.5f + (r.y0 + r.y1) * 0.5f * scale;
                if (osaka::platform::resolve_window_hit_test(
                        st, static_cast<int32_t>(sx), static_cast<int32_t>(sy), w, h) !=
                    osaka::platform::WindowHitTestResult::Normal) {
                    fail("Window mode: CONFIGMENU sound option click consumed by window drag");
                }
                float px = 0.0f;
                float py = 0.0f;
                osaka::platform::map_window_point_to_drawable(sx, sy, w, h, w, h, px, py);
                cfg.sound_mode = 1 - idx;
                const auto a = menu.handle_click(px, py, w, h, true, false, cfg, nullptr);
                if (a != osaka::ui::ConfigMenuAction::ConfigChanged || cfg.sound_mode != idx) {
                    fail("Window mode preset " + std::to_string(preset) +
                         ": CONFIGMENU sound option click not applied");
                }
            }
            const auto& rc = menu.close_button_rect();
            const float scale = osaka::ui::ConfigMenuController::compute_ui_scale(w, h);
            const auto ca = menu.handle_click(
                static_cast<float>(w) * 0.5f + (rc.x0 + rc.x1) * 0.5f * scale,
                static_cast<float>(h) * 0.5f + (rc.y0 + rc.y1) * 0.5f * scale,
                w, h, true, false, cfg, nullptr);
            if (ca != osaka::ui::ConfigMenuAction::Closed || menu.is_open()) {
                fail("Window mode preset " + std::to_string(preset) +
                     ": CONFIGMENU close click failed");
            }
        }
    }

    // 4. Validate ScreenSaverController and TvHudController on real assets.
    osaka::ui::ScreenSaverController saver;
    if (!saver.init(model02, anim02, &err)) {
        fail("ScreenSaverController init failed: " + err);
    } else {
        saver.set_idle_timeout(0.05f);
        saver.update(0.06f);
        if (!saver.is_active()) {
            fail("ScreenSaverController failed to activate after idle timeout");
        }
        saver.update(0.033f);
        saver.notify_activity();
        if (saver.is_active()) {
            fail("ScreenSaverController did not deactivate on activity");
        }
    }

    osaka::ui::TvHudController tv_hud;
    if (!tv_hud.init(model01, anim01, &err)) {
        fail("TvHudController init failed: " + err);
    } else {
        tv_hud.update(1.0f / 30.0f);
        tv_hud.set_money_value(7940);
        if (tv_hud.dial_digit(0) != 0 || tv_hud.dial_digit(1) != 4 ||
            tv_hud.dial_digit(2) != 9 || tv_hud.dial_digit(3) != 7) {
            fail("TvHudController money dial digit extraction mismatch");
        }
    }

    std::printf("[ok] Phase 6 validated: Pink+Blue cloth (%zu springs x 300 frames, stable), "
                "FONTTABLE.tga (256x256), ConfigMenu (47 meshes), ScreenSaver, and TvHud\n",
                total_springs_verified);
}

void test_debug_panel_unit() {
    using namespace osaka::ui;

    struct Vp { int w; int h; };
    const Vp viewports[] = {{640, 480}, {1280, 720}, {2400, 1080}, {1080, 2400}};

    for (const Vp& vp : viewports) {
        // Expected button count per mode: every keyboard shortcut is reachable by touch in the room.
        const struct { DebugPanelMode mode; size_t buttons; } modes[] = {
            {DebugPanelMode::Room, 8}, {DebugPanelMode::Shop, 2}, {DebugPanelMode::Ending, 1}};
        for (const auto& m : modes) {
            const auto layout = compute_debug_panel_layout(vp.w, vp.h, m.mode, 4);
            if (layout.buttons.size() != m.buttons) {
                fail("DebugPanel button count mismatch at " + std::to_string(vp.w) + "x" +
                     std::to_string(vp.h));
            }
            for (const auto& b : layout.buttons) {
                // Each button fully on screen.
                if (b.x < 0.0f || b.y < 0.0f || b.x + b.w > vp.w || b.y + b.h > vp.h) {
                    fail("DebugPanel button off-screen: " + b.text);
                }
                // Tapping the centre of a button triggers its own action.
                const DebugAction got = debug_panel_hit(layout, b.x + b.w * 0.5f, b.y + b.h * 0.5f);
                if (got != b.action) {
                    fail("DebugPanel hit-test mismatch for " + b.text);
                }
            }
            // Taps far from any button do nothing.
            if (debug_panel_hit(layout, static_cast<float>(vp.w) - 1.0f,
                                static_cast<float>(vp.h) - 1.0f) != DebugAction::None) {
                fail("DebugPanel hit-test matched an empty corner");
            }
        }
        // Text must be at least as large as the old 0.75-scale HUD (12 px glyphs at 640x480).
        const auto room = compute_debug_panel_layout(vp.w, vp.h, DebugPanelMode::Room, 4);
        if (room.cell < 12.0f) {
            fail("DebugPanel text smaller than the original HUD");
        }
    }

    // Buttons of the room layout must not overlap each other.
    const auto room = compute_debug_panel_layout(640, 480, DebugPanelMode::Room, 4);
    for (size_t i = 0; i < room.buttons.size(); ++i) {
        for (size_t j = i + 1; j < room.buttons.size(); ++j) {
            const auto& a = room.buttons[i];
            const auto& b = room.buttons[j];
            const bool apart = a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y;
            if (!apart) {
                fail("DebugPanel buttons overlap: " + a.text + " / " + b.text);
            }
        }
    }

    // Long shop text shrinks to fit one line instead of running off the screen.
    const auto shop = compute_debug_panel_layout(640, 480, DebugPanelMode::Shop, 1);
    const float fit = debug_panel_fit_scale(shop, 80, 640);
    if (fit * BitmapFont::kDefaultCellSize * 0.75f * 80.0f > 640.0f) {
        fail("DebugPanel shop text does not fit the viewport");
    }

    std::printf("[ok] Debug panel: touch labels cover all 8 developer keys (room), shop and ending\n");
}

} // namespace

int main(int argc, char* argv[]) {
    fs::path data_dir;
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--data-dir" && i + 1 < argc) {
            data_dir = argv[++i];
        }
    }

    test_cloth_unit();
    test_camera_and_raycast_unit();
    test_font_and_ui_unit();
    test_window_mode_config_menu_input_unit();
    test_debug_panel_unit();

    if (!data_dir.empty()) {
        if (fs::exists(data_dir)) {
            test_real_cloth_font_and_ui_assets(data_dir);
        } else {
            std::printf("[skip] Data directory not found (%s)\n", data_dir.string().c_str());
        }
    }

    if (g_failures != 0) {
        std::fprintf(stderr, "[FAILED] %d assertion(s) failed.\n", g_failures);
        return 1;
    }
    return 0;
}
