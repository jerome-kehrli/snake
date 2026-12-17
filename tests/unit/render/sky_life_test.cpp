// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/render/sky_life.h (starlings, geese, bats) and
// src/render/night_life.h (the frogs' chorus, the owl on its branch).

#include <gtest/gtest.h>

#include <cmath>

#include <glm/glm.hpp>

#include "fake_gl.h"
#include "render/night_life.h"
#include "render/sky_life.h"

using namespace render;

namespace {

constexpr float kDt = 1.0f / 30.0f;

SkyLife::Conditions sky(float hour)
{
    SkyLife::Conditions c;
    const bool night = hour < 5.0f || hour > 21.0f;
    c.night = night ? 1.0f : 0.0f;
    c.daylight = night ? 0.0f : 1.0f;
    c.cameraPos = glm::vec3(0.0f, -20.0f, 8.0f);
    c.cameraForward = glm::vec3(0.0f, 20.0f, -8.0f);
    c.cameraUp = glm::normalize(glm::vec3(0.0f, 8.0f, 20.0f));
    c.tanHalfFov = std::tan(0.5f * glm::radians(42.0f));
    for (int i = 0; i < 4; ++i) {
        c.lamps[i] = glm::vec3(i < 2 ? -10.0f : 10.0f, i % 2 == 0 ? -10.0f : 10.0f, 2.5f);
        c.lampOn[i] = night ? 1.0f : 0.0f;
    }
    return c;
}

int countKind(const SkyLife& s, float kind)
{
    int n = 0;
    for (const SkyLife::Instance& i : s.instances())
        if (i.kind == kind) ++n;
    return n;
}

// Is the point in the camera's view (the conditions' camera)?
bool inView(const SkyLife::Conditions& c, const glm::vec3& p)
{
    const glm::vec3 f = glm::normalize(c.cameraForward);
    const glm::vec3 d = p - c.cameraPos;
    const float along = glm::dot(d, f);
    if (along <= 0.0f) return false;
    const float up = glm::dot(d, glm::normalize(c.cameraUp)) / along;
    return std::fabs(up) < c.tanHalfFov * 1.05f;
}

} // namespace

TEST(SkyLife, AnEmptySkyMostOfTheTime)
{
    SkyLife s;
    // Summer noon, rain: nothing.
    SkyLife::Conditions c = sky(12.0f);
    c.season = glm::vec4(0, 1, 0, 0);
    c.rain = 1.0f;
    for (int i = 0; i < 30 * 120; ++i) s.update(kDt, c);
    EXPECT_FALSE(s.anyActive());
    EXPECT_TRUE(s.instances().empty());
}

TEST(SkyLife, StarlingsComeAtDuskInAutumn)
{
    SkyLife s;
    SkyLife::Conditions c = sky(18.0f);
    c.season = glm::vec4(0, 0, 1, 0);
    c.dusk = 1.0f;
    bool came = false;
    for (int i = 0; i < 30 * 60 && !came; ++i) {
        s.update(kDt, c);
        came = s.active(SkyLife::Kind::Starlings);
    }
    ASSERT_TRUE(came);
    for (int i = 0; i < 30 * 8; ++i) s.update(kDt, c);
    // A few hundred birds, together, swirling in view.
    const int n = countKind(s, 0.0f);
    EXPECT_GE(n, 200);
    glm::vec3 centre(0.0f);
    for (const SkyLife::Instance& b : s.instances()) centre += b.pos / static_cast<float>(n);
    EXPECT_TRUE(inView(c, centre));
    float spread = 0.0f;
    for (const SkyLife::Instance& b : s.instances()) spread = std::max(spread, glm::length(b.pos - centre));
    EXPECT_GT(spread, 2.0f);
    EXPECT_LT(spread, 30.0f);
    // The flock changes shape: its extent along x changes over time.
    auto extentX = [&]() {
        float lo = 1e9f, hi = -1e9f;
        for (const SkyLife::Instance& b : s.instances()) {
            lo = std::min(lo, b.pos.x);
            hi = std::max(hi, b.pos.x);
        }
        return hi - lo;
    };
    float lo = 1e9f, hi = 0.0f;
    for (int i = 0; i < 30 * 30; ++i) {
        s.update(kDt, c);
        if (i % 30 == 0) {
            lo = std::min(lo, extentX());
            hi = std::max(hi, extentX());
        }
    }
    EXPECT_GT(hi, lo * 1.3f);
    // Night falls: they go to roost, and the sky is empty again.
    c.dusk = 0.0f;
    for (int i = 0; i < 30 * 30 && s.active(SkyLife::Kind::Starlings); ++i) s.update(kDt, c);
    EXPECT_FALSE(s.active(SkyLife::Kind::Starlings));
    EXPECT_EQ(countKind(s, 0.0f), 0);
}

