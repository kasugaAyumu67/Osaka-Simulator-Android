#pragma once

// Bitmap font quad builder and renderer for texture00/FONTTABLE.tga (256x256, 16x16 grid).
// Reversed from Hg_BitmapFont_Ctor (VA 0x00475440).

#include "assets/bin_archive.h"
#include "render/gl_loader.h"
#include "render/tga_loader.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace osaka::ui {

struct FontVertex {
    float x = 0.0f;
    float y = 0.0f;
    float u = 0.0f;
    float v = 0.0f;
};

struct TextMetrics {
    float width = 0.0f;
    float height = 0.0f;
    size_t glyph_count = 0;
};

class BitmapFont {
public:
    static constexpr uint32_t kGridCols = 16u;
    static constexpr uint32_t kGridRows = 16u;
    static constexpr float kDefaultCellSize = 16.0f; // 0x10 in Hg_BitmapFont_Ctor (VA 0x00475440)

    BitmapFont() = default;
    ~BitmapFont() = default;

    // Loads and decodes FONTTABLE.tga from texture00.bin (CPU-only; safe for headless tests).
    bool load_from_archive(const osaka::assets::BinArchive& texture00,
                           std::string* error_out = nullptr);

    // Uploads font atlas texture + compiles minimal orthographic GLSL 330 shader for GPU drawing.
    bool init_gpu(const osaka::gl::Functions& gl, std::string* error_out = nullptr);
    void destroy_gpu(const osaka::gl::Functions& gl);
    void reset_gpu_handles();

    // Builds 6-vertex triangle list quads (top-left pixel coordinates) for UTF-8/ASCII/Shift-JIS
    // printable characters mapped onto the 16x16 grid of fontTable.TGA.
    void build_quads(std::string_view text,
                     float start_x,
                     float start_y,
                     float scale,
                     std::vector<FontVertex>& out_vertices) const;

    TextMetrics measure(std::string_view text, float scale = 1.0f) const;

    // Renders `text` in 2D screen coordinates (viewport_w x viewport_h, top-left origin).
    void draw_text(const osaka::gl::Functions& gl,
                   std::string_view text,
                   float x,
                   float y,
                   float scale,
                   int viewport_w,
                   int viewport_h,
                   const float rgba[4]) const;

    bool is_loaded() const { return !atlas_.pixels.empty(); }
    uint32_t atlas_width() const { return atlas_.width; }
    uint32_t atlas_height() const { return atlas_.height; }

private:
    osaka::render::RgbaImage atlas_{};
    GLuint tex_id_ = 0;
    GLuint program_ = 0;
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    GLint u_viewport_ = -1;
    GLint u_color_ = -1;
    GLint u_tex_ = -1;
};

} // namespace osaka::ui
