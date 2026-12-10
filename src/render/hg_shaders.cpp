#include "render/hg_shaders.h"

#include <vector>

namespace osaka::render {

namespace {

constexpr const char* kHgVertexShaderGlsl = R"GLSL(
#version 330 core

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec4 aColor;
layout(location = 3) in vec2 aUV;
layout(location = 4) in vec4 aWeights;
layout(location = 5) in uvec4 aBoneIndices;

uniform mat4 uModel;
uniform mat4 uViewProj;
)GLSL"
"uniform mat4 uBones[" HG_STR(HG_MAX_BONES) "];\n"
R"GLSL(

uniform int uWeightCount;
uniform int uUseVertexColor;
uniform int uConstantMode;
uniform int uLightMode; // 0 = Directional (A1D1), 1 = Point (A1P1)

uniform vec3 uLightDir;      // normalized direction toward directional light
uniform vec3 uLightPos;      // world-space point light position
uniform vec3 uAmbientColor;  // c80
uniform vec3 uLightColor;    // c81
uniform vec4 uMaterialColor; // c78
uniform vec4 uGlobalTint;    // c74
uniform vec4 uUvRow0;        // c91
uniform vec4 uUvRow1;        // c92

out vec4 vColor;
out vec2 vUV;

void main() {
    vec3 worldPos;
    vec3 worldNorm;

    if (uWeightCount > 0) {
        vec4 p = vec4(aPos, 1.0);
        mat4 b0 = uBones[aBoneIndices.x];
        vec3 accP = (b0 * p).xyz * aWeights.x;
        vec3 accN = (mat3(b0) * aNormal) * aWeights.x;

        if (uWeightCount >= 2) {
            mat4 b1 = uBones[aBoneIndices.y];
            accP += (b1 * p).xyz * aWeights.y;
            accN += (mat3(b1) * aNormal) * aWeights.y;
        }
        if (uWeightCount >= 3) {
            mat4 b2 = uBones[aBoneIndices.z];
            accP += (b2 * p).xyz * aWeights.z;
            accN += (mat3(b2) * aNormal) * aWeights.z;
        }
        if (uWeightCount >= 4) {
            mat4 b3 = uBones[aBoneIndices.w];
            accP += (b3 * p).xyz * aWeights.w;
            accN += (mat3(b3) * aNormal) * aWeights.w;
        }

        worldPos = accP;
        float nlen = length(accN);
        worldNorm = (nlen > 1e-6) ? (accN / nlen) : vec3(0.0, 1.0, 0.0);
    } else {
        worldPos = (uModel * vec4(aPos, 1.0)).xyz;
        vec3 n = mat3(uModel) * aNormal;
        float nlen = length(n);
        worldNorm = (nlen > 1e-6) ? (n / nlen) : vec3(0.0, 1.0, 0.0);
    }

    gl_Position = uViewProj * vec4(worldPos, 1.0);

    if (uConstantMode != 0) {
        vColor = uMaterialColor * uGlobalTint;
    } else {
        vec3 L = (uLightMode == 0)
            ? normalize(uLightDir)
            : normalize(uLightPos - worldPos);
        // Exact Half-Lambert formula from HgLambertShader*.vsa:
        // dp4 r0, vec4(N, 1.0), vec4(0.5 * L, 0.5) = 0.5 * dot(N, L) + 0.5
        float halfLambert = 0.5 * dot(worldNorm, L) + 0.5;
        vec3 lit = uAmbientColor + uLightColor * halfLambert;
        if (uUseVertexColor != 0) {
            lit *= aColor.rgb;
        }
        lit = min(lit, vec3(1.0));
        vColor = vec4(lit, 1.0) * uMaterialColor * uGlobalTint;
    }

    vec4 uv4 = vec4(aUV, 1.0, 1.0);
    vUV = vec2(dot(uv4, uUvRow0), dot(uv4, uUvRow1));
}
)GLSL";

constexpr const char* kHgFragmentShaderGlsl = R"GLSL(
#version 330 core

in vec4 vColor;
in vec2 vUV;

uniform sampler2D uTex0;
uniform float uAlphaTest;

out vec4 fragColor;

