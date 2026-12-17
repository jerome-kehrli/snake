// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#include "render/trees.h"

#include <cmath>
#include <map>
#include <random>
#include <tuple>

#include <glm/gtc/matrix_transform.hpp>

namespace render::geometry {

namespace {

constexpr float kPi = 3.14159265358979f;

// Icosphere: evenly spread triangles, which look good once faceted.
MeshData icosphere(int subdivisions)
{
    const float t = (1.0f + std::sqrt(5.0f)) * 0.5f;
    std::vector<glm::vec3> p = {
        { -1, t, 0 }, { 1, t, 0 }, { -1, -t, 0 }, { 1, -t, 0 }, { 0, -1, t }, { 0, 1, t },
        { 0, -1, -t }, { 0, 1, -t }, { t, 0, -1 }, { t, 0, 1 }, { -t, 0, -1 }, { -t, 0, 1 },
    };
    for (glm::vec3& v : p) v = glm::normalize(v);
    std::vector<uint32_t> f = { 0, 11, 5, 0, 5, 1, 0, 1, 7, 0, 7, 10, 0, 10, 11, 1, 5, 9, 5, 11, 4, 11, 10, 2,
                                10, 7, 6, 7, 1, 8, 3, 9, 4, 3, 4, 2, 3, 2, 6, 3, 6, 8, 3, 8, 9, 4, 9, 5,
                                2, 4, 11, 6, 2, 10, 8, 6, 7, 9, 8, 1 };
    for (int s = 0; s < subdivisions; ++s) {
        std::map<std::pair<uint32_t, uint32_t>, uint32_t> mid;
        auto middle = [&](uint32_t a, uint32_t b) {
            const auto key = std::make_pair(std::min(a, b), std::max(a, b));
            auto it = mid.find(key);
            if (it != mid.end()) return it->second;
            p.push_back(glm::normalize(p[a] + p[b]));
            const uint32_t i = static_cast<uint32_t>(p.size() - 1);
            mid[key] = i;
            return i;
        };
        std::vector<uint32_t> g;
        for (size_t i = 0; i < f.size(); i += 3) {
            const uint32_t a = f[i], b = f[i + 1], c = f[i + 2];
            const uint32_t ab = middle(a, b), bc = middle(b, c), ca = middle(c, a);
            g.insert(g.end(), { a, ab, ca, b, bc, ab, c, ca, bc, ab, bc, ca });
        }
        f.swap(g);
    }
    MeshData m;
    for (const glm::vec3& v : p) {
        Vertex x;
        x.position = v;
        x.normal = v;
        m.vertices.push_back(x);
    }
    m.indices = f;
    return m;
}

// Every triangle gets its own vertices and its face normal: the faceted,
// stylized look.
void appendFlat(MeshData& out, const MeshData& in)
{
    for (size_t i = 0; i + 2 < in.indices.size(); i += 3) {
        const Vertex& a = in.vertices[in.indices[i]];
        const Vertex& b = in.vertices[in.indices[i + 1]];
        const Vertex& c = in.vertices[in.indices[i + 2]];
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
}

// Smooth bumps, to break the perfect spheres.
float lumps(const glm::vec3& p, float s)
{
    return std::sin(p.x * 2.7f + s) * std::sin(p.y * 3.1f + s * 1.7f) * std::sin(p.z * 2.3f + s * 2.3f)
         + 0.5f * std::sin(p.x * 5.3f + s * 3.1f + p.z * 4.1f);
}

// A tube along a polyline, radius from r0 to r1, few sides (stylized).
void appendTube(MeshData& out, const std::vector<glm::vec3>& line, float r0, float r1, int sides, float height)
{
    MeshData m;
    const int n = static_cast<int>(line.size());
    for (int i = 0; i < n; ++i) {
        const glm::vec3 T = glm::normalize(i + 1 < n ? line[i + 1] - line[i] : line[i] - line[i - 1]);
        const glm::vec3 ref = std::fabs(T.z) < 0.9f ? glm::vec3(0, 0, 1) : glm::vec3(1, 0, 0);
        const glm::vec3 side = glm::normalize(glm::cross(T, ref));
        const glm::vec3 up = glm::cross(side, T);
        const float r = r0 + (r1 - r0) * static_cast<float>(i) / static_cast<float>(n - 1);
        for (int j = 0; j <= sides; ++j) {
            const float a = 2.0f * kPi * static_cast<float>(j) / static_cast<float>(sides);
            Vertex v;
            v.normal = side * std::cos(a) + up * std::sin(a);
            v.position = line[i] + v.normal * r;
            v.uv = glm::vec2(line[i].z / height, static_cast<float>(j) / static_cast<float>(sides));
            v.tangent = T;
            m.vertices.push_back(v);
        }
    }
    const uint32_t row = static_cast<uint32_t>(sides + 1);
    for (uint32_t i = 0; i + 1 < static_cast<uint32_t>(n); ++i)
        for (uint32_t j = 0; j < static_cast<uint32_t>(sides); ++j) {
            const uint32_t a = i * row + j;
            m.indices.insert(m.indices.end(), { a, a + row, a + 1, a + 1, a + row, a + row + 1 });
        }
    appendFlat(out, m);
}

} // namespace

TreeMeshes tree(TreeKind kind, unsigned seed)
{
    std::mt19937 rng(seed * 7919u + 13u);
    auto rnd = [&rng](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); };
    TreeMeshes t;

