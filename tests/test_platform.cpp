// Automated unit + integration tests for Phase 4 (tsu_han.cfg Shift-JIS parser/writer,
// tsu_han.dat byte-for-byte round-trip, Clipper BMP mask decoder, InputState, MonotonicClock,
// and window geometry/bounds helpers). Reads strictly read-only from --data-dir.

#include "assets/bin_archive.h"
#include "assets/bin_manifest.h"
#include "platform/clipper.h"
#include "platform/clock.h"
#include "platform/config.h"
#include "platform/input.h"
#include "platform/save_data.h"
#include "platform/window.h"

#include <SDL_timer.h>
#include <SDL_touch.h>
#include <SDL_events.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

int g_failures = 0;

void fail(const std::string& msg) {
    std::fprintf(stderr, "[FAIL] %s\n", msg.c_str());
    ++g_failures;
}

std::vector<uint8_t> read_file_bytes(const fs::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(ifs)),
                                std::istreambuf_iterator<char>());
}

void test_config_unit() {
    using namespace osaka::platform;

    const AppConfig def = AppConfig::defaults(1024, 768, true);
    if (!def.is_valid() || def.init_x != 512 || def.init_y != 384 ||
        def.window_width() != 640 || def.window_height() != 640) {
        fail("AppConfig::defaults mismatch");
    }

    // Verify exact resolution matrix (VA 0x0045A430 / 0x0045A480).
    AppConfig c = def;
    c.window_mode = 0; // Window&Clip
    c.window_config = 0;
    if (c.window_width() != 640 || c.window_height() != 640) fail("Clip 0 res mismatch");
    c.window_config = 1;
    if (c.window_width() != 800 || c.window_height() != 800) fail("Clip 1 res mismatch");
    c.window_config = 2;
    if (c.window_width() != 1200 || c.window_height() != 1200) fail("Clip 2 res mismatch");

    c.window_mode = 1; // Window
    c.window_config = 0;
    if (c.window_width() != 640 || c.window_height() != 480) fail("Window 0 res mismatch");
    c.window_config = 1;
    if (c.window_width() != 800 || c.window_height() != 600) fail("Window 1 res mismatch");
    c.window_config = 2;
    if (c.window_width() != 1280 || c.window_height() != 1024) fail("Window 2 res mismatch");

    // Round-trip synthetic config with negative InitX (multi-monitor).
    c.shader_mode = 1;
    c.window_mode = 2;
    c.topmost_mode = 1;
    c.fix_mode = 1;
    c.init_x = -200;
    c.init_y = 120;
    c.sound_mode = 0;
    c.camera_mode = 0;
    c.hirahira_mode = 0;
    c.clear_mode = 1;

    const auto bytes = serialize_cfg_bytes(c);
    AppConfig roundtrip{};
    std::string err;
    if (!parse_cfg_bytes(bytes, roundtrip, &err) || !(roundtrip == c)) {
        fail("AppConfig synthetic round-trip failed: " + err);
    }

    // Range validation must reject out-of-range fields.
    AppConfig bad = def;
    bad.window_config = 3;
    if (bad.is_valid()) {
        fail("AppConfig::is_valid failed to reject window_config=3");
    }
    const auto bad_bytes = serialize_cfg_bytes(bad);
    AppConfig ignored{};
    if (parse_cfg_bytes(bad_bytes, ignored, &err)) {
        fail("parse_cfg_bytes accepted out-of-range window_config=3");
    }

    // Bounds clamping check (VA 0x00427430).
    int32_t x = 2000;
    int32_t y = -700;
    clamp_initial_window_pos(x, y, 640, 640, 1920, 1080, false);
    if (x != 0 || y != 0) {
        fail("clamp_initial_window_pos failed to reset off-screen coords");
    }
    x = 100;
    y = 200;
    clamp_initial_window_pos(x, y, 640, 640, 1920, 1080, false);
    if (x != 100 || y != 200) {
        fail("clamp_initial_window_pos altered valid in-bounds coords");
    }

    // MSAA fallback chain check (4 -> {4,2,0}, 2 -> {2,0}, 0 -> {0}, 8 -> {8,4,2,0}).
    if (build_msaa_fallback_chain(4) != std::vector<int>({4, 2, 0})) {
        fail("build_msaa_fallback_chain(4) mismatch");
    }
    if (build_msaa_fallback_chain(2) != std::vector<int>({2, 0})) {
        fail("build_msaa_fallback_chain(2) mismatch");
    }
    if (build_msaa_fallback_chain(0) != std::vector<int>({0})) {
        fail("build_msaa_fallback_chain(0) mismatch");
    }
    if (build_msaa_fallback_chain(8) != std::vector<int>({8, 4, 2, 0})) {
        fail("build_msaa_fallback_chain(8) mismatch");
    }
}

