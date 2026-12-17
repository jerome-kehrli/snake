// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#include "render/mesh.h"

#include <cmath>
#include <cstddef>
#include <unordered_map>
#include <tuple>

namespace render {

void MeshData::append(const MeshData& other, const glm::mat4& transform)
{
    const uint32_t base = static_cast<uint32_t>(vertices.size());
    const glm::mat3 normalMat = glm::transpose(glm::inverse(glm::mat3(transform)));
    for (Vertex v : other.vertices) {
        v.position = glm::vec3(transform * glm::vec4(v.position, 1.0f));
        v.normal = glm::normalize(normalMat * v.normal);
        v.tangent = glm::normalize(glm::mat3(transform) * v.tangent);
        vertices.push_back(v);
    }
    for (uint32_t i : other.indices) indices.push_back(base + i);
}

void MeshData::computeNormals()
{
    // Weld identical positions so that seams get a single normal (a hash
    // map: big meshes, like the snow, are rebuilt while playing).
    struct Key
    {
        long x, y, z;
        bool operator==(const Key& o) const { return x == o.x && y == o.y && z == o.z; }
    };
    struct KeyHash
    {
        size_t operator()(const Key& k) const
        {
            return static_cast<size_t>(k.x) * 73856093u ^ static_cast<size_t>(k.y) * 19349663u ^ static_cast<size_t>(k.z) * 83492791u;
        }
    };
    std::unordered_map<Key, size_t, KeyHash> weld;
    weld.reserve(vertices.size());
    std::vector<size_t> group(vertices.size());
    for (size_t i = 0; i < vertices.size(); ++i) {
        const glm::vec3 p = vertices[i].position * 1.0e4f;
        const Key key{ std::lround(p.x), std::lround(p.y), std::lround(p.z) };
        auto it = weld.find(key);
        if (it == weld.end()) it = weld.emplace(key, weld.size()).first;
        group[i] = it->second;
    }

    std::vector<glm::vec3> acc(weld.size(), glm::vec3(0.0f));
    for (size_t t = 0; t + 2 < indices.size(); t += 3) {
        const glm::vec3& a = vertices[indices[t]].position;
        const glm::vec3& b = vertices[indices[t + 1]].position;
        const glm::vec3& c = vertices[indices[t + 2]].position;
        const glm::vec3 n = glm::cross(b - a, c - a);  // area weighted
        for (int k = 0; k < 3; ++k) acc[group[indices[t + k]]] += n;
    }
    for (size_t i = 0; i < vertices.size(); ++i) {
        const glm::vec3 n = acc[group[i]];
        const float len = glm::length(n);
        if (len > 1e-12f) vertices[i].normal = n / len;
    }
}

Mesh::~Mesh()
{
    if (ibo_) glDeleteBuffers(1, &ibo_);
    if (vbo_) glDeleteBuffers(1, &vbo_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
}

void Mesh::upload(const MeshData& data, bool dynamic)
{
    if (!vao_) {
        glGenVertexArrays(1, &vao_);
        glGenBuffers(1, &vbo_);
        glGenBuffers(1, &ibo_);
        glBindVertexArray(vao_);
        glBindBuffer(GL_ARRAY_BUFFER, vbo_);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo_);
        const GLsizei stride = sizeof(Vertex);
        glEnableVertexAttribArray(kAttribPosition);
        glVertexAttribPointer(kAttribPosition, 3, GL_FLOAT, GL_FALSE, stride,
                              reinterpret_cast<const void*>(offsetof(Vertex, position)));
        glEnableVertexAttribArray(kAttribNormal);
        glVertexAttribPointer(kAttribNormal, 3, GL_FLOAT, GL_FALSE, stride,
                              reinterpret_cast<const void*>(offsetof(Vertex, normal)));
        glEnableVertexAttribArray(kAttribUV);
        glVertexAttribPointer(kAttribUV, 2, GL_FLOAT, GL_FALSE, stride,
                              reinterpret_cast<const void*>(offsetof(Vertex, uv)));
        glEnableVertexAttribArray(kAttribTangent);
        glVertexAttribPointer(kAttribTangent, 3, GL_FLOAT, GL_FALSE, stride,
                              reinterpret_cast<const void*>(offsetof(Vertex, tangent)));
    } else {
        glBindVertexArray(vao_);
        glBindBuffer(GL_ARRAY_BUFFER, vbo_);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo_);
    }

    // The bounding sphere, for frustum culling.
    if (!data.vertices.empty()) {
        glm::vec3 lo(data.vertices[0].position), hi = lo;
        for (const Vertex& v : data.vertices) {
            lo = glm::min(lo, v.position);
            hi = glm::max(hi, v.position);
        }
        center_ = 0.5f * (lo + hi);
        radius_ = 0.0f;
        for (const Vertex& v : data.vertices) radius_ = std::max(radius_, glm::length(v.position - center_));
    } else {
        center_ = glm::vec3(0.0f);
        radius_ = 0.0f;
    }

    const GLenum usage = dynamic ? GL_STREAM_DRAW : GL_STATIC_DRAW;
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.vertices.size() * sizeof(Vertex)),
                 data.vertices.empty() ? nullptr : data.vertices.data(), usage);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.indices.size() * sizeof(uint32_t)),
                 data.indices.empty() ? nullptr : data.indices.data(), usage);
    indexCount_ = static_cast<GLsizei>(data.indices.size());
    glBindVertexArray(0);
}

void Mesh::draw() const
{
    if (!indexCount_) return;
    glBindVertexArray(vao_);
    glDrawElements(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);
}

} // namespace render
