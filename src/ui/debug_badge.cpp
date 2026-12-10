#include "ui/debug_badge.h"

#include "ui/debug_badge_data.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace osaka::ui {

namespace {

// Mockup measurements (drawable height 1280): circle diameter 125 px, right margin 62 px,
// top margin 50 px. Expressed relative to the viewport height.
constexpr float kDiameterPerHeight = 125.0f / 1280.0f;
constexpr float kRightMarginPerHeight = 62.0f / 1280.0f;
constexpr float kTopMarginPerHeight = 50.0f / 1280.0f;

constexpr const char* kBadgeVertGlsl = R"GLSL(
#version 330 core
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUV;
uniform vec4 uViewport;
out vec2 vUV;
void main() {
    vec2 ndc = vec2((aPos.x / uViewport.x) * 2.0 - 1.0,
                    1.0 - (aPos.y / uViewport.y) * 2.0);
    gl_Position = vec4(ndc, 0.0, 1.0);
    vUV = aUV;
}
)GLSL";

constexpr const char* kBadgeFragGlsl = R"GLSL(
#version 330 core
in vec2 vUV;
uniform sampler2D uTex;
out vec4 FragColor;
void main() {
    // Straight alpha artwork: the circle's transparent corners stay transparent.
    FragColor = texture(uTex, vUV);
}
)GLSL";

GLuint compile_badge_shader(const osaka::gl::Functions& gl,
                            GLenum stage,
                            const char* src,
                            std::string* err) {
    GLuint s = gl.CreateShader(stage);
    const std::string gl_src = osaka::gl::make_shader_source(src);
    const char* gl_src_ptr = gl_src.c_str();
    gl.ShaderSource(s, 1, &gl_src_ptr, nullptr);
    gl.CompileShader(s);
    GLint ok = 0;
    gl.GetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512]{};
        gl.GetShaderInfoLog(s, sizeof(log), nullptr, log);
        if (err) {
            *err = std::string("DebugBadge shader compile error: ") + log;
        }
        gl.DeleteShader(s);
        return 0;
    }
    return s;
}

// Standard base64 decoder for the embedded artwork (ignores whitespace, stops at '=').
std::vector<uint8_t> decode_base64(const char* text) {
    auto value_of = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    std::vector<uint8_t> out;
    out.reserve(debug_badge_data::kWidth * debug_badge_data::kHeight * 4u);
    uint32_t acc = 0;
    int bits = 0;
    for (const char* p = text; *p != '\0'; ++p) {
        if (*p == '=') {
            break;
        }
        const int v = value_of(*p);
        if (v < 0) {
            continue;
        }
        acc = (acc << 6) | static_cast<uint32_t>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<uint8_t>((acc >> bits) & 0xFFu));
        }
    }
    return out;
}

} // namespace

bool DebugBadge::init_gpu(const osaka::gl::Functions& gl, std::string* error_out) {
    destroy_gpu(gl);

    const std::vector<uint8_t> rgba = decode_base64(debug_badge_data::kBase64);
    const size_t expected = static_cast<size_t>(debug_badge_data::kWidth) *
                            static_cast<size_t>(debug_badge_data::kHeight) * 4u;
    if (rgba.size() != expected) {
        if (error_out) {
            *error_out = "DebugBadge artwork has an unexpected size";
        }
        return false;
    }

    const GLuint vs = compile_badge_shader(gl, GL_VERTEX_SHADER, kBadgeVertGlsl, error_out);
    if (vs == 0) {
        return false;
    }
    const GLuint fs = compile_badge_shader(gl, GL_FRAGMENT_SHADER, kBadgeFragGlsl, error_out);
    if (fs == 0) {
        gl.DeleteShader(vs);
        return false;
    }

    program_ = gl.CreateProgram();
    gl.AttachShader(program_, vs);
    gl.AttachShader(program_, fs);
    gl.LinkProgram(program_);
    gl.DeleteShader(vs);
    gl.DeleteShader(fs);

    GLint linked = 0;
    gl.GetProgramiv(program_, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[512]{};
        gl.GetProgramInfoLog(program_, sizeof(log), nullptr, log);
        if (error_out) {
            *error_out = std::string("DebugBadge program link error: ") + log;
        }
        destroy_gpu(gl);
        return false;
    }
    u_viewport_ = gl.GetUniformLocation(program_, "uViewport");
    u_tex_ = gl.GetUniformLocation(program_, "uTex");

    glGenTextures(1, &tex_);
    glBindTexture(GL_TEXTURE_2D, tex_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D,
                 0,
                 GL_RGBA8,
                 static_cast<GLsizei>(debug_badge_data::kWidth),
                 static_cast<GLsizei>(debug_badge_data::kHeight),
                 0,
                 GL_RGBA,
                 GL_UNSIGNED_BYTE,
                 rgba.data());
    glBindTexture(GL_TEXTURE_2D, 0);

    // Unit quad vertices are rebuilt per draw in pixel space, so only the layout is set here.
    gl.GenVertexArrays(1, &vao_);
    gl.GenBuffers(1, &vbo_);
    gl.BindVertexArray(vao_);
    gl.BindBuffer(GL_ARRAY_BUFFER, vbo_);
    struct Vtx {
        float x;
        float y;
        float u;
        float v;
    };
    gl.EnableVertexAttribArray(0);
    gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vtx),
                           reinterpret_cast<const void*>(offsetof(Vtx, x)));
    gl.EnableVertexAttribArray(1);
    gl.VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vtx),
                           reinterpret_cast<const void*>(offsetof(Vtx, u)));
    gl.BindVertexArray(0);
    return true;
}