void test_save_data_unit() {
    using namespace osaka::platform;

    SaveData s{};
    s.version = kSaveDataVersion;
    s.camera_distance = 1234.5f;
    s.camera_target[0] = 1.5f;
    s.camera_target[1] = 2.5f;
    s.camera_target[2] = -3.5f;
    s.money = 42000;
    s.set_item_count("chair", 1);
    s.set_item_count("akazukinCap", 0);
    s.set_item_count(std::string(300, 'x'), 7); // exercises MFC 0xFF + u16 length prefix

    std::vector<uint8_t> bin;
    std::string err;
    if (!serialize_dat_bytes(s, bin, &err)) {
        fail("serialize_dat_bytes synthetic failed: " + err);
        return;
    }

    SaveData out{};
    if (!parse_dat_bytes(bin, out, &err)) {
        fail("parse_dat_bytes synthetic failed: " + err);
        return;
    }
    if (out.version != s.version || out.money != s.money || out.items != s.items ||
        out.camera_distance != s.camera_distance || !out.is_unlocked("chair") ||
        out.is_unlocked("akazukinCap")) {
        fail("SaveData synthetic round-trip mismatch");
    }

    // Must reject unsupported future version (> 0x00010000).
    bin[0] = 1; // 0x00010001
    if (parse_dat_bytes(bin, out, &err)) {
        fail("parse_dat_bytes accepted version 0x00010001");
    }
}

// Touch gestures (Android): one finger = left, long press / two-finger tap = right,
// pinch = wheel, and nothing from touch-emulated mouse events while several fingers are down.
void test_touch_gestures_unit() {
    using namespace osaka::platform;

    auto finger = [](uint32_t type, int64_t id, float x, float y) {
        SDL_Event ev{};
        ev.type = type;
        ev.tfinger.fingerId = id;
        ev.tfinger.x = x;
        ev.tfinger.y = y;
        return ev;
    };
    auto touch_mouse_motion = [](int32_t xrel) {
        SDL_Event ev{};
        ev.type = SDL_MOUSEMOTION;
        ev.motion.which = SDL_TOUCH_MOUSEID;
        ev.motion.xrel = xrel;
        return ev;
    };
    auto touch_mouse_down = [](Uint8 button, bool down) {
        SDL_Event ev{};
        ev.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
        ev.button.which = SDL_TOUCH_MOUSEID;
        ev.button.button = button;
        return ev;
    };

    // Surface 1000x1000 px so normalized coordinates map to easy pixel distances.
    // 1) Single tap: left pressed on the touch-down frame.
    {
        InputState in;
        in.set_surface_size(1000, 1000);
        in.begin_frame();
        in.handle_event(finger(SDL_FINGERDOWN, 1, 0.5f, 0.5f));
        in.handle_event(touch_mouse_down(SDL_BUTTON_LEFT, true));
        if (!in.mouse_pressed(MouseButton::Left)) fail("touch tap: left not pressed");
        in.begin_frame();
        in.handle_event(finger(SDL_FINGERUP, 1, 0.5f, 0.5f));
        in.handle_event(touch_mouse_down(SDL_BUTTON_LEFT, false));
        if (!in.mouse_released(MouseButton::Left)) fail("touch tap: left not released");
        if (in.mouse_pressed(MouseButton::Right)) fail("single tap produced a right click");
    }

    // 2) Pinch spread 200 px -> 400 px = positive wheel (zoom in), no orbit drag, no right click.
    {
        InputState in;
        in.set_surface_size(1000, 1000);
        in.begin_frame();
        in.handle_event(finger(SDL_FINGERDOWN, 1, 0.40f, 0.5f));
        in.handle_event(touch_mouse_down(SDL_BUTTON_LEFT, true));
        in.handle_event(finger(SDL_FINGERDOWN, 2, 0.60f, 0.5f)); // 200 px apart
        in.begin_frame();
        in.handle_event(finger(SDL_FINGERMOTION, 1, 0.30f, 0.5f));
        in.handle_event(finger(SDL_FINGERMOTION, 2, 0.70f, 0.5f)); // 400 px apart
        in.handle_event(touch_mouse_motion(25)); // emulated drag while pinching: must be ignored
        if (in.wheel_y() <= 0) fail("pinch spread did not zoom in (wheel_y <= 0)");
        if (in.mouse_dx() != 0) fail("pinch leaked touch-emulated motion into camera drag");
        if (in.mouse_pressed(MouseButton::Right) || in.mouse_down(MouseButton::Left)) {
            fail("pinch left a left button held or pressed right");
        }
    }

    // 3) Two-finger tap (no movement, quick release) = right click.
    {
        InputState in;
        in.set_surface_size(1000, 1000);
        in.begin_frame();
        in.handle_event(finger(SDL_FINGERDOWN, 1, 0.5f, 0.5f));
        in.handle_event(finger(SDL_FINGERDOWN, 2, 0.6f, 0.5f));
        in.handle_event(finger(SDL_FINGERUP, 1, 0.5f, 0.5f));
        in.handle_event(finger(SDL_FINGERUP, 2, 0.6f, 0.5f));
        in.begin_frame();
        if (!in.mouse_pressed(MouseButton::Right)) fail("two-finger tap did not right-click");
        in.begin_frame();
        if (in.mouse_down(MouseButton::Right)) fail("right click did not release next frame");
    }

    // 4) Long press with one finger = right click while still held, once.
    {
        InputState in;
        in.set_surface_size(1000, 1000);
        in.begin_frame();
        in.handle_event(finger(SDL_FINGERDOWN, 1, 0.5f, 0.5f));
        in.handle_event(touch_mouse_down(SDL_BUTTON_LEFT, true));
        SDL_Delay(500);
        in.begin_frame(); // long press fires here
        if (!in.mouse_pressed(MouseButton::Right)) fail("long press did not right-click");
        in.begin_frame();
        if (in.mouse_pressed(MouseButton::Right) || in.mouse_down(MouseButton::Right)) {
            fail("long press right-click repeated");
        }
        in.handle_event(finger(SDL_FINGERUP, 1, 0.5f, 0.5f));
    }

    // 5) Dragging one finger past the slop is an orbit, never a long press.
    {
        InputState in;
        in.set_surface_size(1000, 1000);
        in.begin_frame();
        in.handle_event(finger(SDL_FINGERDOWN, 1, 0.5f, 0.5f));
        in.handle_event(finger(SDL_FINGERMOTION, 1, 0.6f, 0.5f)); // 100 px drag
        SDL_Delay(500);
        in.begin_frame();
        if (in.mouse_pressed(MouseButton::Right)) fail("dragged finger turned into a long press");
        in.handle_event(finger(SDL_FINGERUP, 1, 0.6f, 0.5f));
    }
}

