// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#pragma once

#include <algorithm>
#include <cmath>

#include <cstdint>
#include <vector>

#include <glm/glm.hpp>

#include "render/gl.h"

namespace render {

// Attribute slots, identical for every program.
enum : GLuint
{
    kAttribPosition = 0,
    kAttribNormal = 1,
    kAttribUV = 2,
    kAttribTangent = 3,
    kAttribColor = 4,
    kAttribBlade = 5,     // grass instances
    kAttribBlade2 = 6,
};

struct Vertex
{
    glm::vec3 position{ 0.0f };
    glm::vec3 normal{ 0.0f, 0.0f, 1.0f };
    glm::vec2 uv{ 0.0f };
    glm::vec3 tangent{ 1.0f, 0.0f, 0.0f };
};

// Geometry on the CPU side.
struct MeshData
{
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    void clear() { vertices.clear(); indices.clear(); }
    void append(const MeshData& other, const glm::mat4& transform);

    // Recomputes smooth normals from the triangles. Vertices sharing the same
    // position (UV seams, poles) get the same normal.
    void computeNormals();
};

// Geometry on the GPU side.
class Mesh
{
public:
    Mesh() = default;
    ~Mesh();
    Mesh(const Mesh&) = delete;
    Mesh& operator=(const Mesh&) = delete;

    // Uploads the data. `dynamic` meshes may be uploaded again every frame.
    void upload(const MeshData& data, bool dynamic = false);
    void draw() const;
    bool empty() const { return indexCount_ == 0; }

    // Frustum culling: could it show inside these planes (a, b, c, d: inside
    // where a x + b y + c z + d >= 0), placed by `model`? `margin` (world
    // units) covers what the vertex shader moves (swaying in the wind).
    bool inside(const glm::mat4& model, const glm::vec4* planes, int count, float margin) const
    {
        const glm::vec3 c = glm::vec3(model * glm::vec4(center_, 1.0f));
        const float scale = std::sqrt(std::max(glm::dot(glm::vec3(model[0]), glm::vec3(model[0])),
                                               std::max(glm::dot(glm::vec3(model[1]), glm::vec3(model[1])),
                                                        glm::dot(glm::vec3(model[2]), glm::vec3(model[2])))));
        const float r = radius_ * scale + margin;
        for (int i = 0; i < count; ++i)
            if (glm::dot(glm::vec3(planes[i]), c) + planes[i].w < -r * glm::length(glm::vec3(planes[i]))) return false;
        return true;
    }

private:
    glm::vec3 center_{ 0.0f };   // bounding sphere, model space
    float radius_ = 0.0f;
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    GLuint ibo_ = 0;
    GLsizei indexCount_ = 0;
};

} // namespace render