void DebugBadge::destroy_gpu(const osaka::gl::Functions& gl) {
    if (vbo_ != 0) {
        gl.DeleteBuffers(1, &vbo_);
        vbo_ = 0;
    }
    if (vao_ != 0) {
        gl.DeleteVertexArrays(1, &vao_);
        vao_ = 0;
    }
    if (tex_ != 0) {
        glDeleteTextures(1, &tex_);
        tex_ = 0;
    }
    if (program_ != 0) {
        gl.DeleteProgram(program_);
        program_ = 0;
    }
}

void DebugBadge::reset_gpu_handles() {
    tex_ = 0;
    program_ = 0;
    vao_ = 0;
    vbo_ = 0;
}

void DebugBadge::layout(int viewport_w, int viewport_h, float& center_x, float& center_y, float& diameter) {
    const float h = static_cast<float>(std::max(1, viewport_h));
    const float w = static_cast<float>(std::max(1, viewport_w));
    diameter = kDiameterPerHeight * h;
    const float right_margin = kRightMarginPerHeight * h;
    const float top_margin = kTopMarginPerHeight * h;
    center_x = w - right_margin - diameter * 0.5f;
    center_y = top_margin + diameter * 0.5f;
}

bool DebugBadge::hit(float px, float py, int viewport_w, int viewport_h, float pad_px) {
    float cx = 0.0f;
    float cy = 0.0f;
    float d = 0.0f;
    layout(viewport_w, viewport_h, cx, cy, d);
    const float r = d * 0.5f + pad_px;
    const float dx = px - cx;
    const float dy = py - cy;
    return dx * dx + dy * dy <= r * r;
}

void DebugBadge::draw(const osaka::gl::Functions& gl, int viewport_w, int viewport_h) const {
    if (!is_ready() || viewport_w <= 0 || viewport_h <= 0) {
        return;
    }
    float cx = 0.0f;
    float cy = 0.0f;
    float d = 0.0f;
    layout(viewport_w, viewport_h, cx, cy, d);
    const float x0 = cx - d * 0.5f;
    const float y0 = cy - d * 0.5f;
    const float x1 = cx + d * 0.5f;
    const float y1 = cy + d * 0.5f;

    struct Vtx {
        float x;
        float y;
        float u;
        float v;
    };
    const std::array<Vtx, 6> verts = {{
        {x0, y0, 0.0f, 0.0f},
        {x1, y0, 1.0f, 0.0f},
        {x1, y1, 1.0f, 1.0f},
        {x0, y0, 0.0f, 0.0f},
        {x1, y1, 1.0f, 1.0f},
        {x0, y1, 0.0f, 1.0f},
    }};

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    gl.UseProgram(program_);
    const float vp[4] = {static_cast<float>(viewport_w), static_cast<float>(viewport_h), 0.0f, 0.0f};
    gl.Uniform4fv(u_viewport_, 1, vp);
    gl.Uniform1i(u_tex_, 0);

    gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex_);

    gl.BindVertexArray(vao_);
    gl.BindBuffer(GL_ARRAY_BUFFER, vbo_);
    gl.BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(Vtx)),
                  verts.data(), GL_DYNAMIC_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(verts.size()));
    gl.BindVertexArray(0);

    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
}

} // namespace osaka::ui
