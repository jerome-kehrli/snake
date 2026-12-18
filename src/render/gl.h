// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

// Minimal, self-contained OpenGL 3.3 core profile loader.
//
// Only the entry points and constants used by the game are declared. Every
// function is fetched at runtime through the window toolkit, which avoids any
// dependency on platform GL headers (Windows only ships OpenGL 1.1 ones) and
// on loader generators.

#pragma once

#include <cstddef>

#if defined(_WIN32) && !defined(__CYGWIN__)
#define SNAKE_GLAPI __stdcall
#else
#define SNAKE_GLAPI
#endif

typedef unsigned int GLenum;
typedef unsigned int GLbitfield;
typedef unsigned int GLuint;
typedef unsigned long long GLuint64;
typedef int GLint;
typedef int GLsizei;
typedef unsigned char GLboolean;
typedef unsigned char GLubyte;
typedef float GLfloat;
typedef char GLchar;
typedef std::ptrdiff_t GLsizeiptr;
typedef std::ptrdiff_t GLintptr;

// --- constants ----------------------------------------------------------------
#define GL_FALSE                          0
#define GL_TRUE                           1
#define GL_NONE                           0
#define GL_ZERO                           0
#define GL_ONE                            1
#define GL_NO_ERROR                       0

#define GL_DEPTH_BUFFER_BIT               0x00000100
#define GL_COLOR_BUFFER_BIT               0x00004000

#define GL_POINTS                         0x0000
#define GL_LINES                          0x0001
#define GL_LINE_STRIP                     0x0003
#define GL_TRIANGLES                      0x0004
#define GL_TRIANGLE_STRIP                 0x0005

#define GL_LESS                           0x0201
#define GL_LEQUAL                         0x0203
#define GL_GREATER                        0x0204
#define GL_SRC_ALPHA                      0x0302
#define GL_ONE_MINUS_SRC_ALPHA            0x0303
#define GL_FRONT                          0x0404
#define GL_BACK                           0x0405
#define GL_CCW                            0x0901

#define GL_CULL_FACE                      0x0B44
#define GL_DEPTH_TEST                     0x0B71
#define GL_BLEND                          0x0BE2
#define GL_TEXTURE_2D                     0x0DE1
#define GL_POLYGON_OFFSET_FILL            0x8037
#define GL_SCISSOR_TEST                   0x0C11
#define GL_MULTISAMPLE                    0x809D
#define GL_PROGRAM_POINT_SIZE             0x8642

#define GL_UNSIGNED_BYTE                  0x1401
#define GL_UNSIGNED_SHORT                 0x1403
#define GL_UNSIGNED_INT                   0x1405
#define GL_FLOAT                          0x1406

#define GL_DEPTH_COMPONENT                0x1902
#define GL_RGB                            0x1907
#define GL_RGBA                           0x1908
#define GL_RGBA8                          0x8058
#define GL_DEPTH_COMPONENT24              0x81A6

#define GL_VENDOR                         0x1F00
#define GL_RENDERER                       0x1F01
#define GL_TIME_ELAPSED                   0x88BF
#define GL_QUERY_RESULT                   0x8866
#define GL_VERSION                        0x1F02
#define GL_SHADING_LANGUAGE_VERSION       0x8B8C

#define GL_NEAREST                        0x2600
#define GL_LINEAR                         0x2601
#define GL_LINEAR_MIPMAP_LINEAR           0x2703
#define GL_TEXTURE_MAG_FILTER             0x2800
#define GL_TEXTURE_MIN_FILTER             0x2801
#define GL_TEXTURE_WRAP_S                 0x2802
#define GL_TEXTURE_WRAP_T                 0x2803
#define GL_TEXTURE_BORDER_COLOR           0x1004
#define GL_CLAMP_TO_BORDER                0x812D
#define GL_CLAMP_TO_EDGE                  0x812F
#define GL_TEXTURE0                       0x84C0
#define GL_TEXTURE_COMPARE_MODE           0x884C
#define GL_TEXTURE_COMPARE_FUNC           0x884D
#define GL_COMPARE_REF_TO_TEXTURE         0x884E

#define GL_ARRAY_BUFFER                   0x8892
#define GL_ELEMENT_ARRAY_BUFFER           0x8893
#define GL_STREAM_DRAW                    0x88E0
#define GL_STATIC_DRAW                    0x88E4
#define GL_DYNAMIC_DRAW                   0x88E8
#define GL_STREAM_READ                    0x88E1
#define GL_PIXEL_PACK_BUFFER              0x88EB
#define GL_MAP_READ_BIT                   0x0001

