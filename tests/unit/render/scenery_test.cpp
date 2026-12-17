// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#include <gtest/gtest.h>

#include <cmath>
#include <set>

#include "render/scenery.h"

using namespace render;
using namespace render::scenery;

namespace {

constexpr float kPi = 3.14159265358979f;

std::vector<Obstacle> someTrees(const glm::vec2& half)
{
    // A ring of forest from 4 to 26 cells beyond the walls.
    std::vector<Obstacle> trees;
    for (int i = 0; i < 400; ++i) {
        const float a = static_cast<float>(i) * 2.39996f;
        const float d = 4.0f + static_cast<float>((i * 37) % 220) / 10.0f;
        const glm::vec2 dir(std::cos(a), std::sin(a));
        const float t = std::min((half.x + d) / std::max(std::fabs(dir.x), 1e-3f), (half.y + d) / std::max(std::fabs(dir.y), 1e-3f));
        trees.push_back(Obstacle{ dir * t, 1.2f });
    }
    return trees;
}

void expectFlatNormals(const MeshData& m)
{
    ASSERT_FALSE(m.vertices.empty());
    ASSERT_EQ(m.indices.size() % 3, 0u);
    for (uint32_t i : m.indices) ASSERT_LT(i, m.vertices.size());
    for (const Vertex& v : m.vertices) EXPECT_NEAR(glm::length(v.normal), 1.0f, 1e-3f);
}

} // namespace

TEST(Scenery, EdgeDistance)
{
    const glm::vec2 half(10.0f, 6.0f);
    EXPECT_FLOAT_EQ(edgeDistance(glm::vec2(0.0f), half), -6.0f);
    EXPECT_FLOAT_EQ(edgeDistance(glm::vec2(13.0f, 0.0f), half), 3.0f);
    EXPECT_FLOAT_EQ(edgeDistance(glm::vec2(0.0f, -9.0f), half), 3.0f);
}

TEST(Scenery, PlacesEverythingOffTheBoardAndOutOfTheWay)
{
    for (float size : { 6.0f, 9.0f, 12.0f }) {
        const glm::vec2 half(size + 0.34f);
        const std::vector<Obstacle> trees = someTrees(half);
        for (uint32_t seed = 1; seed < 40; ++seed) {
            const Layout l = place(seed, half, trees);
            ASSERT_TRUE(l.valid);
            // The cottage: at the edge of the forest, far enough not to hide the board.
            const float dc = edgeDistance(l.cottage, half);
            EXPECT_GE(dc, 9.0f);
            EXPECT_LE(dc, 14.0f);
            // The pond: in the meadow, all of it beyond the walls and the orchard.
            EXPECT_GT(edgeDistance(l.pond, half) - l.pondRadius * 1.25f, 4.7f);
            EXPECT_GE(l.pondRadius, 1.9f);
            EXPECT_LE(l.pondRadius, 2.6f);
            EXPECT_GT(glm::length(l.pond - l.cottage), l.pondRadius + kCottageClearance);
            EXPECT_GE(l.vaneLamp, 0);
            EXPECT_LT(l.vaneLamp, 4);
            EXPECT_GE(l.roofKind, 0);
            EXPECT_LT(l.roofKind, 3);
            // The front of the cottage looks towards the board.
            const glm::vec2 front(std::sin(l.cottageYaw), -std::cos(l.cottageYaw));
            EXPECT_GT(glm::dot(front, glm::normalize(-l.cottage)), 0.2f);
        }
    }
}

TEST(Scenery, PlacesChangeWithTheSeedButNotWithoutIt)
{
    const glm::vec2 half(12.34f);
    const std::vector<Obstacle> trees = someTrees(half);
    const Layout a = place(7, half, trees);
    const Layout b = place(7, half, trees);
    EXPECT_EQ(a.cottage, b.cottage);
    EXPECT_EQ(a.pond, b.pond);
    std::set<std::pair<int, int>> cottages;
    for (uint32_t seed = 1; seed <= 10; ++seed) {
        const Layout l = place(seed, half, trees);
        cottages.insert({ static_cast<int>(std::floor(l.cottage.x)), static_cast<int>(std::floor(l.cottage.y)) });
    }
    EXPECT_GE(cottages.size(), 6u);
}

TEST(Scenery, TheCottageAvoidsTheTreesWhenItCan)
{
    const glm::vec2 half(12.34f);
    const std::vector<Obstacle> trees = someTrees(half);
    int clear = 0;
    for (uint32_t seed = 1; seed <= 20; ++seed) {
        const Layout l = place(seed, half, trees);
        bool ok = true;
        for (const Obstacle& t : trees)
            if (glm::length(t.pos - l.cottage) < kCottageClearance + 0.5f * t.radius) ok = false;
        clear += ok ? 1 : 0;
    }
    EXPECT_GE(clear, 18);
}

