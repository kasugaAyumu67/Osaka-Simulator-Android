#include "ui/debug_panel.h"

#include "ui/bitmap_font.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace osaka::ui {

namespace {

// Matches BitmapFont::build_quads: each glyph advances 0.75 cells and is one cell tall.
constexpr float kAdvancePerCell = 0.75f;
constexpr float kMinCell = 12.0f;
constexpr float kMaxCell = 48.0f;
constexpr float kTouchPadCells = 0.3f; // extra finger-friendly hit area, in cells

struct ButtonSpec {
    DebugAction action;
    const char* label;
};

constexpr ButtonSpec kRoomButtons[] = {
    {DebugAction::Tv, "TV"},
    {DebugAction::Outfit, "OUT"},
    {DebugAction::Accessory, "ACC"},
    {DebugAction::Routine, "ACT"},
    {DebugAction::Face, "FACE"},
    {DebugAction::Money, "+5K"},
    {DebugAction::Time, "TIME"},
    {DebugAction::End, "END"},
};

constexpr ButtonSpec kShopButtons[] = {
    {DebugAction::Tv, "TV"},
    {DebugAction::End, "END"},
};

constexpr ButtonSpec kEndingButtons[] = {
    {DebugAction::End, "SKIP"},
};

} // namespace

float debug_panel_cell_px(int viewport_w, int viewport_h) {
    const float w = static_cast<float>(std::max(1, viewport_w));
    const float h = static_cast<float>(std::max(1, viewport_h));
    // About 4% of the short side, but never so big that a 28-character line cannot fit the width.
    float cell = std::min(w, h) * 0.04f;
    cell = std::min(cell, w / 26.0f);
    return std::clamp(cell, kMinCell, kMaxCell);
}

DebugPanelLayout compute_debug_panel_layout(int viewport_w,
                                            int viewport_h,
                                            DebugPanelMode mode,
                                            int hud_lines) {
    DebugPanelLayout out;
    const float w = static_cast<float>(std::max(1, viewport_w));
    out.cell = debug_panel_cell_px(viewport_w, viewport_h);
    out.text_scale = out.cell / BitmapFont::kDefaultCellSize;
    out.margin = out.cell * 0.6f;
    out.hud_x = out.margin;
    out.hud_y = out.margin;
    out.hud_line_h = out.cell * 1.3f;

    const float gap = out.cell * 0.4f;
    const float button_h = out.cell * 1.8f;
    float y = out.hud_y + static_cast<float>(std::max(0, hud_lines)) * out.hud_line_h + gap;
    float x = out.hud_x;
    const float max_x = w - out.margin;

    const ButtonSpec* specs = kRoomButtons;
    size_t count = std::size(kRoomButtons);
    if (mode == DebugPanelMode::Shop) {
        specs = kShopButtons;
        count = std::size(kShopButtons);
    } else if (mode == DebugPanelMode::Ending) {
        specs = kEndingButtons;
        count = std::size(kEndingButtons);
    }

    for (size_t i = 0; i < count; ++i) {
        DebugButton b;
        b.action = specs[i].action;
        b.text = std::string("[ ") + specs[i].label + " ]";
        // Padding of half a cell on each side of the text.
        b.w = static_cast<float>(b.text.size()) * kAdvancePerCell * out.cell + out.cell;
        b.h = button_h;
        if (x > out.hud_x && x + b.w > max_x) {
            // Wrap to the next row when the button would run off the right edge.
            x = out.hud_x;
            y += button_h + gap;
        }
        b.x = x;
        b.y = y;
        x += b.w + gap;
        out.buttons.push_back(std::move(b));
    }
    return out;
}

float debug_panel_fit_scale(const DebugPanelLayout& layout, size_t chars, int viewport_w) {
    if (chars == 0) {
        return layout.text_scale;
    }
    const float avail = static_cast<float>(std::max(1, viewport_w)) - 2.0f * layout.hud_x;
    const float fit_cell = avail / (static_cast<float>(chars) * kAdvancePerCell);
    return std::min(layout.cell, fit_cell) / BitmapFont::kDefaultCellSize;
}

DebugAction debug_panel_hit(const DebugPanelLayout& layout, float px, float py) {
    const float pad = layout.cell * kTouchPadCells;
    for (const auto& b : layout.buttons) {
        if (px >= b.x - pad && px <= b.x + b.w + pad && py >= b.y - pad && py <= b.y + b.h + pad) {
            return b.action;
        }
    }
    return DebugAction::None;
}

} // namespace osaka::ui
