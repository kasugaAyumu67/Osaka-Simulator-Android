// OsakaSimulatorRecomp - Playable SDL2/OpenGL 3.3 Core host
// Authentic desktop-pet gameplay loop matching App_System_FrameTick (VA 0x00459880):
// - 3D Room + unlocked animated props (model00.bin) + Day/Evening/Night clock
// - Autonomous Osaka FSM + real model04.bin 3D outfit meshes + OSAKA.hgm accessories
// - Clickable 3D TSU_HANTV broadcast (Chiyo-chichi, TVAnimateTexture, 8-digit MoneyDial, 3D item showcase)
// - Clickable 3D CONFIGMENU.hgm panel (right-click) with live window/audio/camera/save controls
// - Optional debug overlay & developer shortcuts gated behind --debug or F3.

#include "assets/bin_archive.h"
#include "assets/bin_manifest.h"
#include "audio/sound_manager.h"
#include "engine/camera.h"
#include "engine/cloth_dynamics.h"
#include "game/ending_sequence.h"
#include "game/item_catalog.h"
#include "game/osaka_fsm.h"
#include "game/room_props.h"
#include "game/tsuhan_tv.h"
#include "hg/hg_loader.h"
#include "platform/clipper.h"
#include "platform/clock.h"
#include "platform/config.h"
#include "platform/input.h"
#include "platform/window.h"
#include "render/gl_loader.h"
#include "render/hg_renderer.h"
#include "ui/bitmap_font.h"
#include "ui/debug_badge.h"
#include "ui/debug_panel.h"
#include "ui/config_menu.h"
#include "ui/screen_saver.h"

#include <algorithm>
#include <cstdio>
#include <string_view>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

// Errors go to stderr on desktop. On Android stderr is not shown in logcat, so use SDL_Log
// (tag "SDL") instead; that is where the reason for a silent exit shows up.
#if defined(__ANDROID__)
#define OSAKA_LOG_ERR(...) SDL_Log(__VA_ARGS__)
#else
#define OSAKA_LOG_ERR(...) std::fprintf(stderr, __VA_ARGS__)
#endif

#if defined(__ANDROID__)
#include <SDL_main.h>   // Android entry point: SDLActivity calls SDL_main(argc, argv)
#include <SDL_system.h> // SDL_AndroidGetExternalStoragePath
#endif

namespace fs = std::filesystem;

namespace {

constexpr const char* kAppTitle = "Osaka Simulator";
constexpr const char* kAppVersion = "1.0.0";

void print_usage(const char* argv0) {
    std::printf(
        "Usage: %s [options]\n"
        "  --data-dir <dir>           Read-only game directory (default: \"Osaka Simulator FINAL\")\n"
        "  --save-dir <dir>           Writable save directory outside data-dir (default: \"build/user_save\")\n"
        "  --window-config <0..2>     Override WindowConfig preset (0=640, 1=800, 2=1200/1280)\n"
        "  --window-mode <0..2>       Override WindowMode (0=Window&Clip, 1=Window, 2=Fullscreen)\n"
        "  --routine <id>             Start with a specific Osaka routine (e.g. chair, chairRide, kotatsu)\n"
        "  --time <day|evening|night> Override room time of day\n"
        "  --lang <en|jp>             Config menu language (default: en)\n"
        "  --msaa <0|2|4>             OpenGL MSAA samples with graceful fallback (default: 4)\n"
        "  --screensaver              Enable 30s idle screensaver overlay (tsu_han .scr mode)\n"
        "  --debug                    Enable debug HUD overlay and developer hotkeys (also toggle with F3)\n"
        "  --no-audio                 Use Null audio backend\n"
        "  --smoke-test               Render 1 frame and exit without saving\n"
        "  --version                  Print build version and exit\n"
        "  --help                     Show this help message\n",
        argv0);
}

bool load_hg_entry(const osaka::assets::BinArchive& arch,
                   std::string_view key,
                   osaka::hg::HgFile& out,
                   std::string& err) {
    const auto bytes = arch.find(key);
    if (bytes.empty()) {
        err = "Asset not found: " + std::string(key);
        return false;
    }
    return osaka::hg::parse_hg_stream(bytes, out, 0xFFFFFFFFu, &err);
}

} // namespace

