#pragma once

// Minimal cross-platform OpenGL 3.3 Core loader backed by SDL_GL_GetProcAddress.
// Avoids external code generators while keeping Linux and Windows builds self-contained.

#include <string>

#if defined(__ANDROID__)
// Android: OpenGL ES 3.0. libGLESv3 exports every entry point directly, so the
// Functions table is bound to those symbols instead of being resolved at runtime.
#include <GLES3/gl3.h>
#define OSAKA_GLES 1

typedef decltype(&glGenVertexArrays) PFNGLGENVERTEXARRAYSPROC;
typedef decltype(&glBindVertexArray) PFNGLBINDVERTEXARRAYPROC;
typedef decltype(&glDeleteVertexArrays) PFNGLDELETEVERTEXARRAYSPROC;
typedef decltype(&glGenBuffers) PFNGLGENBUFFERSPROC;
typedef decltype(&glBindBuffer) PFNGLBINDBUFFERPROC;
typedef decltype(&glBufferData) PFNGLBUFFERDATAPROC;
typedef decltype(&glBufferSubData) PFNGLBUFFERSUBDATAPROC;
typedef decltype(&glDeleteBuffers) PFNGLDELETEBUFFERSPROC;
typedef decltype(&glEnableVertexAttribArray) PFNGLENABLEVERTEXATTRIBARRAYPROC;
typedef decltype(&glVertexAttribPointer) PFNGLVERTEXATTRIBPOINTERPROC;
typedef decltype(&glVertexAttribIPointer) PFNGLVERTEXATTRIBIPOINTERPROC;
typedef decltype(&glCreateShader) PFNGLCREATESHADERPROC;
typedef decltype(&glShaderSource) PFNGLSHADERSOURCEPROC;
typedef decltype(&glCompileShader) PFNGLCOMPILESHADERPROC;
typedef decltype(&glGetShaderiv) PFNGLGETSHADERIVPROC;
typedef decltype(&glGetShaderInfoLog) PFNGLGETSHADERINFOLOGPROC;
typedef decltype(&glDeleteShader) PFNGLDELETESHADERPROC;
typedef decltype(&glCreateProgram) PFNGLCREATEPROGRAMPROC;
typedef decltype(&glAttachShader) PFNGLATTACHSHADERPROC;
typedef decltype(&glLinkProgram) PFNGLLINKPROGRAMPROC;
typedef decltype(&glGetProgramiv) PFNGLGETPROGRAMIVPROC;
typedef decltype(&glGetProgramInfoLog) PFNGLGETPROGRAMINFOLOGPROC;
typedef decltype(&glUseProgram) PFNGLUSEPROGRAMPROC;
typedef decltype(&glDeleteProgram) PFNGLDELETEPROGRAMPROC;
typedef decltype(&glGetUniformLocation) PFNGLGETUNIFORMLOCATIONPROC;
typedef decltype(&glUniform1i) PFNGLUNIFORM1IPROC;
typedef decltype(&glUniform1f) PFNGLUNIFORM1FPROC;
typedef decltype(&glUniform3fv) PFNGLUNIFORM3FVPROC;
typedef decltype(&glUniform4fv) PFNGLUNIFORM4FVPROC;
typedef decltype(&glUniformMatrix4fv) PFNGLUNIFORMMATRIX4FVPROC;
typedef decltype(&glActiveTexture) PFNGLACTIVETEXTUREPROC;
typedef decltype(&glGenerateMipmap) PFNGLGENERATEMIPMAPPROC;
#else
#define GL_GLEXT_PROTOTYPES 0
#include <SDL_opengl.h>
#include <SDL_opengl_glext.h>
#endif

namespace osaka::gl {

struct Functions {
    PFNGLGENVERTEXARRAYSPROC GenVertexArrays = nullptr;
    PFNGLBINDVERTEXARRAYPROC BindVertexArray = nullptr;
    PFNGLDELETEVERTEXARRAYSPROC DeleteVertexArrays = nullptr;

    PFNGLGENBUFFERSPROC GenBuffers = nullptr;
    PFNGLBINDBUFFERPROC BindBuffer = nullptr;
    PFNGLBUFFERDATAPROC BufferData = nullptr;
    PFNGLBUFFERSUBDATAPROC BufferSubData = nullptr;
    PFNGLDELETEBUFFERSPROC DeleteBuffers = nullptr;

    PFNGLENABLEVERTEXATTRIBARRAYPROC EnableVertexAttribArray = nullptr;
    PFNGLVERTEXATTRIBPOINTERPROC VertexAttribPointer = nullptr;
    PFNGLVERTEXATTRIBIPOINTERPROC VertexAttribIPointer = nullptr;

    PFNGLCREATESHADERPROC CreateShader = nullptr;
    PFNGLSHADERSOURCEPROC ShaderSource = nullptr;
    PFNGLCOMPILESHADERPROC CompileShader = nullptr;
    PFNGLGETSHADERIVPROC GetShaderiv = nullptr;
    PFNGLGETSHADERINFOLOGPROC GetShaderInfoLog = nullptr;
    PFNGLDELETESHADERPROC DeleteShader = nullptr;

    PFNGLCREATEPROGRAMPROC CreateProgram = nullptr;
    PFNGLATTACHSHADERPROC AttachShader = nullptr;
    PFNGLLINKPROGRAMPROC LinkProgram = nullptr;
    PFNGLGETPROGRAMIVPROC GetProgramiv = nullptr;
    PFNGLGETPROGRAMINFOLOGPROC GetProgramInfoLog = nullptr;
    PFNGLUSEPROGRAMPROC UseProgram = nullptr;
    PFNGLDELETEPROGRAMPROC DeleteProgram = nullptr;

    PFNGLGETUNIFORMLOCATIONPROC GetUniformLocation = nullptr;
    PFNGLUNIFORM1IPROC Uniform1i = nullptr;
    PFNGLUNIFORM1FPROC Uniform1f = nullptr;
    PFNGLUNIFORM3FVPROC Uniform3fv = nullptr;
    PFNGLUNIFORM4FVPROC Uniform4fv = nullptr;
    PFNGLUNIFORMMATRIX4FVPROC UniformMatrix4fv = nullptr;

    PFNGLACTIVETEXTUREPROC ActiveTexture = nullptr;
    PFNGLGENERATEMIPMAPPROC GenerateMipmap = nullptr;
};

// Loads required OpenGL 3.3 Core function pointers from the current SDL GL context.
// Returns false if any required symbol is unavailable.
bool load(Functions& out_funcs);

// Rewrites the desktop "#version 330 core" header to "#version 300 es" when building for
// GLES (with the mandatory default precision statements). Returns the source unchanged on desktop.
std::string make_shader_source(const char* src);

} // namespace osaka::gl
