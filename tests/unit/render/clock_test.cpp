// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/render/clock.h (time of day, seasons, sun and moon).

#include <gtest/gtest.h>

#include <cmath>
#include <string>

#include "render/clock.h"

using namespace render;

namespace {

const Clock::Season kSeasons[4] = { Clock::Spring, Clock::Summer, Clock::Autumn, Clock::Winter };

Clock clockAt(Clock::Season s, float hour)
{
    Clock c;
    c.setSeason(s);
    c.setHour(hour);
    return c;
}

float noon(const Clock& c) { return 0.5f * (c.sunrise() + c.sunset()); }

} // namespace

TEST(Clock, StartsInTheMorningInTheMiddleOfSummer)
{
    const Clock c;
    EXPECT_FLOAT_EQ(c.hour(), 10.0f);
    EXPECT_EQ(c.season(), Clock::Summer);
    EXPECT_STREQ(c.seasonName(), "Summer");
    EXPECT_TRUE(c.dayCycle());
    EXPECT_TRUE(c.seasonCycle());
    EXPECT_EQ(c.seasonWeights(), glm::vec4(0, 1, 0, 0));
}

TEST(Clock, SetSeasonGoesToTheMiddleOfIt)
{
    const char* names[4] = { "Spring", "Summer", "Autumn", "Winter" };
    for (int i = 0; i < 4; ++i) {
        Clock c;
        c.setSeason(kSeasons[i]);
        EXPECT_EQ(c.season(), kSeasons[i]);
        EXPECT_STREQ(c.seasonName(), names[i]);
        glm::vec4 w(0.0f);
        w[i] = 1.0f;
        EXPECT_EQ(c.seasonWeights(), w);
    }
}

TEST(Clock, NextSeasonGoesRoundTheYear)
{
    Clock c;
    c.setSeason(Clock::Spring);
    for (int i = 1; i <= 8; ++i) {
        c.nextSeason();
        EXPECT_EQ(c.season(), kSeasons[i % 4]);
        glm::vec4 w(0.0f);
        w[i % 4] = 1.0f;
        EXPECT_EQ(c.seasonWeights(), w);   // in the middle of the new season
    }
}

TEST(Clock, SunriseAndSunsetDependOnTheSeason)
{
    const float rise[4] = { 6.5f, 5.5f, 7.0f, 8.0f };
    const float set[4] = { 19.5f, 21.0f, 18.5f, 17.0f };
    for (int i = 0; i < 4; ++i) {
        const Clock c = clockAt(kSeasons[i], 12.0f);
        EXPECT_FLOAT_EQ(c.sunrise(), rise[i]) << i;
        EXPECT_FLOAT_EQ(c.sunset(), set[i]) << i;
    }
    // Long days in summer, short in winter.
    const float summer = clockAt(Clock::Summer, 12.0f).sunset() - clockAt(Clock::Summer, 12.0f).sunrise();
    const float winter = clockAt(Clock::Winter, 12.0f).sunset() - clockAt(Clock::Winter, 12.0f).sunrise();
    EXPECT_GT(summer, winter + 5.0f);
}

TEST(Clock, SeasonsBlendSmoothlyAtTheChange)
{
    // Season and hour: about a fortieth of a season per real minute; walk
    // through a whole year in small steps and check the weights.
    Clock c;
    c.setSeason(Clock::Spring);
    c.setHour(12.0f);
    c.setDayCycle(false);
    glm::vec4 last = c.seasonWeights();
    bool blended = false;
    for (int i = 0; i < 4 * 400; ++i) {
        c.update(25.0f * 24.0f * Clock::kSeasonDays / 400.0f);   // a 400th of a season
        const glm::vec4 w = c.seasonWeights();
        EXPECT_NEAR(w.x + w.y + w.z + w.w, 1.0f, 1e-5f);
        for (int k = 0; k < 4; ++k) {
            EXPECT_GE(w[k], 0.0f);
            EXPECT_LT(std::fabs(w[k] - last[k]), 0.05f);   // no jump
        }
        int nonZero = 0;
        for (int k = 0; k < 4; ++k) nonZero += w[k] > 0.0f ? 1 : 0;
        EXPECT_LE(nonZero, 2);
        if (nonZero == 2) blended = true;
        last = w;
    }
    EXPECT_TRUE(blended);
    EXPECT_EQ(c.season(), Clock::Spring);   // a whole year later
}

