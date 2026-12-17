// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/render/terrain.h (the 3D map as meshes: levels, cliffs, rock, low walls).

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <random>
#include <string>

#include "render/terrain.h"

using namespace render;

namespace {

// The renderer's wall: as thick as it is high.
constexpr float kT = 0.34f;
constexpr float kH = 0.34f;

snake::Board terraced(unsigned seed, int w = 18, int h = 18)
{
    snake::Board b;
    std::mt19937 rng(seed);
    b.makeTerraced(w, h, rng);
    return b;
}

void expectWellFormed(const MeshData& m, const std::string& what)
{
    ASSERT_EQ(m.indices.size() % 3, 0u) << what;
    for (uint32_t i : m.indices) ASSERT_LT(i, m.vertices.size()) << what;
    for (const Vertex& v : m.vertices) {
        ASSERT_TRUE(std::isfinite(v.position.x) && std::isfinite(v.position.y) && std::isfinite(v.position.z)) << what;
        EXPECT_NEAR(glm::length(v.normal), 1.0f, 1e-4f) << what;
    }
    // Every triangle wound to face its normal.
    for (size_t t = 0; t + 2 < m.indices.size(); t += 3) {
        const Vertex& a = m.vertices[m.indices[t]];
        const Vertex& b = m.vertices[m.indices[t + 1]];
        const Vertex& c = m.vertices[m.indices[t + 2]];
        EXPECT_GT(glm::dot(glm::cross(b.position - a.position, c.position - a.position), a.normal), 0.0f) << what;
    }
}

// The triangles of a mesh facing `n`, as their centroids.
std::vector<glm::vec3> facesTowards(const MeshData& m, const glm::vec3& n)
{
    std::vector<glm::vec3> out;
    for (size_t t = 0; t + 2 < m.indices.size(); t += 3) {
        const Vertex& a = m.vertices[m.indices[t]];
        if (glm::dot(a.normal, n) < 0.999f) continue;
        out.push_back((a.position + m.vertices[m.indices[t + 1]].position + m.vertices[m.indices[t + 2]].position) / 3.0f);
    }
    return out;
}

// Highest top face of a mesh above the point p (a horizontal square of
// half size r around it).
float topAt(const MeshData& m, glm::vec2 p, float r)
{
    float z = -1e9f;
    for (size_t t = 0; t + 2 < m.indices.size(); t += 6) {
        const Vertex& a = m.vertices[m.indices[t]];
        if (a.normal.z < 0.999f) continue;
        glm::vec2 lo(1e9f), hi(-1e9f);
        for (int k = 0; k < 6 && t + static_cast<size_t>(k) < m.indices.size(); ++k) {
            lo = glm::min(lo, glm::vec2(m.vertices[m.indices[t + static_cast<size_t>(k)]].position));
            hi = glm::max(hi, glm::vec2(m.vertices[m.indices[t + static_cast<size_t>(k)]].position));
        }
        if (p.x - r >= lo.x - 1e-4f && p.x + r <= hi.x + 1e-4f && p.y - r >= lo.y - 1e-4f && p.y + r <= hi.y + 1e-4f)
            z = std::max(z, a.position.z);
    }
    return z;
}

int levelSteps(const snake::Board& b)
{
    int n = 0;
    for (int y = 0; y < b.height(); ++y)
        for (int x = 0; x < b.width(); ++x) {
            if (x + 1 < b.width() && b.level(x, y) != b.level(x + 1, y)) ++n;
            if (y + 1 < b.height() && b.level(x, y) != b.level(x, y + 1)) ++n;
        }
    return n;
}

} // namespace

// --- rimBase ----------------------------------------------------------------

TEST(TerrainRimBase, IsZeroOnTheFlatBoard)
{
    snake::Board b;
    b.makeFlat(18, 18, false);
    for (int x = 0; x < 18; ++x) {
        EXPECT_EQ(rimBase(b, x, 0), 0);
        EXPECT_EQ(rimBase(b, x, 17), 0);
    }
}

TEST(TerrainRimBase, IsTheHighestOfTheCellAndItsNeighbours)
{
    const snake::Board b = terraced(4);
    for (int y = 0; y < b.height(); ++y)
        for (int x = 0; x < b.width(); ++x) {
            int want = b.level(x, y);
            if (x > 0) want = std::max(want, b.level(x - 1, y));
            if (x + 1 < b.width()) want = std::max(want, b.level(x + 1, y));
            if (y > 0) want = std::max(want, b.level(x, y - 1));
            if (y + 1 < b.height()) want = std::max(want, b.level(x, y + 1));
            EXPECT_EQ(rimBase(b, x, y), want) << x << "," << y;
        }
}

