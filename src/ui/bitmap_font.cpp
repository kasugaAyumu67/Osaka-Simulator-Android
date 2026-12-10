#include "ui/bitmap_font.h"

#include <algorithm>
#include <cstdio>

namespace osaka::ui {

namespace {

constexpr const char* kFontVertGlsl = R"GLSL(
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

constexpr const char* kFontFragGlsl = R"GLSL(
#version 330 core
in vec2 vUV;
uniform sampler2D uTex;
uniform vec4 uColor;
out vec4 FragColor;
void main() {
    vec4 s = texture(uTex, vUV);
    // fontTable.TGA is 24-bit RGB (black background, bright glyphs): use luminance as alpha.
    float lum = max(s.r, max(s.g, s.b));
    if (lum < 0.1) discard;
    FragColor = vec4(s.rgb * uColor.rgb, lum * uColor.a);
}
)GLSL";

GLuint compile_font_shader(const osaka::gl::Functions& gl,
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
            *err = std::string("BitmapFont shader compile error: ") + log;
        }
        gl.DeleteShader(s);
        return 0;
    }
    return s;
}

} // namespace

bool BitmapFont::load_from_archive(const osaka::assets::BinArchive& texture00,
                                   std::string* error_out) {
    const auto bytes = texture00.find("FONTTABLE");
    if (bytes.empty()) {
        if (error_out) {
            *error_out = "FONTTABLE.tga not found in texture00.bin";
        }
        return false;
    }
    if (!osaka::render::decode_tga(bytes, atlas_, error_out)) {
        return false;
    }
    if (atlas_.width < kGridCols || atlas_.height < kGridRows) {
        if (error_out) {
            *error_out = "Unexpected FONTTABLE.tga dimensions";
        }
        atlas_ = {};
        return false;
    }
    return true;
}

bool BitmapFont::init_gpu(const osaka::gl::Functions& gl, std::string* error_out) {
    destroy_gpu(gl);
    if (!is_loaded()) {
        if (error_out) {
            *error_out = "BitmapFont::init_gpu called before load_from_archive";
        }
        return false;
    }

    const GLuint vs = compile_font_shader(gl, GL_VERTEX_SHADER, kFontVertGlsl, error_out);
    if (vs == 0) {
        return false;
    }
    const GLuint fs = compile_font_shader(gl, GL_FRAGMENT_SHADER, kFontFragGlsl, error_out);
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
            *error_out = std::string("BitmapFont program link error: ") + log;
        }
        destroy_gpu(gl);
        return false;
    }

    u_viewport_ = gl.GetUniformLocation(program_, "uViewport");
    u_color_ = gl.GetUniformLocation(program_, "uColor");
    u_tex_ = gl.GetUniformLocation(program_, "uTex");

    glGenTextures(1, &tex_id_);
    glBindTexture(GL_TEXTURE_2D, tex_id_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D,
                 0,
                 GL_RGBA8,
                 static_cast<GLsizei>(atlas_.width),
                 static_cast<GLsizei>(atlas_.height),
                 0,
                 GL_RGBA,
                 GL_UNSIGNED_BYTE,
                 atlas_.pixels.data());
    glBindTexture(GL_TEXTURE_2D, 0);

    gl.GenVertexArrays(1, &vao_);
    gl.GenBuffers(1, &vbo_);
    gl.BindVertexArray(vao_);
    gl.BindBuffer(GL_ARRAY_BUFFER, vbo_);
    gl.EnableVertexAttribArray(0);
    gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(FontVertex),
                           reinterpret_cast<const void*>(offsetof(FontVertex, x)));
    gl.EnableVertexAttribArray(1);
    gl.VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(FontVertex),
                           reinterpret_cast<const void*>(offsetof(FontVertex, u)));
    gl.BindVertexArray(0);

    return true;
}

void BitmapFont::destroy_gpu(const osaka::gl::Functions& gl) {
    if (vbo_ != 0) {
        gl.DeleteBuffers(1, &vbo_);
        vbo_ = 0;
    }
    if (vao_ != 0) {
        gl.DeleteVertexArrays(1, &vao_);
        vao_ = 0;
    }
    if (tex_id_ != 0) {
        glDeleteTextures(1, &tex_id_);
        tex_id_ = 0;
    }
    if (program_ != 0) {
        gl.DeleteProgram(program_);
        program_ = 0;
    }
}

