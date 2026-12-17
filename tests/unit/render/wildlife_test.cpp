// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/render/wildlife.h (butterflies, the robin on the wall, the hawk's shadow).

#include <gtest/gtest.h>

#include <cmath>
#include <set>
#include <vector>

#include "fake_gl.h"
#include "render/shaders.h"
#include "render/wildlife.h"

using namespace render;

namespace {

constexpr float kDt = 1.0f / 30.0f;

struct Drawn
{
    const Mesh* mesh;
    glm::mat4 model;
    int material;
    glm::vec3 colour;
    bool shadow;
    glm::vec3 at() const { return glm::vec3(model[3]); }
};

std::vector<Drawn> drawAll(const Wildlife& w)
{
    std::vector<Drawn> out;
    w.draw([&out](const Mesh& m, const glm::mat4& model, int material, const glm::vec3& colour, bool shadow) {
        out.push_back(Drawn{ &m, model, material, colour, shadow });
    });
    return out;
}

const glm::vec3 kButterflyColours[5] = { { 0.98f, 0.55f, 0.10f }, { 0.98f, 0.88f, 0.25f }, { 0.35f, 0.55f, 0.95f },
                                         { 0.95f, 0.95f, 0.92f }, { 0.85f, 0.30f, 0.45f } };

// Butterfly wings drawn (two per butterfly).
int butterflyWings(const std::vector<Drawn>& d)
{
    int n = 0;
    for (const Drawn& x : d)
        for (const glm::vec3& c : kButterflyColours)
            if (x.colour == c) ++n;
    return n;
}

// The robin's body is the only thing that casts a shadow.
int birds(const std::vector<Drawn>& d)
{
    int n = 0;
    for (const Drawn& x : d) n += x.shadow ? 1 : 0;
    return n;
}

Wildlife::Conditions sunnySummer()
{
    Wildlife::Conditions c;
    c.daylight = 1.0f;
    c.clouds = 0.0f;
    c.season = glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
    c.sunDir = glm::vec3(0.0f, 0.0f, 1.0f);
    c.boardHalf = glm::vec2(9.0f);
    c.wallHeight = 0.34f;
    c.snakeHead = glm::vec3(0.0f, 0.0f, 0.22f);
    return c;
}

void run(Wildlife& w, const Wildlife::Conditions& c, float seconds)
{
    for (float t = 0.0f; t < seconds; t += kDt) w.update(kDt, c);
}

// Runs until the robin lands (it chirps): where.
bool waitForTheBird(Wildlife& w, const Wildlife::Conditions& c, glm::vec3* at)
{
    for (int i = 0; i < 30 * 40; ++i) {
        w.update(kDt, c);
        if (w.takeChirp(at)) return true;
    }
    return false;
}

} // namespace

TEST(Wildlife, InitUploadsItsMeshesAndReleasesThem)
{
    FakeGl gl;
    {
        Wildlife w;
        w.init();
        EXPECT_EQ(gl.live("vertexArrays"), 3);   // wing, body, ball
        EXPECT_EQ(gl.live("buffers"), 6);
    }
    EXPECT_EQ(gl.liveTotal(), 0);
}

TEST(Wildlife, NothingBeforeInitNorBeforeAnythingComes)
{
    FakeGl gl;
    Wildlife w;
    w.update(kDt, sunnySummer());
    EXPECT_TRUE(drawAll(w).empty());
    int shadows = 0;
    w.drawShadows([&shadows](const glm::vec2&, const glm::vec2&, float, float) { ++shadows; });
    EXPECT_EQ(shadows, 0);
    glm::vec3 at;
    EXPECT_FALSE(w.takeChirp(&at));
    EXPECT_FALSE(w.takeCry());
}

TEST(Wildlife, ButterfliesOnSunnyDaysInSummer)
{
    FakeGl gl;
    Wildlife w;
    w.init();
    run(w, sunnySummer(), 30.0f);
    const std::vector<Drawn> d = drawAll(w);
    EXPECT_EQ(butterflyWings(d), 2 * 12);
    std::set<const Mesh*> meshes;
    for (const Drawn& x : d) {
        EXPECT_EQ(x.material, shaders::kMatPlain);
        meshes.insert(x.mesh);
    }
    EXPECT_LE(meshes.size(), 3u);
}

