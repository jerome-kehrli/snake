// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/render/snow.h (the snow piled on and around the walls).

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <random>

#include "render/snow.h"

using namespace render;

namespace {

constexpr float kT = 0.34f;
constexpr float kH = 0.34f;

snake::Board flat(bool wrap = false)
{
    snake::Board b;
    b.makeFlat(18, 18, wrap);
    return b;
}

snake::Board terraced(unsigned seed)
{
    snake::Board b;
    std::mt19937 rng(seed);
    b.makeTerraced(18, 18, rng);
    return b;
}

float maxZ(const MeshData& m)
{
    float z = -1e9f;
    for (const Vertex& v : m.vertices) z = std::max(z, v.position.z);
    return z;
}

// How far outside the board a point is (negative: inside).
float outside(const glm::vec3& p, const snake::Board& b)
{
    return std::max(std::fabs(p.x) - 0.5f * static_cast<float>(b.width()), std::fabs(p.y) - 0.5f * static_cast<float>(b.height()));
}

void expectWellFormed(const MeshData& m)
{
    ASSERT_FALSE(m.vertices.empty());
    ASSERT_EQ(m.indices.size() % 3, 0u);
    for (uint32_t i : m.indices) ASSERT_LT(i, m.vertices.size());
    for (const Vertex& v : m.vertices) {
        ASSERT_TRUE(std::isfinite(v.position.x) && std::isfinite(v.position.y) && std::isfinite(v.position.z));
        EXPECT_NEAR(glm::length(v.normal), 1.0f, 1e-3f);
    }
}

} // namespace

TEST(Snow, NothingWithoutCover)
{
    EXPECT_TRUE(buildSnow(flat(), kT, kH, 0.0f).vertices.empty());
    EXPECT_TRUE(buildSnow(flat(), kT, kH, 0.019f).indices.empty());
    EXPECT_TRUE(buildSnow(terraced(2), kT, kH, 0.0f).vertices.empty());
    EXPECT_TRUE(buildSnow(flat(), kT, kH, -1.0f).vertices.empty());
}

TEST(Snow, SomeSnowAsSoonAsThereIsCover)
{
    EXPECT_FALSE(buildSnow(flat(), kT, kH, 0.05f).vertices.empty());
}

TEST(Snow, IsAWellFormedMesh)
{
    expectWellFormed(buildSnow(flat(), kT, kH, 0.5f));
    expectWellFormed(buildSnow(flat(true), kT, kH, 1.0f));
    for (unsigned seed = 1; seed <= 3; ++seed) expectWellFormed(buildSnow(terraced(seed), kT, kH, 1.0f));
}

TEST(Snow, MostlyFacesUp)
{
    const MeshData m = buildSnow(flat(), kT, kH, 0.8f);
    int up = 0;
    for (const Vertex& v : m.vertices) up += v.normal.z > 0.0f ? 1 : 0;
    EXPECT_GT(static_cast<float>(up) / static_cast<float>(m.vertices.size()), 0.6f);
}

TEST(Snow, GrowsWithTheCover)
{
    const snake::Board b = flat();
    float lastTop = 0.0f, lastDrift = 0.0f;
    for (float cover : { 0.1f, 0.4f, 0.7f, 1.0f }) {
        const MeshData m = buildSnow(b, kT, kH, cover);
        const float top = maxZ(m);
        EXPECT_GT(top, lastTop) << cover;           // a thicker cap on the walls
        float drift = 0.0f;                         // deeper drifts outside
        for (const Vertex& v : m.vertices)
            if (outside(v.position, b) > kT + 0.2f) drift = std::max(drift, v.position.z);
        EXPECT_GT(drift, lastDrift) << cover;
        lastTop = top;
        lastDrift = drift;
    }
    // The cap on the wall: never higher than its full thickness allows.
    EXPECT_GT(lastTop, kH + 0.05f);
    EXPECT_LT(lastTop, kH + 0.13f * 1.35f + 0.01f);
}

TEST(Snow, StaysAlongTheWallsOfTheFlatBoard)
{
    const snake::Board b = flat();
    for (float cover : { 0.2f, 1.0f }) {
        const MeshData m = buildSnow(b, kT, kH, cover);
        for (const Vertex& v : m.vertices) {
            const float d = outside(v.position, b);
            // The cap overhangs the wall a little, the drifts lie just outside.
            EXPECT_GT(d, -0.12f);
            EXPECT_LT(d, kT + 0.8f);
            EXPECT_GT(v.position.z, -0.05f);
            EXPECT_LT(v.position.z, kH + 0.3f);
        }
    }
}

TEST(Snow, LowerOnTheWrappedBoardWhereTheWallIsAKerb)
{
    // With connected edges the wall is only a low kerb (0.07).
    const float wrapped = maxZ(buildSnow(flat(true), kT, kH, 1.0f));
    const float walled = maxZ(buildSnow(flat(false), kT, kH, 1.0f));
    EXPECT_LT(wrapped, walled - 0.2f);
}

TEST(Snow, OnTheTerracesItLiesOnTheWallsAndAlongTheSteps)
{
    for (unsigned seed = 1; seed <= 4; ++seed) {
        const snake::Board b = terraced(seed);
        const MeshData m = buildSnow(b, kT, kH, 1.0f);
        const float cutX = static_cast<float>(b.cutX()) - 9.0f;
        const float cutY = static_cast<float>(b.cutY()) - 9.0f;
        for (const Vertex& v : m.vertices) {
            const float d = outside(v.position, b);
            const bool nearWall = d > -0.12f && d < kT + 0.8f;
            const bool nearStep = std::fabs(v.position.x - cutX) < 0.45f || std::fabs(v.position.y - cutY) < 0.45f;
            EXPECT_TRUE(nearWall || nearStep) << v.position.x << "," << v.position.y;
            EXPECT_GT(v.position.z, -0.05f);
            EXPECT_LT(v.position.z, static_cast<float>(b.maxLevel()) + kH + 0.3f);
        }
    }
}

TEST(Snow, TheCapFollowsTheHeightOfTheWall)
{
    const snake::Board b = terraced(5);
    const MeshData m = buildSnow(b, kT, kH, 1.0f);
    // On top of the wall, along the south edge, above each cell: the cap is
    // just above the wall (level + rimH), never far above.
    for (int x = 1; x + 1 < b.width(); ++x) {
        if (x == b.cutX() - 1 || x == b.cutX()) continue;
        const float cx = static_cast<float>(x) - 9.0f + 0.5f;
        float top = -1e9f;
        for (const Vertex& v : m.vertices)
            if (std::fabs(v.position.x - cx) < 0.3f && std::fabs(v.position.y + 9.0f + 0.5f * kT) < 0.05f)
                top = std::max(top, v.position.z);
        const float wall = static_cast<float>(b.level(x, 0)) + kH;
        EXPECT_GT(top, wall) << x;
        EXPECT_LT(top, wall + 0.2f) << x;
    }
}

TEST(Snow, IsDeterministic)
{
    const MeshData a = buildSnow(terraced(7), kT, kH, 0.6f);
    const MeshData b = buildSnow(terraced(7), kT, kH, 0.6f);
    ASSERT_EQ(a.vertices.size(), b.vertices.size());
    EXPECT_EQ(a.indices, b.indices);
    for (size_t i = 0; i < a.vertices.size(); ++i) EXPECT_EQ(a.vertices[i].position, b.vertices[i].position);
}
