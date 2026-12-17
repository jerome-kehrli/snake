// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#include "fake_gl.h"

#include <cstring>
#include <stdexcept>

FakeGl* FakeGl::current = nullptr;

namespace {

FakeGl& F() { return *FakeGl::current; }
void rec(const char* name) { if (FakeGl::current) FakeGl::current->calls.emplace_back(name); }

template <class T> T zero() { return T(); }
template <> void zero<void>() {}

// Every entry point: records the call, does nothing, returns zero.
#define FAKE_DEFAULT(ret, name, params) \
    ret SNAKE_GLAPI fakeDefault##name params { rec("gl" #name); return zero<ret>(); }
SNAKE_GL_FUNCTIONS(FAKE_DEFAULT)
#undef FAKE_DEFAULT

// The ones with a behaviour.
#define GEN_DELETE(Name, kind) \
    void SNAKE_GLAPI fakeGen##Name(GLsizei n, GLuint* ids) \
    { rec("glGen" #Name); for (GLsizei i = 0; i < n; ++i) ids[i] = F().newObject(kind); } \
    void SNAKE_GLAPI fakeDelete##Name(GLsizei n, const GLuint* ids) \
    { rec("glDelete" #Name); for (GLsizei i = 0; i < n; ++i) F().dropObject(kind, ids[i]); }
GEN_DELETE(Buffers, "buffers")
GEN_DELETE(Textures, "textures")
GEN_DELETE(VertexArrays, "vertexArrays")
GEN_DELETE(Framebuffers, "framebuffers")
GEN_DELETE(Renderbuffers, "renderbuffers")
GEN_DELETE(Queries, "queries")
#undef GEN_DELETE

GLuint SNAKE_GLAPI fakeCreateShader(GLenum type)
{
    rec("glCreateShader");
    const GLuint id = F().newObject("shaders");
    F().sources.push_back({ id, type, std::string() });
    return id;
}
void SNAKE_GLAPI fakeDeleteShader(GLuint id) { rec("glDeleteShader"); F().dropObject("shaders", id); }
GLuint SNAKE_GLAPI fakeCreateProgram() { rec("glCreateProgram"); return F().newObject("programs"); }
void SNAKE_GLAPI fakeDeleteProgram(GLuint id) { rec("glDeleteProgram"); F().dropObject("programs", id); }

void SNAKE_GLAPI fakeShaderSource(GLuint shader, GLsizei count, const GLchar* const* string, const GLint* length)
{
    rec("glShaderSource");
    std::string all;
    for (GLsizei i = 0; i < count; ++i) all += length ? std::string(string[i], static_cast<size_t>(length[i])) : std::string(string[i]);
    for (auto& s : F().sources)
        if (s.id == shader) s.source = all;
}

void writeLog(GLsizei bufSize, GLsizei* length, GLchar* log)
{
    const std::string& text = F().errorLog;
    const size_t n = bufSize > 0 ? std::min(text.size(), static_cast<size_t>(bufSize - 1)) : 0;
    if (log && bufSize > 0) {
        std::memcpy(log, text.data(), n);
        log[n] = 0;
    }
    if (length) *length = static_cast<GLsizei>(n);
}

bool compileFails(GLuint shader)
{
    if (!F().failCompile) return false;
    if (F().failCompileType == 0) return true;
    for (const auto& s : F().sources)
        if (s.id == shader) return s.type == F().failCompileType;
    return false;
}

void SNAKE_GLAPI fakeGetShaderiv(GLuint shader, GLenum pname, GLint* params)
{
    rec("glGetShaderiv");
    const bool fails = compileFails(shader);
    if (pname == GL_COMPILE_STATUS) *params = fails ? 0 : 1;
    else if (pname == GL_INFO_LOG_LENGTH) *params = fails ? static_cast<GLint>(F().errorLog.size() + 1) : 0;
    else *params = 0;
}
void SNAKE_GLAPI fakeGetShaderInfoLog(GLuint, GLsizei bufSize, GLsizei* length, GLchar* log)
{
    rec("glGetShaderInfoLog");
    writeLog(bufSize, length, log);
}
void SNAKE_GLAPI fakeGetProgramiv(GLuint, GLenum pname, GLint* params)
{
    rec("glGetProgramiv");
    if (pname == GL_LINK_STATUS) *params = F().failLink ? 0 : 1;
    else if (pname == GL_INFO_LOG_LENGTH) *params = F().failLink ? static_cast<GLint>(F().errorLog.size() + 1) : 0;
    else *params = 0;
}
void SNAKE_GLAPI fakeGetProgramInfoLog(GLuint, GLsizei bufSize, GLsizei* length, GLchar* log)
{
    rec("glGetProgramInfoLog");
    writeLog(bufSize, length, log);
}

GLint SNAKE_GLAPI fakeGetUniformLocation(GLuint, const GLchar* name)
{
    rec("glGetUniformLocation");
    F().uniformNamesAsked.insert(name);
    return F().locationOf(name);
}
void setUniform(GLint location, std::vector<float> v)
{
    if (location < 0) return;
    F().uniforms[F().uniformName(location)] = std::move(v);
}
void SNAKE_GLAPI fakeUniform1i(GLint l, GLint a) { rec("glUniform1i"); setUniform(l, { static_cast<float>(a) }); }
void SNAKE_GLAPI fakeUniform1f(GLint l, GLfloat a) { rec("glUniform1f"); setUniform(l, { a }); }
void SNAKE_GLAPI fakeUniform2f(GLint l, GLfloat a, GLfloat b) { rec("glUniform2f"); setUniform(l, { a, b }); }
void SNAKE_GLAPI fakeUniform3f(GLint l, GLfloat a, GLfloat b, GLfloat c) { rec("glUniform3f"); setUniform(l, { a, b, c }); }
void SNAKE_GLAPI fakeUniform4f(GLint l, GLfloat a, GLfloat b, GLfloat c, GLfloat d) { rec("glUniform4f"); setUniform(l, { a, b, c, d }); }
void SNAKE_GLAPI fakeUniformMatrix4fv(GLint l, GLsizei count, GLboolean, const GLfloat* v)
{
    rec("glUniformMatrix4fv");
    setUniform(l, std::vector<float>(v, v + 16 * count));
}
void SNAKE_GLAPI fakeUniformMatrix3fv(GLint l, GLsizei count, GLboolean, const GLfloat* v)
{
    rec("glUniformMatrix3fv");
    setUniform(l, std::vector<float>(v, v + 9 * count));
}
void SNAKE_GLAPI fakeUniform2fv(GLint l, GLsizei count, const GLfloat* v)
{
    rec("glUniform2fv");
    setUniform(l, std::vector<float>(v, v + 2 * count));
}

void SNAKE_GLAPI fakeBufferData(GLenum, GLsizeiptr size, const void*, GLenum)
{
    rec("glBufferData");
    F().bufferSizes.push_back(static_cast<long long>(size));
}
void SNAKE_GLAPI fakeTexImage2D(GLenum, GLint, GLint internalformat, GLsizei w, GLsizei h, GLint, GLenum, GLenum, const void*)
{
    rec("glTexImage2D");
    F().textures.push_back({ w, h, static_cast<unsigned>(internalformat) });
}
void SNAKE_GLAPI fakeDrawArrays(GLenum mode, GLint, GLsizei count)
{
    rec("glDrawArrays");
    ++F().drawCalls;
    F().drawnElements += count;
    if (mode == 0x0000) F().drawnPoints += count;   // GL_POINTS
}
void SNAKE_GLAPI fakeDrawElements(GLenum, GLsizei count, GLenum, const void*)
{
    rec("glDrawElements");
    ++F().drawCalls;
    F().drawnElements += count;
}
void SNAKE_GLAPI fakeDrawArraysInstanced(GLenum, GLint, GLsizei count, GLsizei instances)
{
    rec("glDrawArraysInstanced");
    ++F().drawCalls;
    F().drawnElements += static_cast<long long>(count) * instances;
}
void SNAKE_GLAPI fakeEnable(GLenum cap) { rec("glEnable"); F().enabled.insert(cap); }
void SNAKE_GLAPI fakeDisable(GLenum cap) { rec("glDisable"); F().enabled.erase(cap); }
void SNAKE_GLAPI fakeViewport(GLint x, GLint y, GLsizei w, GLsizei h)
{
    rec("glViewport");
    F().viewport[0] = x; F().viewport[1] = y; F().viewport[2] = w; F().viewport[3] = h;
}
GLenum SNAKE_GLAPI fakeCheckFramebufferStatus(GLenum) { rec("glCheckFramebufferStatus"); return F().framebufferStatus; }
const GLubyte* SNAKE_GLAPI fakeGetString(GLenum)
{
    rec("glGetString");
    return reinterpret_cast<const GLubyte*>("FakeGL 3.3");
}
void SNAKE_GLAPI fakeGetIntegerv(GLenum, GLint* data) { rec("glGetIntegerv"); *data = 0; }
void SNAKE_GLAPI fakeGetQueryObjectui64v(GLuint, GLenum, GLuint64* params) { rec("glGetQueryObjectui64v"); *params = 1000; }

struct Entry { const char* name; gl::GenericProc proc; };

gl::GenericProc lookup(const char* name)
{
#define P(f) reinterpret_cast<gl::GenericProc>(&f)
    static const Entry custom[] = {
        { "glGenBuffers", P(fakeGenBuffers) }, { "glDeleteBuffers", P(fakeDeleteBuffers) },
        { "glGenTextures", P(fakeGenTextures) }, { "glDeleteTextures", P(fakeDeleteTextures) },
        { "glGenVertexArrays", P(fakeGenVertexArrays) }, { "glDeleteVertexArrays", P(fakeDeleteVertexArrays) },
        { "glGenFramebuffers", P(fakeGenFramebuffers) }, { "glDeleteFramebuffers", P(fakeDeleteFramebuffers) },
        { "glGenRenderbuffers", P(fakeGenRenderbuffers) }, { "glDeleteRenderbuffers", P(fakeDeleteRenderbuffers) },
        { "glGenQueries", P(fakeGenQueries) }, { "glDeleteQueries", P(fakeDeleteQueries) },
        { "glCreateShader", P(fakeCreateShader) }, { "glDeleteShader", P(fakeDeleteShader) },
        { "glCreateProgram", P(fakeCreateProgram) }, { "glDeleteProgram", P(fakeDeleteProgram) },
        { "glShaderSource", P(fakeShaderSource) },
        { "glGetShaderiv", P(fakeGetShaderiv) }, { "glGetShaderInfoLog", P(fakeGetShaderInfoLog) },
        { "glGetProgramiv", P(fakeGetProgramiv) }, { "glGetProgramInfoLog", P(fakeGetProgramInfoLog) },
        { "glGetUniformLocation", P(fakeGetUniformLocation) },
        { "glUniform1i", P(fakeUniform1i) }, { "glUniform1f", P(fakeUniform1f) },
        { "glUniform2f", P(fakeUniform2f) }, { "glUniform3f", P(fakeUniform3f) },
        { "glUniform4f", P(fakeUniform4f) }, { "glUniformMatrix4fv", P(fakeUniformMatrix4fv) },
        { "glUniformMatrix3fv", P(fakeUniformMatrix3fv) }, { "glUniform2fv", P(fakeUniform2fv) },
        { "glBufferData", P(fakeBufferData) }, { "glTexImage2D", P(fakeTexImage2D) },
        { "glDrawArrays", P(fakeDrawArrays) }, { "glDrawElements", P(fakeDrawElements) },
        { "glDrawArraysInstanced", P(fakeDrawArraysInstanced) },
        { "glEnable", P(fakeEnable) }, { "glDisable", P(fakeDisable) }, { "glViewport", P(fakeViewport) },
        { "glCheckFramebufferStatus", P(fakeCheckFramebufferStatus) },
        { "glGetString", P(fakeGetString) }, { "glGetIntegerv", P(fakeGetIntegerv) },
        { "glGetQueryObjectui64v", P(fakeGetQueryObjectui64v) },
    };
    for (const Entry& e : custom)
        if (std::strcmp(e.name, name) == 0) return e.proc;
#define FAKE_ENTRY(ret, fn, params) \
    if (std::strcmp(name, "gl" #fn) == 0) return P(fakeDefault##fn);
    SNAKE_GL_FUNCTIONS(FAKE_ENTRY)
#undef FAKE_ENTRY
#undef P
    return nullptr;
}

} // namespace

FakeGl::FakeGl()
{
    if (current) throw std::logic_error("only one FakeGl at a time");
    current = this;
    const char* missing = nullptr;
    if (!gl::load(&lookup, &missing)) throw std::logic_error(std::string("fake GL lacks ") + missing);
}

FakeGl::~FakeGl()
{
    current = nullptr;
}

int FakeGl::count(const std::string& name) const
{
    int n = 0;
    for (const auto& c : calls) n += c == name;
    return n;
}

int FakeGl::created(const std::string& kind) const
{
    auto it = created_.find(kind);
    return it == created_.end() ? 0 : it->second;
}

int FakeGl::deleted(const std::string& kind) const
{
    auto it = deleted_.find(kind);
    return it == deleted_.end() ? 0 : it->second;
}

int FakeGl::live(const std::string& kind) const
{
    auto it = live_.find(kind);
    return it == live_.end() ? 0 : static_cast<int>(it->second.size());
}

int FakeGl::liveTotal() const
{
    int n = 0;
    for (const auto& k : live_) n += static_cast<int>(k.second.size());
    return n;
}

unsigned FakeGl::newObject(const std::string& kind)
{
    const unsigned id = next_++;
    live_[kind].insert(id);
    ++created_[kind];
    return id;
}

void FakeGl::dropObject(const std::string& kind, unsigned id)
{
    if (id == 0) return;   // deleting 0 is allowed and does nothing
    ++deleted_[kind];
    live_[kind].erase(id);
}

int FakeGl::locationOf(const std::string& name)
{
    auto it = locations_.find(name);
    if (it != locations_.end()) return it->second;
    const int l = static_cast<int>(locations_.size());
    locations_[name] = l;
    return l;
}

std::string FakeGl::uniformName(int location) const
{
    for (const auto& l : locations_)
        if (l.second == location) return l.first;
    return std::string();
}