void test_input_and_clock_unit() {
    using namespace osaka::platform;

    InputState in;
    in.begin_frame();

    SDL_Event key_down{};
    key_down.type = SDL_KEYDOWN;
    key_down.key.keysym.scancode = SDL_SCANCODE_ESCAPE;
    in.handle_event(key_down);

    SDL_Event mouse_down{};
    mouse_down.type = SDL_MOUSEBUTTONDOWN;
    mouse_down.button.button = SDL_BUTTON_LEFT;
    mouse_down.button.x = 120;
    mouse_down.button.y = 240;
    in.handle_event(mouse_down);

    SDL_Event motion{};
    motion.type = SDL_MOUSEMOTION;
    motion.motion.x = 135;
    motion.motion.y = 250;
    motion.motion.xrel = 15;
    motion.motion.yrel = 10;
    in.handle_event(motion);

    SDL_Event wheel{};
    wheel.type = SDL_MOUSEWHEEL;
    wheel.wheel.y = 2;
    in.handle_event(wheel);

    if (!in.key_pressed(SDL_SCANCODE_ESCAPE) || !in.key_down(SDL_SCANCODE_ESCAPE) ||
        !in.dik_pressed(0x01) || !in.mouse_pressed(MouseButton::Left) ||
        in.mouse_x() != 135 || in.mouse_y() != 250 || in.mouse_dx() != 15 ||
        in.mouse_dy() != 10 || in.wheel_y() != 2) {
        fail("InputState frame 1 press/motion check failed");
    }

    // Frame 2: held (not pressed), deltas reset.
    in.begin_frame();
    if (in.key_pressed(SDL_SCANCODE_ESCAPE) || !in.key_down(SDL_SCANCODE_ESCAPE) ||
        in.mouse_pressed(MouseButton::Left) || !in.mouse_down(MouseButton::Left) ||
        in.mouse_dx() != 0 || in.wheel_y() != 0) {
        fail("InputState frame 2 hold/reset check failed");
    }

    // Frame 3: released.
    in.begin_frame();
    SDL_Event key_up = key_down;
    key_up.type = SDL_KEYUP;
    in.handle_event(key_up);
    if (!in.key_released(SDL_SCANCODE_ESCAPE) || in.key_down(SDL_SCANCODE_ESCAPE)) {
        fail("InputState frame 3 release check failed");
    }

    // MonotonicClock smoke check.
    MonotonicClock clk;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    const double dt = clk.tick(0.1);
    if (dt <= 0.0 || dt > 0.1 || clk.frame_count() != 1u || clk.total_seconds() <= 0.0) {
        fail("MonotonicClock tick validation failed");
    }

    // Clipper drag border hit-test check.
    if (clipper_is_drag_border(320, 320, 640, 640) ||
        !clipper_is_drag_border(20, 320, 640, 640)) {
        fail("clipper_is_drag_border geometry check failed");
    }
}

