#include "ui/config_menu_en.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <string_view>

namespace osaka::ui {

namespace {

struct Color {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
};

// Compact 5x7 uppercase + digits + punctuation bitmap font (each row uses 5 LSBs, bit 4 = left).
const uint8_t* glyph_5x7(char ch) {
    static constexpr uint8_t kSpace[7] = {0, 0, 0, 0, 0, 0, 0};
    static constexpr uint8_t kA[7] = {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
    static constexpr uint8_t kB[7] = {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E};
    static constexpr uint8_t kC[7] = {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E};
    static constexpr uint8_t kD[7] = {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E};
    static constexpr uint8_t kE[7] = {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F};
    static constexpr uint8_t kF[7] = {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10};
    static constexpr uint8_t kG[7] = {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F};
    static constexpr uint8_t kH[7] = {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
    static constexpr uint8_t kI[7] = {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E};
    static constexpr uint8_t kJ[7] = {0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C};
    static constexpr uint8_t kK[7] = {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11};
    static constexpr uint8_t kL[7] = {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F};
    static constexpr uint8_t kM[7] = {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11};
    static constexpr uint8_t kN[7] = {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11};
    static constexpr uint8_t kO[7] = {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
    static constexpr uint8_t kP[7] = {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10};
    static constexpr uint8_t kQ[7] = {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D};
    static constexpr uint8_t kR[7] = {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11};
    static constexpr uint8_t kS[7] = {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E};
    static constexpr uint8_t kT[7] = {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04};
    static constexpr uint8_t kU[7] = {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
    static constexpr uint8_t kV[7] = {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04};
    static constexpr uint8_t kW[7] = {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11};
    static constexpr uint8_t kX[7] = {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11};
    static constexpr uint8_t kY[7] = {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04};
    static constexpr uint8_t kZ[7] = {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F};
    static constexpr uint8_t k0[7] = {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E};
    static constexpr uint8_t k1[7] = {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E};
    static constexpr uint8_t k2[7] = {0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F};
    static constexpr uint8_t k3[7] = {0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E};
    static constexpr uint8_t k4[7] = {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02};
    static constexpr uint8_t k5[7] = {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E};
    static constexpr uint8_t k6[7] = {0x0E, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x0E};
    static constexpr uint8_t k7[7] = {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08};
    static constexpr uint8_t k8[7] = {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E};
    static constexpr uint8_t k9[7] = {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C};
    static constexpr uint8_t kDash[7] = {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00};
    static constexpr uint8_t kColon[7] = {0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00};
    static constexpr uint8_t kSlash[7] = {0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10};
    static constexpr uint8_t kQuest[7] = {0x0E, 0x11, 0x01, 0x06, 0x04, 0x00, 0x04};
    static constexpr uint8_t kDot[7] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x04};
    static constexpr uint8_t kPct[7] = {0x19, 0x19, 0x02, 0x04, 0x08, 0x13, 0x13};
    static constexpr uint8_t kYen[7] = {0x11, 0x0A, 0x04, 0x1F, 0x04, 0x1F, 0x04};

    const char u = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    switch (u) {
        case 'A': return kA; case 'B': return kB; case 'C': return kC; case 'D': return kD;
        case 'E': return kE; case 'F': return kF; case 'G': return kG; case 'H': return kH;
        case 'I': return kI; case 'J': return kJ; case 'K': return kK; case 'L': return kL;
        case 'M': return kM; case 'N': return kN; case 'O': return kO; case 'P': return kP;
        case 'Q': return kQ; case 'R': return kR; case 'S': return kS; case 'T': return kT;
        case 'U': return kU; case 'V': return kV; case 'W': return kW; case 'X': return kX;
        case 'Y': return kY; case 'Z': return kZ;
        case '0': return k0; case '1': return k1; case '2': return k2; case '3': return k3;
        case '4': return k4; case '5': return k5; case '6': return k6; case '7': return k7;
        case '8': return k8; case '9': return k9;
        case '-': return kDash; case ':': return kColon; case '/': return kSlash;
        case '?': return kQuest; case '.': return kDot; case '%': return kPct;
        case '$': return kYen;
        default: return kSpace;
    }
}

class Canvas {
public:
    Canvas(uint8_t* pixels, int w, int h) : px_(pixels), w_(w), h_(h) {}

    void set_px(int x, int y, Color c) {
        if (x < 0 || y < 0 || x >= w_ || y >= h_) {
            return;
        }
        uint8_t* dst = px_ + static_cast<size_t>((y * w_ + x) * 4);
        dst[0] = c.r;
        dst[1] = c.g;
        dst[2] = c.b;
        dst[3] = c.a;
    }

    void fill_rect(int x0, int y0, int x1, int y1, Color c) {
        for (int y = std::max(0, y0); y < std::min(h_, y1); ++y) {
            for (int x = std::max(0, x0); x < std::min(w_, x1); ++x) {
                set_px(x, y, c);
            }
        }
    }

    void draw_rounded_box(int x0, int y0, int x1, int y1, int radius, Color fill, Color border,
                          int border_w = 2) {
        for (int y = y0; y < y1; ++y) {
            for (int x = x0; x < x1; ++x) {
                int dx = 0;
                int dy = 0;
                if (x < x0 + radius) dx = (x0 + radius) - x;
                else if (x >= x1 - radius) dx = x - (x1 - radius - 1);
                if (y < y0 + radius) dy = (y0 + radius) - y;
                else if (y >= y1 - radius) dy = y - (y1 - radius - 1);

                const int d2 = dx * dx + dy * dy;
                if (d2 > radius * radius) {
                    continue;
                }
                const bool on_edge = (x < x0 + border_w) || (x >= x1 - border_w) ||
                                     (y < y0 + border_w) || (y >= y1 - border_w) ||
                                     (d2 > (radius - border_w) * (radius - border_w));
                set_px(x, y, on_edge ? border : fill);
            }
        }
    }

    void draw_circle(int cx, int cy, int r, Color fill, Color border) {
        for (int dy = -r; dy <= r; ++dy) {
            for (int dx = -r; dx <= r; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 <= r * r) {
                    const bool edge = d2 >= (r - 2) * (r - 2);
                    set_px(cx + dx, cy + dy, edge ? border : fill);
                }
            }
        }
    }

    void draw_text(int x, int y, std::string_view text, int scale, Color col) {
        const int step = 6 * scale;
        int cur_x = x;
        for (char ch : text) {
            const uint8_t* rows = glyph_5x7(ch);
            for (int ry = 0; ry < 7; ++ry) {
                for (int rx = 0; rx < 5; ++rx) {
                    if ((rows[ry] & (1u << (4 - rx))) != 0u) {
                        fill_rect(cur_x + rx * scale,
                                  y + ry * scale,
                                  cur_x + (rx + 1) * scale,
                                  y + (ry + 1) * scale,
                                  col);
                    }
                }
            }
            cur_x += step;
        }
    }

    void draw_text_centered(int x0, int y0, int x1, int y1, std::string_view text, int scale,
                            Color col) {
        const int tw = static_cast<int>(text.size()) * 6 * scale - scale;
        const int th = 7 * scale;
        const int x = x0 + (x1 - x0 - tw) / 2;
        const int y = y0 + (y1 - y0 - th) / 2;
        draw_text(x, y, text, scale, col);
    }

private:
    uint8_t* px_;
    int w_;
    int h_;
};

} // namespace

bool build_english_config_texture(const osaka::render::RgbaImage& src_jp_config,
                                  osaka::render::RgbaImage& out_en_config,
                                  bool free_view_on) {
    if (src_jp_config.width != 512u || src_jp_config.height != 512u ||
        src_jp_config.pixels.size() != 512u * 512u * 4u) {
        return false;
    }

    // Start from decoded CONFIG.tga to preserve the original star sprite (3..29, 324..350)
    // and 3D digit glyphs 0..9, ., , % (0..208, 496..512).
    out_en_config = src_jp_config;
    out_en_config.has_alpha_channel = true;
    Canvas c(out_en_config.pixels.data(), 512, 512);

    // Palette inspired by Osaka Simulator's warm pastel UI.
    constexpr Color kClear{0, 0, 0, 0};
    constexpr Color kPanelBg{252, 246, 236, 245};
    constexpr Color kPanelBorder{218, 128, 112, 255};
    constexpr Color kHeaderBg{235, 138, 124, 255};
    constexpr Color kRowBg{244, 234, 218, 255};
    constexpr Color kHintBg{238, 243, 249, 255};
    constexpr Color kHintBorder{162, 186, 212, 255};
    constexpr Color kSlotFill{255, 255, 255, 255};
    constexpr Color kSlotBorder{190, 140, 130, 255};
    constexpr Color kTextDark{68, 48, 44, 255};
    constexpr Color kTextMuted{115, 92, 86, 255};
    constexpr Color kTextWhite{255, 255, 255, 255};
    constexpr Color kBtnNorm{242, 224, 206, 255};
    constexpr Color kBtnNormBorder{192, 130, 114, 255};
    constexpr Color kBtnHover{255, 198, 108, 255};
    constexpr Color kBtnHoverBorder{210, 118, 46, 255};
    constexpr Color kOkNorm{196, 226, 248, 255};
    constexpr Color kOkNormBorder{94, 148, 196, 255};
    constexpr Color kOkHover{124, 192, 246, 255};
    constexpr Color kOkHoverBorder{56, 116, 178, 255};
    constexpr Color kQuitHover{246, 142, 132, 255};
    constexpr Color kQuitHoverBorder{194, 68, 58, 255};

    // 1. Main background panel: UVpx [0..384, 0..320] maps 1:1 to UI [-192..+192, -160..+160].
    c.fill_rect(0, 0, 385, 321, kClear);
    c.draw_rounded_box(2, 2, 382, 318, 12, kPanelBg, kPanelBorder, 3);
    c.draw_rounded_box(5, 5, 379, 27, 8, kHeaderBg, kHeaderBg, 0);
    c.draw_text_centered(5, 5, 379, 27, "OSAKA SIMULATOR - CONFIG", 2, kTextWhite);

    // Subtle left/right column cards.
    c.draw_rounded_box(10, 32, 246, 126, 8, kRowBg, kPanelBorder, 1);
    c.draw_rounded_box(252, 32, 374, 218, 8, kRowBg, kPanelBorder, 1);

    // Left column: Window Size (stars at px x=186,209,231 y=51) & Window Mode (x=185,208,231 y=95).
    c.draw_text(177, 36, "L   M   S", 1, kTextMuted);
    c.draw_text(18, 48, "WINDOW SIZE", 2, kTextDark);
    c.draw_circle(186, 51, 8, kSlotFill, kSlotBorder);
    c.draw_circle(209, 53, 8, kSlotFill, kSlotBorder);
    c.draw_circle(231, 51, 8, kSlotFill, kSlotBorder);
    c.draw_text(18, 66, "1200 / 800 / 640", 1, kTextMuted);

    c.draw_text(176, 80, "C   W   F", 1, kTextMuted);
    c.draw_text(18, 92, "WINDOW MODE", 2, kTextDark);
    c.draw_circle(185, 95, 8, kSlotFill, kSlotBorder);
    c.draw_circle(208, 92, 8, kSlotFill, kSlotBorder);
    c.draw_circle(231, 94, 8, kSlotFill, kSlotBorder);
    c.draw_text(18, 110, "CLIP / WIN / FULL", 1, kTextMuted);

    // Left lower card: FREE VIEW pill (click target, see kFreeViewPill* in config_menu_en.h)
    // followed by a short controls reference.
    c.draw_rounded_box(10, 134, 246, 218, 8, kHintBg, kHintBorder, 1);
    if (free_view_on) {
        c.draw_rounded_box(20, 138, 238, 156, 9, kBtnHover, kBtnHoverBorder, 2);
        c.draw_text_centered(20, 138, 238, 156, "FREE VIEW: ON", 2, kTextDark);
    } else {
        c.draw_rounded_box(20, 138, 238, 156, 9, kBtnNorm, kBtnNormBorder, 2);
        c.draw_text_centered(20, 138, 238, 156, "FREE VIEW: OFF", 2, kTextMuted);
    }
    c.draw_text(20, 163, "CONTROLS", 1, kTextDark);
    c.draw_text(20, 175, "L-CLICK : BUY TV / CAM", 1, kTextMuted);
    c.draw_text(20, 186, "R-CLICK : CONFIG MENU", 1, kTextMuted);
    c.draw_text(20, 197, "1/2/3   : WINDOW SIZE", 1, kTextMuted);
    c.draw_text(20, 208, "F11 FULL  F3 DEBUG  DRAG: ORBIT", 1, kTextMuted);

    // Right column: 5 binary toggles (stars at OFF x~331, ON x~354).
    c.draw_text(320, 36, "OFF ON", 1, kTextMuted);
    c.draw_text(260, 49, "FIX POS", 1, kTextDark);
    c.draw_circle(331, 52, 8, kSlotFill, kSlotBorder);
    c.draw_circle(354, 54, 8, kSlotFill, kSlotBorder);

    c.draw_text(260, 89, "ON TOP", 1, kTextDark);
    c.draw_circle(332, 92, 8, kSlotFill, kSlotBorder);
    c.draw_circle(354, 91, 8, kSlotFill, kSlotBorder);

    c.draw_text(320, 120, "MAN AUT", 1, kTextMuted);
    c.draw_text(260, 133, "CAMERA", 1, kTextDark);
    c.draw_circle(332, 136, 8, kSlotFill, kSlotBorder);
    c.draw_circle(355, 134, 8, kSlotFill, kSlotBorder);

    c.draw_text(260, 163, "CLOTH", 1, kTextDark);
    c.draw_circle(331, 166, 8, kSlotFill, kSlotBorder);
    c.draw_circle(355, 166, 8, kSlotFill, kSlotBorder);

    c.draw_text(260, 195, "SOUND", 1, kTextDark);
    c.draw_circle(330, 198, 8, kSlotFill, kSlotBorder);
    c.draw_circle(352, 198, 8, kSlotFill, kSlotBorder);

    // Status box above action buttons (aligns with 3D digits at y=235 and y=255).
    c.draw_rounded_box(10, 224, 374, 270, 8, kRowBg, kPanelBorder, 1);
    c.draw_text(22, 231, "MONEY", 2, kTextDark);
    c.draw_text(22, 251, "COLLECTION", 2, kTextDark);

    // 2. Action buttons: UVpx x=390..505, 115x34 each (normal + hover, ALL in English).
    auto draw_action_btn = [&](int y0, int y1, std::string_view label, Color fill, Color border,
                               Color txt) {
        c.fill_rect(389, y0 - 1, 507, y1 + 1, kClear);
        c.draw_rounded_box(390, y0, 505, y1, 8, fill, border, 2);
        c.draw_text_centered(390, y0, 505, y1, label, 2, txt);
    };
    draw_action_btn(3, 37, "RESET", kBtnNorm, kBtnNormBorder, kTextDark);           // initialize0
    draw_action_btn(44, 78, "RESET", kBtnHover, kBtnHoverBorder, kTextDark);        // initialize1
    draw_action_btn(87, 121, "QUIT", kBtnNorm, kBtnNormBorder, kTextDark);          // quit0
    draw_action_btn(128, 162, "QUIT", kQuitHover, kQuitHoverBorder, kTextWhite);    // quit1
    draw_action_btn(169, 203, "CLOSE", kOkNorm, kOkNormBorder, kTextDark);          // ok0
    draw_action_btn(210, 244, "CLOSE", kOkHover, kOkHoverBorder, kTextWhite);       // ok1

    // 3. Confirmation dialog buttons: YES (y=256..280) and NO (y=280..304), normal + hover.
    auto draw_dlg_btn = [&](int x0, int y0, int x1, int y1, std::string_view label, Color fill,
                            Color border, Color txt) {
        c.fill_rect(x0, y0, x1, y1, kClear);
        c.draw_rounded_box(x0 + 1, y0 + 1, x1 - 1, y1 - 1, 6, fill, border, 2);
        c.draw_text_centered(x0 + 1, y0 + 1, x1 - 1, y1 - 1, label, 2, txt);
    };
    draw_dlg_btn(390, 256, 449, 280, "YES", kOkHover, kOkHoverBorder, kTextWhite);     // okOVER
    draw_dlg_btn(450, 256, 505, 280, "YES", kOkNorm, kOkNormBorder, kTextDark);        // okOFF
    draw_dlg_btn(390, 280, 449, 304, "NO", kBtnNorm, kBtnNormBorder, kTextDark);       // cancelOFF
    draw_dlg_btn(450, 280, 505, 304, "NO", kQuitHover, kQuitHoverBorder, kTextWhite);  // cancelOVER

    // 4. Confirmation dialog panels: UVpx x=299..505 (206x85).
    // Buttons occupy right half of dialog (UI x=36..95), so place dialog text cleanly on left half.
    c.fill_rect(299, 338, 506, 424, kClear);
    c.draw_rounded_box(300, 339, 504, 422, 10, kPanelBg, kPanelBorder, 3);
    c.draw_text(312, 356, "QUIT GAME?", 2, kTextDark);
    c.draw_text(312, 384, "EXIT NOW?", 1, kTextMuted);

    c.fill_rect(299, 425, 506, 509, kClear);
    c.draw_rounded_box(300, 426, 504, 507, 10, kPanelBg, kPanelBorder, 3);
    c.draw_text(312, 443, "RESET SAVE?", 2, kTextDark);
    c.draw_text(312, 471, "CLEAR ITEMS?", 1, kTextMuted);

    // 5. Replace nYen kanji glyph (208..224, 496..512) with a crisp Yen symbol ('$').
    c.fill_rect(208, 496, 224, 512, kClear);
    c.draw_text_centered(208, 496, 224, 512, "$", 2, kTextDark);

    return true;
}

} // namespace osaka::ui
