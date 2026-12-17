// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#include <gtest/gtest.h>

#include <vector>

#include <algorithm>
#include <cmath>
#include <random>
#include <set>
#include <string>

#include "render/farm.h"

using namespace render;
using namespace render::scenery;
using namespace render::farm;

namespace {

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

// The trees the horses go round: the forest, less those in the paddocks.
std::vector<Obstacle> obstaclesFor(const Layout& l, const glm::vec2& half)
{
    std::vector<Obstacle> out;
    for (const Obstacle& t : someTrees(half))
        if (paddockInside(l.cows, t.pos) < -1.0f && paddockInside(l.sheep, t.pos) < -1.0f) out.push_back(Obstacle{ t.pos, 0.45f });
    return out;
}

// A forest as the renderer grows it: trunks (radius 0.1 to 0.25) at least
// 1.9 apart, 4 to 26 beyond the walls; rocks, larger far out (the big ones
// as firm as the trunks); none in the paddocks, the pond or the cottage.
MeadowObstacles forestFor(const Layout& l, const glm::vec2& half, uint32_t seed)
{
    std::mt19937 rng(seed * 7u + 3u);
    auto rnd = [&rng](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); };
    auto clear = [&l](const glm::vec2& p, float m) {
        return paddockInside(l.cows, p) < -m && paddockInside(l.sheep, p) < -m && pondDepth(l, p) < -m && !nearCottage(l, p, m);
    };
    MeadowObstacles o;
    std::vector<glm::vec2> trees;
    for (int attempt = 0; attempt < 6000 && trees.size() < 110; ++attempt) {
        const glm::vec2 p(rnd(-half.x - 27.0f, half.x + 27.0f), rnd(-half.y - 27.0f, half.y + 27.0f));
        const float dist = edgeDistance(p, half);
        if (dist < 4.0f || dist > 26.0f || !clear(p, 1.0f)) continue;
        if (std::any_of(trees.begin(), trees.end(), [&p](const glm::vec2& t) { return glm::length(p - t) < 1.9f; })) continue;
        trees.push_back(p);
        o.firm.push_back(Obstacle{ p, 0.14f * rnd(0.8f, 1.2f) * (1.0f + 0.02f * dist) });
    }
    for (int i = 0; i < 120; ++i) {
        const glm::vec2 p(rnd(-half.x - 22.0f, half.x + 22.0f), rnd(-half.y - 22.0f, half.y + 22.0f));
        const float dist = edgeDistance(p, half);
        const float reach = rnd(0.2f, 0.55f) * (1.0f + 0.12f * dist) * rnd(0.8f, 1.4f);
        if (dist < 0.6f || !clear(p, 0.4f + reach)) continue;
        (reach >= 0.45f ? o.firm : o.loose).push_back(Obstacle{ p, reach });
    }
    return o;
}

// How far a point is from the edge of the nearest of them.
float roomFrom(const std::vector<Obstacle>& list, const glm::vec2& p)
{
    float r = 1e9f;
    for (const Obstacle& o : list) r = std::min(r, glm::length(p - o.pos) - o.radius);
    return r;
}

glm::vec2 corner(const Paddock& p, int k)
{
    return paddockWorld(p, glm::vec2((k & 1) ? p.half.x : -p.half.x, (k & 2) ? p.half.y : -p.half.y));
}

void expectWellFormed(const MeshData& m, const char* what)
{
    ASSERT_FALSE(m.vertices.empty()) << what;
    ASSERT_EQ(m.indices.size() % 3, 0u) << what;
    for (uint32_t i : m.indices) ASSERT_LT(i, m.vertices.size()) << what;
    for (const Vertex& v : m.vertices) {
        for (int k = 0; k < 3; ++k) ASSERT_TRUE(std::isfinite(v.position[k])) << what;
        EXPECT_NEAR(glm::length(v.normal), 1.0f, 1e-3f) << what;
        EXPECT_GE(v.uv.x, 0.0f) << what;
        EXPECT_LE(v.uv.x, static_cast<float>(kPartWood)) << what;
        EXPECT_FLOAT_EQ(v.uv.x, std::round(v.uv.x)) << what;
    }
}

struct Meadow
{
    glm::vec2 half;
    Layout layout;
    std::vector<Obstacle> obstacles;
    Herd herd;
};

Meadow make(uint32_t seed, float size = 12.0f)
{
    Meadow s;
    s.half = glm::vec2(size + 0.34f);
    s.layout = place(seed, s.half, someTrees(s.half));
    s.obstacles = obstaclesFor(s.layout, s.half);
    s.herd.init(s.layout, s.half, s.obstacles);
    return s;
}