TEST(TerrainRimBase, ClampsCellsOutsideTheBoard)
{
    const snake::Board b = terraced(9);
    EXPECT_EQ(rimBase(b, -3, -3), rimBase(b, 0, 0));
    EXPECT_EQ(rimBase(b, 40, 5), rimBase(b, b.width() - 1, 5));
    EXPECT_EQ(rimBase(b, 5, 40), rimBase(b, 5, b.height() - 1));
}

// --- flat board -------------------------------------------------------------

TEST(TerrainFlat, HasNoLevelsNorCliffs)
{
    snake::Board b;
    b.makeFlat(18, 18, false);
    const TerrainMeshes t = buildTerrain(b, kT, kH);
    EXPECT_TRUE(t.tops.vertices.empty());
    EXPECT_TRUE(t.cliffs.vertices.empty());
    EXPECT_FALSE(t.rims.vertices.empty());
    EXPECT_FALSE(t.rock.vertices.empty());
}

TEST(TerrainFlat, RimIsALowWallFlushWithTheBoard)
{
    snake::Board b;
    b.makeFlat(16, 12, false);
    const float t = 0.3f, h = 0.5f;
    const TerrainMeshes m = buildTerrain(b, t, h);
    expectWellFormed(m.rims, "rims");
    float inner = 1e9f, outer = -1e9f, zMin = 1e9f, zMax = -1e9f;
    for (const Vertex& v : m.rims.vertices) {
        const float out = std::max(std::fabs(v.position.x) - 8.0f, std::fabs(v.position.y) - 6.0f);
        inner = std::min(inner, out);
        outer = std::max(outer, out);
        zMin = std::min(zMin, v.position.z);
        zMax = std::max(zMax, v.position.z);
    }
    EXPECT_NEAR(inner, 0.0f, 1e-5f);   // flush with the edge of the board, never on it
    EXPECT_NEAR(outer, t, 1e-5f);      // as thick as asked
    EXPECT_NEAR(zMin, 0.0f, 1e-6f);
    EXPECT_NEAR(zMax, h, 1e-6f);
}

TEST(TerrainFlat, OneBrickPerEdgeCellAndTheCorners)
{
    snake::Board b;
    b.makeFlat(10, 7, false);
    const TerrainMeshes m = buildTerrain(b, kT, kH);
    // Boxes of 24 vertices: 2 per column, 2 per row, 4 corners.
    EXPECT_EQ(m.rims.vertices.size(), static_cast<size_t>(24 * (2 * 10 + 2 * 7 + 4)));
    EXPECT_EQ(m.rock.vertices.size(), m.rims.vertices.size());
}

TEST(TerrainFlat, RockIsAThinFootUnderTheRim)
{
    snake::Board b;
    b.makeFlat(18, 18, false);
    const TerrainMeshes m = buildTerrain(b, kT, kH);
    expectWellFormed(m.rock, "rock");
    for (const Vertex& v : m.rock.vertices) {
        EXPECT_GE(v.position.z, -0.05f - 1e-6f);
        EXPECT_LE(v.position.z, 1e-6f);
        EXPECT_GE(std::max(std::fabs(v.position.x), std::fabs(v.position.y)), 9.0f - 1e-5f);
    }
}

// --- terraced board ---------------------------------------------------------

TEST(TerrainTerraced, MeshesAreWellFormed)
{
    for (unsigned seed = 1; seed <= 5; ++seed) {
        const TerrainMeshes m = buildTerrain(terraced(seed), kT, kH);
        expectWellFormed(m.tops, "tops");
        expectWellFormed(m.cliffs, "cliffs");
        expectWellFormed(m.rock, "rock");
        expectWellFormed(m.rims, "rims");
    }
}

