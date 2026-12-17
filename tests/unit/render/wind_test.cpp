// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/render/wind.h (calm periods and gusts, direction, scroll).

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

#include "render/wind.h"

using namespace render;

namespace {

constexpr float kDt = 1.0f / 30.0f;

} // namespace

TEST(Wind, StartsAsALightBreeze)
{
    const Wind w;
    EXPECT_FLOAT_EQ(w.strength(), 0.15f);
    EXPECT_NEAR(glm::length(w.direction()), 1.0f, 1e-5f);
    EXPECT_GT(w.direction().x, 0.0f);   // the starting angle: 0.6 rad
    EXPECT_NEAR(std::atan2(w.direction().y, w.direction().x), 0.6f, 1e-4f);
    EXPECT_EQ(w.scroll(), glm::vec2(0.0f));
}

TEST(Wind, StrengthStaysInRangeAndDirectionIsAUnitVector)
{
    Wind w;
    for (int i = 0; i < 30 * 300; ++i) {
        w.update(kDt);
        ASSERT_GE(w.strength(), 0.0f);
        ASSERT_LE(w.strength(), 1.0f);
        ASSERT_NEAR(glm::length(w.direction()), 1.0f, 1e-4f);
    }
}

TEST(Wind, AlternatesCalmsAndGusts)
{
    Wind w;
    float lo = 1.0f, hi = 0.0f;
    for (int i = 0; i < 30 * 120; ++i) {
        w.update(kDt);
        lo = std::min(lo, w.strength());
        hi = std::max(hi, w.strength());
    }
    EXPECT_LT(lo, 0.21f);   // calm: a light breeze
    EXPECT_GT(lo, 0.05f);   // never quite still
    EXPECT_GT(hi, 0.45f);   // gusts
}

// No jumps: neither the direction on the first update (it starts at the
// starting angle) nor the strength when a gust ends (the flutter dies down).
TEST(Wind, ChangesSmoothly)
{
    Wind w;
    float last = w.strength();
    glm::vec2 lastDir = w.direction();
    for (int i = 0; i < 30 * 200; ++i) {
        w.update(kDt);
        EXPECT_LT(std::fabs(w.strength() - last), 0.05f) << "frame " << i;
        EXPECT_GT(glm::dot(w.direction(), lastDir), 0.999f) << "frame " << i;
        last = w.strength();
        lastDir = w.direction();
    }
}

TEST(Wind, StormyBiasMakesItStronger)
{
    // Same random sequence: the bias only scales the strength up.
    Wind calm, stormy;
    stormy.setBias(1.0f);
    for (int i = 0; i < 30 * 120; ++i) {
        calm.update(kDt);
        stormy.update(kDt);
        EXPECT_GE(stormy.strength(), calm.strength());
        EXPECT_GE(stormy.strength(), 0.3f);
    }
}

TEST(Wind, ScrollMovesWithTheWindFasterInGusts)
{
    Wind w;
    for (int i = 0; i < 100; ++i) {
        const glm::vec2 before = w.scroll();
        w.update(kDt);
        const glm::vec2 step = w.scroll() - before;
        const glm::vec2 want = w.direction() * (1.5f + 6.0f * w.strength()) * kDt;
        EXPECT_NEAR(step.x, want.x, 1e-5f);
        EXPECT_NEAR(step.y, want.y, 1e-5f);
    }
}

TEST(Wind, NoTimeNoScroll)
{
    Wind w;
    for (int i = 0; i < 50; ++i) w.update(kDt);
    const glm::vec2 s = w.scroll();
    w.update(0.0f);
    EXPECT_EQ(w.scroll(), s);
}

TEST(Wind, IsDeterministic)
{
    Wind a, b;
    for (int i = 0; i < 2000; ++i) {
        a.update(kDt);
        b.update(kDt);
    }
    EXPECT_FLOAT_EQ(a.strength(), b.strength());
    EXPECT_EQ(a.direction(), b.direction());
    EXPECT_EQ(a.scroll(), b.scroll());
}

TEST(Wind, GustsTurnTheDirectionOverTime)
{
    Wind w;
    const glm::vec2 start = w.direction();
    float minDot = 1.0f;
    for (int i = 0; i < 30 * 600; ++i) {
        w.update(kDt);
        minDot = std::min(minDot, glm::dot(w.direction(), start));
    }
    EXPECT_LT(minDot, 0.95f);
}