// The far points of an animal: its muzzle, the tip of its tail, its hooves.
std::vector<glm::vec3> farPoints(const Animal& a)
{
    const Pose p = pose(a, 0.0f);
    const Skeleton& k = skeleton(a.species);
    std::vector<glm::vec3> pts;
    pts.push_back(glm::vec3(p.head * glm::vec4(k.muzzle, 1.0f)));
    pts.push_back(glm::vec3(p.tail * glm::vec4(0.0f, 0.0f, -0.6f, 1.0f)));
    glm::vec3 f[4];
    feet(a, 0.0f, f);
    for (const glm::vec3& x : f) pts.push_back(x);
    return pts;
}

int count(const Herd& h, Species s)
{
    int n = 0;
    for (const Animal& a : h.animals()) n += a.species == s ? 1 : 0;
    return n;
}

} // namespace

TEST(Farm, PaddocksStandInTheMeadowApartFromEverything)
{
    for (float size : { 6.0f, 9.0f, 12.0f }) {
        const glm::vec2 half(size + 0.34f);
        const std::vector<Obstacle> trees = someTrees(half);
        for (uint32_t seed = 1; seed < 40; ++seed) {
            const Layout l = place(seed, half, trees);
            ASSERT_TRUE(l.farm) << size << " " << seed;
            for (const Paddock* p : { &l.cows, &l.sheep }) {
                // All of it beyond the walls, the lamps and the orchard, not far out.
                for (int k = 0; k < 4; ++k) {
                    EXPECT_GE(edgeDistance(corner(*p, k), half), kPaddockMinEdge);
                    EXPECT_LE(edgeDistance(corner(*p, k), half), kPaddockMaxEdge);
                }
                // Clear of the pond and the cottage.
                for (int u = -4; u <= 4; ++u)
                    for (int v = -4; v <= 4; ++v) {
                        const glm::vec2 q = paddockWorld(*p, glm::vec2(p->half.x * static_cast<float>(u) / 4.0f, p->half.y * static_cast<float>(v) / 4.0f));
                        EXPECT_LT(pondDepth(l, q), -0.5f);
                        EXPECT_FALSE(nearCottage(l, q, 0.5f));
                    }
                // The gate towards the board.
                const glm::vec2 gate = paddockWorld(*p, glm::vec2(0.0f, p->half.y * static_cast<float>(p->gate)));
                EXPECT_LT(edgeDistance(gate, half), edgeDistance(p->centre, half));
            }
            // Apart from each other.
            for (int k = 0; k < 4; ++k) {
                EXPECT_LT(paddockInside(l.cows, corner(l.sheep, k)), -2.0f);
                EXPECT_LT(paddockInside(l.sheep, corner(l.cows, k)), -2.0f);
            }
            // The cows have more room.
            EXPECT_GT(l.cows.half.x * l.cows.half.y, l.sheep.half.x * l.sheep.half.y);
        }
    }
}

TEST(Farm, PaddocksChangeWithTheSeedButNotWithoutIt)
{
    const glm::vec2 half(12.34f);
    const std::vector<Obstacle> trees = someTrees(half);
    const Layout a = place(7, half, trees);
    const Layout b = place(7, half, trees);
    EXPECT_EQ(a.cows.centre, b.cows.centre);
    EXPECT_EQ(a.sheep.centre, b.sheep.centre);
    EXPECT_EQ(a.cows.yaw, b.cows.yaw);
    std::set<std::pair<int, int>> pens;
    for (uint32_t seed = 1; seed <= 10; ++seed) {
        const Layout l = place(seed, half, trees);
        pens.insert({ static_cast<int>(std::floor(l.cows.centre.x)), static_cast<int>(std::floor(l.cows.centre.y)) });
    }
    EXPECT_GE(pens.size(), 6u);
}

TEST(Farm, PaddockFrame)
{
    Paddock p;
    p.centre = glm::vec2(10.0f, 5.0f);
    p.half = glm::vec2(3.0f, 2.0f);
    p.yaw = 0.7f;
    const glm::vec2 q(1.2f, -0.4f);
    const glm::vec2 back = paddockLocal(p, paddockWorld(p, q));
    EXPECT_NEAR(back.x, q.x, 1e-5f);
    EXPECT_NEAR(back.y, q.y, 1e-5f);
    EXPECT_NEAR(paddockInside(p, p.centre), 2.0f, 1e-5f);
    EXPECT_NEAR(paddockInside(p, paddockWorld(p, glm::vec2(2.5f, 0.0f))), 0.5f, 1e-5f);
    EXPECT_LT(paddockInside(p, paddockWorld(p, glm::vec2(0.0f, 2.5f))), 0.0f);
}