TEST(SkyLife, NoStarlingsInSpringOrAtNoon)
{
    SkyLife s;
    SkyLife::Conditions c = sky(18.0f);
    c.season = glm::vec4(1, 0, 0, 0);
    c.dusk = 1.0f;
    c.rain = 0.6f;   // (and no geese in the rain)
    for (int i = 0; i < 30 * 90; ++i) s.update(kDt, c);
    EXPECT_FALSE(s.active(SkyLife::Kind::Starlings));
    c.season = glm::vec4(0, 0, 1, 0);
    c.dusk = 0.0f;
    for (int i = 0; i < 30 * 90; ++i) s.update(kDt, c);
    EXPECT_FALSE(s.active(SkyLife::Kind::Starlings));
}

TEST(SkyLife, GeesePassInAVHonking)
{
    SkyLife s;
    SkyLife::Conditions c = sky(11.0f);
    c.season = glm::vec4(1, 0, 0, 0);
    s.force(SkyLife::Kind::Geese);
    EXPECT_TRUE(s.active(SkyLife::Kind::Geese));
    s.update(kDt, c);
    const int n = countKind(s, 1.0f);
    ASSERT_GE(n, 7);
    // The V: the leader in front, the others behind it, on both sides.
    const SkyLife::Instance& lead = s.instances()[0];
    const glm::vec3 f = lead.forward;
    const glm::vec3 side(-f.y, f.x, 0.0f);
    int left = 0, right = 0;
    for (const SkyLife::Instance& g : s.instances()) {
        EXPECT_LE(glm::dot(g.pos - lead.pos, f), 1e-3f);
        EXPECT_GT(g.pos.z, 2.0f);   // up in the air
        const float sd = glm::dot(g.pos - lead.pos, side);
        if (sd > 0.5f) ++left;
        if (sd < -0.5f) ++right;
    }
    EXPECT_GT(left, 0);
    EXPECT_GT(right, 0);
    // They move along, beating their wings, honk, and are gone.
    const glm::vec3 start = lead.pos;
    const float flap = lead.flap;
    int honks = 0;
    glm::vec3 at;
    for (int i = 0; i < 30 * 60 && s.active(SkyLife::Kind::Geese); ++i) {
        s.update(kDt, c);
        if (s.takeHonk(&at)) ++honks;
        if (i == 30) {
            EXPECT_GT(glm::length(s.instances()[0].pos - start), 3.0f);
            EXPECT_NE(s.instances()[0].flap, flap);
        }
    }
    EXPECT_FALSE(s.active(SkyLife::Kind::Geese));
    EXPECT_GE(honks, 2);
    EXPECT_FALSE(s.takeHonk(&at));
}

TEST(SkyLife, GeeseComeBySpringDays)
{
    SkyLife s;
    SkyLife::Conditions c = sky(11.0f);
    c.season = glm::vec4(1, 0, 0, 0);
    bool came = false;
    for (int i = 0; i < 30 * 200 && !came; ++i) {
        s.update(kDt, c);
        came = s.active(SkyLife::Kind::Geese);
    }
    EXPECT_TRUE(came);
}

TEST(SkyLife, BatsFlitAboutOnWarmNightsAroundTheLamps)
{
    SkyLife s;
    SkyLife::Conditions c = sky(23.0f);
    c.season = glm::vec4(0, 1, 0, 0);
    bool came = false;
    for (int i = 0; i < 30 * 90 && !came; ++i) {
        s.update(kDt, c);
        came = s.active(SkyLife::Kind::Bats);
    }
    ASSERT_TRUE(came);
    // Erratic: they turn a lot.
    float turning = 0.0f;
    std::vector<glm::vec3> last;
    float nearLamp = 1e9f;
    for (int i = 0; i < 30 * 20; ++i) {
        s.update(kDt, c);
        std::vector<glm::vec3> now;
        for (const SkyLife::Instance& b : s.instances()) {
            if (b.kind != 2.0f) continue;
            now.push_back(b.forward);
            EXPECT_GE(b.pos.z, 0.7f);
            for (const glm::vec3& l : c.lamps) nearLamp = std::min(nearLamp, glm::length(b.pos - l));
        }
        if (now.size() == last.size())
            for (size_t k = 0; k < now.size(); ++k) turning += std::acos(glm::clamp(glm::dot(now[k], last[k]), -1.0f, 1.0f));
        last = now;
    }
    EXPECT_GT(turning / static_cast<float>(std::max<size_t>(1, last.size())), 20.0f);   // radians in 20 s
    EXPECT_LT(nearLamp, 2.5f);
    // Day breaks: they go.
    c = sky(12.0f);
    for (int i = 0; i < 30 * 40 && s.active(SkyLife::Kind::Bats); ++i) s.update(kDt, c);
    EXPECT_FALSE(s.active(SkyLife::Kind::Bats));
}

