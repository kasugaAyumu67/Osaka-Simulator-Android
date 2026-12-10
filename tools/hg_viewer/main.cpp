// tools/hg_viewer — Interactive SDL2 + OpenGL 3.3 Core viewer for Osaka Simulator .hgm/.hga assets.
// Reads strictly read-only from --data-dir (default: "Osaka Simulator FINAL").

#include "assets/bin_archive.h"
#include "assets/bin_manifest.h"
#include "hg/hg_loader.h"
#include "render/gl_loader.h"
#include "render/hg_renderer.h"
#include "render/math3d.h"

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr int kInitWidth = 800;
constexpr int kInitHeight = 800;
constexpr float kPi = 3.14159265358979323846f;

struct OutfitPreset {
    const char* name;
    const char* skin_body;
    const char* skin_arm;
    const char* skin_leg;
    const char* skin_neck;
    const char* cloth_tex;
};

constexpr OutfitPreset kOutfits[] = {
    {"Default",     "osaka_skinBody.tga",        "osaka_skinArm.tga",         "osaka_skinLeg.tga",         "osaka_skinNeck.tga",        "clothPink.tga"},
    {"Azumanga",    "osaka_skinAzmanga.tga",     "osaka_armAzmanga.tga",      "osaka_legAzmanga.tga",      "osaka_skinNeck.tga",        "clothAzmanga.tga"},
    {"Cheerleader", "osaka_skinCheerLeader.tga", "osaka_armCheerLeader.tga",  "osaka_legCheerLeader.tga",  "osaka_neckCheerLeader.tga", "clothCheerLeader.tga"},
    {"Yamayuri",    "osaka_skinYamayuri.tga",    "osaka_armYamayuri.tga",     "osaka_legYamayuri.tga",     "osaka_skinNeck.tga",        "clothYamayuri.tga"},
    {"Hatan",       "osaka_skinHatan.tga",       "osaka_armHatan.tga",        "osaka_legHatan.tga",        "osaka_neckHatan.tga",       "clothHatan.tga"},
    {"Momo",        "osaka_skinMomo.tga",        "osaka_armMomo.tga",         "osaka_legMomo.tga",         "osaka_neckMomo.tga",        "clothOrange.tga"},
};

void print_usage(const char* argv0) {
    std::printf(
        "Usage: %s [options]\n"
        "  --data-dir <dir>   Read-only game directory (default: \"Osaka Simulator FINAL\")\n"
        "  --anim <key>       Initial animation from animation00.bin (default: OSAKACHAIR00)\n"
        "  --no-room          Hide room.hgm background on startup\n"
        "  --smoke-test       Load assets, render 1 frame, check GL errors, and exit\n"
        "  --help             Show this help message\n",
        argv0);
}

void print_controls() {
    std::printf(
        "[hg_viewer] Controls:\n"
        "  Left Drag  : Orbit camera\n"
        "  Wheel      : Zoom in / out\n"
        "  Space      : Pause / Resume animation\n"
        "  [ / ]      : Previous / Next animation (.hga)\n"
        "  L          : Toggle Directional (A1D1) / Point (A1P1) Half-Lambert lighting\n"
        "  T          : Cycle Osaka uniform textures\n"
        "  F          : Cycle Osaka facial expression (1..12)\n"
        "  A          : Toggle head accessories (headAcce)\n"
        "  B          : Toggle room.hgm background\n"
        "  D          : Cycle Day / Evening / Night sky\n"
        "  W          : Toggle wireframe\n"
        "  R          : Reset camera\n"
        "  ESC        : Quit\n");
}

bool load_hg_from_archive(const osaka::assets::BinArchive& arch,
                          std::string_view key,
                          osaka::hg::HgFile& out,
                          std::string& err) {
    const auto slice = arch.find(key);
    if (slice.empty()) {
        err = "Asset not found: " + std::string(key);
        return false;
    }
    return osaka::hg::parse_hg_stream(slice, out, 0xFFFFFFFFu, &err);
}

void apply_room_time_of_day(osaka::render::HgSceneState& room, int tod) {
    // 0 = Day, 1 = Evening, 2 = Night
    room.set_node_visible_override("skyCilinderDay", tod == 0);
    room.set_node_visible_override("room_mado1_Day", tod == 0);
    room.set_node_visible_override("skyCilinderEvening", tod == 1);
    room.set_node_visible_override("room_mado2_evening", tod == 1);
    room.set_node_visible_override("skyCilinderNight", tod == 2);
    room.set_node_visible_override("room_mado0_Night", tod == 2);
}