TEST(Farm, AHerdOfEachKind)
{
    for (uint32_t seed = 1; seed <= 20; ++seed) {
        Meadow s = make(seed);
        EXPECT_GE(count(s.herd, Species::Cow), 3);
        EXPECT_LE(count(s.herd, Species::Cow), 4);
        EXPECT_GE(count(s.herd, Species::Sheep), 4);
        EXPECT_LE(count(s.herd, Species::Sheep), 6);
        EXPECT_EQ(count(s.herd, Species::Horse), 2);
        for (const Animal& a : s.herd.animals()) {
            EXPECT_TRUE(s.herd.allowed(a, a.pos));
            EXPECT_EQ(a.pen, a.species == Species::Cow ? 0 : a.species == Species::Sheep ? 1 : -1);
        }
    }
    // The same seed, the same herd.
    Meadow a = make(3), b = make(3);
    ASSERT_EQ(a.herd.animals().size(), b.herd.animals().size());
    for (size_t i = 0; i < a.herd.animals().size(); ++i) EXPECT_EQ(a.herd.animals()[i].pos, b.herd.animals()[i].pos);
}

TEST(Farm, NoPaddockNoAnimal)
{
    Layout l;
    l.valid = true;
    l.farm = false;
    Herd h;
    h.init(l, glm::vec2(9.34f), {});
    EXPECT_TRUE(h.animals().empty());
    h.update(0.1f, Herd::Conditions());
}

TEST(Farm, AnimalsStayWhereTheyBelong)
{
    for (uint32_t seed : { 1u, 5u, 9u }) {
        for (float size : { 6.0f, 12.0f }) {
            Meadow s = make(seed, size);
            Herd::Conditions c;
            float moved[3] = { 0.0f, 0.0f, 0.0f };
            bool grazed = false, walked = false;
            std::vector<glm::vec2> start;
            for (const Animal& a : s.herd.animals()) start.push_back(a.pos);
            for (int f = 0; f < 30 * 400; ++f) {
                s.herd.update(1.0f / 30.0f, c);
                if (f % 15 != 0) continue;
                for (size_t i = 0; i < s.herd.animals().size(); ++i) {
                    const Animal& a = s.herd.animals()[i];
                    ASSERT_TRUE(s.herd.allowed(a, a.pos)) << seed;
                    moved[static_cast<int>(a.species)] = std::max(moved[static_cast<int>(a.species)], glm::length(a.pos - start[i]));
                    grazed = grazed || a.graze > 0.95f;
                    walked = walked || a.act == Animal::Act::Walk;
                    if (a.pen >= 0) {
                        // All of it inside the fence.
                        const Paddock& p = a.pen == 0 ? s.layout.cows : s.layout.sheep;
                        for (const glm::vec3& q : farPoints(a)) EXPECT_GT(paddockInside(p, glm::vec2(q)), 0.05f);
                    } else {
                        // The horses: in the meadow, never on the board, in a
                        // paddock, the pond, the cottage nor a tree.
                        EXPECT_GE(edgeDistance(a.pos, s.half), kMeadowMinEdge);
                        EXPECT_LE(edgeDistance(a.pos, s.half), kMeadowMaxEdge);
                        for (const glm::vec3& q : farPoints(a)) {
                            EXPECT_LT(paddockInside(s.layout.cows, glm::vec2(q)), 0.0f);
                            EXPECT_LT(paddockInside(s.layout.sheep, glm::vec2(q)), 0.0f);
                            EXPECT_LT(pondDepth(s.layout, glm::vec2(q)), 0.0f);
                            EXPECT_FALSE(nearCottage(s.layout, glm::vec2(q), 0.0f));
                            EXPECT_GT(edgeDistance(glm::vec2(q), s.half), 2.0f);
                        }
                        for (const Obstacle& o : s.obstacles) EXPECT_GT(glm::length(o.pos - a.pos), o.radius + 0.5f);
                    }
                }
            }
            // They do not stand still all day.
            EXPECT_GT(moved[0], 0.8f) << seed;
            EXPECT_GT(moved[1], 0.8f) << seed;
            EXPECT_GT(moved[2], 2.0f) << seed;
            EXPECT_TRUE(grazed);
            EXPECT_TRUE(walked);
        }
    }
}

TEST(Farm, AnimalsKeepApart)
{
    for (uint32_t seed : { 2u, 4u, 6u, 8u }) {
        Meadow s = make(seed);
        Herd::Conditions c;
        float worst = 1e9f;
        for (int f = 0; f < 30 * 300; ++f) {
            s.herd.update(1.0f / 30.0f, c);
            if (f < 30 * 5 || f % 10 != 0) continue;
            const std::vector<Animal>& v = s.herd.animals();
            for (size_t i = 0; i < v.size(); ++i)
                for (size_t j = i + 1; j < v.size(); ++j) {
                    if (v[i].pen != v[j].pen) continue;
                    const float minD = skeleton(v[i].species).radius * v[i].size + skeleton(v[j].species).radius * v[j].size;
                    worst = std::min(worst, glm::length(v[i].pos - v[j].pos) / minD);
                }
        }
        EXPECT_GT(worst, 0.75f) << seed;
    }
}