TEST(Wildlife, ButterfliesFlyLowAroundTheBoard)
{
    FakeGl gl;
    Wildlife w;
    w.init();
    Wildlife::Conditions c = sunnySummer();
    c.wind = 1.0f;   // (none comes to rest on the snake)
    for (int i = 0; i < 30 * 60; ++i) {
        w.update(kDt, c);
        if (i % 30 != 0) continue;
        for (const Drawn& x : drawAll(w)) {
            bool butterfly = false;
            for (const glm::vec3& col : kButterflyColours) butterfly = butterfly || x.colour == col;
            if (!butterfly) continue;
            EXPECT_GE(x.at().z, 0.15f - 1e-4f);
            EXPECT_LE(x.at().z, 1.8f + 1e-4f);
            EXPECT_LT(std::fabs(x.at().x), 9.0f + 6.0f + 3.0f);
            EXPECT_LT(std::fabs(x.at().y), 9.0f + 6.0f + 3.0f);
        }
    }
}

TEST(Wildlife, NoButterfliesAtNightInTheRainOrInWinter)
{
    FakeGl gl;
    Wildlife::Conditions night = sunnySummer();
    night.daylight = 0.0f;
    Wildlife::Conditions rain = sunnySummer();
    rain.rain = 0.8f;
    Wildlife::Conditions winter = sunnySummer();
    winter.season = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
    for (const Wildlife::Conditions& c : { night, rain, winter }) {
        Wildlife w;
        w.init();
        run(w, sunnySummer(), 20.0f);
        run(w, c, 30.0f);
        EXPECT_EQ(butterflyWings(drawAll(w)), 0);
    }
}

TEST(Wildlife, FewerButterfliesInAutumn)
{
    FakeGl gl;
    Wildlife w;
    w.init();
    Wildlife::Conditions c = sunnySummer();
    c.season = glm::vec4(0.0f, 0.0f, 1.0f, 0.0f);
    run(w, c, 40.0f);
    EXPECT_EQ(butterflyWings(drawAll(w)), 2 * 4);   // 12 x 0.3, rounded
}

TEST(Wildlife, TheRobinLandsOnTheWallAndChirps)
{
    FakeGl gl;
    Wildlife w;
    w.init();
    const Wildlife::Conditions c = sunnySummer();
    glm::vec3 at;
    ASSERT_TRUE(waitForTheBird(w, c, &at));
    // On the top of the low wall, in its middle.
    const bool onX = std::fabs(std::fabs(at.x) - 9.19f) < 1e-4f && std::fabs(at.y) <= 0.85f * 9.19f + 1e-4f;
    const bool onY = std::fabs(std::fabs(at.y) - 9.19f) < 1e-4f && std::fabs(at.x) <= 0.85f * 9.19f + 1e-4f;
    EXPECT_TRUE(onX || onY) << at.x << "," << at.y;
    EXPECT_FLOAT_EQ(at.z, 0.34f);
    EXPECT_EQ(birds(drawAll(w)), 1);
}

TEST(Wildlife, TheRobinPerchesAtTheHeightOfTheWall)
{
    FakeGl gl;
    Wildlife w;
    w.init();
    Wildlife::Conditions c = sunnySummer();
    c.wallTopAt = [](const glm::vec2& p) { return p.x > 0.0f ? 3.34f : 1.34f; };
    glm::vec3 at;
    ASSERT_TRUE(waitForTheBird(w, c, &at));
    EXPECT_FLOAT_EQ(at.z, at.x > 0.0f ? 3.34f : 1.34f);
    // While it hops along, it stays on the wall.
    for (int i = 0; i < 30 * 10; ++i) {
        w.update(kDt, c);
        glm::vec3 p;
        if (w.takeChirp(&p)) {
            EXPECT_FLOAT_EQ(p.z, p.x > 0.0f ? 3.34f : 1.34f);
            EXPECT_GE(std::max(std::fabs(p.x), std::fabs(p.y)), 9.0f);
        }
    }
}

TEST(Wildlife, TheRobinFliesOffWhenTheSnakeComesClose)
{
    FakeGl gl;
    Wildlife w;
    w.init();
    Wildlife::Conditions c = sunnySummer();
    glm::vec3 at;
    ASSERT_TRUE(waitForTheBird(w, c, &at));
    c.snakeHead = at + glm::vec3(0.5f, 0.5f, 0.0f);
    w.update(kDt, c);
    glm::vec3 alarm;
    EXPECT_TRUE(w.takeChirp(&alarm));   // an alarm call
    run(w, c, 1.0f);
    // Away from the snake, and up.
    const std::vector<Drawn> d = drawAll(w);
    ASSERT_EQ(birds(d), 1);
    for (const Drawn& x : d)
        if (x.shadow) {
            EXPECT_GT(glm::length(glm::vec2(x.at() - c.snakeHead)), 1.0f);
            EXPECT_GT(x.at().z, at.z);
        }
    run(w, c, 2.0f);
    EXPECT_EQ(birds(drawAll(w)), 0);   // gone
}

