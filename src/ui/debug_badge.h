#pragma once

// Corner "Debug" badge that replaces the old [DBG] text button. It draws the supplied circular
// artwork (debug_badge_data.h) as a textured quad and reports taps that toggle the debug HUD.
// Placement is measured from the supplied mockup: the circle sits at the top-right corner,
// with its diameter and margins expressed as fractions of the viewport height so it scales.

#include "render/gl_loader.h"

#include <cstdint>
#include <string>

namespace osaka::ui {

class DebugBadge {
public:
    bool init_gpu(const osaka::gl::Functions& gl, std::string* error_out = nullptr);
    void destroy_gpu(const osaka::gl::Functions& gl);
    void reset_gpu_handles();
    bool is_ready() const { return tex_ != 0 && program_ != 0 && vao_ != 0 && vbo_ != 0; }

    // Badge circle in drawable pixels (top-left origin).
    static void layout(int viewport_w, int viewport_h, float& center_x, float& center_y, float& diameter);

    // True when (px, py) lies inside the badge circle grown by pad_px (finger-friendly).
    static bool hit(float px, float py, int viewport_w, int viewport_h, float pad_px);

    void draw(const osaka::gl::Functions& gl, int viewport_w, int viewport_h) const;

private:
    GLuint tex_ = 0;
    GLuint program_ = 0;
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    GLint u_viewport_ = -1;
    GLint u_tex_ = -1;
};

} // namespace osaka::ui