TEST(Farm, LivelyByDayStillAtNight)
{
  for (uint32_t seed = 11; seed <= 20; ++seed) {
    SCOPED_TRACE(seed);
    Meadow s = make(seed);
    const size_t n = s.herd.animals().size();
    std::vector<glm::vec2> start(n);
    std::vector<float> walked(n, 0.0f);
    std::vector<bool> shook(n, false);
    for (size_t i = 0; i < n; ++i) start[i] = s.herd.animals()[i].pos;
    Herd::Conditions day;
    for (int f = 0; f < 30 * 180; ++f) {
        std::vector<glm::vec2> before(n);
        for (size_t i = 0; i < n; ++i) before[i] = s.herd.animals()[i].pos;
        s.herd.update(1.0f / 30.0f, day);
        for (size_t i = 0; i < n; ++i) {
            const Animal& a = s.herd.animals()[i];
            walked[i] += glm::length(a.pos - before[i]);
            shook[i] = shook[i] || a.shake > 0.9f;
        }
    }
    // Three minutes of a dry day: every one walks about and shakes its head.
    for (size_t i = 0; i < n; ++i) {
        EXPECT_GT(walked[i], 1.0f) << "animal " << i;
        EXPECT_TRUE(shook[i]) << "animal " << i;
    }
    // At night, no head shaking.
    Herd::Conditions night;
    night.night = 1.0f;
    for (int f = 0; f < 30 * 10; ++f) s.herd.update(1.0f / 30.0f, night);
    for (int f = 0; f < 30 * 60; ++f) {
        s.herd.update(1.0f / 30.0f, night);
        for (const Animal& a : s.herd.animals()) EXPECT_LT(a.shake, 0.9f);
    }
  }
}

TEST(Farm, NightLyingDownRainHeadsDown)
{
    Meadow s = make(11);
    Herd::Conditions night;
    night.night = 1.0f;
    for (int f = 0; f < 30 * 30; ++f) s.herd.update(1.0f / 30.0f, night);
    for (const Animal& a : s.herd.animals()) {
        if (a.species == Species::Horse) {
            // The horses doze on their feet, their heads low.
            EXPECT_EQ(a.lie, 0.0f);
            EXPECT_GT(a.graze, 0.4f);
        } else {
            EXPECT_EQ(a.lie, 1.0f);
            EXPECT_EQ(a.speed, 0.0f);
        }
        EXPECT_TRUE(s.herd.allowed(a, a.pos));
    }
    // And they get up in the morning.
    Herd::Conditions day;
    for (int f = 0; f < 30 * 30; ++f) s.herd.update(1.0f / 30.0f, day);
    for (const Animal& a : s.herd.animals()) EXPECT_EQ(a.lie, 0.0f);
    // In the rain they walk less.
    auto walking = [](Meadow& st, const Herd::Conditions& c) {
        int n = 0;
        for (int f = 0; f < 30 * 600; ++f) {
            st.herd.update(1.0f / 30.0f, c);
            for (const Animal& a : st.herd.animals()) n += a.speed > 0.1f ? 1 : 0;
        }
        return n;
    };
    Meadow dry = make(12), wet = make(12);
    Herd::Conditions rain;
    rain.rain = 1.0f;
    rain.wind = 0.5f;
    EXPECT_LT(walking(wet, rain), walking(dry, Herd::Conditions()) * 0.7f);
}

TEST(Farm, CallsNowAndThenNotAtNight)
{
    Meadow s = make(3);
    std::set<int> heard;
    Species sp;
    glm::vec2 at;
    for (int f = 0; f < 30 * 400; ++f) {
        s.herd.update(1.0f / 30.0f, Herd::Conditions());
        if (s.herd.takeCall(&sp, &at)) {
            heard.insert(static_cast<int>(sp));
            EXPECT_FALSE(s.herd.takeCall(&sp, &at));   // once
        }
    }
    EXPECT_EQ(heard.size(), 3u);
    Herd::Conditions night;
    night.night = 1.0f;
    int calls = 0;
    for (int f = 0; f < 30 * 400; ++f) {
        s.herd.update(1.0f / 30.0f, night);
        calls += s.herd.takeCall(&sp, &at) ? 1 : 0;
    }
    EXPECT_EQ(calls, 0);
}