void main() {
    vec4 texel = texture(uTex0, vUV);
    vec4 color = vColor * texel;
    if (uAlphaTest > 0.0 && color.a < uAlphaTest) {
        discard;
    }
    fragColor = color;
}
)GLSL";

GLuint compile_shader(const osaka::gl::Functions& gl,
                      GLenum type,
                      const char* src,
                      std::string* error_out) {
    GLuint shader = gl.CreateShader(type);
    const std::string gl_src = osaka::gl::make_shader_source(src);
    const char* gl_src_ptr = gl_src.c_str();
    gl.ShaderSource(shader, 1, &gl_src_ptr, nullptr);
    gl.CompileShader(shader);

    GLint status = 0;
    gl.GetShaderiv(shader, GL_COMPILE_STATUS, &status);
    if (status == GL_FALSE) {
        GLint log_len = 0;
        gl.GetShaderiv(shader, GL_INFO_LOG_LENGTH, &log_len);
        std::string log(static_cast<size_t>(log_len > 0 ? log_len : 1), '\0');
        if (log_len > 0) {
            gl.GetShaderInfoLog(shader, log_len, nullptr, log.data());
        }
        if (error_out) {
            *error_out = "GLSL compile failed: " + log;
        }
        gl.DeleteShader(shader);
        return 0;
    }
    return shader;
}

} // namespace

const char* hg_vertex_shader_glsl() {
    return kHgVertexShaderGlsl;
}

const char* hg_fragment_shader_glsl() {
    return kHgFragmentShaderGlsl;
}

bool HgShaderProgram::create(const osaka::gl::Functions& gl, std::string* error_out) {
    destroy(gl);

    GLuint vs = compile_shader(gl, GL_VERTEX_SHADER, kHgVertexShaderGlsl, error_out);
    if (vs == 0) {
        return false;
    }
    GLuint fs = compile_shader(gl, GL_FRAGMENT_SHADER, kHgFragmentShaderGlsl, error_out);
    if (fs == 0) {
        gl.DeleteShader(vs);
        return false;
    }

    program = gl.CreateProgram();
    gl.AttachShader(program, vs);
    gl.AttachShader(program, fs);
    gl.LinkProgram(program);

    gl.DeleteShader(vs);
    gl.DeleteShader(fs);

    GLint linked = 0;
    gl.GetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked == GL_FALSE) {
        GLint log_len = 0;
        gl.GetProgramiv(program, GL_INFO_LOG_LENGTH, &log_len);
        std::string log(static_cast<size_t>(log_len > 0 ? log_len : 1), '\0');
        if (log_len > 0) {
            gl.GetProgramInfoLog(program, log_len, nullptr, log.data());
        }
        if (error_out) {
            *error_out = "GLSL link failed: " + log;
        }
        gl.DeleteProgram(program);
        program = 0;
        return false;
    }

    u_model = gl.GetUniformLocation(program, "uModel");
    u_view_proj = gl.GetUniformLocation(program, "uViewProj");
    u_bones = gl.GetUniformLocation(program, "uBones");
    u_weight_count = gl.GetUniformLocation(program, "uWeightCount");
    u_use_vertex_color = gl.GetUniformLocation(program, "uUseVertexColor");
    u_constant_mode = gl.GetUniformLocation(program, "uConstantMode");
    u_light_mode = gl.GetUniformLocation(program, "uLightMode");
    u_light_dir = gl.GetUniformLocation(program, "uLightDir");
    u_light_pos = gl.GetUniformLocation(program, "uLightPos");
    u_ambient_color = gl.GetUniformLocation(program, "uAmbientColor");
    u_light_color = gl.GetUniformLocation(program, "uLightColor");
    u_material_color = gl.GetUniformLocation(program, "uMaterialColor");
    u_global_tint = gl.GetUniformLocation(program, "uGlobalTint");
    u_uv_row0 = gl.GetUniformLocation(program, "uUvRow0");
    u_uv_row1 = gl.GetUniformLocation(program, "uUvRow1");
    u_tex0 = gl.GetUniformLocation(program, "uTex0");
    u_alpha_test = gl.GetUniformLocation(program, "uAlphaTest");
    return true;
}

void HgShaderProgram::destroy(const osaka::gl::Functions& gl) {
    if (program != 0) {
        gl.DeleteProgram(program);
        program = 0;
    }
}

} // namespace osaka::render