TEST(TerrainTerraced, TopsAreOneQuadPerRaisedRectangleAtItsLevel)
{
    for (unsigned seed = 1; seed <= 5; ++seed) {
        const snake::Board b = terraced(seed);
        const TerrainMeshes m = buildTerrain(b, kT, kH);
        int raised = 0;
        float area = 0.0f;
        for (int q = 0; q < 4; ++q) {
            const int x = (q & 1) ? b.cutX() : 0, y = (q & 2) ? b.cutY() : 0;
            if (b.level(x, y) > 0) {
                ++raised;
                area += static_cast<float>(((q & 1) ? b.width() - b.cutX() : b.cutX()) * ((q & 2) ? b.height() - b.cutY() : b.cutY()));
            }
        }
        EXPECT_EQ(m.tops.vertices.size(), static_cast<size_t>(4 * raised)) << seed;
        float meshArea = 0.0f;
        for (size_t t = 0; t + 2 < m.tops.indices.size(); t += 3) {
            const glm::vec3& a = m.tops.vertices[m.tops.indices[t]].position;
            const glm::vec3& c1 = m.tops.vertices[m.tops.indices[t + 1]].position;
            const glm::vec3& c2 = m.tops.vertices[m.tops.indices[t + 2]].position;
            meshArea += 0.5f * glm::cross(c1 - a, c2 - a).z;
        }
        EXPECT_NEAR(meshArea, area, 1e-3f) << seed;
        // Each corner lies at the level of the cell inside it.
        for (const Vertex& v : m.tops.vertices) {
            EXPECT_EQ(v.normal, glm::vec3(0, 0, 1));
            const float cx = v.position.x + 9.0f, cy = v.position.y + 9.0f;
            bool found = false;
            for (int dy = -1; dy <= 0 && !found; ++dy)
                for (int dx = -1; dx <= 0 && !found; ++dx) {
                    const int x = static_cast<int>(std::lround(cx)) + dx, y = static_cast<int>(std::lround(cy)) + dy;
                    if (x >= 0 && y >= 0 && x < b.width() && y < b.height() && static_cast<float>(b.level(x, y)) == v.position.z)
                        found = true;
                }
            EXPECT_TRUE(found);
        }
    }
}

TEST(TerrainTerraced, OneCliffQuadPerStepFacingTheLowerSide)
{
    for (unsigned seed = 1; seed <= 5; ++seed) {
        const snake::Board b = terraced(seed);
        const TerrainMeshes m = buildTerrain(b, kT, kH);
        EXPECT_EQ(m.cliffs.vertices.size(), static_cast<size_t>(4 * levelSteps(b))) << seed;
        for (size_t q = 0; q + 3 < m.cliffs.vertices.size(); q += 4) {
            const Vertex& v = m.cliffs.vertices[q];
            glm::vec3 lo(1e9f), hi(-1e9f);
            for (size_t k = 0; k < 4; ++k) {
                lo = glm::min(lo, m.cliffs.vertices[q + k].position);
                hi = glm::max(hi, m.cliffs.vertices[q + k].position);
            }
            // Vertical, one cell wide, horizontal normal.
            EXPECT_FLOAT_EQ(v.normal.z, 0.0f);
            EXPECT_NEAR(glm::length(glm::vec2(hi - lo)), 1.0f, 1e-5f);
            // From the lower level up to the higher one, facing the lower cell.
            const glm::vec2 mid = 0.5f * glm::vec2(lo + hi) + glm::vec2(9.0f);
            const glm::vec2 front = mid + 0.5f * glm::vec2(v.normal);
            const glm::vec2 back = mid - 0.5f * glm::vec2(v.normal);
            const int lower = b.level(static_cast<int>(std::floor(front.x)), static_cast<int>(std::floor(front.y)));
            const int upper = b.level(static_cast<int>(std::floor(back.x)), static_cast<int>(std::floor(back.y)));
            EXPECT_LT(lower, upper);
            EXPECT_FLOAT_EQ(lo.z, static_cast<float>(lower));
            EXPECT_FLOAT_EQ(hi.z, static_cast<float>(upper));
        }
    }
}