TEST(Clock, TheSunRisesInTheEastIsHighestInTheSouthAndSetsInTheWest)
{
    for (Clock::Season s : kSeasons) {
        const Clock rise = clockAt(s, clockAt(s, 12.0f).sunrise());
        EXPECT_NEAR(rise.sunElevation(), 0.0f, 1e-4f);
        EXPECT_GT(rise.sunDirection().x, 0.99f);
        const Clock set = clockAt(s, clockAt(s, 12.0f).sunset() - 1e-3f);
        EXPECT_NEAR(set.sunElevation(), 0.0f, 1e-3f);
        EXPECT_LT(set.sunDirection().x, -0.99f);
        const Clock mid = clockAt(s, noon(rise));
        EXPECT_NEAR(mid.sunDirection().x, 0.0f, 1e-4f);
        EXPECT_LT(mid.sunDirection().y, 0.0f);   // in the south
        EXPECT_GT(mid.sunElevation(), 0.4f);
        EXPECT_NEAR(glm::length(mid.sunDirection()), 1.0f, 1e-5f);
    }
}

TEST(Clock, TheSunIsHigherInSummerThanInWinter)
{
    const Clock summer = clockAt(Clock::Summer, noon(clockAt(Clock::Summer, 12.0f)));
    const Clock winter = clockAt(Clock::Winter, noon(clockAt(Clock::Winter, 12.0f)));
    EXPECT_NEAR(summer.sunElevation(), std::sin(glm::radians(62.0f)), 1e-4f);
    EXPECT_NEAR(winter.sunElevation(), std::sin(glm::radians(30.0f)), 1e-4f);
}

TEST(Clock, TheSunIsBelowTheHorizonAtNight)
{
    for (Clock::Season s : kSeasons)
        for (float h : { 0.0f, 2.0f, 4.0f, 22.5f, 23.9f }) {
            const Clock c = clockAt(s, h);
            EXPECT_LT(c.sunElevation(), 0.0f) << h;
        }
}

TEST(Clock, DaylightIsFullByDayAndNoneAtNight)
{
    for (Clock::Season s : kSeasons) {
        EXPECT_FLOAT_EQ(clockAt(s, 13.0f).daylight(), 1.0f);
        EXPECT_FLOAT_EQ(clockAt(s, 1.0f).daylight(), 0.0f);
        // Twilight: in between at sunrise.
        const Clock dawn = clockAt(s, clockAt(s, 12.0f).sunrise());
        EXPECT_NEAR(dawn.daylight(), 0.5f, 1e-3f);
    }
}

TEST(Clock, TheMoonIsUpAtNight)
{
    for (Clock::Season s : kSeasons) {
        const Clock c = clockAt(s, 1.0f);
        EXPECT_GT(c.moonDirection().z, 0.2f);
        EXPECT_NEAR(glm::length(c.moonDirection()), 1.0f, 1e-5f);
    }
}

TEST(Clock, AnHourLasts25SecondsByDayAnd12AtNight)
{
    Clock day = clockAt(Clock::Summer, 10.0f);
    day.update(25.0f);
    EXPECT_NEAR(day.hour(), 11.0f, 1e-4f);
    Clock night = clockAt(Clock::Summer, 1.0f);
    night.update(12.0f);
    EXPECT_NEAR(night.hour(), 2.0f, 1e-4f);
}

TEST(Clock, MidnightWrapsToZero)
{
    Clock c = clockAt(Clock::Spring, 23.5f);
    c.update(12.0f);
    EXPECT_NEAR(c.hour(), 0.5f, 1e-4f);
}