    if (kind == TreeKind::Round) {
        // A trunk leaning a little, forking into two branches under the crown.
        const float trunkH = rnd(1.0f, 1.4f);
        const glm::vec2 lean(rnd(-0.12f, 0.12f), rnd(-0.12f, 0.12f));
        std::vector<glm::vec3> trunk;
        for (int i = 0; i <= 5; ++i) {
            const float u = static_cast<float>(i) / 5.0f;
            trunk.push_back(glm::vec3(lean * u * u, trunkH * u));
        }
        const glm::vec3 top = trunk.back();
        const float crownR = rnd(0.75f, 0.95f);
        t.height = trunkH + crownR * 1.9f;
        appendTube(t.trunk, trunk, 0.13f, 0.075f, 7, t.height);
        for (int b = 0; b < 2; ++b) {
            const float a = rnd(0.0f, 2.0f * kPi);
            const glm::vec3 dir(std::cos(a) * 0.55f, std::sin(a) * 0.55f, 0.8f);
            appendTube(t.trunk, { top - glm::vec3(0, 0, 0.15f), top + dir * 0.35f, top + dir * 0.7f }, 0.06f, 0.03f, 5, t.height);
        }

        // The crown: a big clump and smaller ones around it.
        const MeshData ball = icosphere(2);
        const int clumps = 4 + static_cast<int>(rng() % 3u);
        for (int c = 0; c < clumps; ++c) {
            glm::vec3 centre = top + glm::vec3(0, 0, crownR * 0.85f);
            float r = crownR;
            if (c > 0) {
                const float a = 2.0f * kPi * static_cast<float>(c) / static_cast<float>(clumps - 1) + rnd(-0.3f, 0.3f);
                const float d = crownR * rnd(0.6f, 0.85f);
                centre += glm::vec3(std::cos(a) * d, std::sin(a) * d, rnd(-0.35f, 0.25f) * crownR);
                r = crownR * rnd(0.5f, 0.7f);
            }
            const float s = rnd(0.0f, 100.0f);
            const float variation = rnd(0.0f, 1.0f);
            MeshData m = ball;
            for (Vertex& v : m.vertices) {
                const glm::vec3 d = v.position;
                glm::vec3 p = centre + d * r * (1.0f + 0.14f * lumps(d, s));
                p.z -= std::max(0.0f, -d.z) * r * 0.25f;   // flatter underneath
                v.position = p;
                v.uv = glm::vec2(p.z / t.height, variation);
            }
            appendFlat(t.foliage, m);
        }
    } else {
        // Conifer: a straight trunk and stacked, drooping cones.
        const float h = rnd(2.4f, 3.2f);
        t.height = h;
        appendTube(t.trunk, { glm::vec3(0.0f), glm::vec3(0, 0, h * 0.5f) }, 0.11f, 0.06f, 6, h);
        const int tiers = 4;
        for (int k = 0; k < tiers; ++k) {
            const float u = static_cast<float>(k) / static_cast<float>(tiers);
            const float base = h * (0.18f + 0.62f * u);
            const float tip = std::min(h, base + h * 0.42f);
            const float r = (0.95f - 0.62f * u) * rnd(0.9f, 1.1f);
            const int sides = 9;
            const float twist = rnd(0.0f, 1.0f);
            const float variation = rnd(0.0f, 1.0f);
            MeshData m;
            Vertex apex;
            apex.position = glm::vec3(0, 0, tip);
            apex.uv = glm::vec2(tip / h, variation);
            m.vertices.push_back(apex);
            for (int j = 0; j < sides; ++j) {
                const float a = 2.0f * kPi * (static_cast<float>(j) + twist) / static_cast<float>(sides);
                const float rr = r * rnd(0.85f, 1.1f);
                Vertex v;
                // The rim droops between the "branches".
                v.position = glm::vec3(std::cos(a) * rr, std::sin(a) * rr, base - (j % 2) * 0.08f);
                v.uv = glm::vec2(v.position.z / h, variation);
                m.vertices.push_back(v);
            }
            Vertex under;
            under.position = glm::vec3(0, 0, base + 0.12f);
            under.uv = glm::vec2(under.position.z / h, variation);
            m.vertices.push_back(under);
            const uint32_t last = static_cast<uint32_t>(sides + 1);
            for (int j = 0; j < sides; ++j) {
                const uint32_t a = static_cast<uint32_t>(1 + j);
                const uint32_t b = static_cast<uint32_t>(1 + (j + 1) % sides);
                m.indices.insert(m.indices.end(), { 0u, a, b, a, last, b });
            }
            appendFlat(t.foliage, m);
        }
    }
    return t;
}

} // namespace render::geometry