TEST(Scenery, PondShape)
{
    Layout l;
    l.pond = glm::vec2(20.0f, -3.0f);
    l.pondRadius = 2.0f;
    l.pondShape = glm::vec4(0.1f, 1.0f, 0.08f, 2.0f);
    for (int i = 0; i < 36; ++i) {
        const float a = static_cast<float>(i) * 2.0f * kPi / 36.0f;
        const float r = pondRadiusAt(l, a);
        EXPECT_GT(r, 2.0f * (1.0f - 0.22f));
        EXPECT_LT(r, 2.0f * (1.0f + 0.22f));
        const glm::vec2 dir(std::cos(a), std::sin(a));
        EXPECT_NEAR(pondDepth(l, l.pond + dir * r), 0.0f, 1e-4f);
        EXPECT_GT(pondDepth(l, l.pond + dir * (r * 0.5f)), 0.0f);
        EXPECT_LT(pondDepth(l, l.pond + dir * (r + 0.5f)), 0.0f);
    }
    // Irregular: not a circle.
    float lo = 1e9f, hi = 0.0f;
    for (int i = 0; i < 72; ++i) {
        const float r = pondRadiusAt(l, static_cast<float>(i) * kPi / 36.0f);
        lo = std::min(lo, r);
        hi = std::max(hi, r);
    }
    EXPECT_GT(hi - lo, 0.2f);
}

TEST(Scenery, NearCottageFollowsItsTurn)
{
    Layout l;
    l.cottage = glm::vec2(5.0f, 5.0f);
    l.cottageYaw = 0.5f * kPi;   // the front looks towards +x
    EXPECT_TRUE(nearCottage(l, l.cottage, 0.0f));
    // Turned a quarter: its width lies along y.
    EXPECT_TRUE(nearCottage(l, l.cottage + glm::vec2(0.0f, kCottageHalfWidth - 0.1f), 0.0f));
    EXPECT_FALSE(nearCottage(l, l.cottage + glm::vec2(kCottageHalfWidth - 0.1f, 0.0f), 0.0f));
    EXPECT_TRUE(nearCottage(l, l.cottage + glm::vec2(kCottageHalfWidth - 0.1f, 0.0f), 0.5f));
}

TEST(Scenery, CottageMeshes)
{
    const CottageMeshes c = buildCottage();
    for (const MeshData* m : { &c.walls, &c.timber, &c.roof, &c.stone, &c.wood, &c.glass }) expectFlatNormals(*m);
    // Walls, a roof above them, a chimney above the roof, windows on the walls.
    float roofTop = 0.0f;
    for (const Vertex& v : c.roof.vertices) roofTop = std::max(roofTop, v.position.z);
    EXPECT_GT(roofTop, kCottageRidge);
    EXPECT_LT(roofTop, kCottageRidge + 0.3f);
    EXPECT_GT(c.chimneyTop.z, roofTop);
    EXPECT_EQ(c.windows.size(), 3u);
    EXPECT_EQ(c.windowNormals.size(), c.windows.size());
    for (const Vertex& v : c.walls.vertices) {
        EXPECT_LE(std::fabs(v.position.x), kCottageHalfWidth + 1e-4f);
        EXPECT_LE(std::fabs(v.position.y), kCottageHalfDepth + 1e-4f);
    }
    // The normals of the box faces point out of the house.
    for (const Vertex& v : c.walls.vertices) {
        if (std::fabs(v.normal.z) > 0.5f) continue;
        EXPECT_GE(glm::dot(glm::vec2(v.normal), glm::vec2(v.position)), 0.0f);
    }
}

TEST(Scenery, VaneMeshes)
{
    const MeshData fixed = vaneFixed();
    const MeshData arrow = vaneArrow();
    ASSERT_FALSE(fixed.vertices.empty());
    expectFlatNormals(arrow);
    // The arrow points along +x: the head reaches further than the tail.
    float front = -1e9f, back = 1e9f;
    for (const Vertex& v : arrow.vertices) {
        front = std::max(front, v.position.x);
        back = std::min(back, v.position.x);
    }
    EXPECT_GT(front, 0.5f);
    EXPECT_LT(back, -0.5f);
}

TEST(Scenery, PondPlantsStayInThePond)
{
    Layout l;
    l.pond = glm::vec2(18.0f, 2.0f);
    l.pondRadius = 2.2f;
    l.pondShape = glm::vec4(0.1f, 0.3f, 0.07f, 1.1f);
    l.seed = 1234u;
    const PondPlants p = buildPondPlants(l);
    int reeds = 0;
    for (int g = 0; g < 4; ++g) {
        reeds += static_cast<int>(p.reeds[g].vertices.size());
        for (const Vertex& v : p.reeds[g].vertices) {
            EXPECT_LE(v.position.z, kReedHeight + 0.1f);
            EXPECT_LT(glm::length(glm::vec2(v.position)), l.pondRadius * 1.5f);
        }
    }
    EXPECT_GT(reeds, 0);
    EXPECT_FALSE(p.pads.vertices.empty());
    EXPECT_FALSE(p.petals.vertices.empty());   // at least one flower
    for (const Vertex& v : p.pads.vertices) EXPECT_GT(pondDepth(l, l.pond + glm::vec2(v.position)), 0.0f);
    EXPECT_GE(p.stones.size(), 9u);
}