#define GL_FRAGMENT_SHADER                0x8B30
#define GL_VERTEX_SHADER                  0x8B31
#define GL_COMPILE_STATUS                 0x8B81
#define GL_LINK_STATUS                    0x8B82
#define GL_INFO_LOG_LENGTH                0x8B84

#define GL_READ_FRAMEBUFFER               0x8CA8
#define GL_DRAW_FRAMEBUFFER               0x8CA9
#define GL_FRAMEBUFFER_COMPLETE           0x8CD5
#define GL_COLOR_ATTACHMENT0              0x8CE0
#define GL_DEPTH_ATTACHMENT               0x8D00
#define GL_FRAMEBUFFER                    0x8D40
#define GL_RENDERBUFFER                   0x8D41
#define GL_PACK_ALIGNMENT                 0x0D05
#define GL_UNPACK_ALIGNMENT               0x0CF5
#define GL_CLIP_DISTANCE0                 0x3000
#define GL_RED                            0x1903
#define GL_R8                             0x8229
#define GL_RGBA16F                        0x881A
#define GL_HALF_FLOAT                     0x140B
#define GL_REPEAT                         0x2901
#define GL_DEPTH_COMPONENT32F             0x8CAC

// --- entry points ------------------------------------------------------------
// X(return type, name, parameter list)
#define SNAKE_GL_FUNCTIONS(X) \
    X(void, Clear, (GLbitfield mask)) \
    X(void, Finish, (void)) \
    X(void, GenQueries, (GLsizei n, GLuint* ids)) \
    X(void, DeleteQueries, (GLsizei n, const GLuint* ids)) \
    X(void, BeginQuery, (GLenum target, GLuint id)) \
    X(void, EndQuery, (GLenum target)) \
    X(void, GetQueryObjectui64v, (GLuint id, GLenum pname, GLuint64* params)) \
    X(void, ClearColor, (GLfloat r, GLfloat g, GLfloat b, GLfloat a)) \
    X(void, Viewport, (GLint x, GLint y, GLsizei w, GLsizei h)) \
    X(void, Scissor, (GLint x, GLint y, GLsizei w, GLsizei h)) \
    X(void, Enable, (GLenum cap)) \
    X(void, Disable, (GLenum cap)) \
    X(void, BlendFunc, (GLenum s, GLenum d)) \
    X(void, DepthMask, (GLboolean flag)) \
    X(void, DepthFunc, (GLenum func)) \
    X(void, CullFace, (GLenum mode)) \
    X(void, PolygonOffset, (GLfloat factor, GLfloat units)) \
    X(void, ColorMask, (GLboolean r, GLboolean g, GLboolean b, GLboolean a)) \
    X(const GLubyte*, GetString, (GLenum name)) \
    X(void, GetIntegerv, (GLenum pname, GLint* data)) \
    X(GLenum, GetError, (void)) \
    X(void, PixelStorei, (GLenum pname, GLint param)) \
    X(void, ReadPixels, (GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, void* data)) \
    X(void, DrawArrays, (GLenum mode, GLint first, GLsizei count)) \
    X(void, DrawElements, (GLenum mode, GLsizei count, GLenum type, const void* indices)) \
    X(void, GenTextures, (GLsizei n, GLuint* textures)) \
    X(void, DeleteTextures, (GLsizei n, const GLuint* textures)) \
    X(void, BindTexture, (GLenum target, GLuint texture)) \
    X(void, TexImage2D, (GLenum target, GLint level, GLint internalformat, GLsizei w, GLsizei h, GLint border, GLenum format, GLenum type, const void* pixels)) \
    X(void, TexParameteri, (GLenum target, GLenum pname, GLint param)) \
    X(void, TexParameterfv, (GLenum target, GLenum pname, const GLfloat* params)) \
    X(void, ActiveTexture, (GLenum texture)) \
    X(void, GenBuffers, (GLsizei n, GLuint* buffers)) \
    X(void, DeleteBuffers, (GLsizei n, const GLuint* buffers)) \
    X(void, BindBuffer, (GLenum target, GLuint buffer)) \
    X(void, BufferData, (GLenum target, GLsizeiptr size, const void* data, GLenum usage)) \
    X(void, BufferSubData, (GLenum target, GLintptr offset, GLsizeiptr size, const void* data)) \
    X(void, GenVertexArrays, (GLsizei n, GLuint* arrays)) \
    X(void, DeleteVertexArrays, (GLsizei n, const GLuint* arrays)) \
    X(void, BindVertexArray, (GLuint array)) \
    X(void, EnableVertexAttribArray, (GLuint index)) \
    X(void, VertexAttribPointer, (GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void* pointer)) \
    X(GLuint, CreateShader, (GLenum type)) \
    X(void, ShaderSource, (GLuint shader, GLsizei count, const GLchar* const* string, const GLint* length)) \
    X(void, CompileShader, (GLuint shader)) \
    X(void, GetShaderiv, (GLuint shader, GLenum pname, GLint* params)) \
    X(void, GetShaderInfoLog, (GLuint shader, GLsizei bufSize, GLsizei* length, GLchar* infoLog)) \
    X(void, DeleteShader, (GLuint shader)) \
    X(GLuint, CreateProgram, (void)) \
    X(void, AttachShader, (GLuint program, GLuint shader)) \
    X(void, BindAttribLocation, (GLuint program, GLuint index, const GLchar* name)) \
    X(void, LinkProgram, (GLuint program)) \
    X(void, GetProgramiv, (GLuint program, GLenum pname, GLint* params)) \
    X(void, GetProgramInfoLog, (GLuint program, GLsizei bufSize, GLsizei* length, GLchar* infoLog)) \
    X(void, DeleteProgram, (GLuint program)) \
    X(void, UseProgram, (GLuint program)) \
    X(GLint, GetUniformLocation, (GLuint program, const GLchar* name)) \
    X(void, Uniform1i, (GLint location, GLint v0)) \
    X(void, Uniform1f, (GLint location, GLfloat v0)) \
    X(void, Uniform2f, (GLint location, GLfloat v0, GLfloat v1)) \
    X(void, Uniform3f, (GLint location, GLfloat v0, GLfloat v1, GLfloat v2)) \
    X(void, Uniform4f, (GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3)) \
    X(void, UniformMatrix4fv, (GLint location, GLsizei count, GLboolean transpose, const GLfloat* value)) \
    X(void, UniformMatrix3fv, (GLint location, GLsizei count, GLboolean transpose, const GLfloat* value)) \
    X(void, GenFramebuffers, (GLsizei n, GLuint* framebuffers)) \
    X(void, DeleteFramebuffers, (GLsizei n, const GLuint* framebuffers)) \
    X(void, BindFramebuffer, (GLenum target, GLuint framebuffer)) \
    X(void, FramebufferTexture2D, (GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level)) \
    X(GLenum, CheckFramebufferStatus, (GLenum target)) \
    X(void, GenRenderbuffers, (GLsizei n, GLuint* renderbuffers)) \
    X(void, DeleteRenderbuffers, (GLsizei n, const GLuint* renderbuffers)) \
    X(void, BindRenderbuffer, (GLenum target, GLuint renderbuffer)) \
    X(void, RenderbufferStorage, (GLenum target, GLenum internalformat, GLsizei w, GLsizei h)) \
    X(void, RenderbufferStorageMultisample, (GLenum target, GLsizei samples, GLenum internalformat, GLsizei w, GLsizei h)) \
    X(void, FramebufferRenderbuffer, (GLenum target, GLenum attachment, GLenum renderbuffertarget, GLuint renderbuffer)) \
    X(void, BlitFramebuffer, (GLint sx0, GLint sy0, GLint sx1, GLint sy1, GLint dx0, GLint dy0, GLint dx1, GLint dy1, GLbitfield mask, GLenum filter)) \
    X(void, DrawBuffer, (GLenum buf)) \
    X(void, ReadBuffer, (GLenum src)) \
    X(void, DrawArraysInstanced, (GLenum mode, GLint first, GLsizei count, GLsizei instancecount)) \
    X(void, VertexAttribDivisor, (GLuint index, GLuint divisor)) \
    X(void, TexSubImage2D, (GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, const void* pixels)) \
    X(void, Uniform2fv, (GLint location, GLsizei count, const GLfloat* value)) \
    X(void*, MapBufferRange, (GLenum target, GLintptr offset, GLsizeiptr length, GLbitfield access)) \
    X(GLboolean, UnmapBuffer, (GLenum target))