TEST(Wildlife, NoRobinInTheRainNorAtNight)
{
    FakeGl gl;
    Wildlife::Conditions rain = sunnySummer();
    rain.rain = 0.5f;
    Wildlife::Conditions night = sunnySummer();
    night.daylight = 0.2f;
    for (const Wildlife::Conditions& c : { rain, night }) {
        Wildlife w;
        w.init();
        glm::vec3 at;
        EXPECT_FALSE(waitForTheBird(w, c, &at));
        EXPECT_EQ(birds(drawAll(w)), 0);
    }
}

TEST(Wildlife, TheHawkCirclesOnClearDaysAndCries)
{
    FakeGl gl;
    Wildlife w;
    w.init();
    const Wildlife::Conditions c = sunnySummer();
    bool cried = false;
    for (int i = 0; i < 30 * 35 && !cried; ++i) {
        w.update(kDt, c);
        cried = w.takeCry();
    }
    ASSERT_TRUE(cried);
    EXPECT_FALSE(w.takeCry());   // once
    run(w, c, 3.0f);
    struct Shadow { glm::vec2 at, size; float angle, dark; };
    std::vector<Shadow> s;
    w.drawShadows([&s](const glm::vec2& at, const glm::vec2& size, float angle, float dark) { s.push_back({ at, size, angle, dark }); });
    ASSERT_EQ(s.size(), 3u);   // body and two wings
    for (const Shadow& x : s) {
        EXPECT_GT(x.dark, 0.0f);
        EXPECT_LE(x.dark, 0.3f);
        // The sun straight up: right under the hawk, over the board.
        EXPECT_LT(glm::length(x.at), 4.0f * std::sqrt(2.0f) + 9.0f + 1.0f);
    }
    EXPECT_NEAR(glm::length(s[1].at - s[2].at), 1.5f, 0.01f);   // the wings on both sides
}

TEST(Wildlife, NoHawkShadowWithALowSun)
{
    FakeGl gl;
    Wildlife w;
    w.init();
    Wildlife::Conditions c = sunnySummer();
    run(w, c, 33.0f);
    int n = 0;
    w.drawShadows([&n](const glm::vec2&, const glm::vec2&, float, float) { ++n; });
    ASSERT_EQ(n, 3);   // the hawk is there
    n = 0;
    c.sunDir = glm::normalize(glm::vec3(1.0f, 0.0f, 0.1f));
    w.update(kDt, c);
    w.drawShadows([&n](const glm::vec2&, const glm::vec2&, float, float) { ++n; });
    EXPECT_EQ(n, 0);
}

TEST(Wildlife, NoHawkUnderTheClouds)
{
    FakeGl gl;
    Wildlife w;
    w.init();
    Wildlife::Conditions c = sunnySummer();
    c.clouds = 0.8f;
    for (int i = 0; i < 30 * 90; ++i) {
        w.update(kDt, c);
        EXPECT_FALSE(w.takeCry());
    }
}

TEST(Wildlife, AButterflyComesToRestOnTheSnakeOnCalmDays)
{
    FakeGl gl;
    auto restingFrames = [](float wind) {
        Wildlife w;
        w.init();
        Wildlife::Conditions c = sunnySummer();
        c.snakeHead = glm::vec3(2.0f, 3.0f, 0.5f);
        c.wind = wind;
        int resting = 0;
        for (int i = 0; i < 30 * 60; ++i) {
            w.update(kDt, c);
            const std::vector<Drawn> d = drawAll(w);
            if (!d.empty() && glm::length(d.front().at() - (c.snakeHead + glm::vec3(0.0f, 0.0f, 0.2f))) < 1e-4f) ++resting;
        }
        return resting;
    };
    EXPECT_GT(restingFrames(0.0f), 30 * 3);   // 4 to 8 seconds
    EXPECT_EQ(restingFrames(0.8f), 0);
}

// A new board: the robin perched on the old walls flies off (on the 3D map
// the walls are at other heights).
TEST(Wildlife, TheRobinFliesOffWhenTheBoardChanges)
{
    FakeGl gl;
    Wildlife w;
    w.init();
    const Wildlife::Conditions c = sunnySummer();
    glm::vec3 at;
    ASSERT_TRUE(waitForTheBird(w, c, &at));
    ASSERT_EQ(birds(drawAll(w)), 1);
    w.boardChanged();
    run(w, c, 6.0f);
    EXPECT_EQ(birds(drawAll(w)), 0);
    glm::vec3 p;
    EXPECT_FALSE(w.takeChirp(&p));
}