TEST(SkyLife, NoBatsInWinter)
{
    SkyLife s;
    SkyLife::Conditions c = sky(23.0f);
    c.season = glm::vec4(0, 0, 0, 1);
    for (int i = 0; i < 30 * 120; ++i) s.update(kDt, c);
    EXPECT_FALSE(s.active(SkyLife::Kind::Bats));
}

TEST(SkyLife, DrawIsOneInstancedCallAndNothingWhenEmpty)
{
    FakeGl gl;
    {
        SkyLife s;
        s.init();
        s.draw(glm::mat4(1.0f), SkyLife::Light());
        EXPECT_EQ(gl.drawCalls, 0);
        s.force(SkyLife::Kind::Bats);
        s.update(kDt, sky(23.0f));
        s.draw(glm::mat4(1.0f), SkyLife::Light());
        EXPECT_EQ(gl.drawCalls, 1);
        EXPECT_EQ(gl.count("glDrawArraysInstanced"), 1);
    }
    EXPECT_EQ(gl.liveTotal(), 0);
}

// --- the frogs' chorus ----------------------------------------------------------------

namespace {

NightChorus::Conditions rainyNight()
{
    NightChorus::Conditions c;
    c.night = 1.0f;
    c.rain = 0.8f;
    c.boardHalf = glm::vec2(9.0f);
    return c;
}

} // namespace

TEST(NightChorus, FrogsComeOutOnRainyNightsOnly)
{
    NightChorus ch;
    NightChorus::Conditions c = rainyNight();
    c.rain = 0.0f;
    for (int i = 0; i < 30 * 60; ++i) ch.update(kDt, c);
    EXPECT_FALSE(ch.active());
    c = rainyNight();
    c.night = 0.0f;
    for (int i = 0; i < 30 * 60; ++i) ch.update(kDt, c);
    EXPECT_FALSE(ch.active());
    c = rainyNight();
    for (int i = 0; i < 30 * 30 && !ch.active(); ++i) ch.update(kDt, c);
    ASSERT_TRUE(ch.active());
    // In the grass along the walls, outside the board, facing it.
    ASSERT_GE(ch.frogs().size(), 5u);
    for (const NightChorus::Frog& f : ch.frogs()) {
        const float out = std::max(std::fabs(f.pos.x), std::fabs(f.pos.y));
        EXPECT_GT(out, 9.0f + c.wall);
        EXPECT_LT(out, 9.0f + c.wall + 1.5f);
        const glm::vec2 in = -glm::vec2(f.pos);
        EXPECT_GT(glm::dot(glm::normalize(in), glm::vec2(std::cos(f.yaw), std::sin(f.yaw))), 0.0f);
    }
}

TEST(NightChorus, TheyCroakInWavesPuffingTheirSacs)
{
    NightChorus ch;
    NightChorus::Conditions c = rainyNight();
    ch.force();
    int waves = 0;
    float maxSac = 0.0f, minSac = 1.0f;
    for (int i = 0; i < 30 * 30; ++i) {
        ch.update(kDt, c);
        if (ch.takeChorus(nullptr)) ++waves;
        for (const NightChorus::Frog& f : ch.frogs()) {
            EXPECT_GE(f.sac, 0.0f);
            EXPECT_LE(f.sac, 1.0f);
            if (f.present >= 1.0f) {
                maxSac = std::max(maxSac, f.sac);
                minSac = std::min(minSac, f.sac);
            }
        }
    }
    EXPECT_GE(waves, 2);
    EXPECT_GT(maxSac, 0.9f);   // blown up as they croak ...
    EXPECT_LT(minSac, 0.1f);   // ... and empty in between
    // The frog on the board croaks along (or on its own).
    float s = 0.0f;
    for (int i = 0; i < 30 * 12; ++i) {
        ch.update(kDt, c);
        s = std::max(s, ch.sac(3.7f, static_cast<float>(i) * kDt));
    }
    EXPECT_GT(s, 0.5f);
    NightChorus alone;
    s = 0.0f;
    for (int i = 0; i < 200; ++i) s = std::max(s, alone.sac(3.7f, static_cast<float>(i) * 0.05f));
    EXPECT_GT(s, 0.5f);
}