void test_clipper_bmp_unit() {
    // Construct a minimal 2x2 24-bit bottom-up BMP:
    // Bottom row: pure green (0,255,0) [transparent], black (0,0,0) [opaque]
    // Top row:    white (255,255,255) [opaque], pure green (0,255,0) [transparent]
    // Row stride for 2 pixels * 3 bytes = 6 -> padded to 8 bytes.
    std::vector<uint8_t> bmp(54 + 16, 0);
    bmp[0] = 'B';
    bmp[1] = 'M';
    bmp[10] = 54; // pixel offset
    bmp[14] = 40; // BITMAPINFOHEADER
    bmp[18] = 2;  // width = 2
    bmp[22] = 2;  // height = 2 (bottom-up)
    bmp[26] = 1;  // planes
    bmp[28] = 24; // bpp = 24

    // Row 0 (bottom -> y=1): (B=0,G=255,R=0), (B=0,G=0,R=0)
    bmp[54 + 0] = 0;
    bmp[54 + 1] = 255;
    bmp[54 + 2] = 0;
    bmp[54 + 3] = 0;
    bmp[54 + 4] = 0;
    bmp[54 + 5] = 0;
    // Row 1 (top -> y=0): (B=255,G=255,R=255), (B=0,G=255,R=0)
    bmp[54 + 8] = 255;
    bmp[54 + 9] = 255;
    bmp[54 + 10] = 255;
    bmp[54 + 11] = 0;
    bmp[54 + 12] = 255;
    bmp[54 + 13] = 0;

    osaka::platform::ClipperMask mask;
    std::string err;
    if (!osaka::platform::decode_clipper_bmp(bmp, mask, &err)) {
        fail("decode_clipper_bmp synthetic failed: " + err);
        return;
    }
    if (mask.width != 2u || mask.height != 2u || !mask.is_opaque(0, 0) || mask.is_opaque(1, 0) ||
        mask.is_opaque(0, 1) || !mask.is_opaque(1, 1) || mask.opaque_pixel_count() != 2u) {
        fail("decode_clipper_bmp synthetic pixel mask mismatch");
    }
}

