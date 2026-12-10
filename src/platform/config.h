#pragma once

// Portable configuration parser/serializer for Osaka Simulator's tsu_han.cfg (Shift-JIS/CP932).
// Reversed from CfgFile_Load (VA 0x00415A00), CfgFile_Save (VA 0x00415C40),
// Config_SetDefaults (VA 0x0045A130), Config_GetWidth (VA 0x0045A430), and Config_GetHeight (VA 0x0045A480).

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace osaka::platform {

enum class WindowPreset : int32_t {
    Small = 0,  // 640x640 (Clip) / 640x480 (Window/Fullscreen)
    Medium = 1, // 800x800 (Clip) / 800x600 (Window/Fullscreen)
    Large = 2,  // 1200x1200 (Clip) / 1280x1024 (Window/Fullscreen)
};

enum class WindowMode : int32_t {
    WindowClip = 0,
    Window = 1,
    Fullscreen = 2,
};

struct AppConfig {
    int32_t shader_mode = 0;   // 0..1 (0: HW if available, 1: SW)
    int32_t window_config = 0; // 0..2 (WindowPreset)
    int32_t window_mode = 0;   // 0..2 (WindowMode)
    int32_t topmost_mode = 0;  // 0..1 (Always-on-top)
    int32_t fix_mode = 0;      // 0..1 (Lock window position)
    int32_t init_x = 512;      // Initial window X
    int32_t init_y = 384;      // Initial window Y
    int32_t sound_mode = 1;    // 0..1 (Audio enabled)
    int32_t camera_mode = 1;   // 0..1 (0: Manual, 1: Auto)
    int32_t hirahira_mode = 1; // 0..1 (Cloth dynamics enabled)
    int32_t clear_mode = 0;    // 0..1 (1: Reset tsu_han.dat)
    // Android/recomp extension (not in the original tsu_han.cfg). Stored as an optional
    // 12th parameter line, written only when enabled, so original files round-trip unchanged.
    int32_t free_view_mode = 0; // 0..1 (Free view camera: drag orbits, wheel zooms)

    // Matches Config_SetDefaults (VA 0x0045A130).
    static AppConfig defaults(int32_t screen_w = 1024,
                              int32_t screen_h = 768,
                              bool default_clip_mode = true);

    // Matches CfgFile_Load (VA 0x00415A00) range validation.
    bool is_valid() const;

    // Matches Config_GetWidth (VA 0x0045A430) and Config_GetHeight (VA 0x0045A480).
    int32_t window_width() const;
    int32_t window_height() const;

    bool is_clipper_mode() const { return window_mode == static_cast<int32_t>(WindowMode::WindowClip); }
    bool is_fullscreen() const { return window_mode == static_cast<int32_t>(WindowMode::Fullscreen); }
    bool is_topmost() const { return topmost_mode != 0; }
    bool is_position_fixed() const { return fix_mode != 0; }
    bool is_free_view() const { return free_view_mode != 0; }

    bool operator==(const AppConfig& other) const = default;
};

// Parses raw tsu_han.cfg bytes (Shift-JIS/CP932 comments starting with "//" are safely skipped).
bool parse_cfg_bytes(std::span<const uint8_t> bytes,
                     AppConfig& out_cfg,
                     std::string* error_out = nullptr);

bool load_cfg_file(const std::filesystem::path& path,
                   AppConfig& out_cfg,
                   std::string* error_out = nullptr);

// Serializes AppConfig into original Shift-JIS + CRLF tsu_han.cfg format (VA 0x00415C40).
std::vector<uint8_t> serialize_cfg_bytes(const AppConfig& cfg);

bool save_cfg_file(const std::filesystem::path& path,
                   const AppConfig& cfg,
                   std::string* error_out = nullptr);

} // namespace osaka::platform
