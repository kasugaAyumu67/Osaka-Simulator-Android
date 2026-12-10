#pragma once

// Procedural 512x512 English texture generator for model02/CONFIGMENU.hgm.
// Preserves the star sprite and 3D digit glyphs from decoded texture02/CONFIG.tga while
// repainting all panel labels, normal/hover buttons, and confirmation dialogs in crisp English.
// Never modifies any file inside "Osaka Simulator FINAL/".

#include "render/tga_loader.h"

namespace osaka::ui {

enum class UiLanguage : uint8_t {
    English = 0, // Default: 100% consistent English CONFIGMENU atlas
    Japanese = 1 // Original texture02/CONFIG.tga (--lang jp)
};

// Generates a 512x512 RGBA English CONFIGMENU atlas starting from decoded CONFIG.tga.
// free_view_on paints the FREE VIEW toggle as ON (default: OFF); both variants share the
// same layout, so the menu can switch between them without touching the 3D hitboxes.
// Returns false if src_jp_config is not 512x512 RGBA.
bool build_english_config_texture(const osaka::render::RgbaImage& src_jp_config,
                                  osaka::render::RgbaImage& out_en_config,
                                  bool free_view_on = false);

// UI-space hitbox of the FREE VIEW pill painted by build_english_config_texture
// (atlas px [20..238] x [138..156]; UI = px - (192, 160)).
inline constexpr float kFreeViewPillX0 = -172.0f;
inline constexpr float kFreeViewPillY0 = -22.0f;
inline constexpr float kFreeViewPillX1 = 46.0f;
inline constexpr float kFreeViewPillY1 = -4.0f;

} // namespace osaka::ui