TEST(Farm, GrazingPutsTheMuzzleInTheGrass)
{
    for (Species sp : { Species::Cow, Species::Sheep, Species::Horse }) {
        const Skeleton& k = skeleton(sp);
        const float g = grazePitch(sp);
        EXPECT_GT(g, 0.1f);
        EXPECT_LT(g, 2.5f);
        EXPECT_NEAR(muzzleAt(sp, g, k.headGraze).z, 0.05f, 0.01f);
        // Head up, the muzzle well above the grass, ahead of the body.
        const glm::vec3 up = muzzleAt(sp, k.neckRest, k.headRest);
        EXPECT_GT(up.z, 0.35f);
        EXPECT_GT(up.x, k.hips[0].x);
        // The pose agrees.
        Animal a;
        a.species = sp;
        a.graze = 1.0f;
        const Pose p = pose(a, 0.0f);
        EXPECT_NEAR(glm::vec3(p.head * glm::vec4(k.muzzle, 1.0f)).z, 0.05f, 0.04f);
    }
}

TEST(Farm, HoovesOnTheGround)
{
    for (Species sp : { Species::Cow, Species::Sheep, Species::Horse }) {
        Animal a;
        a.species = sp;
        a.pos = glm::vec2(3.0f, -2.0f);
        a.yaw = 0.8f;
        glm::vec3 f[4];
        // Standing.
        feet(a, 0.0f, f);
        for (const glm::vec3& x : f) EXPECT_NEAR(x.z, 0.0f, 0.012f);
        // Walking: each foot on the ground or lifted, never under it.
        a.speed = skeleton(sp).walkSpeed;
        a.act = Animal::Act::Walk;
        for (int i = 0; i < 16; ++i) {
            a.phase = static_cast<float>(i) * 0.4f;
            feet(a, 0.0f, f);
            int down = 0;
            for (const glm::vec3& x : f) {
                EXPECT_GT(x.z, -0.01f);
                EXPECT_LT(x.z, 0.25f * skeleton(sp).legLength);
                down += x.z < 0.04f * skeleton(sp).legLength ? 1 : 0;
            }
            EXPECT_GE(down, 2);
        }
        // Lying: the legs folded under the body, nothing deep in the ground.
        a.speed = 0.0f;
        a.lie = 1.0f;
        feet(a, 0.0f, f);
        for (const glm::vec3& x : f) {
            EXPECT_GT(x.z, -0.06f);
            EXPECT_LT(x.z, 0.5f * skeleton(sp).legLength);
        }
        EXPECT_LT(pose(a, 0.0f).body[3].z, -0.2f);
    }
}

TEST(Farm, MeshesAreWellFormed)
{
    for (Species sp : { Species::Cow, Species::Sheep, Species::Horse }) {
        const AnimalMeshes m = buildAnimal(sp);
        expectWellFormed(m.body, "body");
        expectWellFormed(m.neck, "neck");
        expectWellFormed(m.head, "head");
        expectWellFormed(m.tail, "tail");
        expectWellFormed(m.upper, "upper leg");
        expectWellFormed(m.lower, "lower leg");
        // The body stands above the ground, about as tall as a cell.
        float top = 0.0f;
        for (const Vertex& v : m.body.vertices) {
            EXPECT_GT(v.position.z, 0.25f);
            top = std::max(top, v.position.z);
        }
        EXPECT_GT(top, 0.6f);
        EXPECT_LT(top, 1.25f);
        // The lower leg ends at the length of a leg part (the hoof's sole).
        float low = 0.0f;
        for (const Vertex& v : m.lower.vertices) low = std::max(low, v.position.z);
        EXPECT_NEAR(low, legSegment(sp), 1e-4f);
    }
}

TEST(Farm, FencesFollowThePaddock)
{
    const glm::vec2 half(9.34f);
    const Layout l = place(4, half, someTrees(half));
    for (int rails : { 2, 3 }) {
        const Paddock& p = rails == 2 ? l.cows : l.sheep;
        const MeshData m = buildFence(p, rails, 4);
        expectWellFormed(m, "fence");
        for (const Vertex& v : m.vertices) {
            EXPECT_FLOAT_EQ(v.uv.x, static_cast<float>(kPartWood));
            // Along the fence line, on the ground, low.
            const glm::vec2 q = paddockLocal(p, glm::vec2(v.position));
            const float off = std::min(std::fabs(std::fabs(q.x) - p.half.x), std::fabs(std::fabs(q.y) - p.half.y));
            EXPECT_LT(off, 0.2f);
            EXPECT_LT(std::fabs(q.x), p.half.x + 0.2f);
            EXPECT_LT(std::fabs(q.y), p.half.y + 0.2f);
            EXPECT_GE(v.position.z, -0.06f);
            EXPECT_LE(v.position.z, kFenceHeight + 0.15f);
        }
    }
    // The same paddock and seed, the same fence.
    EXPECT_EQ(buildFence(l.cows, 2, 4).vertices.size(), buildFence(l.cows, 2, 4).vertices.size());
}

