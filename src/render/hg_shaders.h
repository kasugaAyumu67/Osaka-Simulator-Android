#pragma once

// Bone palette size for skinning. GLES 3.0 guarantees only 256 vertex uniform vectors, and
// uBones[N] takes N vectors per matrix (4 each). The original DX8 shader used at most 20
// bones per draw, so 32 on Android leaves room for the other uniforms.
#if defined(__ANDROID__)
#define HG_MAX_BONES 32
#else
#define HG_MAX_BONES 64
#endif
#define HG_STR_INNER(x) #x
#define HG_STR(x) HG_STR_INNER(x)

// GLSL 330 core equivalents of the 15 DirectX 8 Hg* shaders (.vsa / .psa).
// See docs/05-shaders-e-render.md for full disassembly and register mapping.

#include "render/gl_loader.h"

#include <string>

namespace osaka::render {

// Returns the GLSL 330 core vertex shader source (supports Constant, Lambert A1D1/A1P1, VC, 2/3/4WS).
const char* hg_vertex_shader_glsl();

// Returns the GLSL 330 core fragment shader source (matches HgConstantShader.psa / HgLambertShader.psa).
const char* hg_fragment_shader_glsl();

struct HgShaderProgram {
    GLuint program = 0;

    GLint u_model = -1;
    GLint u_view_proj = -1;
    GLint u_bones = -1;
    GLint u_weight_count = -1;
    GLint u_use_vertex_color = -1;
    GLint u_constant_mode = -1;
    GLint u_light_mode = -1;
    GLint u_light_dir = -1;
    GLint u_light_pos = -1;
    GLint u_ambient_color = -1;
    GLint u_light_color = -1;
    GLint u_material_color = -1;
    GLint u_global_tint = -1;
    GLint u_uv_row0 = -1;
    GLint u_uv_row1 = -1;
    GLint u_tex0 = -1;
    GLint u_alpha_test = -1;

    bool create(const osaka::gl::Functions& gl, std::string* error_out = nullptr);
    void destroy(const osaka::gl::Functions& gl);
    void reset_handles() { program = 0; }
};

} // namespace osaka::render