int main(int argc, char* argv[]) {
#if defined(__ANDROID__)
    // SDL picks the Activity orientation from its window shape at runtime and overrides the
    // manifest. The game is a landscape-only layout, so ask for both landscape directions.
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
#endif
#if defined(__ANDROID__)
    // Android has no command line. The original game folder is read from the app's external
    // files directory (Android/data/<package>/files/Osaka Simulator FINAL), see README.
    const char* android_ext = SDL_AndroidGetExternalStoragePath();
    const fs::path android_root = (android_ext != nullptr) ? fs::path(android_ext) : fs::path("/sdcard");
    fs::path data_dir = android_root / "Osaka Simulator FINAL";
    fs::path save_dir = android_root / "save";
#else
    fs::path data_dir = "Osaka Simulator FINAL";
    fs::path save_dir = "build/user_save";
#endif
    std::string initial_routine;
    std::string override_time;
    osaka::ui::UiLanguage ui_lang = osaka::ui::UiLanguage::English;
    int msaa_samples = 4;
    int override_window_config = -1;
    int override_window_mode = -1;
    bool debug_mode = false;
    bool screensaver_mode = false;
    bool no_audio = false;
    bool smoke_test = false;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        }
        if (std::strcmp(argv[i], "--version") == 0) {
            std::printf("osaka-sim %s\n", kAppVersion);
            return 0;
        }
        if (std::strcmp(argv[i], "--smoke-test") == 0) {
            smoke_test = true;
        } else if (std::strcmp(argv[i], "--no-audio") == 0) {
            no_audio = true;
        } else if (std::strcmp(argv[i], "--debug") == 0) {
            debug_mode = true;
        } else if (std::strcmp(argv[i], "--screensaver") == 0) {
            screensaver_mode = true;
        } else if (std::strcmp(argv[i], "--data-dir") == 0 && i + 1 < argc) {
            data_dir = argv[++i];
        } else if (std::strcmp(argv[i], "--save-dir") == 0 && i + 1 < argc) {
            save_dir = argv[++i];
        } else if (std::strcmp(argv[i], "--routine") == 0 && i + 1 < argc) {
            initial_routine = argv[++i];
        } else if (std::strcmp(argv[i], "--time") == 0 && i + 1 < argc) {
            override_time = argv[++i];
        } else if (std::strcmp(argv[i], "--lang") == 0 && i + 1 < argc) {
            const char* lv = argv[++i];
            if (std::strcmp(lv, "jp") == 0 || std::strcmp(lv, "ja") == 0) {
                ui_lang = osaka::ui::UiLanguage::Japanese;
            } else if (std::strcmp(lv, "en") == 0) {
                ui_lang = osaka::ui::UiLanguage::English;
            } else {
                OSAKA_LOG_ERR( "Invalid --lang value: %s (expected en or jp)\n", lv);
                return 1;
            }
        } else if (std::strcmp(argv[i], "--msaa") == 0 && i + 1 < argc) {
            msaa_samples = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--window-config") == 0 && i + 1 < argc) {
            override_window_config = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--window-mode") == 0 && i + 1 < argc) {
            override_window_mode = std::atoi(argv[++i]);
        } else {
            OSAKA_LOG_ERR( "Unknown option: %s\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        }
    }

    if (osaka::game::is_path_inside_dir(save_dir, data_dir)) {
        OSAKA_LOG_ERR(
                     "[error] --save-dir (%s) must be outside read-only --data-dir (%s)\n",
                     save_dir.string().c_str(),
                     data_dir.string().c_str());
        return 1;
    }

#if defined(__ANDROID__)
    {
        std::error_code ec;
        fs::create_directories(save_dir, ec);
    }
#endif

    // 1. Load tsu_han.cfg (save_dir first, falling back read-only to data_dir/tsu_han.cfg).
    osaka::platform::AppConfig cfg = osaka::platform::AppConfig::defaults();
    std::string err;
    osaka::game::GameSession::load_config(data_dir, save_dir, cfg, nullptr);
    if (override_window_config >= 0 && override_window_config <= 2) {
        cfg.window_config = override_window_config;
    }
    if (override_window_mode >= 0 && override_window_mode <= 2) {
        cfg.window_mode = override_window_mode;
    }
#if defined(__ANDROID__)
    // Phones are always fullscreen: the window follows the display's real aspect ratio
    // (ultrawide included), and the Clipper/window presets do not apply.
    cfg.window_mode = 2;
#endif

    // 2. Load read-only game archives.
    osaka::assets::BinArchive model00;
    osaka::assets::BinArchive model01;
    osaka::assets::BinArchive model02;
    osaka::assets::BinArchive model03;
    osaka::assets::BinArchive model04;
    osaka::assets::BinArchive anim00;
    osaka::assets::BinArchive anim01;
    osaka::assets::BinArchive anim02;
    osaka::assets::BinArchive anim03;
    osaka::assets::BinArchive clip_arch;

    if (!model00.load(data_dir, *osaka::assets::find_archive("model00"), &err) ||
        !model01.load(data_dir, *osaka::assets::find_archive("model01"), &err) ||
        !model02.load(data_dir, *osaka::assets::find_archive("model02"), &err) ||
        !model03.load(data_dir, *osaka::assets::find_archive("model03"), &err) ||
        !model04.load(data_dir, *osaka::assets::find_archive("model04"), &err) ||
        !anim00.load(data_dir, *osaka::assets::find_archive("animation00"), &err) ||
        !anim01.load(data_dir, *osaka::assets::find_archive("animation01"), &err) ||
        !anim02.load(data_dir, *osaka::assets::find_archive("animation02"), &err) ||
        !anim03.load(data_dir, *osaka::assets::find_archive("animation03"), &err)) {
        OSAKA_LOG_ERR( "[error] Failed to load model/animation archives: %s\n", err.c_str());
        return 1;
    }
    const bool has_clip_arch =
        clip_arch.load(data_dir, *osaka::assets::find_archive("clipper00"), nullptr);

    std::vector<osaka::assets::BinArchive> texture_archives;
    texture_archives.reserve(5);
    for (const char* tid : {"texture00", "texture01", "texture02", "texture03", "texture04"}) {
        osaka::assets::BinArchive ta;
        if (!ta.load(data_dir, *osaka::assets::find_archive(tid), &err)) {
            OSAKA_LOG_ERR( "[error] %s\n", err.c_str());
            return 1;
        }
        texture_archives.push_back(std::move(ta));
    }

    // 3. Parse Room, RoomProps + Outfit Meshes, Cloth, UI, Audio, and GameSession.
    osaka::hg::HgFile room_file;
    osaka::hg::HgFile cloth_file;
    if (!load_hg_entry(model00, "ROOM", room_file, err) ||
        !load_hg_entry(model04, "DYNAMICSCLOTHPINK", cloth_file, err)) {
        OSAKA_LOG_ERR( "[error] %s\n", err.c_str());
        return 1;
    }

    osaka::render::HgSceneState room_state;
    room_state.init_from_file(std::move(room_file));
    room_state.update_world_matrices();

    osaka::game::RoomPropsManager room_props;
    if (!room_props.init(model00, model04, &err)) {
        OSAKA_LOG_ERR( "[error] RoomPropsManager::init failed: %s\n", err.c_str());
        return 1;
    }

    osaka::engine::ClothSimulator cloth_sim;
    if (!cloth_file.geometries.empty() && !cloth_file.materials.empty()) {
        cloth_sim.init(cloth_file.geometries[0], cloth_file.materials[0]);
    }

    osaka::engine::RoomCamera camera;
    camera.set_mode(cfg.camera_mode ? osaka::engine::CameraMode::Auto
                                    : osaka::engine::CameraMode::Manual);

    osaka::game::GameSession session;
    if (!session.init(model01, model03, model04, anim00, anim01, anim03, &err)) {
        OSAKA_LOG_ERR( "[error] GameSession::init failed: %s\n", err.c_str());
        return 1;
    }
    if (!session.load_progress(data_dir, save_dir, cfg, &camera, &err)) {
        OSAKA_LOG_ERR( "[warn] Save load failed (%s); starting New Game\n", err.c_str());
        session.inventory().reset_new_game();
        session.osaka().sync_with_inventory(session.inventory());
    }
    // Free view is a config option; enabling it after the save load keeps the restored eye.
    camera.set_free_view(cfg.is_free_view());

    // Matches App_System_InitAll (VA 0x00459310): consume ClearMode=1 once on boot and reset to 0.
    if (cfg.clear_mode != 0) {
        cfg.clear_mode = 0;
        if (!smoke_test) {
            osaka::game::GameSession::save_config(data_dir, save_dir, cfg, nullptr);
        }
    }
    if (!initial_routine.empty()) {
        if (!session.osaka().start_routine_if_unlocked(
                initial_routine, session.inventory(), nullptr, /*immediate=*/true)) {
            OSAKA_LOG_ERR(
                         "[warn] Ignoring --routine %s (unknown or not unlocked in tsu_han.dat)\n",
                         initial_routine.c_str());
        }
    }
    if (override_time == "day") {
        session.room_time().set_time_of_day(osaka::game::TimeOfDay::Day);
    } else if (override_time == "evening") {
        session.room_time().set_time_of_day(osaka::game::TimeOfDay::Evening);
    } else if (override_time == "night") {
        session.room_time().set_time_of_day(osaka::game::TimeOfDay::Night);
    }
    session.room_time().apply_to_room(room_state);
    room_props.update(session.inventory(), session.osaka());

    osaka::ui::BitmapFont font;
    osaka::ui::DebugBadge debug_badge;
    if (!font.load_from_archive(texture_archives[0], &err)) {
        OSAKA_LOG_ERR( "[warn] BitmapFont load failed: %s\n", err.c_str());
    }

    osaka::ui::ConfigMenuController config_menu;
    config_menu.set_language(ui_lang);
    config_menu.init(model02, nullptr);
    config_menu.set_status(session.inventory().money(), session.inventory().collection_ratio());

    osaka::ui::ScreenSaverController screen_saver;
    screen_saver.init(model02, anim02, nullptr);
    screen_saver.set_idle_timeout(30.0f); // ScreenSaver_Update VA 0x00420CB0 (30000 ms)

    osaka::audio::SoundManager audio;
    const auto audio_backend =
        no_audio ? osaka::audio::AudioBackend::Null : osaka::audio::AudioBackend::Sdl2;
    if (!audio.init(data_dir, cfg, audio_backend, &err)) {
        OSAKA_LOG_ERR( "[warn] Audio fallback to Null (%s)\n", err.c_str());
        audio.init(data_dir, cfg, osaka::audio::AudioBackend::Null, nullptr);
    }

    // 4. Create SDL2 + OpenGL 3.3 window with Clipper support.
    osaka::platform::ClipperMask clipper_mask;
    auto load_mask_for_cfg = [&](const osaka::platform::AppConfig& c)
        -> const osaka::platform::ClipperMask* {
        if (!c.is_clipper_mode() || !has_clip_arch) {
            return nullptr;
        }
        if (osaka::platform::load_clipper_mask(clip_arch,
                                               static_cast<uint32_t>(c.window_width()),
                                               static_cast<uint32_t>(c.window_height()),
                                               clipper_mask,
                                               nullptr)) {
            return &clipper_mask;
        }
        return nullptr;
    };

    osaka::platform::PlatformWindow window;
    window.set_drag_mode(osaka::platform::WindowDragMode::ClipperBorder);
    window.set_msaa_samples(msaa_samples);
    if (!window.create(cfg, kAppTitle, load_mask_for_cfg(cfg), &err)) {
        OSAKA_LOG_ERR( "[error] %s\n", err.c_str());
        return 1;
    }

    osaka::gl::Functions gl{};
    osaka::render::HgRenderer renderer;
    osaka::render::HgGpuModel room_gpu;
    osaka::render::HgGpuModel osaka_gpu;
    osaka::render::HgGpuModel endroll_gpu;
    osaka::render::HgGpuModel smoke_gpu;
    osaka::render::HgGpuModel screensaver_gpu;
    uint64_t gl_gen = 0;

    auto init_gpu_resources = [&]() -> bool {
        renderer.reset_gpu_handles();
        room_gpu.reset_gpu_handles();
        osaka_gpu.reset_gpu_handles();
        room_props.reset_gpu_handles();
        config_menu.reset_gpu_handles();
        session.shop().reset_gpu_handles();
        endroll_gpu.reset_gpu_handles();
        smoke_gpu.reset_gpu_handles();
        screensaver_gpu.reset_gpu_handles();
        font.reset_gpu_handles();
        debug_badge.reset_gpu_handles();
        if (!osaka::gl::load(gl)) {
            return false;
        }
        if (!renderer.init(gl, &texture_archives, &err)) {
            OSAKA_LOG_ERR( "[error] HgRenderer::init failed: %s\n", err.c_str());
            return false;
        }
        room_gpu.upload(gl, room_state);
        osaka_gpu.upload(gl, session.osaka().scene_state());
        session.inventory().apply_equipment_visuals(
            session.osaka().scene_state(), &osaka_gpu, session.osaka().face_index());
        room_props.upload_gpu(gl);
        config_menu.upload_gpu(gl, &renderer, &texture_archives);
        session.shop().upload_gpu(gl);
        endroll_gpu.upload(gl, session.ending().endroll_scene());
        osaka::game::EndingSequence::apply_gpu_texture_overrides(endroll_gpu);
        smoke_gpu.upload(gl, session.ending().smoke_scene());
        if (!screen_saver.scene_state().nodes().empty()) {
            screensaver_gpu.upload(gl, screen_saver.scene_state());
        }
        if (font.is_loaded()) {
            font.init_gpu(gl, nullptr);
        }
        debug_badge.init_gpu(gl, nullptr);
        gl_gen = window.gl_context_generation();
        return true;
    };

    if (!init_gpu_resources()) {
        return 1;
    }

    osaka::render::LightParams light;
    light.mode = osaka::render::LightMode::Directional;
    light.direction = {0.4f, 0.7f, -0.6f};
    light.ambient = {0.45f, 0.45f, 0.48f};
    light.diffuse = {0.75f, 0.74f, 0.72f};

    if (debug_mode) {
        std::printf(
            "[osaka-sim] v%s | MSAA:%dx | RMB/M=ConfigMenu | LMB=Buy TV / Manual Cam | F3=Debug\n"
            "  Dev keys (F3): T=Shop | O=Outfit | A=Accessory | N=Walk Routine | F=Face | Y=+5000Y | D=Time | E=Ending\n",
            kAppVersion,
            window.msaa_samples());
    }

    osaka::platform::InputState input;
    osaka::platform::MonotonicClock clock;
    size_t manual_routine_idx = 0;
    uint32_t last_completed_routines = session.osaka().completed_routines();

    auto apply_window_reconfig = [&]() {
        if (window.reconfigure(cfg, load_mask_for_cfg(cfg), nullptr) &&
            window.gl_context_generation() != gl_gen) {
            init_gpu_resources();
        }
    };

    bool was_ending_active = false;
    bool running = true;
    while (running) {
        window.poll_events(input);
        const float dt = static_cast<float>(clock.tick(0.1));

        const bool had_pointer_activity =
            input.mouse_pressed(osaka::platform::MouseButton::Left) ||
            input.mouse_pressed(osaka::platform::MouseButton::Right) ||
            input.mouse_dx() != 0 || input.mouse_dy() != 0 || input.wheel_y() != 0;
        if (had_pointer_activity) {
            screen_saver.notify_activity();
        }

        if (input.quit_requested()) {
            running = false;
        }
        if (input.key_pressed(SDL_SCANCODE_F3)) {
            debug_mode = !debug_mode;
            screen_saver.notify_activity();
        }
        if (input.key_pressed(SDL_SCANCODE_ESCAPE)) {
            screen_saver.notify_activity();
            if (session.ending().is_active()) {
                session.ending().stop(&audio);
            } else if (config_menu.is_open()) {
                config_menu.close(&audio);
            } else {
                running = false;
            }
        }

        // Standard window controls (F11 fullscreen, 1/2/3 presets).
        if (input.key_pressed(SDL_SCANCODE_F11)) {
            screen_saver.notify_activity();
            const bool next_fs = !window.is_fullscreen();
            cfg.window_mode = next_fs ? 2 : 0;
            apply_window_reconfig();
            if (!smoke_test) {
                osaka::game::GameSession::save_config(data_dir, save_dir, cfg, nullptr);
            }
        }
        if (!window.is_fullscreen()) {
            int32_t new_preset = -1;
            if (input.key_pressed(SDL_SCANCODE_1)) new_preset = 0;
            if (input.key_pressed(SDL_SCANCODE_2)) new_preset = 1;
            if (input.key_pressed(SDL_SCANCODE_3)) new_preset = 2;
            if (new_preset >= 0) {
                screen_saver.notify_activity();
                cfg.window_config = new_preset;
                apply_window_reconfig();
                if (!smoke_test) {
                    osaka::game::GameSession::save_config(data_dir, save_dir, cfg, nullptr);
                }
            }
        }

        // Right-click (or M key) opens/toggles real 3D CONFIGMENU.hgm panel.
        // Guard against closing on the exact same frame it was opened via right-click.
        bool menu_opened_this_frame = false;
        if (!session.ending().is_active()) {
            if (input.key_pressed(SDL_SCANCODE_M)) {
                screen_saver.notify_activity();
                if (config_menu.is_open()) {
                    config_menu.close(&audio);
                } else {
                    config_menu.set_status(session.inventory().money(),
                                           session.inventory().collection_ratio());
                    config_menu.open(&audio);
                    menu_opened_this_frame = true;
                }
            } else if (!config_menu.is_open() &&
                       input.mouse_pressed(osaka::platform::MouseButton::Right)) {
                screen_saver.notify_activity();
                config_menu.set_status(session.inventory().money(),
                                       session.inventory().collection_ratio());
                config_menu.open(&audio);
                menu_opened_this_frame = true;
            }
        }

        int draw_w = 1;
        int draw_h = 1;
        window.drawable_size(draw_w, draw_h);
        // Pinch-to-zoom needs the surface size to turn normalized finger positions into pixels.
        input.set_surface_size(draw_w, draw_h);
        const float aspect = static_cast<float>(draw_w) / static_cast<float>(draw_h);
        // SDL reports mouse in window points; picking/viewport use drawable pixels.
        // Re-query every frame so hitboxes follow window.reconfigure(...) resizes.
        int win_w = 1;
        int win_h = 1;
        window.window_size(win_w, win_h);
        float mx = 0.0f;
        float my = 0.0f;
        osaka::platform::map_window_point_to_drawable(static_cast<float>(input.mouse_x()),
                                                      static_cast<float>(input.mouse_y()),
                                                      win_w,
                                                      win_h,
                                                      draw_w,
                                                      draw_h,
                                                      mx,
                                                      my);

        // Touch controls for the debug HUD. Each label runs the same action as its keyboard key,
        // so phones without a keyboard can use the developer tools. The hit test uses the same
        // layout that was drawn last frame.
        const auto current_debug_mode = [&]() {
            if (session.ending().is_active()) return osaka::ui::DebugPanelMode::Ending;
            if (session.shop().is_active()) return osaka::ui::DebugPanelMode::Shop;
            return osaka::ui::DebugPanelMode::Room;
        };
        osaka::ui::DebugAction debug_tap = osaka::ui::DebugAction::None;
        if (debug_mode && font.is_loaded() && !config_menu.is_open() &&
            input.mouse_pressed(osaka::platform::MouseButton::Left)) {
            const auto mode = current_debug_mode();
            const int hud_lines = mode == osaka::ui::DebugPanelMode::Room ? 4 : 1;
            const auto layout =
                osaka::ui::compute_debug_panel_layout(draw_w, draw_h, mode, hud_lines);
            debug_tap = osaka::ui::debug_panel_hit(layout, mx, my);
        }
        const auto dbg_key = [&](SDL_Scancode sc, osaka::ui::DebugAction action) {
            return input.key_pressed(sc) || debug_tap == action;
        };

        // Developer-only shortcuts (active ONLY when --debug or F3 is enabled).
        if (debug_mode && !config_menu.is_open()) {
            if (dbg_key(SDL_SCANCODE_E, osaka::ui::DebugAction::End)) {
                screen_saver.notify_activity();
                if (session.ending().is_active()) {
                    session.ending().stop(&audio);
                } else {
                    session.shop().dismiss_broadcast(nullptr);
                    session.ending().start(&audio, nullptr);
                }
            }
            if (!session.ending().is_active()) {
                if (dbg_key(SDL_SCANCODE_D, osaka::ui::DebugAction::Time)) {
                    screen_saver.notify_activity();
                    const auto next_tod = static_cast<osaka::game::TimeOfDay>(
                        (static_cast<int>(session.room_time().current()) + 1) % 3);
                    session.room_time().set_time_of_day(next_tod);
                    session.room_time().apply_to_room(room_state);
                    audio.play("kettei");
                }
                if (dbg_key(SDL_SCANCODE_T, osaka::ui::DebugAction::Tv)) {
                    screen_saver.notify_activity();
                    if (!session.shop().is_active()) {
                        session.trigger_shop_broadcast(&audio);
                    } else {
                        session.shop().dismiss_broadcast(&audio);
                    }
                }
                if (!session.shop().is_active()) {
                    if (dbg_key(SDL_SCANCODE_O, osaka::ui::DebugAction::Outfit)) {
                        screen_saver.notify_activity();
                        session.inventory().cycle_owned_outfit();
                        session.inventory().apply_equipment_visuals(
                            session.osaka().scene_state(),
                            &osaka_gpu,
                            session.osaka().face_index());
                        audio.play("kettei");
                    }
                    if (dbg_key(SDL_SCANCODE_A, osaka::ui::DebugAction::Accessory)) {
                        screen_saver.notify_activity();
                        session.inventory().cycle_owned_accessory();
                        session.inventory().apply_equipment_visuals(
                            session.osaka().scene_state(),
                            &osaka_gpu,
                            session.osaka().face_index());
                        audio.play("kettei");
                    }
                    if (dbg_key(SDL_SCANCODE_N, osaka::ui::DebugAction::Routine)) {
                        screen_saver.notify_activity();
                        const auto routines = osaka::game::osaka_routines();
                        for (size_t step = 1; step <= routines.size(); ++step) {
                            const size_t cand = (manual_routine_idx + step) % routines.size();
                            if (osaka::game::is_routine_unlocked(
                                    routines[cand], session.inventory())) {
                                manual_routine_idx = cand;
                                session.osaka().start_routine(
                                    routines[cand].id,
                                    &audio,
                                    /*immediate=*/false,
                                    session.inventory().is_owned("kotatsu"));
                                break;
                            }
                        }
                    }
                    if (dbg_key(SDL_SCANCODE_F, osaka::ui::DebugAction::Face)) {
                        screen_saver.notify_activity();
                        session.osaka().cycle_face_debug();
                        session.inventory().apply_equipment_visuals(
                            session.osaka().scene_state(),
                            &osaka_gpu,
                            session.osaka().face_index());
                        audio.play("kettei");
                    }
                    if (dbg_key(SDL_SCANCODE_Y, osaka::ui::DebugAction::Money)) {
                        screen_saver.notify_activity();
                        session.inventory().add_money(5000);
                        config_menu.set_status(session.inventory().money(),
                                               session.inventory().collection_ratio());
                        audio.play("kettei");
                    }
                }
            }
        }

        // Corner "Debug" badge (top-right, ui/debug_badge.h) toggles the debug HUD, same as F3.
        // It only reacts when no modal UI is open, and its hit area is padded for fingers.
        bool debug_button_hit = debug_tap != osaka::ui::DebugAction::None;
        if (debug_badge.is_ready() && !session.ending().is_active() && !config_menu.is_open() &&
            !session.shop().is_active()) {
            const float pad = 12.0f * std::max(1.0f, static_cast<float>(draw_h) / 540.0f);
            const bool over = osaka::ui::DebugBadge::hit(mx, my, draw_w, draw_h, pad);
            if (over && input.mouse_pressed(osaka::platform::MouseButton::Left)) {
                debug_mode = !debug_mode;
                screen_saver.notify_activity();
                debug_button_hit = true;
            }
        }

        // Modal input priority matching App_System_HitTestCursor (VA 0x00459BF0)
        // and App_System_FrameTick (VA 0x00459880):
        // 1. ConfigMenu (freezes simulation dt=0 while open)
        // 2. TSU_HANTV Buy Button hit-test (VA 0x00426860)
        // 3. Manual Camera drag/wheel (CameraManual_Update VA 0x0040CBC0)
        float sim_dt = dt;
        if (config_menu.is_open() && !session.ending().is_active()) {
            sim_dt = 0.0f;
            if (!menu_opened_this_frame) {
                const int32_t prev_preset = cfg.window_config;
                const int32_t prev_mode = cfg.window_mode;
                const auto action = config_menu.handle_click(
                    mx,
                    my,
                    draw_w,
                    draw_h,
                    input.mouse_pressed(osaka::platform::MouseButton::Left),
                    input.mouse_pressed(osaka::platform::MouseButton::Right),
                    cfg,
                    &audio);
                if (action == osaka::ui::ConfigMenuAction::RequestExit) {
                    running = false;
                } else if (action == osaka::ui::ConfigMenuAction::RequestClearSave) {
                    session.shop().dismiss_broadcast(nullptr);
                    session.inventory().reset_new_game();
                    session.osaka().sync_with_inventory(session.inventory());
                    session.inventory().apply_equipment_visuals(
                        session.osaka().scene_state(), &osaka_gpu, session.osaka().face_index());
                    room_props.update(session.inventory(), session.osaka());
                    config_menu.set_status(session.inventory().money(),
                                           session.inventory().collection_ratio());
                    cfg.clear_mode = 0;
                    if (!smoke_test) {
                        session.save_progress(data_dir, save_dir, &camera, nullptr);
                        osaka::game::GameSession::save_config(data_dir, save_dir, cfg, nullptr);
                    }
                } else if (action == osaka::ui::ConfigMenuAction::ConfigChanged) {
                    camera.set_mode(cfg.camera_mode ? osaka::engine::CameraMode::Auto
                                                    : osaka::engine::CameraMode::Manual);
                    camera.set_free_view(cfg.is_free_view());
                    audio.set_enabled(cfg.sound_mode != 0);
                    window.set_topmost(cfg.is_topmost());
                    window.set_fix_mode(cfg.is_position_fixed());
                    if (cfg.window_config != prev_preset || cfg.window_mode != prev_mode) {
                        apply_window_reconfig();
                    }
                    if (!smoke_test) {
                        osaka::game::GameSession::save_config(data_dir, save_dir, cfg, nullptr);
                    }
                }
            }
        } else if (!session.ending().is_active()) {
            if (session.shop().is_active()) {
                // Real mouse click on TSU_HANTV screen (TsuHanTV_HitTestBuyButton VA 0x00426860).
                if (!debug_button_hit &&
                    input.mouse_pressed(osaka::platform::MouseButton::Left) &&
                    session.shop().hit_test_buy_button(mx, my, draw_w, draw_h)) {
                    const osaka::game::ItemDef* bought = session.shop().current_offer();
                    const auto res =
                        session.shop().purchase_current_offer(session.inventory(), &audio);
                    if (res == osaka::game::PurchaseResult::Ok ||
                        res == osaka::game::PurchaseResult::TriggeredEnding) {
                        // Immediately wear newly bought outfits/accessories on Osaka.
                        if (bought != nullptr) {
                            if (bought->category == osaka::game::ItemCategory::Outfit) {
                                session.inventory().equip_outfit(bought->id);
                            } else if (bought->category == osaka::game::ItemCategory::Accessory) {
                                session.inventory().equip_accessory(bought->id);
                            }
                            session.inventory().apply_equipment_visuals(
                                session.osaka().scene_state(),
                                &osaka_gpu,
                                session.osaka().face_index());
                        }
                        room_props.update(session.inventory(), session.osaka());
                        config_menu.set_status(session.inventory().money(),
                                               session.inventory().collection_ratio());
                        if (!smoke_test) {
                            session.save_progress(data_dir, save_dir, &camera, nullptr);
                        }
                    }
                }
            } else {
                // Matches App_System_HitTestCursor (VA 0x00459BF0) hit==2 -> CameraManual_Update
                // (VA 0x0040CBC0): left-click inside the room orbits Manual Camera only.
                // Free view also takes drags (orbit) regardless of the Manual/Auto setting.
                if (!debug_button_hit &&
                    (camera.mode() == osaka::engine::CameraMode::Manual || camera.free_view())) {
                    const float drag_dx = input.mouse_down(osaka::platform::MouseButton::Left)
                                              ? static_cast<float>(input.mouse_dx())
                                              : 0.0f;
                    const float drag_dy = input.mouse_down(osaka::platform::MouseButton::Left)
                                              ? static_cast<float>(input.mouse_dy())
                                              : 0.0f;
                    camera.apply_manual_input(drag_dx, drag_dy, static_cast<float>(input.wheel_y()));
                }
            }
        }

        // Modal overlays own every left click: stop the window hit-test from turning the
        // client area into a WM drag handle on the next poll_events() (App_System_HitTestCursor
        // VA 0x00459BF0 gives CONFIGMENU/TSU_HANTV priority over window dragging).
        window.set_ui_modal_active(config_menu.is_open() || session.shop().is_active() ||
                                   session.ending().is_active());

        // Advance simulation.
        if (sim_dt > 0.0f) {
            const int32_t prev_money = session.inventory().money();
            session.update(sim_dt, room_state, &audio);
            room_props.update(session.inventory(), session.osaka());
            cloth_sim.step_unskinned(sim_dt, cfg.hirahira_mode != 0);
            if (screensaver_mode) {
                screen_saver.update(sim_dt);
            }
            if (session.inventory().money() != prev_money) {
                config_menu.set_status(session.inventory().money(),
                                       session.inventory().collection_ratio());
            }

            // Autonomous wardrobe variety: occasionally change into another owned outfit/accessory
            // when Osaka completes a routine naturally.
            if (session.osaka().completed_routines() != last_completed_routines) {
                last_completed_routines = session.osaka().completed_routines();
                if ((last_completed_routines % 3u) == 0u) {
                    session.inventory().cycle_owned_outfit();
                    session.inventory().apply_equipment_visuals(
                        session.osaka().scene_state(), &osaka_gpu, session.osaka().face_index());
                }
            }
        }

        // Clean return from Ending sequence to room (refresh post-ending LCD TV & save progress).
        if (was_ending_active && !session.ending().is_active()) {
            room_props.update(session.inventory(), session.osaka());
            config_menu.set_status(session.inventory().money(),
                                   session.inventory().collection_ratio());
            if (!smoke_test) {
                session.save_progress(data_dir, save_dir, &camera, nullptr);
                osaka::game::GameSession::save_config(data_dir, save_dir, cfg, nullptr);
            }
        }
        was_ending_active = session.ending().is_active();

        const auto koshi = session.osaka().koshi_world_position();
        camera.update_auto({koshi.x, koshi.y + 15.0f, koshi.z}, 1450.0f, sim_dt);

        // Render Queue 1: 3D Perspective World (Room + Unlocked Props + Osaka + 3D Outfit OR Ending).
        glViewport(0, 0, draw_w, draw_h);
        if (session.ending().is_active()) {
            glClearColor(0.02f, 0.02f, 0.04f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            // Pass 1: 3D SMOKE backdrop (+0x464 in Ending_Ctor VA 0x0041B4F0).
            const auto end_view = osaka::render::mat4_look_at_lh(
                {0.0f, 50.0f, -600.0f}, {0.0f, 50.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
            const auto end_proj =
                osaka::render::mat4_perspective_lh_gl(0.78539816f, aspect, 10.0f, 10000.0f);
            const auto end_vp = osaka::render::mat4_mul(end_view, end_proj);
            renderer.draw_scene(
                gl, session.ending().smoke_scene(), smoke_gpu, end_vp, light, false, nullptr, true);

            // Pass 2: 2D/UI Orthographic ENDROLL credits (+0xB38 cameraIndi in VA 0x0041B4F0).
            glClear(GL_DEPTH_BUFFER_BIT);
            const auto end_ui_vp = osaka::game::EndingSequence::compute_ui_view_proj(draw_w, draw_h);
            const auto end_root = osaka::game::EndingSequence::compute_root_matrix(draw_w, draw_h);
            session.ending().endroll_scene().update_world_matrices(end_root);
            osaka::render::LightParams end_light;
            end_light.mode = osaka::render::LightMode::Directional;
            end_light.direction = {0.0f, 0.0f, 1.0f};
            end_light.ambient = {1.0f, 1.0f, 1.0f};
            end_light.diffuse = {0.0f, 0.0f, 0.0f};
            renderer.draw_scene(
                gl, session.ending().endroll_scene(), endroll_gpu, end_ui_vp, end_light, false,
                nullptr, true);
        } else {
            glClearColor(0.55f, 0.72f, 0.88f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            const auto view_proj = camera.view_proj_matrix(aspect);

            renderer.draw_scene(gl, room_state, room_gpu, view_proj, light, false);
            room_props.draw_room_props(gl, renderer, view_proj, light);
            if (session.osaka().is_visible()) {
                renderer.draw_scene(
                    gl, session.osaka().scene_state(), osaka_gpu, view_proj, light, false);
                room_props.draw_osaka_outfit(
                    gl, renderer, session.inventory(), session.osaka().scene_state(), view_proj,
                    light, cfg.hirahira_mode != 0);
            }

            // Render Queue 2: 3D Orthographic UI Overlays (cameraIndi VA 0x00452D30).
            if (session.shop().is_active()) {
                session.shop().draw(
                    gl, renderer, &room_props, &session.osaka().scene_state(), &osaka_gpu,
                    draw_w, draw_h);
            }
            if (config_menu.is_open()) {
                config_menu.set_status(session.inventory().money(),
                                       session.inventory().collection_ratio());
                config_menu.draw(gl, renderer, cfg, mx, my, draw_w, draw_h);
            } else if (screensaver_mode && screen_saver.is_active() && !session.shop().is_active() &&
                       !screensaver_gpu.geometries().empty()) {
                const float w = static_cast<float>(std::max(1, draw_w));
                const float h = static_cast<float>(std::max(1, draw_h));
                const auto ui_vp = osaka::render::mat4_ortho_ui_gl(w * 100.0f, h * 100.0f);
                const float ui_s = std::min(w / 640.0f, h / 480.0f) * 100.0f;
                const float sc_t[3] = {0.0f, 0.0f, 0.0f};
                const float sc_r[3] = {0.0f, 0.0f, 0.0f};
                const float sc_s[3] = {ui_s, ui_s, ui_s};
                screen_saver.scene_state().update_world_matrices(
                    osaka::render::mat4_hg_trs(sc_t, sc_r, sc_s));
                osaka::render::LightParams ui_light;
                ui_light.ambient = {1.0f, 1.0f, 1.0f};
                ui_light.diffuse = {0.0f, 0.0f, 0.0f};
                glClear(GL_DEPTH_BUFFER_BIT);
                renderer.draw_scene(
                    gl, screen_saver.scene_state(), screensaver_gpu, ui_vp, ui_light, false,
                    nullptr, true);
            }
        }

        // Optional Debug HUD (ONLY visible when --debug or F3 is enabled). Text is larger and has a
        // dark shadow so it reads over the room. The labels under it are tappable (see above).
        if (debug_mode && font.is_loaded()) {
            const float white[4] = {1.0f, 1.0f, 1.0f, 1.0f};
            const float yellow[4] = {1.0f, 0.95f, 0.45f, 1.0f};
            const float shadow[4] = {0.0f, 0.0f, 0.0f, 0.9f};
            const auto hud_mode = current_debug_mode();
            const int hud_lines = hud_mode == osaka::ui::DebugPanelMode::Room ? 4 : 1;
            const auto layout =
                osaka::ui::compute_debug_panel_layout(draw_w, draw_h, hud_mode, hud_lines);

            const auto draw_line = [&](std::string_view text, float x, float y, const float color[4]) {
                const float scale = osaka::ui::debug_panel_fit_scale(layout, text.size(), draw_w);
                const float off = 2.0f * scale;
                font.draw_text(gl, text, x + off, y + off, scale, draw_w, draw_h, shadow);
                font.draw_text(gl, text, x, y, scale, draw_w, draw_h, color);
            };

            if (hud_mode == osaka::ui::DebugPanelMode::Ending) {
                char end_hud[160]{};
                std::snprintf(end_hud,
                              sizeof(end_hud),
                              "[DEBUG] ENDING  %.1fs / %.1fs",
                              session.ending().elapsed_seconds(),
                              session.ending().total_duration_seconds());
                draw_line(end_hud, layout.hud_x, layout.hud_y, yellow);
            } else if (hud_mode == osaka::ui::DebugPanelMode::Shop) {
                draw_line(session.shop().build_hud_text(session.inventory()),
                          layout.hud_x, layout.hud_y, yellow);
            } else {
                const auto* routine = session.osaka().current_routine();
                const auto* outfit = session.inventory().equipped_outfit();
                const char* phase_lbl = "LOOP";
                switch (session.osaka().current_phase()) {
                    case osaka::game::RoutinePhase::WalkTo: phase_lbl = "WALK"; break;
                    case osaka::game::RoutinePhase::Enter:  phase_lbl = "ENTER"; break;
                    case osaka::game::RoutinePhase::Away:   phase_lbl = "AWAY"; break;
                    case osaka::game::RoutinePhase::Loop:   phase_lbl = "LOOP"; break;
                    case osaka::game::RoutinePhase::Exit:   phase_lbl = "EXIT"; break;
                }
                char lines[4][64]{};
                std::snprintf(lines[0], sizeof(lines[0]), "[DEBUG] YEN:%d", session.inventory().money());
                std::snprintf(lines[1], sizeof(lines[1]), "ITEMS:%zu/%zu  PROPS:%zu",
                              session.inventory().unlocked_count(),
                              session.inventory().total_items(),
                              room_props.visible_prop_count());
                std::snprintf(lines[2], sizeof(lines[2]), "TIME:%s  ACT:%s(%s)",
                              session.room_time().label(),
                              routine ? routine->id : "idle",
                              phase_lbl);
                std::snprintf(lines[3], sizeof(lines[3]), "OUTFIT:%s", outfit ? outfit->id : "none");
                for (int i = 0; i < 4; ++i) {
                    draw_line(lines[i], layout.hud_x,
                              layout.hud_y + static_cast<float>(i) * layout.hud_line_h, white);
                }
            }

            if (!config_menu.is_open()) {
                for (const auto& b : layout.buttons) {
                    draw_line(b.text, b.x + layout.cell * 0.5f, b.y + layout.cell * 0.4f, yellow);
                }
            }
        }

        // Corner "Debug" badge: hidden while the config menu or the ending sequence is up.
        if (debug_badge.is_ready() && !session.ending().is_active() && !config_menu.is_open()) {
            debug_badge.draw(gl, draw_w, draw_h);
        }

        window.swap_buffers();
        if (smoke_test) {
            running = false;
        }
    }

    if (!smoke_test) {
        if (!window.is_fullscreen()) {
            int wx = cfg.init_x;
            int wy = cfg.init_y;
            window.window_position(wx, wy);
            cfg.init_x = wx;
            cfg.init_y = wy;
        }
        session.save_progress(data_dir, save_dir, &camera, nullptr);
        osaka::game::GameSession::save_config(data_dir, save_dir, cfg, nullptr);
    }

    session.ending().stop(&audio);
    font.destroy_gpu(gl);
    debug_badge.destroy_gpu(gl);
    screensaver_gpu.destroy(gl);
    smoke_gpu.destroy(gl);
    endroll_gpu.destroy(gl);
    session.shop().destroy_gpu(gl);
    config_menu.destroy_gpu(gl);
    room_props.destroy_gpu(gl);
    osaka_gpu.destroy(gl);
    room_gpu.destroy(gl);
    renderer.destroy(gl);
    return 0;
}