TEST(Farm, HoovesSetDownWhileWalking)
{
    for (uint32_t seed : { 1u, 4u, 7u }) {
        Meadow s = make(seed);
        Herd::Conditions c;
        size_t steps[3] = { 0, 0, 0 };
        // The side of each animal's last step, front and hind.
        std::vector<int> lastSide(2 * s.herd.animals().size(), 0);
        int alternated = 0, repeated = 0;
        for (int f = 0; f < 30 * 600; ++f) {
            s.herd.update(1.0f / 30.0f, c);
            for (const Step& st : s.herd.steps()) {
                ASSERT_LT(st.animal, s.herd.animals().size());
                const Animal& a = s.herd.animals()[st.animal];
                EXPECT_EQ(st.species, a.species);
                // Walking, not lying.
                EXPECT_GT(a.speed, 0.0f);
                EXPECT_LT(a.lie, 0.05f);
                // Under the hoof that is set down: on the ground, at the end
                // of its swing forward.
                glm::vec3 hooves[4];
                feet(a, 0.0f, hooves);
                EXPECT_LT(glm::length(glm::vec2(hooves[st.leg]) - st.pos), 1e-4f);
                EXPECT_LT(hooves[st.leg].z, 0.05f * skeleton(a.species).legLength);
                EXPECT_FLOAT_EQ(st.yaw, a.yaw);
                // Left and right in turn (the front legs, and the hind ones).
                const int side = st.leg % 2 == 0 ? 1 : -1;
                int& last = lastSide[2 * st.animal + (st.leg < 2 ? 0 : 1)];
                if (last != 0) (last != side ? alternated : repeated)++;
                last = side;
                // On its own side of the body.
                const glm::vec2 left(-std::sin(a.yaw), std::cos(a.yaw));
                EXPECT_GT(static_cast<float>(side) * glm::dot(st.pos - a.pos, left), 0.0f);
                ++steps[static_cast<int>(a.species)];
            }
        }
        for (size_t n : steps) EXPECT_GT(n, 20u) << seed;
        EXPECT_GT(alternated, 100);
        // (but when a horse breaks into a trot, or back to a walk, which
        // happens often: legs that did not alternate would give about 1:1)
        EXPECT_LT(repeated * 12, alternated);
    }
}

TEST(Farm, NoStepStandingOrLying)
{
    Meadow s = make(3);
    Herd::Conditions c;
    c.night = 1.0f;
    // Night: they stop, the cows and the sheep lie down, the horses doze.
    for (int f = 0; f < 30 * 20; ++f) s.herd.update(1.0f / 30.0f, c);
    for (int f = 0; f < 30 * 60; ++f) {
        s.herd.update(1.0f / 30.0f, c);
        EXPECT_TRUE(s.herd.steps().empty());
    }
    // A new place: none left from before.
    s.herd.init(s.layout, s.half, s.obstacles);
    EXPECT_TRUE(s.herd.steps().empty());
}

TEST(Farm, HoofprintsCloveOrShod)
{
    Hoofprint h[2];
    Step st;
    st.pos = glm::vec2(2.0f, 1.0f);
    st.yaw = 0.7f;
    glm::vec2 claw[2];
    for (Species sp : { Species::Cow, Species::Sheep }) {
        st.species = sp;
        ASSERT_EQ(hoofprints(st, h), 2);
        // Two claws, either side of the hoof, along the way it goes.
        EXPECT_LT(glm::length(0.5f * (h[0].pos + h[1].pos) - st.pos), 1e-5f);
        EXPECT_GT(glm::length(h[0].pos - h[1].pos), 0.01f);
        for (int i = 0; i < 2; ++i) {
            EXPECT_EQ(h[i].shape, 0);
            EXPECT_GT(h[i].size.x, h[i].size.y);
            EXPECT_NEAR(h[i].angle, st.yaw, 0.2f);
        }
        claw[sp == Species::Cow ? 0 : 1] = h[0].size;
    }
    // A cow's are twice as large as a sheep's.
    EXPECT_GT(claw[0].x, 1.6f * claw[1].x);
    EXPECT_GT(claw[0].y, 1.6f * claw[1].y);
    // A horse: one round print, the horseshoe.
    st.species = Species::Horse;
    ASSERT_EQ(hoofprints(st, h), 1);
    EXPECT_EQ(h[0].shape, 1);
    EXPECT_EQ(h[0].pos, st.pos);
    EXPECT_NEAR(h[0].size.x, h[0].size.y, 0.03f);
    EXPECT_GT(h[0].size.x, claw[0].y * 2.0f);
    // A larger animal, a larger print.
    st.size = 1.1f;
    Hoofprint big[2];
    hoofprints(st, big);
    EXPECT_GT(big[0].size.x, h[0].size.x);
}

