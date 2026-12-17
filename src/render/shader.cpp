// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#include "render/shader.h"

#include <cstring>
#include <stdexcept>
#include <vector>

#include <glm/gtc/type_ptr.hpp>

#include "render/mesh.h"

namespace render {

namespace {

GLuint compile(const std::string& name, GLenum type, const char* src)
{
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetShaderiv(s, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log(static_cast<size_t>(len > 1 ? len : 1));
        glGetShaderInfoLog(s, len, nullptr, log.data());
        glDeleteShader(s);
        throw std::runtime_error("Cannot compile " + name
            + (type == GL_VERTEX_SHADER ? " vertex" : " fragment") + " shader:\n" + log.data());
    }
    return s;
}

} // namespace

Shader::~Shader()
{
    if (program_) glDeleteProgram(program_);
}

void Shader::build(const char* name, const char* vertexSrc, const char* fragmentSrc)
{
    name_ = name;
    if (program_) {   // built again: the old program goes
        glDeleteProgram(program_);
        program_ = 0;
        locations_.clear();
    }
    GLuint vs = compile(name_, GL_VERTEX_SHADER, vertexSrc);
    GLuint fs = 0;
    try {
        fs = compile(name_, GL_FRAGMENT_SHADER, fragmentSrc);
    } catch (...) {
        glDeleteShader(vs);
        throw;
    }

    program_ = glCreateProgram();
    glAttachShader(program_, vs);
    glAttachShader(program_, fs);
    // Fixed attribute slots shared by every mesh (see mesh.h).
    glBindAttribLocation(program_, kAttribPosition, "aPosition");
    glBindAttribLocation(program_, kAttribNormal, "aNormal");
    glBindAttribLocation(program_, kAttribUV, "aUV");
    glBindAttribLocation(program_, kAttribTangent, "aTangent");
    glBindAttribLocation(program_, kAttribColor, "aColor");
    glBindAttribLocation(program_, kAttribBlade, "aBlade");
    glBindAttribLocation(program_, kAttribBlade2, "aBlade2");
    glLinkProgram(program_);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(program_, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetProgramiv(program_, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log(static_cast<size_t>(len > 1 ? len : 1));
        glGetProgramInfoLog(program_, len, nullptr, log.data());
        throw std::runtime_error("Cannot link " + name_ + " program:\n" + log.data());
    }
}

GLint Shader::location(const char* name)
{
    uint64_t h = 1469598103934665603ull;   // FNV-1a
    for (const char* c = name; *c; ++c) h = (h ^ static_cast<unsigned char>(*c)) * 1099511628211ull;
    std::vector<Location>& bucket = locations_[h];
    for (const Location& l : bucket)
        if (std::strcmp(l.name.c_str(), name) == 0) return l.location;
    const GLint loc = glGetUniformLocation(program_, name);
    bucket.push_back({ name, loc });
    return loc;
}

void Shader::set(const char* name, int v) { glUniform1i(location(name), v); }
void Shader::set(const char* name, float v) { glUniform1f(location(name), v); }
void Shader::set(const char* name, const glm::vec2& v) { glUniform2f(location(name), v.x, v.y); }
void Shader::set(const char* name, const glm::vec3& v) { glUniform3f(location(name), v.x, v.y, v.z); }
void Shader::set(const char* name, const glm::vec4& v) { glUniform4f(location(name), v.x, v.y, v.z, v.w); }
void Shader::set(const char* name, const glm::mat3& m) { glUniformMatrix3fv(location(name), 1, GL_FALSE, glm::value_ptr(m)); }
void Shader::set(const char* name, const glm::mat4& m) { glUniformMatrix4fv(location(name), 1, GL_FALSE, glm::value_ptr(m)); }

} // namespace render
