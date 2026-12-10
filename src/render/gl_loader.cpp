#include "render/gl_loader.h"

#include <SDL.h>

#include <cstdio>

namespace osaka::gl {

namespace {

template <typename FnPtr>
bool load_proc(FnPtr& target, const char* name) {
    void* addr = SDL_GL_GetProcAddress(name);
    if (addr == nullptr) {
        std::fprintf(stderr, "[gl_loader] Missing OpenGL 3.3 symbol: %s\n", name);
        return false;
    }
    target = reinterpret_cast<FnPtr>(addr);
    return true;
}

} // namespace

bool load(Functions& out_funcs) {
#if defined(OSAKA_GLES)
    out_funcs.GenVertexArrays = &glGenVertexArrays;
    out_funcs.BindVertexArray = &glBindVertexArray;
    out_funcs.DeleteVertexArrays = &glDeleteVertexArrays;
    out_funcs.GenBuffers = &glGenBuffers;
    out_funcs.BindBuffer = &glBindBuffer;
    out_funcs.BufferData = &glBufferData;
    out_funcs.BufferSubData = &glBufferSubData;
    out_funcs.DeleteBuffers = &glDeleteBuffers;
    out_funcs.EnableVertexAttribArray = &glEnableVertexAttribArray;
    out_funcs.VertexAttribPointer = &glVertexAttribPointer;
    out_funcs.VertexAttribIPointer = &glVertexAttribIPointer;
    out_funcs.CreateShader = &glCreateShader;
    out_funcs.ShaderSource = &glShaderSource;
    out_funcs.CompileShader = &glCompileShader;
    out_funcs.GetShaderiv = &glGetShaderiv;
    out_funcs.GetShaderInfoLog = &glGetShaderInfoLog;
    out_funcs.DeleteShader = &glDeleteShader;
    out_funcs.CreateProgram = &glCreateProgram;
    out_funcs.AttachShader = &glAttachShader;
    out_funcs.LinkProgram = &glLinkProgram;
    out_funcs.GetProgramiv = &glGetProgramiv;
    out_funcs.GetProgramInfoLog = &glGetProgramInfoLog;
    out_funcs.UseProgram = &glUseProgram;
    out_funcs.DeleteProgram = &glDeleteProgram;
    out_funcs.GetUniformLocation = &glGetUniformLocation;
    out_funcs.Uniform1i = &glUniform1i;
    out_funcs.Uniform1f = &glUniform1f;
    out_funcs.Uniform3fv = &glUniform3fv;
    out_funcs.Uniform4fv = &glUniform4fv;
    out_funcs.UniformMatrix4fv = &glUniformMatrix4fv;
    out_funcs.ActiveTexture = &glActiveTexture;
    out_funcs.GenerateMipmap = &glGenerateMipmap;
    return true;
#else
    bool ok = true;
    ok &= load_proc(out_funcs.GenVertexArrays, "glGenVertexArrays");
    ok &= load_proc(out_funcs.BindVertexArray, "glBindVertexArray");
    ok &= load_proc(out_funcs.DeleteVertexArrays, "glDeleteVertexArrays");

    ok &= load_proc(out_funcs.GenBuffers, "glGenBuffers");
    ok &= load_proc(out_funcs.BindBuffer, "glBindBuffer");
    ok &= load_proc(out_funcs.BufferData, "glBufferData");
    ok &= load_proc(out_funcs.BufferSubData, "glBufferSubData");
    ok &= load_proc(out_funcs.DeleteBuffers, "glDeleteBuffers");

    ok &= load_proc(out_funcs.EnableVertexAttribArray, "glEnableVertexAttribArray");
    ok &= load_proc(out_funcs.VertexAttribPointer, "glVertexAttribPointer");
    ok &= load_proc(out_funcs.VertexAttribIPointer, "glVertexAttribIPointer");

    ok &= load_proc(out_funcs.CreateShader, "glCreateShader");
    ok &= load_proc(out_funcs.ShaderSource, "glShaderSource");
    ok &= load_proc(out_funcs.CompileShader, "glCompileShader");
    ok &= load_proc(out_funcs.GetShaderiv, "glGetShaderiv");
    ok &= load_proc(out_funcs.GetShaderInfoLog, "glGetShaderInfoLog");
    ok &= load_proc(out_funcs.DeleteShader, "glDeleteShader");

    ok &= load_proc(out_funcs.CreateProgram, "glCreateProgram");
    ok &= load_proc(out_funcs.AttachShader, "glAttachShader");
    ok &= load_proc(out_funcs.LinkProgram, "glLinkProgram");
    ok &= load_proc(out_funcs.GetProgramiv, "glGetProgramiv");
    ok &= load_proc(out_funcs.GetProgramInfoLog, "glGetProgramInfoLog");
    ok &= load_proc(out_funcs.UseProgram, "glUseProgram");
    ok &= load_proc(out_funcs.DeleteProgram, "glDeleteProgram");

    ok &= load_proc(out_funcs.GetUniformLocation, "glGetUniformLocation");
    ok &= load_proc(out_funcs.Uniform1i, "glUniform1i");
    ok &= load_proc(out_funcs.Uniform1f, "glUniform1f");
    ok &= load_proc(out_funcs.Uniform3fv, "glUniform3fv");
    ok &= load_proc(out_funcs.Uniform4fv, "glUniform4fv");
    ok &= load_proc(out_funcs.UniformMatrix4fv, "glUniformMatrix4fv");

    ok &= load_proc(out_funcs.ActiveTexture, "glActiveTexture");
    ok &= load_proc(out_funcs.GenerateMipmap, "glGenerateMipmap");
    return ok;
#endif
}

std::string make_shader_source(const char* src) {
#if defined(OSAKA_GLES)
    std::string out(src);
    // GLSL ES requires #version to be the first statement: no leading newline or comment.
    // Our raw shader literals start with a newline, which desktop drivers tolerate but
    // strict ES compilers reject.
    const std::string desktop_version = "#version 330 core";
    const size_t pos = out.find(desktop_version);
    if (pos == std::string::npos) {
        return out;
    }
    out.erase(0, pos);
    out.replace(0, desktop_version.size(),
                "#version 300 es\nprecision highp float;\nprecision highp int;");
    return out;
#else
    return std::string(src);
#endif
}

} // namespace osaka::gl
