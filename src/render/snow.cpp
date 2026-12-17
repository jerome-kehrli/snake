// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#include "render/snow.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

#include "render/geometry.h"

namespace render {

namespace {

float hash1(float x)
{
    const float s = std::sin(x * 127.1f + 311.7f) * 43758.5453f;
    return s - std::floor(s);
}

// Smooth 1D value noise (0..1).
float noise1(float x)
{
    const float i = std::floor(x);
    const float f = x - i;
    const float u = f * f * (3.0f - 2.0f * f);
    return hash1(i) * (1.0f - u) + hash1(i + 1.0f) * u;
}

// A pillow of snow along a segment from a to b (on the ground plane, at
// height z), `width` across, overhanging by `over` on both sides. Its height
// varies along the way (lumps), using the world position so that pieces
// side by side join up.
void pillow(MeshData& m, glm::vec2 a, glm::vec2 b, float z, float width, float over, float height, float droop, float seed)
{
    const glm::vec2 d = b - a;
    const float len = glm::length(d);
    if (len < 1e-3f || height < 0.004f) return;
    const glm::vec2 t = d / len;
    const glm::vec2 n(-t.y, t.x);
    const int along = std::max(2, static_cast<int>(len / 0.1f) + 1);
    const int across = 9;
    const float half = 0.5f * width + over;
    const uint32_t base = static_cast<uint32_t>(m.vertices.size());
    for (int i = 0; i <= along; ++i) {
        const float s = len * static_cast<float>(i) / static_cast<float>(along);
        const glm::vec2 p = a + t * s;
        const float w = p.x * 0.91f + p.y * 1.37f + seed;   // a world coordinate along the walls
        const float h = height * (0.65f + 0.45f * noise1(w * 1.4f) + 0.25f * noise1(w * 5.3f));
        for (int j = 0; j <= across; ++j) {
            const float v = (static_cast<float>(j) / static_cast<float>(across)) * 2.0f - 1.0f;   // -1..1 across
            const float x = v * half;
            // Rounded on top, drooping over the edges.
            const float prof = std::sqrt(std::max(0.0f, 1.0f - std::pow(std::fabs(v), 2.6f)));
            const float edge = std::fabs(x) > 0.5f * width ? (std::fabs(x) - 0.5f * width) / std::max(over, 1e-3f) : 0.0f;
            Vertex vx;
            vx.position = glm::vec3(p + n * x, z + h * prof - droop * edge * edge);
            vx.uv = glm::vec2(s, v);
            vx.tangent = glm::vec3(t, 0.0f);
            m.vertices.push_back(vx);
        }
    }
    const uint32_t row = static_cast<uint32_t>(across + 1);
    for (uint32_t i = 0; i < static_cast<uint32_t>(along); ++i)
        for (uint32_t j = 0; j < static_cast<uint32_t>(across); ++j) {
            const uint32_t q = base + i * row + j;
            m.indices.insert(m.indices.end(), { q, q + row, q + 1, q + 1, q + row, q + row + 1 });
        }
}

// Clumps of snow stuck on a face below `top`, sliding down: a few blobs,
// smaller and smaller. `at` on the face, `out` its normal (horizontal).
void clumps(MeshData& m, const MeshData& blob, glm::vec2 at, glm::vec2 out, float top, float bottom, float cover, float seed)
{
    const glm::vec2 side(-out.y, out.x);
    const int count = 2 + static_cast<int>((1.5f + 3.0f * hash1(seed)) * cover);
    float z = top - 0.02f;
    float r = (0.09f + 0.07f * hash1(seed + 1.0f)) * (0.5f + 0.5f * cover);
    glm::vec2 p = at;
    for (int k = 0; k < count && z - r > bottom; ++k) {
        glm::mat4 tr = glm::translate(glm::mat4(1.0f), glm::vec3(p + out * (r * 0.45f), z - r * 0.6f));
        tr = glm::rotate(tr, std::atan2(out.y, out.x), glm::vec3(0, 0, 1));
        m.append(blob, glm::scale(tr, glm::vec3(r * 0.7f, r * 1.2f, r)));
        z -= r * (1.2f + 0.6f * hash1(seed + 3.0f + static_cast<float>(k)));
        p += side * (hash1(seed + 7.0f + static_cast<float>(k)) - 0.5f) * r;
        r *= 0.72f;
    }
}

} // namespace

MeshData buildSnow(const snake::Board& b, float t, float rimH, float cover)
{
    MeshData m;
    if (cover < 0.02f) return m;
    const MeshData blob = geometry::sphere(1.0f, 10, 7);
    const int W = b.width(), H = b.height();
    const float hw = 0.5f * static_cast<float>(W), hh = 0.5f * static_cast<float>(H);
    const float wallH = b.wrap() ? 0.07f : rimH;
    auto X = [hw](int x) { return static_cast<float>(x) - hw; };
    auto Y = [hh](int y) { return static_cast<float>(y) - hh; };
    auto lvl = [&](int x, int y) { return static_cast<float>(b.level(std::clamp(x, 0, W - 1), std::clamp(y, 0, H - 1))); };
    const float capH = 0.13f * cover;
    const float over = 0.05f + 0.05f * cover;

    // The outer walls: cap, clumps down the outer face, a drift outside.
    struct Side { glm::vec2 out; };
    for (int side = 0; side < 4; ++side) {
        const int n = side % 2 == 0 ? W : H;
        for (int i = -1; i <= n; ++i) {
            const int k = std::clamp(i, 0, n - 1);
            // The cell along this side, and the strip of wall outside it.
            int cx = 0, cy = 0;
            glm::vec2 a, c, out;
            if (side == 0) { cx = k; cy = 0; out = { 0, -1 }; }
            else if (side == 1) { cx = W - 1; cy = k; out = { 1, 0 }; }
            else if (side == 2) { cx = k; cy = H - 1; out = { 0, 1 }; }
            else { cx = 0; cy = k; out = { -1, 0 }; }
            const float u0 = i < 0 ? -t : static_cast<float>(i);
            const float u1 = i >= n ? static_cast<float>(n) + t : static_cast<float>(i + 1);
            const float level = b.terraced() ? lvl(cx, cy) : 0.0f;
            const float top = level + wallH;
            // The middle line of the wall strip, along this cell.
            auto onSide = [&](float u, float o) {
                if (side == 0) return glm::vec2(u - hw, -hh - o);
                if (side == 1) return glm::vec2(hw + o, u - hh);
                if (side == 2) return glm::vec2(u - hw, hh + o);
                return glm::vec2(-hw - o, u - hh);
            };
            a = onSide(u0, 0.5f * t);
            c = onSide(u1, 0.5f * t);
            pillow(m, a, c, top, t, over, capH, 0.05f * cover, 0.0f);
            // Drift banked against the foot, outside.
            const glm::vec2 da = onSide(u0, t + 0.3f), dc = onSide(u1, t + 0.3f);
            pillow(m, da, dc, -0.02f, 0.5f, 0.15f, (0.22f + 0.05f * level) * cover, 0.0f, 17.0f);
            // Now and then clumps sliding down the outer face.
            const float seed = static_cast<float>(side * 1000 + i);
            if (i >= 0 && i < n && hash1(seed) < 0.15f + 0.45f * cover) {
                const glm::vec2 at = onSide(static_cast<float>(i) + 0.2f + 0.6f * hash1(seed + 5.0f), t);
                clumps(m, blob, at, out, top, 0.1f, cover, seed);
            }
        }
    }

    if (b.terraced()) {
        // Pillars where the wall steps up: a mound on top.
        auto pillar = [&](glm::vec2 centre, float top) {
            glm::mat4 tr = glm::translate(glm::mat4(1.0f), glm::vec3(centre, top - 0.02f));
            m.append(blob, glm::scale(tr, glm::vec3(0.5f * t + over, 0.5f * t + over, capH * 1.1f + 0.01f)));
        };
        for (int x = 0; x + 1 < W; ++x)
            for (int side = 0; side < 2; ++side) {
                const int y = side ? H - 1 : 0;
                const float a = lvl(x, y), c = lvl(x + 1, y);
                if (a == c) continue;
                const float px = X(x + 1) + (a < c ? -0.5f * t : 0.5f * t);
                pillar({ px, side ? hh + 0.5f * t : -hh - 0.5f * t }, std::max(a, c) + rimH);
            }
        for (int y = 0; y + 1 < H; ++y)
            for (int side = 0; side < 2; ++side) {
                const int x = side ? W - 1 : 0;
                const float a = lvl(x, y), c = lvl(x, y + 1);
                if (a == c) continue;
                const float py = Y(y + 1) + (a < c ? -0.5f * t : 0.5f * t);
                pillar({ side ? hw + 0.5f * t : -hw - 0.5f * t, py }, std::max(a, c) + rimH);
            }
        // The edges between the levels: a cornice over the drop, clumps
        // down the face.
        auto edge = [&](glm::vec2 p0, glm::vec2 p1, glm::vec2 out, float top, float bottom, float seed) {
            // On the higher side, overhanging the face.
            const glm::vec2 inward = -out * 0.06f;
            pillow(m, p0 + inward, p1 + inward, top - 0.01f, 0.14f, 0.06f + 0.05f * cover, 0.07f * cover, 0.06f * cover, seed);
            if (hash1(seed) < 0.2f + 0.5f * cover) {
                const glm::vec2 at = glm::mix(p0, p1, 0.2f + 0.6f * hash1(seed + 2.0f));
                clumps(m, blob, at, out, top, bottom + 0.05f, cover, seed);
            }
        };
        for (int y = 0; y < H; ++y)
            for (int x = 0; x + 1 < W; ++x) {
                const float a = lvl(x, y), c = lvl(x + 1, y);
                if (a == c) continue;
                const float px = X(x + 1);
                edge({ px, Y(y) }, { px, Y(y + 1) }, { a > c ? 1.0f : -1.0f, 0.0f }, std::max(a, c), std::min(a, c),
                     static_cast<float>(5000 + y * 97 + x));
            }
        for (int y = 0; y + 1 < H; ++y)
            for (int x = 0; x < W; ++x) {
                const float a = lvl(x, y), c = lvl(x, y + 1);
                if (a == c) continue;
                const float py = Y(y + 1);
                edge({ X(x), py }, { X(x + 1), py }, { 0.0f, a > c ? 1.0f : -1.0f }, std::max(a, c), std::min(a, c),
                     static_cast<float>(9000 + y * 97 + x));
            }
    }
    m.computeNormals();
    return m;
}

} // namespace render