void apply_osaka_outfit_and_face(osaka::render::HgGpuModel& osaka_gpu,
                                 size_t outfit_idx,
                                 int face_idx) {
    const auto& p = kOutfits[outfit_idx];
    osaka_gpu.set_texture_override("osaka_skinBody", p.skin_body);
    osaka_gpu.set_texture_override("osaka_skinArm", p.skin_arm);
    osaka_gpu.set_texture_override("osaka_skinLeg", p.skin_leg);
    osaka_gpu.set_texture_override("osaka_skinNeck", p.skin_neck);
    osaka_gpu.set_texture_override("osaka_face", "OSAKA_FACE_" + std::to_string(face_idx) + ".tga");
}

} // namespace

int main(int argc, char* argv[]) {
    fs::path data_dir = "Osaka Simulator FINAL";
    std::string initial_anim = "OSAKACHAIR00";
    bool show_room = true;
    bool smoke_test = false;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            print_usage(argv[0]);
            return 0;
        }
        if (arg == "--data-dir" && i + 1 < argc) {
            data_dir = argv[++i];
        } else if (arg == "--anim" && i + 1 < argc) {
            initial_anim = argv[++i];
        } else if (arg == "--no-room") {
            show_room = false;
        } else if (arg == "--smoke-test") {
            smoke_test = true;
        } else {
            std::fprintf(stderr, "[error] Unknown option: %s\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        }
    }

    // Load read-only archives before opening GL context so missing data fails cleanly.
    std::string err;
    osaka::assets::BinArchive model00;
    osaka::assets::BinArchive model04;
    osaka::assets::BinArchive anim00;
    if (!model00.load(data_dir, *osaka::assets::find_archive("model00"), &err) ||
        !model04.load(data_dir, *osaka::assets::find_archive("model04"), &err) ||
        !anim00.load(data_dir, *osaka::assets::find_archive("animation00"), &err)) {
        std::fprintf(stderr, "[error] %s\n", err.c_str());
        return 1;
    }

    std::vector<osaka::assets::BinArchive> texture_archives;
    texture_archives.reserve(5);
    for (const char* tid : {"texture00", "texture01", "texture02", "texture03", "texture04"}) {
        osaka::assets::BinArchive ta;
        if (!ta.load(data_dir, *osaka::assets::find_archive(tid), &err)) {
            std::fprintf(stderr, "[error] %s\n", err.c_str());
            return 1;
        }
        texture_archives.push_back(std::move(ta));
    }

    osaka::hg::HgFile room_file;
    osaka::hg::HgFile osaka_file;
    if (!load_hg_from_archive(model00, "ROOM", room_file, err) ||
        !load_hg_from_archive(model04, "OSAKA", osaka_file, err)) {
        std::fprintf(stderr, "[error] %s\n", err.c_str());
        return 1;
    }

    // Build animation catalog from animation00.bin.
    const auto* anim_desc = anim00.descriptor();
    size_t current_anim_idx = 0;
    const std::string target_key = osaka::assets::normalize_key(initial_anim);
    for (size_t i = 0; i < anim_desc->entry_count; ++i) {
        if (target_key == anim_desc->entries[i].key) {
            current_anim_idx = i;
            break;
        }
    }

    osaka::hg::HgFile current_anim;
    float current_anim_dur = 0.0f;
    auto load_anim_by_index = [&](size_t idx) -> bool {
        const auto bytes = anim00.entry_bytes(idx);
        osaka::hg::HgFile parsed;
        std::string aerr;
        if (!osaka::hg::parse_hg_stream(bytes, parsed, 0xFFFFFFFFu, &aerr)) {
            std::fprintf(stderr, "[warn] Failed to parse anim %s: %s\n",
                         anim_desc->entries[idx].key,
                         aerr.c_str());
            return false;
        }
        float max_dur = 0.0f;
        for (const auto& c : parsed.anim_curves) {
            max_dur = std::max(max_dur, c.total_duration());
        }
        current_anim = std::move(parsed);
        current_anim_dur = max_dur;
        current_anim_idx = idx;
        return true;
    };
    if (!load_anim_by_index(current_anim_idx)) {
        return 1;
    }

    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::fprintf(stderr, "[error] SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);

    SDL_Window* window = SDL_CreateWindow(
        "Osaka Simulator - Hg Viewer (Phase 3)",
        SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,
        kInitWidth,
        kInitHeight,
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_SHOWN);
    if (!window) {
        std::fprintf(stderr, "[error] SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_GLContext ctx = SDL_GL_CreateContext(window);
    if (!ctx) {
        std::fprintf(stderr, "[error] SDL_GL_CreateContext failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    SDL_GL_SetSwapInterval(1);

    osaka::gl::Functions gl{};
    if (!osaka::gl::load(gl)) {
        SDL_GL_DeleteContext(ctx);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    osaka::render::HgRenderer renderer;
    if (!renderer.init(gl, &texture_archives, &err)) {
        std::fprintf(stderr, "[error] HgRenderer::init failed: %s\n", err.c_str());
        SDL_GL_DeleteContext(ctx);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    osaka::render::HgSceneState room_state;
    room_state.init_from_file(std::move(room_file));
    int time_of_day = 0;
    apply_room_time_of_day(room_state, time_of_day);
    room_state.update_world_matrices();

    osaka::render::HgSceneState osaka_state;
    osaka_state.init_from_file(std::move(osaka_file));
    // Original Osaka_Init (VA 0x0042E5B7) scales osakaRoot by 16.66f (0x418547AE)
    // to match room.hgm centimeter coordinates (~151.4 cm tall) and maruKage shadow scale.
    constexpr float kOsakaRootScale = 16.66f;
    osaka_state.set_node_rest_scale("osakaRoot", kOsakaRootScale, kOsakaRootScale, kOsakaRootScale);
    bool show_accessories = false;
    osaka_state.set_node_visible_override("headAcce", show_accessories);
    osaka_state.update_world_matrices();

    osaka::render::HgGpuModel room_gpu;
    osaka::render::HgGpuModel osaka_gpu;
    room_gpu.upload(gl, room_state);
    osaka_gpu.upload(gl, osaka_state);

    size_t outfit_idx = 0;
    int face_idx = 1;
    apply_osaka_outfit_and_face(osaka_gpu, outfit_idx, face_idx);

    osaka::render::LightParams light;
    light.mode = osaka::render::LightMode::Directional;
    light.direction = {0.4f, 0.7f, -0.6f};
    light.position = {120.0f, 220.0f, -180.0f};
    light.ambient = {0.45f, 0.45f, 0.48f};
    light.diffuse = {0.75f, 0.74f, 0.72f};

    float cam_yaw = 0.0f;
    float cam_pitch = 0.16f;
    float cam_dist = 240.0f;
    osaka::render::Vec3 cam_target = {0.0f, 85.0f, 0.0f};

    bool dragging = false;
    bool anim_paused = false;
    bool wireframe = false;
    float anim_frame = 0.0f;
    constexpr float kAnimFps = 30.0f;

    print_controls();
    std::printf("[hg_viewer] Animation: %s | Outfit: %s | Face: %d | Light: Directional (A1D1)\n",
                anim_desc->entries[current_anim_idx].key,
                kOutfits[outfit_idx].name,
                face_idx);

    uint64_t last_ticks = SDL_GetPerformanceCounter();
    const double perf_freq = static_cast<double>(SDL_GetPerformanceFrequency());

    bool running = true;
    while (running) {
        const uint64_t now = SDL_GetPerformanceCounter();
        const float dt =
            static_cast<float>(std::min(0.1, static_cast<double>(now - last_ticks) / perf_freq));
        last_ticks = now;

        SDL_Event ev{};
        while (SDL_PollEvent(&ev) != 0) {
            if (ev.type == SDL_QUIT) {
                running = false;
            } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                dragging = true;
            } else if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT) {
                dragging = false;
            } else if (ev.type == SDL_MOUSEMOTION && dragging) {
                cam_yaw += static_cast<float>(ev.motion.xrel) * 0.008f;
                cam_pitch = std::clamp(cam_pitch + static_cast<float>(ev.motion.yrel) * 0.008f,
                                       -1.35f,
                                       1.35f);
            } else if (ev.type == SDL_MOUSEWHEEL) {
                cam_dist = std::clamp(cam_dist - static_cast<float>(ev.wheel.y) * 28.0f,
                                      60.0f,
                                      1400.0f);
            } else if (ev.type == SDL_KEYDOWN) {
                switch (ev.key.keysym.sym) {
                case SDLK_ESCAPE:
                    running = false;
                    break;
                case SDLK_SPACE:
                    anim_paused = !anim_paused;
                    break;
                case SDLK_LEFTBRACKET:
                    load_anim_by_index((current_anim_idx + anim_desc->entry_count - 1u) %
                                       anim_desc->entry_count);
                    anim_frame = 0.0f;
                    std::printf("[hg_viewer] Animation: %s\n",
                                anim_desc->entries[current_anim_idx].key);
                    break;
                case SDLK_RIGHTBRACKET:
                    load_anim_by_index((current_anim_idx + 1u) % anim_desc->entry_count);
                    anim_frame = 0.0f;
                    std::printf("[hg_viewer] Animation: %s\n",
                                anim_desc->entries[current_anim_idx].key);
                    break;
                case SDLK_l:
                    light.mode = (light.mode == osaka::render::LightMode::Directional)
                                     ? osaka::render::LightMode::Point
                                     : osaka::render::LightMode::Directional;
                    std::printf("[hg_viewer] Light: %s\n",
                                (light.mode == osaka::render::LightMode::Directional)
                                    ? "Directional (A1D1)"
                                    : "Point (A1P1)");
                    break;
                case SDLK_t:
                    outfit_idx = (outfit_idx + 1u) % (sizeof(kOutfits) / sizeof(kOutfits[0]));
                    apply_osaka_outfit_and_face(osaka_gpu, outfit_idx, face_idx);
                    std::printf("[hg_viewer] Outfit: %s\n", kOutfits[outfit_idx].name);
                    break;
                case SDLK_f:
                    face_idx = (face_idx % 12) + 1;
                    apply_osaka_outfit_and_face(osaka_gpu, outfit_idx, face_idx);
                    std::printf("[hg_viewer] Face: OSAKA_FACE_%d.tga\n", face_idx);
                    break;
                case SDLK_a:
                    show_accessories = !show_accessories;
                    osaka_state.set_node_visible_override("headAcce", show_accessories);
                    std::printf("[hg_viewer] Accessories: %s\n", show_accessories ? "ON" : "OFF");
                    break;
                case SDLK_b:
                    show_room = !show_room;
                    break;
                case SDLK_d:
                    time_of_day = (time_of_day + 1) % 3;
                    apply_room_time_of_day(room_state, time_of_day);
                    room_state.update_world_matrices();
                    std::printf("[hg_viewer] Sky: %s\n",
                                time_of_day == 0 ? "Day" : (time_of_day == 1 ? "Evening" : "Night"));
                    break;
                case SDLK_w:
                    wireframe = !wireframe;
                    break;
                case SDLK_r:
                    cam_yaw = 0.0f;
                    cam_pitch = 0.16f;
                    cam_dist = 240.0f;
                    break;
                default:
                    break;
                }
            }
        }

        if (!anim_paused) {
            anim_frame += dt * kAnimFps;
            if (current_anim_dur > 0.0f && anim_frame >= current_anim_dur) {
                anim_frame = std::fmod(anim_frame, current_anim_dur);
            }
        }

        osaka_state.reset_to_rest_pose();
        osaka_state.apply_animation(current_anim, anim_frame, true);
        osaka_state.update_world_matrices();

        // Track Osaka's pelvis (koshi) just like Osaka_Update (VA 0x00445749):
        // place maruKage shadow disc at (koshi.x, 1.0f, koshi.z) above floor and frame camera on her.
        const osaka::render::Vec3 koshi_pos = osaka_state.node_world_position("koshi");
        osaka_state.set_node_current_translation("maruKage", koshi_pos.x, 1.0f, koshi_pos.z);
        osaka_state.update_world_matrices();

        cam_target = {koshi_pos.x, std::max(koshi_pos.y + 15.0f, 15.0f), koshi_pos.z};

        int draw_w = 0;
        int draw_h = 0;
        SDL_GL_GetDrawableSize(window, &draw_w, &draw_h);
        if (draw_w <= 0) {
            draw_w = 1;
        }
        if (draw_h <= 0) {
            draw_h = 1;
        }

        glViewport(0, 0, draw_w, draw_h);
        glClearColor(0.55f, 0.72f, 0.88f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        const float cos_p = std::cos(cam_pitch);
        const osaka::render::Vec3 eye = {
            cam_target.x + std::sin(cam_yaw) * cos_p * cam_dist,
            cam_target.y + std::sin(cam_pitch) * cam_dist,
            cam_target.z - std::cos(cam_yaw) * cos_p * cam_dist,
        };
        const float aspect = static_cast<float>(draw_w) / static_cast<float>(draw_h);
        const auto view = osaka::render::mat4_look_at_lh(eye, cam_target, {0.0f, 1.0f, 0.0f});
        // Tighter near/far ratio (15..15000 vs original 100..10000 at VA 0x0050D29C)
        // keeps 24-bit depth buffer crisp while still rendering the sky dome and allowing close-up zoom.
        const auto proj =
            osaka::render::mat4_perspective_lh_gl(45.0f * kPi / 180.0f, aspect, 15.0f, 15000.0f);
        const auto view_proj = osaka::render::mat4_mul(view, proj);

        if (show_room) {
            renderer.draw_scene(gl, room_state, room_gpu, view_proj, light, wireframe);
        }
        renderer.draw_scene(gl, osaka_state, osaka_gpu, view_proj, light, wireframe);

        SDL_GL_SwapWindow(window);

        if (smoke_test) {
            running = false;
        }
    }

    const GLenum gl_err = glGetError();
    if (gl_err != GL_NO_ERROR) {
        std::fprintf(stderr, "[warn] OpenGL error detected: 0x%04X\n", static_cast<unsigned>(gl_err));
    }

    osaka_gpu.destroy(gl);
    room_gpu.destroy(gl);
    renderer.destroy(gl);
    SDL_GL_DeleteContext(ctx);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return (gl_err == GL_NO_ERROR) ? 0 : 1;
}