TEST(Farm, MeadowWaysGoRoundThePaddocks)
{
    // Every way out of the board, on every side, over many meadows: never
    // in a paddock, the pond nor the cottage; at an even pace.
    int detours = 0, ways = 0;
    float worst = 1e9f;
    for (uint32_t seed = 1; seed <= 80; ++seed) {
        const float size = seed % 3 == 0 ? 6.0f : seed % 3 == 1 ? 9.0f : 12.0f;
        const glm::vec2 half(size + 0.34f);
        const Layout l = place(seed, half, someTrees(half));
        for (int side = 0; side < 4; ++side) {
            const glm::vec2 out(side == 2 ? -1.0f : side == 3 ? 1.0f : 0.0f, side == 0 ? 1.0f : side == 1 ? -1.0f : 0.0f);
            const glm::vec2 along(-out.y, out.x);
            for (float k = -size + 0.5f; k < size; k += 1.0f) {
                const glm::vec2 start = out * (size - 0.5f) + along * k;
                MeadowWay w;
                w.plan(l, start, out, 1.0f);
                ++ways;
                detours += w.shift() > 0.0f ? 1 : 0;
                EXPECT_GE(w.margin(), 1.0f) << seed << " side " << side << " at " << k;
                EXPECT_EQ(w.at(0.0f), start);
                glm::vec2 prev = start;
                for (float s = 0.05f; s <= 24.0f; s += 0.05f) {
                    const glm::vec2 p = w.at(s);
                    EXPECT_NEAR(glm::length(p - prev), 0.05f, 0.002f);
                    prev = p;
                    // Out of the board, off the walls.
                    if (s > 1.2f) {
                        EXPECT_GT(edgeDistance(p, half), 0.1f);
                    }
                    const float in = std::max({ paddockInside(l.cows, p), paddockInside(l.sheep, p), pondDepth(l, p) });
                    worst = std::min(worst, -in);
                    ASSERT_LT(in, -0.9f) << seed << " side " << side << " at " << k << " s " << s;
                    ASSERT_FALSE(nearCottage(l, p, 0.9f));
                }
            }
        }
    }
    // Some had to go round something, most went straight out.
    EXPECT_GT(detours, 10);
    EXPECT_LT(detours, ways / 2);
    EXPECT_GT(worst, 0.9f);
}

