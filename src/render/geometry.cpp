// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#include "render/geometry.h"

#include <algorithm>
#include <cmath>
#include <vector>
#include <functional>

#include <glm/gtc/matrix_transform.hpp>

namespace render::geometry {

namespace {

constexpr float kPi = 3.14159265358979f;

float smoothstep(float e0, float e1, float x)
{
    float t = glm::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Generic UV sphere whose vertices are shaped by `shape(theta, phi)`.
// theta in [0, pi] from the first pole, phi in [0, 2 pi] around.
MeshData shapedSphere(int slices, int stacks,
                      const std::function<glm::vec3(float, float)>& shape,
                      const std::function<glm::vec2(float, float, const glm::vec3&)>& uvOf,
                      const glm::vec3& tangent)
{
    MeshData m;
    for (int i = 0; i <= stacks; ++i) {
        const float theta = kPi * static_cast<float>(i) / static_cast<float>(stacks);
        for (int j = 0; j <= slices; ++j) {
            const float phi = 2.0f * kPi * static_cast<float>(j) / static_cast<float>(slices);
            Vertex v;
            v.position = shape(theta, phi);
            v.uv = uvOf(theta, phi, v.position);
            v.tangent = tangent;
            m.vertices.push_back(v);
        }
    }
    const uint32_t row = static_cast<uint32_t>(slices + 1);
    for (int i = 0; i < stacks; ++i) {
        for (int j = 0; j < slices; ++j) {
            const uint32_t a = static_cast<uint32_t>(i) * row + static_cast<uint32_t>(j);
            const uint32_t b = a + row;
            m.indices.insert(m.indices.end(), { a, b, a + 1, a + 1, b, b + 1 });
        }
    }
    m.computeNormals();
    return m;
}

float hash(unsigned n)
{
    n = (n << 13U) ^ n;
    n = n * (n * n * 15731U + 789221U) + 1376312589U;
    return static_cast<float>(n & 0x7fffffffU) / static_cast<float>(0x7fffffff);
}

} // namespace

MeshData sphere(float radius, int slices, int stacks)
{
    return shapedSphere(
        slices, stacks,
        [radius](float t, float p) {
            return radius * glm::vec3(std::sin(t) * std::cos(p), std::sin(t) * std::sin(p), std::cos(t));
        },
        [](float t, float p, const glm::vec3&) { return glm::vec2(p / (2.0f * kPi), t / kPi); },
        glm::vec3(1, 0, 0));
}

MeshData box(const glm::vec3& size)
{
    MeshData m;
    const glm::vec3 h = size * 0.5f;
    const glm::vec3 normals[6] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
    for (const glm::vec3& n : normals) {
        // Two axes spanning the face.
        glm::vec3 u = std::fabs(n.z) > 0.5f ? glm::vec3(1, 0, 0) : glm::vec3(0, 0, 1);
        glm::vec3 w = glm::cross(n, u);
        const uint32_t base = static_cast<uint32_t>(m.vertices.size());
        const float su[4] = { -1, 1, 1, -1 };
        const float sw[4] = { -1, -1, 1, 1 };
        for (int k = 0; k < 4; ++k) {
            Vertex v;
            v.position = (n + u * su[k] + w * sw[k]) * h;
            v.normal = n;
            v.uv = glm::vec2(su[k] * 0.5f + 0.5f, sw[k] * 0.5f + 0.5f);
            v.tangent = u;
            m.vertices.push_back(v);
        }
        m.indices.insert(m.indices.end(), { base, base + 1, base + 2, base, base + 2, base + 3 });
    }
    return m;
}

MeshData plane(float halfSize)
{
    MeshData m;
    const float c[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
    for (auto& k : c) {
        Vertex v;
        v.position = glm::vec3(k[0] * halfSize, k[1] * halfSize, 0.0f);
        v.uv = glm::vec2(v.position.x, v.position.y);
        m.vertices.push_back(v);
    }
    m.indices = { 0, 1, 2, 0, 2, 3 };
    return m;
}

MeshData cylinder(float radius, float height, int segments)
{
    MeshData m;
    for (int i = 0; i <= 1; ++i) {
        for (int j = 0; j <= segments; ++j) {
            const float a = 2.0f * kPi * static_cast<float>(j) / static_cast<float>(segments);
            Vertex v;
            v.position = glm::vec3(radius * std::cos(a), radius * std::sin(a), height * static_cast<float>(i));
            v.normal = glm::vec3(std::cos(a), std::sin(a), 0.0f);
            v.uv = glm::vec2(static_cast<float>(j) / static_cast<float>(segments), static_cast<float>(i));
            v.tangent = glm::vec3(0, 0, 1);
            m.vertices.push_back(v);
        }
    }
    const uint32_t row = static_cast<uint32_t>(segments + 1);
    for (uint32_t j = 0; j < static_cast<uint32_t>(segments); ++j)
        m.indices.insert(m.indices.end(), { j, j + 1, j + row, j + 1, j + row + 1, j + row });
    return m;
}

MeshData torus(float R, float r, int segments, int sides)
{
    MeshData m;
    for (int i = 0; i <= segments; ++i) {
        const float a = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(segments);
        const glm::vec3 c(R * std::cos(a), R * std::sin(a), 0.0f);
        const glm::vec3 out(std::cos(a), std::sin(a), 0.0f);
        for (int j = 0; j <= sides; ++j) {
            const float b = 2.0f * kPi * static_cast<float>(j) / static_cast<float>(sides);
            Vertex v;
            v.normal = out * std::cos(b) + glm::vec3(0, 0, 1) * std::sin(b);
            v.position = c + v.normal * r;
            v.uv = glm::vec2(static_cast<float>(i) / static_cast<float>(segments), static_cast<float>(j) / static_cast<float>(sides));
            v.tangent = glm::vec3(-std::sin(a), std::cos(a), 0.0f);
            m.vertices.push_back(v);
        }
    }
    const uint32_t row = static_cast<uint32_t>(sides + 1);
    for (uint32_t i = 0; i < static_cast<uint32_t>(segments); ++i)
        for (uint32_t j = 0; j < static_cast<uint32_t>(sides); ++j) {
            const uint32_t a = i * row + j;
            m.indices.insert(m.indices.end(), { a, a + row, a + 1, a + 1, a + row, a + row + 1 });
        }
    return m;
}

MeshData walls(int width, int height, float t, float h)
{
    MeshData m;
    const float hw = static_cast<float>(width) * 0.5f;
    const float hh = static_cast<float>(height) * 0.5f;
    auto add = [&](glm::vec3 center, glm::vec3 size) {
        m.append(box(size), glm::translate(glm::mat4(1.0f), center));
    };
    add({ 0.0f, -hh - t * 0.5f, h * 0.5f }, { 2.0f * hw + 2.0f * t, t, h });
    add({ 0.0f, hh + t * 0.5f, h * 0.5f }, { 2.0f * hw + 2.0f * t, t, h });
    add({ -hw - t * 0.5f, 0.0f, h * 0.5f }, { t, 2.0f * hh, h });
    add({ hw + t * 0.5f, 0.0f, h * 0.5f }, { t, 2.0f * hh, h });
    return m;
}

MeshData apple()
{
    auto shape = [](float t, float p) {
        float r = 1.0f;
        r -= 0.24f * std::exp(-(t * t) / 0.09f);                       // top dimple
        r -= 0.14f * std::exp(-((kPi - t) * (kPi - t)) / 0.12f);       // bottom dimple
        r *= 1.0f + 0.035f * std::cos(5.0f * p) * std::sin(t);          // gentle lobes
        r *= 1.0f + 0.06f * std::sin(t) * std::sin(t);                  // fuller belly
        glm::vec3 d(std::sin(t) * std::cos(p), std::sin(t) * std::sin(p), std::cos(t));
        glm::vec3 pos = d * r;
        pos.z *= 0.9f;
        // Slightly narrower at the bottom, like a real apple.
        const float k = 1.0f - 0.12f * smoothstep(0.2f, -0.9f, pos.z);
        pos.x *= k;
        pos.y *= k;
        return pos;
    };
    return shapedSphere(48, 32, shape,
        [](float t, float p, const glm::vec3&) { return glm::vec2(p / (2.0f * kPi), t / kPi); },
        glm::vec3(0, 0, 1));
}

MeshData leaf()
{
    MeshData m;
    const int along = 12;
    const int across = 4;
    for (int i = 0; i <= along; ++i) {
        const float x = static_cast<float>(i) / static_cast<float>(along);
        // (the sine of pi is a hair below 0 in float: no NaN at the tip)
        const float halfWidth = 0.22f * std::pow(std::max(0.0f, std::sin(kPi * x)), 0.8f) * (1.0f - 0.25f * x);
        for (int j = 0; j <= across; ++j) {
            const float s = static_cast<float>(j) / static_cast<float>(across) * 2.0f - 1.0f;
            Vertex v;
            // Folded along the central vein, and curving down at the tip.
            v.position = glm::vec3(x, s * halfWidth, 0.12f * std::fabs(s) * halfWidth / 0.22f * 0.4f - 0.15f * x * x);
            v.uv = glm::vec2(x, s * 0.5f + 0.5f);
            v.tangent = glm::vec3(1, 0, 0);
            m.vertices.push_back(v);
        }
    }
    const uint32_t row = static_cast<uint32_t>(across + 1);
    for (uint32_t i = 0; i < static_cast<uint32_t>(along); ++i)
        for (uint32_t j = 0; j < static_cast<uint32_t>(across); ++j) {
            const uint32_t a = i * row + j;
            m.indices.insert(m.indices.end(), { a, a + 1, a + row, a + 1, a + row + 1, a + row });
        }
    m.computeNormals();
    return m;
}

MeshData snakeHead()
{
    // Poles along x: theta = 0 is the tip of the snout.
    auto shape = [](float t, float p) {
        const glm::vec3 d(std::cos(t), std::sin(t) * std::cos(p), std::sin(t) * std::sin(p));
        glm::vec3 q;
        // Blunt, rounded snout: flatten the front pole a little.
        const float fx = d.x > 0.0f ? std::pow(d.x, 0.8f) : d.x;
        q.x = fx * (d.x > 0.0f ? 0.45f : 0.26f);
        q.y = d.y * 0.27f;
        q.z = d.z * 0.19f;
        // Wedge shaped: narrower and flatter towards the snout.
        const float f = smoothstep(-0.05f, 0.5f, q.x);
        q.y *= 1.0f - 0.38f * f;
        q.z *= 1.0f - 0.30f * f;
        // Flat top, flatter jaw.
        q.z *= q.z > 0.0f ? 0.95f : 0.70f;
        // Jaw muscles behind the eyes.
        q.y *= 1.0f + 0.14f * std::exp(-((q.x + 0.02f) * (q.x + 0.02f)) / 0.02f);
        // Brow ridge above the eyes.
        q.z += 0.025f * std::exp(-((q.x - 0.17f) * (q.x - 0.17f)) / 0.006f)
                      * std::exp(-((std::fabs(q.y) - 0.13f) * (std::fabs(q.y) - 0.13f)) / 0.003f)
                      * (q.z > 0.0f ? 1.0f : 0.0f);
        return q;
    };
    auto uvOf = [](float, float p, const glm::vec3& pos) {
        // v = 0.25 on top, 0.75 below, like the body tube.
        return glm::vec2(pos.x, p / (2.0f * kPi));
    };
    return shapedSphere(48, 40, shape, uvOf, glm::vec3(1, 0, 0));
}

MeshData tongue()
{
    MeshData m;
    // Real size: about 0.22 cell long, forked over the last third.
    const float th = 0.008f;
    m.append(box({ 0.15f, 0.018f, th }), glm::translate(glm::mat4(1.0f), { 0.075f, 0.0f, 0.0f }));
    for (float side : { -1.0f, 1.0f }) {
        glm::mat4 t = glm::translate(glm::mat4(1.0f), { 0.145f, 0.0f, 0.0f });
        t = glm::rotate(t, side * 0.38f, glm::vec3(0, 0, 1));
        t = glm::translate(t, { 0.04f, 0.0f, 0.0f });
        m.append(box({ 0.08f, 0.011f, th }), t);
    }
    return m;
}

MeshData rock(unsigned seed)
{
    // Chiselled stone: a sphere cut by random flat planes (a faceted, convex
    // block), a little irregular, flat at the bottom; flat shaded so that the
    // facets catch the light. Five families: boulders, flat slabs, standing
    // stones, cracked blocks with a chunk beside them, and jagged crags.
    const unsigned kind = seed % 5U;
    struct Plane { glm::vec3 n; float h; };
    auto planesFor = [](unsigned sd, int count, float hMin, float hMax, float upBias) {
        std::vector<Plane> planes;
        for (int k = 0; k < count; ++k) {
            const unsigned b = sd * 97U + static_cast<unsigned>(k) * 13U;
            glm::vec3 n(hash(b) * 2.0f - 1.0f, hash(b + 1U) * 2.0f - 1.0f, hash(b + 2U) * 2.0f - 1.0f + upBias);
            n = glm::normalize(n + glm::vec3(0.0f, 0.0f, 0.001f));
            planes.push_back({ n, hMin + (hMax - hMin) * hash(b + 3U) });
        }
        return planes;
    };
    auto block = [](const std::vector<Plane>& planes, unsigned sd, glm::vec3 scale, glm::vec3 offset, float yaw) {
        auto shape = [&planes, sd, scale, offset, yaw](float t, float p) {
            // The seam (p = 2 pi) and the far pole (t = pi) exactly as their
            // twins: sin(2 pi) and sin(pi) are not quite 0 in float.
            if (p > 6.283f) p = 0.0f;
            const bool pole = t > 3.1415f;
            const glm::vec3 d = pole ? glm::vec3(0.0f, 0.0f, -1.0f)
                                     : glm::vec3(std::sin(t) * std::cos(p), std::sin(t) * std::sin(p), std::cos(t));
            float r = 1.0f;
            for (const Plane& pl : planes) {
                const float c = glm::dot(d, pl.n);
                if (c > 0.05f) r = std::min(r, pl.h / c);
            }
            // A little roughness on the faces, a function of the direction
            // only: the seam and the poles of the sphere meet exactly, so the
            // stone has no crack.
            const float s1 = 6.283f * hash(sd * 7U + 1U), s2 = 6.283f * hash(sd * 7U + 2U), s3 = 6.283f * hash(sd * 7U + 3U);
            r *= 1.0f + 0.035f * (std::sin(d.x * 9.0f + s1) * std::sin(d.y * 11.0f + s2) * std::sin(d.z * 13.0f + s3)
                                  + 0.5f * std::sin((d.x + d.y) * 23.0f + s3) * std::sin((d.y - d.z) * 19.0f + s1));
            glm::vec3 pos = d * r;
            pos.z = pos.z > 0.0f ? pos.z : pos.z * 0.25f;   // sits flat on the ground
            pos *= scale;
            const float cy = std::cos(yaw), sy = std::sin(yaw);
            return glm::vec3(pos.x * cy - pos.y * sy, pos.x * sy + pos.y * cy, pos.z) + offset;
        };
        return shapedSphere(26, 16, shape,
                            [](float t, float p, const glm::vec3&) { return glm::vec2(p / (2.0f * kPi), t / kPi); },
                            glm::vec3(1, 0, 0));
    };
    MeshData smooth;
    switch (kind) {
    case 0:   // a chunky boulder
        smooth = block(planesFor(seed, 11, 0.62f, 0.92f, 0.3f), seed, glm::vec3(1.0f, 0.9f, 0.62f), glm::vec3(0.0f), 0.0f);
        break;
    case 1:   // a flat slab, tilted top
        smooth = block(planesFor(seed, 9, 0.7f, 0.95f, 0.0f), seed, glm::vec3(1.25f, 1.0f, 0.34f), glm::vec3(0.0f), 0.0f);
        break;
    case 2:   // a standing stone: taller than wide
        smooth = block(planesFor(seed, 10, 0.6f, 0.9f, -0.2f), seed, glm::vec3(0.55f, 0.5f, 1.25f), glm::vec3(0.0f), 0.0f);
        break;
    case 3: { // a cracked block, a chunk broken off beside it
        smooth = block(planesFor(seed, 10, 0.6f, 0.9f, 0.2f), seed, glm::vec3(0.85f, 0.75f, 0.6f), glm::vec3(-0.15f, 0.0f, 0.0f), 0.0f);
        smooth.append(block(planesFor(seed + 51U, 8, 0.55f, 0.85f, 0.4f), seed + 51U, glm::vec3(0.42f, 0.38f, 0.3f),
                            glm::vec3(0.78f, 0.25f, 0.0f), 0.7f),
                      glm::mat4(1.0f));
        smooth.append(block(planesFor(seed + 77U, 7, 0.55f, 0.85f, 0.4f), seed + 77U, glm::vec3(0.22f, 0.2f, 0.16f),
                            glm::vec3(0.45f, -0.7f, 0.0f), 1.9f),
                      glm::mat4(1.0f));
        break;
    }
    default: { // a jagged crag: two leaning blocks
        smooth = block(planesFor(seed, 12, 0.5f, 0.9f, 0.1f), seed, glm::vec3(0.7f, 0.55f, 0.95f), glm::vec3(-0.25f, 0.0f, 0.0f), 0.3f);
        smooth.append(block(planesFor(seed + 33U, 10, 0.5f, 0.9f, 0.1f), seed + 33U, glm::vec3(0.6f, 0.5f, 0.7f),
                            glm::vec3(0.35f, 0.1f, 0.0f), -0.5f),
                      glm::mat4(1.0f));
        break;
    }
    }
    // Flat shading: every triangle its own normal.
    MeshData out;
    for (size_t i = 0; i + 2 < smooth.indices.size(); i += 3) {
        const Vertex& a = smooth.vertices[smooth.indices[i]];
        const Vertex& b = smooth.vertices[smooth.indices[i + 1]];
        const Vertex& c = smooth.vertices[smooth.indices[i + 2]];
        glm::vec3 n = glm::cross(b.position - a.position, c.position - a.position);
        const float l = glm::length(n);
        if (l < 1e-9f) continue;
        n /= l;
        const uint32_t base = static_cast<uint32_t>(out.vertices.size());
        for (const Vertex* v : { &a, &b, &c }) {
            Vertex w = *v;
            w.normal = n;
            w.tangent = glm::normalize(b.position - a.position);
            out.vertices.push_back(w);
        }
        out.indices.insert(out.indices.end(), { base, base + 1, base + 2 });
    }
    return out;
}

MeshData mouseBody()
{
    MeshData m;
    const MeshData ball = sphere(1.0f, 24, 16);
    auto add = [&](glm::vec3 at, glm::vec3 size) {
        glm::mat4 t = glm::translate(glm::mat4(1.0f), at);
        m.append(ball, glm::scale(t, size));
    };
    add({ 0.0f, 0.0f, 0.10f }, { 0.19f, 0.115f, 0.10f });     // body
    add({ -0.06f, 0.0f, 0.09f }, { 0.13f, 0.11f, 0.09f });    // haunches
    add({ 0.17f, 0.0f, 0.105f }, { 0.10f, 0.075f, 0.075f });  // head
    add({ 0.245f, 0.0f, 0.095f }, { 0.06f, 0.042f, 0.04f });  // snout
    return m;
}

MeshData frogBody()
{
    MeshData m;
    const MeshData ball = sphere(1.0f, 20, 14);
    auto add = [&](glm::vec3 at, glm::vec3 size, float yaw) {
        glm::mat4 t = glm::translate(glm::mat4(1.0f), at);
        t = glm::rotate(t, yaw, glm::vec3(0, 0, 1));
        m.append(ball, glm::scale(t, size));
    };
    add({ 0.0f, 0.0f, 0.075f }, { 0.15f, 0.12f, 0.075f }, 0.0f);        // body
    add({ 0.1f, 0.0f, 0.085f }, { 0.08f, 0.10f, 0.055f }, 0.0f);        // head
    for (float s : { -1.0f, 1.0f }) {
        add({ -0.06f, 0.11f * s, 0.04f }, { 0.11f, 0.045f, 0.04f }, 0.5f * s);   // thighs
        add({ 0.02f, 0.14f * s, 0.02f }, { 0.08f, 0.03f, 0.02f }, -0.6f * s);   // feet
        add({ 0.09f, 0.09f * s, 0.03f }, { 0.04f, 0.025f, 0.03f }, 0.3f * s);   // arms
    }
    return m;
}

MeshData mouseEar()
{
    MeshData m;
    m.append(sphere(1.0f, 16, 10), glm::scale(glm::mat4(1.0f), glm::vec3(0.014f, 0.045f, 0.05f)));
    return m;
}

MeshData mouseTail()
{
    // A thin tapering tube along a lazy curve, starting at the origin and
    // going backwards (-x).
    MeshData m;
    const int along = 24;
    const int around = 8;
    for (int i = 0; i <= along; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(along);
        const glm::vec3 c(-0.34f * t, 0.06f * std::sin(t * 4.0f), 0.04f * (1.0f - t) * (1.0f - t) - 0.005f);
        const glm::vec3 c2(-0.34f * (t + 0.01f), 0.06f * std::sin((t + 0.01f) * 4.0f), 0.04f * (1.0f - t - 0.01f) * (1.0f - t - 0.01f) - 0.005f);
        const glm::vec3 T = glm::normalize(c2 - c);
        const glm::vec3 side = glm::normalize(glm::cross(T, glm::vec3(0, 0, 1)));
        const glm::vec3 up = glm::cross(side, T);
        const float r = 0.014f * (1.0f - 0.75f * t);
        for (int j = 0; j <= around; ++j) {
            const float a = 2.0f * kPi * static_cast<float>(j) / static_cast<float>(around);
            Vertex v;
            v.normal = side * std::cos(a) + up * std::sin(a);
            v.position = c + v.normal * r;
            v.uv = glm::vec2(t, static_cast<float>(j) / static_cast<float>(around));
            v.tangent = T;
            m.vertices.push_back(v);
        }
    }
    const uint32_t row = static_cast<uint32_t>(around + 1);
    for (uint32_t i = 0; i < static_cast<uint32_t>(along); ++i)
        for (uint32_t j = 0; j < static_cast<uint32_t>(around); ++j) {
            const uint32_t a = i * row + j;
            m.indices.insert(m.indices.end(), { a, a + row, a + 1, a + 1, a + row, a + row + 1 });
        }
    return m;
}

} // namespace render::geometry
