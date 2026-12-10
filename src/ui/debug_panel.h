#pragma once

// Touch-friendly controls for the F3 debug HUD.
//
// The debug HUD used to list keyboard shortcuts only ("[T]TV [O]OUT ... [E]END"), which does nothing
// on a phone. Every shortcut now also has a tappable label on screen. Tapping a label runs the same
// action as its key, so main.cpp feeds both sources into one dispatch.
//
// Layout and hit-testing are plain math (no GL), so tests/test_engine_ui.cpp covers them headless.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace osaka::ui {

enum class DebugPanelMode : uint8_t {
    Room,   // normal room: all developer actions
    Shop,   // TSU_HANTV broadcast open: only dismiss TV and end-sequence
    Ending, // ending sequence playing: only skip
};

// One entry per developer shortcut. The comment on each names the key it replaces.
enum class DebugAction : uint8_t {
    None,
    Tv,        // T: open or dismiss the TSU_HANTV shop broadcast
    Outfit,    // O: cycle owned outfit
    Accessory, // A: cycle owned accessory
    Routine,   // N: start next unlocked routine
    Face,      // F: cycle face texture
    Money,     // Y: add 5000 yen
    Time,      // D: cycle time of day
    End,       // E: start ending sequence, or skip it while playing
};

struct DebugButton {
    DebugAction action = DebugAction::None;
    std::string text;      // drawn as "[ LABEL ]"
    float x = 0.0f;        // drawable pixels, top-left origin
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

struct DebugPanelLayout {
    float cell = 16.0f;         // glyph size in pixels
    float text_scale = 1.0f;    // passed to BitmapFont::draw_text (cell / 16)
    float margin = 12.0f;
    float hud_x = 12.0f;
    float hud_y = 12.0f;
    float hud_line_h = 16.0f;   // vertical step between HUD text lines
    std::vector<DebugButton> buttons;
};

// Glyph size chosen from the viewport so the text stays readable on a high-DPI phone screen.
float debug_panel_cell_px(int viewport_w, int viewport_h);

// Layout for the given mode. hud_lines is how many text lines the HUD draws above the buttons.
DebugPanelLayout compute_debug_panel_layout(int viewport_w,
                                            int viewport_h,
                                            DebugPanelMode mode,
                                            int hud_lines);

// Text scale that fits `chars` characters on one line of the viewport (never above the layout's).
float debug_panel_fit_scale(const DebugPanelLayout& layout, size_t chars, int viewport_w);

// Returns the button under (px, py), padded for fingers, or DebugAction::None.
DebugAction debug_panel_hit(const DebugPanelLayout& layout, float px, float py);

} // namespace osaka::ui
