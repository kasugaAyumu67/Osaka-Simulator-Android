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
// Returns false if src_jp_config is not 512x512 RGBA.
bool build_english_config_texture(const osaka::render::RgbaImage& src_jp_config,
                                  osaka::render::RgbaImage& out_en_config);

} // namespace osaka::ui