TEST(TerrainTerraced, RockRisesUpToTheLevelOfTheEdgeCell)
{
    for (unsigned seed = 1; seed <= 4; ++seed) {
        const snake::Board b = terraced(seed);
        const TerrainMeshes m = buildTerrain(b, kT, kH);
        const float hw = 9.0f, hh = 9.0f;
        for (int x = 0; x < b.width(); ++x) {
            const float cx = static_cast<float>(x) - hw + 0.5f;
            EXPECT_FLOAT_EQ(topAt(m.rock, { cx, -hh - 0.5f * kT }, 0.05f), static_cast<float>(b.level(x, 0))) << x;
            EXPECT_FLOAT_EQ(topAt(m.rock, { cx, hh + 0.5f * kT }, 0.05f), static_cast<float>(b.level(x, b.height() - 1))) << x;
        }
        for (int y = 0; y < b.height(); ++y) {
            const float cy = static_cast<float>(y) - hh + 0.5f;
            EXPECT_FLOAT_EQ(topAt(m.rock, { -hw - 0.5f * kT, cy }, 0.05f), static_cast<float>(b.level(0, y))) << y;
            EXPECT_FLOAT_EQ(topAt(m.rock, { hw + 0.5f * kT, cy }, 0.05f), static_cast<float>(b.level(b.width() - 1, y))) << y;
        }
        // The rock reaches down below the ground.
        float zMin = 1e9f;
        for (const Vertex& v : m.rock.vertices) zMin = std::min(zMin, v.position.z);
        EXPECT_NEAR(zMin, -0.05f, 1e-6f);
    }
}

TEST(TerrainTerraced, RimIsAWallHighAboveTheEdgeCellAndFlushWithTheBoard)
{
    const snake::Board b = terraced(3);
    const TerrainMeshes m = buildTerrain(b, kT, kH);
    // Where no step is near, the wall is rimH above the level of the cell.
    for (int x = 0; x < b.width(); ++x) {
        if (x == b.cutX() - 1 || x == b.cutX()) continue;   // the pillar at the step
        const float cx = static_cast<float>(x) - 9.0f + 0.5f;
        EXPECT_NEAR(topAt(m.rims, { cx, -9.0f - 0.5f * kT }, 0.05f), static_cast<float>(b.level(x, 0)) + kH, 1e-5f) << x;
        EXPECT_NEAR(topAt(m.rims, { cx, 9.0f + 0.5f * kT }, 0.05f), static_cast<float>(b.level(x, b.height() - 1)) + kH, 1e-5f) << x;
    }
    for (const Vertex& v : m.rims.vertices) {
        const float out = std::max(std::fabs(v.position.x) - 9.0f, std::fabs(v.position.y) - 9.0f);
        EXPECT_GE(out, -1e-5f);
        EXPECT_LE(out, kT + 1e-5f);
    }
}

TEST(TerrainTerraced, StepsOfTheWallGetABrickPillarOnTheLowerSide)
{
    for (unsigned seed = 1; seed <= 4; ++seed) {
        const snake::Board b = terraced(seed);
        const TerrainMeshes m = buildTerrain(b, kT, kH);
        // Along the south edge, at the x cut.
        const int x = b.cutX() - 1;
        const float a = static_cast<float>(b.level(x, 0)), c = static_cast<float>(b.level(x + 1, 0));
        if (a == c) continue;
        const float px = static_cast<float>(x + 1) - 9.0f;
        // The pillar: as thick as the wall, on the lower side of the step,
        // up to the top of the higher wall.
        const float side = a < c ? -1.0f : 1.0f;
        EXPECT_NEAR(topAt(m.rims, { px + side * 0.5f * kT, -9.0f - 0.5f * kT }, 0.05f), std::max(a, c) + kH, 1e-5f) << seed;
        // Beyond the pillar, the lower wall.
        EXPECT_NEAR(topAt(m.rims, { px + side * (kT + 0.2f), -9.0f - 0.5f * kT }, 0.05f), std::min(a, c) + kH, 1e-5f) << seed;
    }
}

TEST(TerrainTerraced, EveryPartOfTheRimHasTheGivenThickness)
{
    const snake::Board b = terraced(6);
    const float t = 0.25f;
    const TerrainMeshes m = buildTerrain(b, t, 0.5f);
    // Faces turned away from the board are at distance t from the edge, the
    // ones turned towards it are flush with it.
    for (const glm::vec3& c : facesTowards(m.rims, { 0, -1, 0 })) {
        if (std::fabs(c.x) < 9.0f && c.y < 0.0f) {
            EXPECT_NEAR(c.y, -9.0f - t, 1e-5f);
        }
    }
    for (const glm::vec3& c : facesTowards(m.rims, { 0, 1, 0 })) {
        if (std::fabs(c.x) < 9.0f && c.y < 0.0f) {
            EXPECT_NEAR(c.y, -9.0f, 1e-5f);
        }
    }
}