TEST(Scenery, AngleDeltaWraps)
{
    EXPECT_NEAR(angleDelta(0.1f, -0.1f), 0.2f, 1e-5f);
    EXPECT_NEAR(angleDelta(3.0f, -3.0f), 6.0f - 2.0f * kPi, 1e-5f);
    EXPECT_NEAR(angleDelta(-3.0f, 3.0f), -(6.0f - 2.0f * kPi), 1e-5f);
}

TEST(Scenery, VanePointsIntoTheWind)
{
    // The wind blows towards +x: it comes from -x, the arrow points to -x.
    EXPECT_NEAR(std::fabs(vaneTarget(glm::vec2(1.0f, 0.0f))), kPi, 1e-5f);
    EXPECT_NEAR(vaneTarget(glm::vec2(0.0f, -1.0f)), 0.5f * kPi, 1e-5f);
    Vane v;
    for (int i = 0; i < 60 * 30; ++i) v.update(1.0f / 60.0f, glm::vec2(0.0f, -1.0f), 0.5f);
    EXPECT_NEAR(angleDelta(v.angle, 0.5f * kPi), 0.0f, 0.25f);
}

TEST(Scenery, VaneLagsAndOvershoots)
{
    Vane v;
    v.angle = 0.0f;
    const glm::vec2 wind(0.0f, -1.0f);   // target: +pi/2
    // Not there at once.
    v.update(0.1f, wind, 0.3f);
    EXPECT_LT(v.angle, 0.5f * 0.5f * kPi);
    // Swings past the wind before settling.
    float most = 0.0f;
    for (int i = 0; i < 60 * 5; ++i) {
        v.update(1.0f / 60.0f, wind, 0.3f);
        most = std::max(most, v.angle);
    }
    EXPECT_GT(most, 0.5f * kPi + 0.05f);
}

TEST(Scenery, VaneIsStableWithLongFramesAndWrapsAround)
{
    Vane v;
    v.angle = 3.0f;
    for (int i = 0; i < 100; ++i) v.update(0.5f, glm::vec2(1.0f, 0.02f), 1.0f);   // target near -pi / pi
    EXPECT_TRUE(std::isfinite(v.angle));
    EXPECT_LE(std::fabs(v.angle), kPi + 1e-4f);
    EXPECT_GT(std::fabs(v.angle), kPi - 0.6f);
    // Nothing happens without time.
    const float before = v.angle;
    v.update(0.0f, glm::vec2(0.0f, 1.0f), 1.0f);
    EXPECT_EQ(v.angle, before);
}

TEST(Scenery, MoreSmokeInTheColdAndTheEvening)
{
    const glm::vec4 summer(0, 1, 0, 0), winter(0, 0, 0, 1), autumn(0, 0, 1, 0);
    EXPECT_GT(smokeRate(winter, 13.0f, 0.0f), smokeRate(summer, 13.0f, 0.0f));
    EXPECT_GT(smokeRate(autumn, 13.0f, 0.0f), smokeRate(summer, 13.0f, 0.0f));
    EXPECT_GT(smokeRate(summer, 20.0f, 0.0f), smokeRate(summer, 13.0f, 0.0f));
    EXPECT_GT(smokeRate(winter, 20.0f, 0.0f), smokeRate(winter, 13.0f, 0.0f));
    EXPECT_LT(smokeRate(winter, 20.0f, 1.0f), smokeRate(winter, 20.0f, 0.0f));
    EXPECT_GT(smokeRate(summer, 3.0f, 1.0f), 0.0f);   // always a little
}

TEST(Scenery, WindowsLitAtNightAndInDarkStorms)
{
    EXPECT_EQ(windowLight(0.0f, 0.0f, 0.0f), 0.0f);
    EXPECT_GT(windowLight(1.0f, 0.0f, 0.0f), 0.99f);
    EXPECT_GT(windowLight(0.0f, 1.0f, 1.0f), 0.8f);
    EXPECT_EQ(windowLight(0.0f, 0.6f, 1.0f), 0.0f);
}

TEST(Scenery, TownGlowsAtNightMoreUnderClouds)
{
    EXPECT_EQ(townGlow(0.0f, 1.0f, 0.0f), 0.0f);
    EXPECT_GT(townGlow(1.0f, 0.0f, 0.0f), 0.3f);
    EXPECT_GT(townGlow(1.0f, 1.0f, 0.0f), townGlow(1.0f, 0.0f, 0.0f));
    EXPECT_LE(townGlow(1.0f, 1.0f, 0.0f), 1.0f);
}

TEST(Scenery, PondSeasons)
{
    EXPECT_EQ(pondFreeze(glm::vec4(0, 1, 0, 0), 0.0f), 0.0f);
    EXPECT_GT(pondFreeze(glm::vec4(0, 0, 0, 1), 0.0f), 0.99f);
    EXPECT_GT(pondFreeze(glm::vec4(0, 0, 0.6f, 0.4f), 1.0f), 0.9f);   // early winter under the snow
    EXPECT_EQ(pondDrop(glm::vec4(1, 0, 0, 0)), 0.0f);
    EXPECT_GT(pondDrop(glm::vec4(0, 0, 1, 0)), pondDrop(glm::vec4(0, 1, 0, 0)));
}