TEST(NightChorus, AFrogHopsAwayFromTheSnakeAndTheyGoWhenTheRainStops)
{
    NightChorus ch;
    NightChorus::Conditions c = rainyNight();
    for (int i = 0; i < 30 * 30 && !ch.active(); ++i) ch.update(kDt, c);
    for (int i = 0; i < 60; ++i) ch.update(kDt, c);
    ASSERT_FALSE(ch.frogs().empty());
    const glm::vec3 before = ch.frogs().front().pos;
    c.snakeHead = before + glm::vec3(0.3f, 0.0f, 0.0f);
    for (int i = 0; i < 30; ++i) ch.update(kDt, c);
    EXPECT_GT(glm::length(glm::vec2(ch.frogs().front().pos - c.snakeHead)), 0.8f);
    c.snakeHead = glm::vec3(0.0f, 0.0f, -100.0f);
    c.rain = 0.0f;
    for (int i = 0; i < 30 * 5; ++i) ch.update(kDt, c);
    EXPECT_FALSE(ch.active());
    EXPECT_TRUE(ch.frogs().empty());
}

// --- the owl on its branch -------------------------------------------------------------

TEST(PerchedOwl, SitsAtNightTurnsItsHeadBlinksAndComesBackAfterAHunt)
{
    PerchedOwl owl;
    EXPECT_FALSE(owl.visible());
    owl.setPerch(glm::vec3(-14.0f, 2.0f, 1.0f), 0.0f);
    owl.update(kDt, 0.0f, false, glm::vec3(0.0f));
    EXPECT_FALSE(owl.visible());   // by day: away
    float minYaw = 9.0f, maxYaw = -9.0f, blink = 0.0f;
    for (int i = 0; i < 30 * 30; ++i) {
        owl.update(kDt, 1.0f, false, glm::vec3(0.0f, 5.0f, 0.0f));
        EXPECT_TRUE(owl.visible());
        EXPECT_FALSE(owl.returning());
        EXPECT_EQ(owl.position(), owl.perch());
        minYaw = std::min(minYaw, owl.headYaw());
        maxYaw = std::max(maxYaw, owl.headYaw());
        blink = std::max(blink, owl.blink());
    }
    EXPECT_GT(maxYaw - minYaw, 1.0f);
    EXPECT_GT(blink, 0.9f);
    // Off hunting (the game draws it then), back after.
    owl.update(kDt, 1.0f, true, glm::vec3(0.0f));
    EXPECT_FALSE(owl.visible());
    owl.update(kDt, 1.0f, false, glm::vec3(0.0f));
    EXPECT_TRUE(owl.visible());
    EXPECT_TRUE(owl.returning());
    EXPECT_GT(glm::length(owl.position() - owl.perch()), 10.0f);
    for (int i = 0; i < 30 * 6; ++i) owl.update(kDt, 1.0f, false, glm::vec3(0.0f));
    EXPECT_FALSE(owl.returning());
    EXPECT_EQ(owl.position(), owl.perch());
}

// A board of another size: the frogs along the old walls go, then come back
// along the new ones.
TEST(NightChorus, ABoardOfAnotherSizeBringsThemAlongItsWalls)
{
    NightChorus ch;
    NightChorus::Conditions c = rainyNight();
    for (int i = 0; i < 30 * 30 && !ch.active(); ++i) ch.update(kDt, c);
    ASSERT_TRUE(ch.active());
    ch.boardChanged();
    EXPECT_TRUE(ch.frogs().empty());
    EXPECT_FALSE(ch.active());
    c.boardHalf = glm::vec2(12.0f);
    for (int i = 0; i < 30 * 30 && !ch.active(); ++i) ch.update(kDt, c);
    ASSERT_TRUE(ch.active());
    for (const NightChorus::Frog& f : ch.frogs()) EXPECT_GT(std::max(std::fabs(f.pos.x), std::fabs(f.pos.y)), 12.0f + c.wall);
}