TEST(Clock, AWholeDayLastsAboutEightMinutes)
{
    Clock c = clockAt(Clock::Spring, 12.0f);
    c.setSeasonCycle(false);
    float t = 0.0f;
    float last = c.hour();
    // Until it is noon again.
    bool wrapped = false;
    while (t < 2000.0f) {
        c.update(0.5f);
        t += 0.5f;
        if (c.hour() < last) wrapped = true;
        if (wrapped && c.hour() >= 12.0f) break;
        last = c.hour();
    }
    // Spring: 13 hours of day (25 s), 11 of night (12 s).
    EXPECT_NEAR(t, 13.0f * 25.0f + 11.0f * 12.0f, 1.0f);
}

TEST(Clock, ASeasonLastsADayAndAHalf)
{
    EXPECT_FLOAT_EQ(Clock::kSeasonDays, 1.5f);
    Clock c = clockAt(Clock::Summer, 10.0f);
    const float season = static_cast<float>(c.season());
    const float days = c.days();
    c.update(25.0f);   // one hour of day: 1/24 of a day, and of the season 1/(24 x 1.5)
    EXPECT_NEAR(c.days() - days, 1.0f / 24.0f + Clock::kSeasonDays / (24.0f * Clock::kSeasonDays), 1e-5f);
    EXPECT_EQ(static_cast<float>(c.season()), season);
}

TEST(Clock, WithoutDayCycleTheHourStands)
{
    Clock c = clockAt(Clock::Summer, 10.0f);
    c.setDayCycle(false);
    EXPECT_FALSE(c.dayCycle());
    const float days = c.days();
    c.update(100.0f);
    EXPECT_FLOAT_EQ(c.hour(), 10.0f);
    EXPECT_GT(c.days(), days);   // the seasons still turn
}

TEST(Clock, WithoutSeasonCycleTheSeasonStands)
{
    Clock c = clockAt(Clock::Autumn, 10.0f);
    c.setSeasonCycle(false);
    EXPECT_FALSE(c.seasonCycle());
    for (int i = 0; i < 1000; ++i) c.update(10.0f);
    EXPECT_EQ(c.season(), Clock::Autumn);
    EXPECT_EQ(c.seasonWeights(), glm::vec4(0, 0, 1, 0));
}

TEST(Clock, NothingMovesWithBothCyclesOff)
{
    Clock c = clockAt(Clock::Winter, 15.0f);
    c.setDayCycle(false);
    c.setSeasonCycle(false);
    const float days = c.days();
    c.update(1000.0f);
    EXPECT_FLOAT_EQ(c.days(), days);
}

TEST(Clock, SkipHoursWrapsRoundTheDay)
{
    Clock c = clockAt(Clock::Summer, 10.0f);
    c.skipHours(2.0f);
    EXPECT_FLOAT_EQ(c.hour(), 12.0f);
    c.skipHours(20.0f);
    EXPECT_FLOAT_EQ(c.hour(), 8.0f);
    c.skipHours(48.0f);
    EXPECT_FLOAT_EQ(c.hour(), 8.0f);
    EXPECT_EQ(c.season(), Clock::Summer);   // the season does not move
}

TEST(Clock, MoonPhaseCyclesEveryEightDays)
{
    Clock c = clockAt(Clock::Spring, 0.0f);
    const float p = c.moonPhase();
    EXPECT_GE(p, 0.0f);
    EXPECT_LT(p, 1.0f);
    c.nextSeason();   // a season later (kSeasonDays days)
    float d = c.moonPhase() - p;
    if (d < 0.0f) d += 1.0f;
    EXPECT_NEAR(d, Clock::kSeasonDays / 8.0f, 1e-5f);
    c.setHour(12.0f);   // half a day more: 1/16
    float e = c.moonPhase() - p;
    if (e < 0.0f) e += 1.0f;
    EXPECT_NEAR(e, Clock::kSeasonDays / 8.0f + 1.0f / 16.0f, 1e-5f);
}
