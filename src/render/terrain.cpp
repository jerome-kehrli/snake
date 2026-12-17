// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================
#include "render/terrain.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

#include "render/geometry.h"

namespace render {

namespace {

// A quad, wound so that it faces `normal`.
void quad(MeshData& m, glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d, const glm::vec3& normal)
{
    if (glm::dot(glm::cross(b - a, c - a), normal) < 0.0f) {
        std::swap(b, d);
    }
    const uint32_t base = static_cast<uint32_t>(m.vertices.size());
    const glm::vec3 t = glm::normalize(b - a);
    for (const glm::vec3& p : { a, b, c, d }) {
        Vertex v;
        v.position = p;
        v.normal = normal;
        v.uv = glm::vec2(glm::dot(p, t), p.z);
        v.tangent = t;
        m.vertices.push_back(v);
    }
    m.indices.insert(m.indices.end(), { base, base + 1, base + 2, base, base + 2, base + 3 });
}

void addBox(MeshData& m, const glm::vec3& lo, const glm::vec3& hi)
{
    if (hi.x - lo.x < 1e-4f || hi.y - lo.y < 1e-4f || hi.z - lo.z < 1e-4f) return;
    m.append(geometry::box(hi - lo), glm::translate(glm::mat4(1.0f), 0.5f * (lo + hi)));
}

} // namespace

int rimBase(const snake::Board& b, int x, int y)
{
    x = std::clamp(x, 0, b.width() - 1);
    y = std::clamp(y, 0, b.height() - 1);
    int l = b.level(x, y);
    const int dx[4] = { 1, -1, 0, 0 };
    const int dy[4] = { 0, 0, 1, -1 };
    for (int i = 0; i < 4; ++i) {
        const int nx = x + dx[i];
        const int ny = y + dy[i];
        if (nx >= 0 && ny >= 0 && nx < b.width() && ny < b.height()) l = std::max(l, b.level(nx, ny));
    }
    return l;
}

TerrainMeshes buildTerrain(const snake::Board& b, float t, float rimH)
{
    TerrainMeshes out;
    const int W = b.width();
    const int H = b.height();
    const float hw = 0.5f * static_cast<float>(W);
    const float hh = 0.5f * static_cast<float>(H);
    auto X = [hw](int x) { return static_cast<float>(x) - hw; };
    auto Y = [hh](int y) { return static_cast<float>(y) - hh; };

    // The raised levels: one quad per rectangle.
    for (int q = 0; q < 4; ++q) {
        const int x0 = (q & 1) ? b.cutX() : 0;
        const int x1 = (q & 1) ? W : b.cutX();
        const int y0 = (q & 2) ? b.cutY() : 0;
        const int y1 = (q & 2) ? H : b.cutY();
        if (x1 <= x0 || y1 <= y0) continue;
        const float z = static_cast<float>(b.level(x0, y0));
        if (z <= 0.0f) continue;
        quad(out.tops, { X(x0), Y(y0), z }, { X(x1), Y(y0), z }, { X(x1), Y(y1), z }, { X(x0), Y(y1), z }, { 0, 0, 1 });
    }

    // The walls between levels, one quad per cell edge, facing the lower side.
    for (int y = 0; y < H; ++y)
        for (int x = 0; x + 1 < W; ++x) {
            const int a = b.level(x, y);
            const int c = b.level(x + 1, y);
            if (a == c) continue;
            const float lo = static_cast<float>(std::min(a, c));
            const float hi = static_cast<float>(std::max(a, c));
            const float px = X(x + 1);
            quad(out.cliffs, { px, Y(y), lo }, { px, Y(y + 1), lo }, { px, Y(y + 1), hi }, { px, Y(y), hi },
                 { a > c ? 1.0f : -1.0f, 0.0f, 0.0f });
        }
    for (int y = 0; y + 1 < H; ++y)
        for (int x = 0; x < W; ++x) {
            const int a = b.level(x, y);
            const int c = b.level(x, y + 1);
            if (a == c) continue;
            const float lo = static_cast<float>(std::min(a, c));
            const float hi = static_cast<float>(std::max(a, c));
            const float py = Y(y + 1);
            quad(out.cliffs, { X(x), py, lo }, { X(x + 1), py, lo }, { X(x + 1), py, hi }, { X(x), py, hi },
                 { 0.0f, a > c ? 1.0f : -1.0f, 0.0f });
        }

    // Around the board: a straight face of rock, flush with the board, up
    // to the ground of the level inside, and the low brick wall on top of it.
    auto lv = [&](int cx, int cy) { return static_cast<float>(b.level(std::clamp(cx, 0, W - 1), std::clamp(cy, 0, H - 1))); };
    auto column = [&](float x0, float y0, float x1, float y1, float ground) {
        addBox(out.rock, { x0, y0, -0.05f }, { x1, y1, ground });
        addBox(out.rims, { x0, y0, ground }, { x1, y1, ground + rimH });
    };
    for (int x = 0; x < W; ++x) {
        column(X(x), -hh - t, X(x + 1), -hh, lv(x, 0));
        column(X(x), hh, X(x + 1), hh + t, lv(x, H - 1));
    }
    for (int y = 0; y < H; ++y) {
        column(-hw - t, Y(y), -hw, Y(y + 1), lv(0, y));
        column(hw, Y(y), hw + t, Y(y + 1), lv(W - 1, y));
    }
    column(-hw - t, -hh - t, -hw, -hh, lv(0, 0));
    column(hw, -hh - t, hw + t, -hh, lv(W - 1, 0));
    column(-hw - t, hh, -hw, hh + t, lv(0, H - 1));
    column(hw, hh, hw + t, hh + t, lv(W - 1, H - 1));
    // Where the wall meets a higher level: a brick pillar as wide as the wall
    // is high, on the lower side, up to the top of the higher wall.
    for (int x = 0; x + 1 < W; ++x)
        for (int side = 0; side < 2; ++side) {
            const int y = side ? H - 1 : 0;
            const float a = lv(x, y), c = lv(x + 1, y);
            if (a == c) continue;
            const float px = X(x + 1);
            const float y0 = side ? hh : -hh - t;
            if (a < c) addBox(out.rims, { px - t, y0, a }, { px, y0 + t, c + rimH });
            else addBox(out.rims, { px, y0, c }, { px + t, y0 + t, a + rimH });
        }
    for (int y = 0; y + 1 < H; ++y)
        for (int side = 0; side < 2; ++side) {
            const int x = side ? W - 1 : 0;
            const float a = lv(x, y), c = lv(x, y + 1);
            if (a == c) continue;
            const float py = Y(y + 1);
            const float x0 = side ? hw : -hw - t;
            if (a < c) addBox(out.rims, { x0, py - t, a }, { x0 + t, py, c + rimH });
            else addBox(out.rims, { x0, py, c }, { x0 + t, py + t, a + rimH });
        }
    return out;
}

} // namespace render
