// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>
#include <utility>

#include <glm/glm.hpp>

#include "render/gl.h"

namespace render {

// A linked GLSL program with cached uniform locations.
class Shader
{
public:
    Shader() = default;
    ~Shader();
    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;

    // Throws std::runtime_error with the compiler log on failure.
    void build(const char* name, const char* vertexSrc, const char* fragmentSrc);

    void use() const { glUseProgram(program_); }
    // Exchanges the programs of two shaders (the renderer switches variants).
    void swap(Shader& other) noexcept
    {
        std::swap(program_, other.program_);
        name_.swap(other.name_);
        locations_.swap(other.locations_);
    }

    void set(const char* name, int v);
    void set(const char* name, float v);
    void set(const char* name, const glm::vec2& v);
    void set(const char* name, const glm::vec3& v);
    void set(const char* name, const glm::vec4& v);
    void set(const char* name, const glm::mat3& m);
    void set(const char* name, const glm::mat4& m);

private:
    GLint location(const char* name);

    GLuint program_ = 0;
    std::string name_;
    // Uniform locations by the hash of their name (no string made for each
    // look-up: thousands a frame); the name is kept to check it.
    struct Location
    {
        std::string name;
        GLint location;
    };
    std::unordered_map<uint64_t, std::vector<Location>> locations_;
};

} // namespace render