void test_original_cfg_dat_and_clipper(const fs::path& data_dir, const fs::path& tmp_dir) {
    using namespace osaka::platform;

    // 1. Validate Osaka Simulator FINAL/tsu_han.cfg (all 11 parameters + byte-for-byte round-trip).
    const fs::path cfg_path = data_dir / "tsu_han.cfg";
    const auto orig_cfg_bytes = read_file_bytes(cfg_path);
    AppConfig cfg{};
    std::string err;
    if (!load_cfg_file(cfg_path, cfg, &err)) {
        fail("load_cfg_file failed: " + err);
    } else {
        if (cfg.shader_mode != 0 || cfg.window_config != 2 || cfg.window_mode != 2 ||
            cfg.topmost_mode != 0 || cfg.fix_mode != 0 || cfg.init_x != 512 || cfg.init_y != 384 ||
            cfg.sound_mode != 1 || cfg.camera_mode != 1 || cfg.hirahira_mode != 1 ||
            cfg.clear_mode != 0) {
            fail("Parsed tsu_han.cfg parameters did not match original values");
        }
        const auto reser_cfg = serialize_cfg_bytes(cfg);
        if (reser_cfg != orig_cfg_bytes) {
            fail("tsu_han.cfg byte-for-byte round-trip mismatch (orig=" +
                 std::to_string(orig_cfg_bytes.size()) + ", reser=" +
                 std::to_string(reser_cfg.size()) + ")");
        }
    }

    // 2. Validate Osaka Simulator FINAL/tsu_han.dat (85 items + exact byte-for-byte round-trip).
    const fs::path dat_path = data_dir / "tsu_han.dat";
    const auto orig_dat_bytes = read_file_bytes(dat_path);
    SaveData save{};
    if (!load_dat_file(dat_path, save, &err)) {
        fail("load_dat_file failed: " + err);
    } else {
        if (save.version != kSaveDataVersion || save.money != 7940 || save.items.size() != 85u ||
            !save.is_unlocked("chair") || !save.is_unlocked("kotatsu") || !save.is_unlocked("tv") ||
            save.is_unlocked("akazukinCap")) {
            fail("Parsed tsu_han.dat content mismatch (money=" + std::to_string(save.money) +
                 ", items=" + std::to_string(save.items.size()) + ")");
        }

        std::vector<uint8_t> reser_dat;
        if (!serialize_dat_bytes(save, reser_dat, &err)) {
            fail("serialize_dat_bytes failed: " + err);
        } else if (reser_dat != orig_dat_bytes) {
            fail("tsu_han.dat byte-for-byte round-trip mismatch (orig=" +
                 std::to_string(orig_dat_bytes.size()) + ", reser=" +
                 std::to_string(reser_dat.size()) + ")");
        }

        // Write/read round-trip test strictly inside build tmp_dir (never inside data_dir).
        if (!tmp_dir.empty()) {
            fs::create_directories(tmp_dir);
            const fs::path tmp_dat = tmp_dir / "tsu_han_roundtrip.dat";
            const fs::path tmp_cfg = tmp_dir / "tsu_han_roundtrip.cfg";
            if (!save_dat_file(tmp_dat, save, &err) || read_file_bytes(tmp_dat) != orig_dat_bytes) {
                fail("Disk round-trip mismatch for tsu_han.dat in tmp_dir: " + err);
            }
            if (!save_cfg_file(tmp_cfg, cfg, &err) || read_file_bytes(tmp_cfg) != orig_cfg_bytes) {
                fail("Disk round-trip mismatch for tsu_han.cfg in tmp_dir: " + err);
            }
        }
    }

    // 3. Validate all 3 Clipper masks from clipper/clipper00.bin (640, 800, 1200).
    osaka::assets::BinArchive clip_arch;
    const auto* clip_desc = osaka::assets::find_archive("clipper00");
    if (!clip_desc || !clip_arch.load(data_dir, *clip_desc, &err)) {
        fail("Failed to load clipper00.bin: " + err);
        return;
    }

    for (uint32_t dim : {640u, 800u, 1200u}) {
        ClipperMask mask;
        if (!load_clipper_mask(clip_arch, dim, dim, mask, &err)) {
            fail("load_clipper_mask(" + std::to_string(dim) + ") failed: " + err);
            continue;
        }
        const double ratio =
            static_cast<double>(mask.opaque_pixel_count()) / static_cast<double>(dim * dim);
        if (mask.width != dim || mask.height != dim || mask.is_opaque(0, 0) ||
            !mask.is_opaque(dim / 2u, dim / 2u) || ratio < 0.75 || ratio > 0.82) {
            fail("Clipper mask " + std::to_string(dim) + " geometry unexpected (opaque ratio=" +
                 std::to_string(ratio) + ")");
        }
    }

    std::printf("[ok] Validated tsu_han.cfg (%zu B, 11 params, byte-for-byte), "
                "tsu_han.dat (%zu B, %zu items, money=%d, byte-for-byte), "
                "and 3 Clipper BMP masks (640/800/1200)\n",
                orig_cfg_bytes.size(),
                orig_dat_bytes.size(),
                save.items.size(),
                save.money);
}

} // namespace

int main(int argc, char* argv[]) {
    fs::path data_dir;
    fs::path tmp_dir;
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--data-dir" && i + 1 < argc) {
            data_dir = argv[++i];
        } else if (std::string_view(argv[i]) == "--tmp-dir" && i + 1 < argc) {
            tmp_dir = argv[++i];
        }
    }

    test_config_unit();
    test_save_data_unit();
    test_input_and_clock_unit();
    test_touch_gestures_unit();
    test_clipper_bmp_unit();

    if (!data_dir.empty()) {
        if (fs::exists(data_dir)) {
            test_original_cfg_dat_and_clipper(data_dir, tmp_dir);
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