#define SNAKE_GL_DECLARE(ret, name, params) \
    typedef ret (SNAKE_GLAPI *PFN_snake_gl##name) params; \
    extern PFN_snake_gl##name snake_gl##name;
SNAKE_GL_FUNCTIONS(SNAKE_GL_DECLARE)
#undef SNAKE_GL_DECLARE

// Map the usual names onto our pointers (prefixed to never clash with the
// symbols exported by the system GL library).
#define glClear snake_glClear
#define glClearColor snake_glClearColor
#define glViewport snake_glViewport
#define glScissor snake_glScissor
#define glEnable snake_glEnable
#define glDisable snake_glDisable
#define glBlendFunc snake_glBlendFunc
#define glDepthMask snake_glDepthMask
#define glDepthFunc snake_glDepthFunc
#define glCullFace snake_glCullFace
#define glPolygonOffset snake_glPolygonOffset
#define glFinish snake_glFinish
#define glGenQueries snake_glGenQueries
#define glDeleteQueries snake_glDeleteQueries
#define glBeginQuery snake_glBeginQuery
#define glEndQuery snake_glEndQuery
#define glGetQueryObjectui64v snake_glGetQueryObjectui64v
#define glColorMask snake_glColorMask
#define glGetString snake_glGetString
#define glGetIntegerv snake_glGetIntegerv
#define glGetError snake_glGetError
#define glPixelStorei snake_glPixelStorei
#define glReadPixels snake_glReadPixels
#define glDrawArrays snake_glDrawArrays
#define glDrawElements snake_glDrawElements
#define glGenTextures snake_glGenTextures
#define glDeleteTextures snake_glDeleteTextures
#define glBindTexture snake_glBindTexture
#define glTexImage2D snake_glTexImage2D
#define glTexParameteri snake_glTexParameteri
#define glTexParameterfv snake_glTexParameterfv
#define glActiveTexture snake_glActiveTexture
#define glGenBuffers snake_glGenBuffers
#define glDeleteBuffers snake_glDeleteBuffers
#define glBindBuffer snake_glBindBuffer
#define glBufferData snake_glBufferData
#define glBufferSubData snake_glBufferSubData
#define glGenVertexArrays snake_glGenVertexArrays
#define glDeleteVertexArrays snake_glDeleteVertexArrays
#define glBindVertexArray snake_glBindVertexArray
#define glEnableVertexAttribArray snake_glEnableVertexAttribArray
#define glVertexAttribPointer snake_glVertexAttribPointer
#define glCreateShader snake_glCreateShader
#define glShaderSource snake_glShaderSource
#define glCompileShader snake_glCompileShader
#define glGetShaderiv snake_glGetShaderiv
#define glGetShaderInfoLog snake_glGetShaderInfoLog
#define glDeleteShader snake_glDeleteShader
#define glCreateProgram snake_glCreateProgram
#define glAttachShader snake_glAttachShader
#define glBindAttribLocation snake_glBindAttribLocation
#define glLinkProgram snake_glLinkProgram
#define glGetProgramiv snake_glGetProgramiv
#define glGetProgramInfoLog snake_glGetProgramInfoLog
#define glDeleteProgram snake_glDeleteProgram
#define glUseProgram snake_glUseProgram
#define glGetUniformLocation snake_glGetUniformLocation
#define glUniform1i snake_glUniform1i
#define glUniform1f snake_glUniform1f
#define glUniform2f snake_glUniform2f
#define glUniform3f snake_glUniform3f
#define glUniform4f snake_glUniform4f
#define glUniformMatrix4fv snake_glUniformMatrix4fv
#define glUniformMatrix3fv snake_glUniformMatrix3fv
#define glGenFramebuffers snake_glGenFramebuffers
#define glDeleteFramebuffers snake_glDeleteFramebuffers
#define glBindFramebuffer snake_glBindFramebuffer
#define glFramebufferTexture2D snake_glFramebufferTexture2D
#define glCheckFramebufferStatus snake_glCheckFramebufferStatus
#define glGenRenderbuffers snake_glGenRenderbuffers
#define glDeleteRenderbuffers snake_glDeleteRenderbuffers
#define glBindRenderbuffer snake_glBindRenderbuffer
#define glRenderbufferStorage snake_glRenderbufferStorage
#define glRenderbufferStorageMultisample snake_glRenderbufferStorageMultisample
#define glFramebufferRenderbuffer snake_glFramebufferRenderbuffer
#define glBlitFramebuffer snake_glBlitFramebuffer
#define glDrawBuffer snake_glDrawBuffer
#define glReadBuffer snake_glReadBuffer
#define glDrawArraysInstanced snake_glDrawArraysInstanced
#define glVertexAttribDivisor snake_glVertexAttribDivisor
#define glTexSubImage2D snake_glTexSubImage2D
#define glUniform2fv snake_glUniform2fv
#define glMapBufferRange snake_glMapBufferRange
#define glUnmapBuffer snake_glUnmapBuffer

namespace gl {

typedef void (*GenericProc)(void);
typedef GenericProc (*ProcLoader)(const char* name);

// Loads every entry point. Returns false and fills `missing` with the name of
// the first function that could not be found.
bool load(ProcLoader loader, const char** missing);

} // namespace gl