void BitmapFont::reset_gpu_handles() {
    vbo_ = 0;
    vao_ = 0;
    tex_id_ = 0;
    program_ = 0;
}

void BitmapFont::build_quads(std::string_view text,
                             float start_x,
                             float start_y,
                             float scale,
                             std::vector<FontVertex>& out_vertices) const {
    out_vertices.clear();
    const float cell = kDefaultCellSize * std::max(0.1f, scale);
    const float inv_cols = 1.0f / static_cast<float>(kGridCols);
    const float inv_rows = 1.0f / static_cast<float>(kGridRows);

    float pen_x = start_x;
    float pen_y = start_y;

    for (char ch : text) {
        if (ch == '\n') {
            pen_x = start_x;
            pen_y += cell;
            continue;
        }
        const auto code = static_cast<uint8_t>(ch);
        // FONTTABLE.tga (256x256, 16x16 grid) begins at ASCII 0x20 (' ') in cell (0, 0).
        if (code < 0x20u || code > 0x7Eu) {
            continue;
        }
        const uint32_t glyph_idx = static_cast<uint32_t>(code - 0x20u);
        const uint32_t col = glyph_idx % kGridCols;
        const uint32_t row = glyph_idx / kGridCols;
        const float u0 = static_cast<float>(col) * inv_cols;
        const float v0 = static_cast<float>(row) * inv_rows;
        const float u1 = u0 + inv_cols;
        const float v1 = v0 + inv_rows;

        const float x0 = pen_x;
        const float y0 = pen_y;
        const float x1 = pen_x + cell;
        const float y1 = pen_y + cell;

        out_vertices.push_back({x0, y0, u0, v0});
        out_vertices.push_back({x1, y0, u1, v0});
        out_vertices.push_back({x1, y1, u1, v1});

        out_vertices.push_back({x0, y0, u0, v0});
        out_vertices.push_back({x1, y1, u1, v1});
        out_vertices.push_back({x0, y1, u0, v1});

        pen_x += cell * 0.75f;
    }
}

TextMetrics BitmapFont::measure(std::string_view text, float scale) const {
    const float cell = kDefaultCellSize * std::max(0.1f, scale);
    TextMetrics m{};
    float cur_w = 0.0f;
    size_t lines = 1u;
    for (char ch : text) {
        if (ch == '\n') {
            m.width = std::max(m.width, cur_w);
            cur_w = 0.0f;
            ++lines;
            continue;
        }
        if (static_cast<uint8_t>(ch) >= 0x20u) {
            cur_w += cell * 0.75f;
            ++m.glyph_count;
        }
    }
    m.width = std::max(m.width, cur_w);
    m.height = static_cast<float>(lines) * cell;
    return m;
}

void BitmapFont::draw_text(const osaka::gl::Functions& gl,
                           std::string_view text,
                           float x,
                           float y,
                           float scale,
                           int viewport_w,
                           int viewport_h,
                           const float rgba[4]) const {
    if (program_ == 0 || vao_ == 0 || tex_id_ == 0 || viewport_w <= 0 || viewport_h <= 0) {
        return;
    }
    std::vector<FontVertex> verts;
    build_quads(text, x, y, scale, verts);
    if (verts.empty()) {
        return;
    }

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    gl.UseProgram(program_);
    const float vp[4] = {
        static_cast<float>(viewport_w),
        static_cast<float>(viewport_h),
        0.0f,
        0.0f,
    };
    gl.Uniform4fv(u_viewport_, 1, vp);
    gl.Uniform4fv(u_color_, 1, rgba);
    gl.Uniform1i(u_tex_, 0);

    gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex_id_);

    gl.BindVertexArray(vao_);
    gl.BindBuffer(GL_ARRAY_BUFFER, vbo_);
    gl.BufferData(GL_ARRAY_BUFFER,
                  static_cast<GLsizeiptr>(verts.size() * sizeof(FontVertex)),
                  verts.data(),
                  GL_DYNAMIC_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(verts.size()));

    gl.BindVertexArray(0);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
}

} // namespace osaka::ui