TEST(Farm, MeadowWaysGoRoundTheTreesAndTheRocks)
{
    // Every way out of the board, over many forests, for every animal (the
    // wild snake too): clear of the paddocks, the pond and the cottage,
    // clear of the trunks and the big rocks by the animal's body beyond the
    // wall (where it must squeeze past one, by kTouch of it at least), round
    // the small rocks when it can; straight out to the wall, then smooth, at
    // an even pace.
    const float bodies[5] = { 0.3f, 0.4f, 0.5f, 0.65f, 0.45f };
    int ways = 0, roomy = 0, overRocks = 0;
    float tightest = 1e9f;
    for (uint32_t seed = 1; seed <= 40; ++seed) {
        const float size = seed % 3 == 0 ? 6.0f : seed % 3 == 1 ? 9.0f : 12.0f;
        const glm::vec2 half(size + 0.34f);
        const Layout l = place(seed, half, someTrees(half));
        const MeadowObstacles forest = forestFor(l, half, seed);
        for (int side = 0; side < 4; ++side) {
            const glm::vec2 out(side == 2 ? -1.0f : side == 3 ? 1.0f : 0.0f, side == 0 ? 1.0f : side == 1 ? -1.0f : 0.0f);
            const glm::vec2 along(-out.y, out.x);
            for (float k = -size + 0.5f; k < size; k += 2.0f) {
                const float body = bodies[(ways + side) % 5];
                const glm::vec2 start = out * (size - 0.5f) + along * k;
                MeadowWay w;
                w.plan(l, forest, start, out, 1.0f, body);
                ++ways;
                const std::string where = std::to_string(seed) + " side " + std::to_string(side) + " at " + std::to_string(k);
                float firm = 1e9f, loose = 1e9f, firmAt = 0.0f;
                glm::vec2 prev = start, dir = out;
                for (float s = 0.05f; s <= MeadowWay::kLength; s += 0.05f) {
                    const glm::vec2 p = w.at(s);
                    // At an even pace, no jump.
                    ASSERT_NEAR(glm::length(p - prev), 0.05f, 0.002f) << where << " s " << s;
                    // Straight out to the wall; beyond, no sharp turn.
                    if (s <= MeadowWay::kStraight) {
                        EXPECT_LT(glm::length(p - (start + out * s)), 1e-3f) << where;
                    }
                    const glm::vec2 d = (p - prev) / 0.05f;
                    if (s > 1.5f) {
                        EXPECT_GT(glm::dot(d, dir), std::cos(0.05f / 0.15f)) << where << " s " << s;   // (radius 0.15 at least)
                    }
                    dir = d;
                    prev = p;
                    ASSERT_LT(std::max({ paddockInside(l.cows, p), paddockInside(l.sheep, p), pondDepth(l, p) }), -0.9f) << where << " s " << s;
                    ASSERT_FALSE(nearCottage(l, p, 0.9f)) << where << " s " << s;
                    // (over the wall it jumps: nothing grows on it, a rock may lie
                    // just beyond it, it has no room to go round)
                    const float room = roomFrom(forest.firm, p);
                    ASSERT_GT(room, 0.1f) << where << " s " << s;
                    if (s > 1.25f && room < firm) {
                        firm = room;
                        firmAt = s;
                    }
                    loose = std::min(loose, roomFrom(forest.loose, p));
                }
                // Never through a trunk nor a big rock; nearly always with
                // room for its body.
                EXPECT_GE(firm, MeadowWay::kTouch * body - 0.01f) << where << " s " << firmAt;
                EXPECT_LT(w.firmRoom(), firm + 0.02f) << where;
                tightest = std::min(tightest, firm / body);
                roomy += firm >= body - 0.01f ? 1 : 0;
                overRocks += loose < body - 0.01f ? 1 : 0;
            }
        }
    }
    EXPECT_GT(roomy, ways * 95 / 100) << roomy << " of " << ways;
    EXPECT_LT(overRocks, ways / 10) << overRocks << " of " << ways;
    EXPECT_GT(tightest, MeadowWay::kTouch);
}

TEST(Farm, MeadowWayStepsOverASmallRockRatherThanThroughATrunk)
{
    // A row of trunks across its way, the only gap with a small rock in it:
    // through the gap, over the rock.
    Layout l;   // (no scenery)
    MeadowObstacles o;
    for (float x = -30.0f; x <= 30.0f; x += 1.0f)
        if (x != 3.0f) o.firm.push_back(Obstacle{ glm::vec2(x, -16.0f), 0.2f });
    o.loose.push_back(Obstacle{ glm::vec2(3.0f, -16.0f), 0.3f });
    MeadowWay w;
    w.plan(l, o, glm::vec2(0.5f, -6.5f), glm::vec2(0.0f, -1.0f), 1.0f, 0.3f);
    EXPECT_GE(w.firmRoom(), 0.3f);
    EXPECT_LT(w.looseRoom(), 0.3f);
    // (and where it crosses the row: in the gap)
    for (float s = 0.0f; s < 20.0f; s += 0.05f) {
        const glm::vec2 p = w.at(s);
        if (std::fabs(p.y + 16.0f) < 0.05f) {
            EXPECT_NEAR(p.x, 3.0f, 0.6f);
        }
    }
    // With a trunk in the gap too: it squeezes past one rather than going
    // through.
    o.firm.push_back(Obstacle{ glm::vec2(3.0f, -16.0f), 0.25f });
    w.plan(l, o, glm::vec2(0.5f, -6.5f), glm::vec2(0.0f, -1.0f), 1.0f, 0.3f);
    EXPECT_GE(w.firmRoom(), MeadowWay::kTouch * 0.3f);
    EXPECT_LT(w.firmRoom(), 0.3f);
}

TEST(Farm, MeadowWayWithNothingInTheWayGoesStraightOut)
{
    Layout l;   // (no scenery)
    MeadowWay w;
    w.plan(l, glm::vec2(3.5f, -9.5f), glm::vec2(0.0f, -1.0f), 1.0f);
    EXPECT_EQ(w.shift(), 0.0f);
    // Away from the board, the meander no wider than before.
    for (float s = 1.0f; s < 20.0f; s += 0.5f) {
        const glm::vec2 p = w.at(s);
        EXPECT_LT(p.y, -9.5f - 0.8f * s);
        EXPECT_LT(std::fabs(p.x - 3.5f), 1.65f);
    }
    // Beyond its end: straight on.
    const glm::vec2 a = w.at(40.0f), b = w.at(41.0f);
    EXPECT_NEAR(glm::length(b - a), 1.0f, 0.01f);
}
