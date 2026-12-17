// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/render/weather.h (the kinds of weather, forecast, snow cover, wetness, lightning).

#include <gtest/gtest.h>

#include <algorithm>
#include <set>
#include <vector>

#include "render/weather.h"

using namespace render;
using Kind = Weather::Kind;

namespace {

constexpr float kDt = 0.1f;

void run(Weather& w, float seconds)
{
    for (float t = 0.0f; t < seconds; t += kDt) w.update(kDt);
}

void expectInRange(const Weather& w)
{
    for (float v : { w.clouds(), w.rain(), w.snow(), w.snowCover(), w.wet(), w.windBias(), w.puddles(), w.rainbow(), w.flash() }) {
        ASSERT_GE(v, 0.0f);
        ASSERT_LE(v, 1.0f);
    }
}

} // namespace

TEST(Weather, StartsSunnyAndChanging)
{
    const Weather w;
    EXPECT_EQ(w.kind(), Kind::Sunny);
    EXPECT_STREQ(w.name(), "Sunny");
    EXPECT_TRUE(w.changing());
    EXPECT_EQ(w.nextKind(), Kind::Cloudy);
    EXPECT_FLOAT_EQ(w.timeToChange(), 60.0f);
    EXPECT_FLOAT_EQ(w.rain(), 0.0f);
    EXPECT_FLOAT_EQ(w.snowCover(), 0.0f);
}

TEST(Weather, KindNames)
{
    EXPECT_STREQ(Weather::kindName(Kind::Sunny, false), "Sunny");
    EXPECT_STREQ(Weather::kindName(Kind::Cloudy, false), "Cloudy");
    EXPECT_STREQ(Weather::kindName(Kind::Windy, false), "Windy");
    EXPECT_STREQ(Weather::kindName(Kind::Rain, false), "Rain");
    EXPECT_STREQ(Weather::kindName(Kind::Rain, true), "Thunderstorm");
    EXPECT_STREQ(Weather::kindName(Kind::Snow, true), "Snow");
    EXPECT_STREQ(Weather::kindName(Kind::Clearing, false), "Clearing up");
}

TEST(Weather, ForcedInstantWeatherIsThereAtOnce)
{
    Weather w;
    w.force(Kind::Rain, true, true);
    EXPECT_EQ(w.kind(), Kind::Rain);
    EXPECT_TRUE(w.storm());
    EXPECT_STREQ(w.name(), "Thunderstorm");
    EXPECT_FLOAT_EQ(w.rain(), 1.0f);
    EXPECT_FLOAT_EQ(w.clouds(), 0.97f);
    EXPECT_FLOAT_EQ(w.wet(), 1.0f);
    EXPECT_FLOAT_EQ(w.puddles(), 1.0f);
    EXPECT_FLOAT_EQ(w.windBias(), 0.55f);

    w.force(Kind::Snow, true);
    EXPECT_FLOAT_EQ(w.snow(), 1.0f);
    EXPECT_FLOAT_EQ(w.rain(), 0.0f);
    EXPECT_FLOAT_EQ(w.snowCover(), 1.0f);

    w.force(Kind::Clearing, true);
    EXPECT_FLOAT_EQ(w.rainbow(), 1.0f);
    EXPECT_FLOAT_EQ(w.wet(), 0.8f);
    EXPECT_FLOAT_EQ(w.snowCover(), 0.0f);

    w.force(Kind::Sunny, true);
    EXPECT_FLOAT_EQ(w.clouds(), 0.12f);
    EXPECT_FLOAT_EQ(w.wet(), 0.0f);
    EXPECT_FLOAT_EQ(w.puddles(), 0.0f);
}

TEST(Weather, ForcedRainWithoutStormIsJustRain)
{
    Weather w;
    w.force(Kind::Rain, true, false);
    EXPECT_FALSE(w.storm());
    EXPECT_STREQ(w.name(), "Rain");
    EXPECT_FLOAT_EQ(w.windBias(), 0.3f);
}

TEST(Weather, ForcedWeatherStays)
{
    Weather w;
    w.force(Kind::Windy, false);
    EXPECT_FALSE(w.changing());
    EXPECT_LT(w.timeToChange(), 0.0f);
    run(w, 600.0f);
    EXPECT_EQ(w.kind(), Kind::Windy);
    EXPECT_NEAR(w.windBias(), 0.6f, 0.01f);
    EXPECT_NEAR(w.clouds(), 0.68f, 0.01f);
}

TEST(Weather, ForcedSlowlyTheRainComesOnceTheSkyIsGrey)
{
    Weather w;
    w.force(Kind::Rain, false, false);
    EXPECT_FLOAT_EQ(w.rain(), 0.0f);
    float lastClouds = w.clouds();
    bool rainedBeforeGrey = false;
    for (int i = 0; i < 600; ++i) {
        w.update(kDt);
        EXPECT_GE(w.clouds(), lastClouds);
        if (w.rain() > 0.01f && w.clouds() < 0.7f) rainedBeforeGrey = true;
        lastClouds = w.clouds();
    }
    EXPECT_FALSE(rainedBeforeGrey);
    EXPECT_GT(w.rain(), 0.5f);
    EXPECT_GT(w.wet(), 0.5f);
}

TEST(Weather, SetChangingFreezesOrResumesTheCycle)
{
    Weather w;
    w.setChanging(false);
    EXPECT_FALSE(w.changing());
    run(w, 200.0f);
    EXPECT_EQ(w.kind(), Kind::Sunny);
    w.setChanging(true);
    EXPECT_FLOAT_EQ(w.timeToChange(), 0.0f);   // long overdue
    w.update(kDt);
    EXPECT_EQ(w.kind(), Kind::Cloudy);
    EXPECT_GT(w.timeToChange(), 0.0f);
}

TEST(Weather, NextFollowsTheForecast)
{
    Weather w;
    for (int i = 0; i < 40; ++i) {
        const Kind want = w.nextKind();
        const bool storm = w.nextStorm();
        w.next();
        EXPECT_EQ(w.kind(), want);
        if (want == Kind::Rain) {
            EXPECT_EQ(w.storm(), storm);
        }
        EXPECT_GT(w.timeToChange(), 0.0f);
    }
}

TEST(Weather, TheForecastComesTrueOnTime)
{
    Weather w;
    w.setSeason(2);   // autumn: every kind may come
    std::set<Kind> seen;
    int changes = 0;
    for (int i = 0; i < 30000 && changes < 40; ++i) {
        const Kind before = w.kind();
        const Kind forecast = w.nextKind();
        const bool storm = w.nextStorm();
        const float left = w.timeToChange();
        w.update(kDt);
        if (w.kind() != before || w.timeToChange() > left) {
            ++changes;
            EXPECT_EQ(w.kind(), forecast);
            if (forecast == Kind::Rain) {
                EXPECT_EQ(w.storm(), storm);
            }
            EXPECT_LE(left, kDt + 1e-4f);   // it changed when the forecast said
        } else {
            EXPECT_NEAR(w.timeToChange(), std::max(0.0f, left - kDt), 1e-3f);
        }
        seen.insert(w.kind());
    }
    EXPECT_EQ(changes, 40);
    EXPECT_GE(seen.size(), 5u);
}

TEST(Weather, NeverSnowsInSummer)
{
    Weather w;
    w.setSeason(1);
    for (int i = 0; i < 200; ++i) {
        EXPECT_NE(w.nextKind(), Kind::Snow);
        w.next();
        EXPECT_NE(w.kind(), Kind::Snow);
    }
}

TEST(Weather, SnowsOftenInWinter)
{
    Weather w;
    w.setSeason(3);
    int snow = 0, rain = 0;
    for (int i = 0; i < 300; ++i) {
        w.next();
        if (w.kind() == Kind::Snow) ++snow;
        if (w.kind() == Kind::Rain) ++rain;
    }
    EXPECT_GT(snow, rain);
}

TEST(Weather, SnowPilesUpWhileItFallsAndMeltsAfterwards)
{
    Weather w;
    w.force(Kind::Snow, false);
    float last = 0.0f;
    for (int i = 0; i < 1200; ++i) {
        w.update(kDt);
        EXPECT_GE(w.snowCover(), last);
        last = w.snowCover();
    }
    EXPECT_GT(w.snowCover(), 0.5f);
    // The sun comes back: it melts, and the ground gets wet.
    w.force(Kind::Sunny, false);
    run(w, 10.0f);
    const float peak = w.snowCover();   // (the last flakes still fall)
    run(w, 30.0f);
    EXPECT_LT(w.snowCover(), peak);
    EXPECT_GT(w.wet(), 0.3f);
    run(w, 400.0f);
    EXPECT_FLOAT_EQ(w.snowCover(), 0.0f);
}

TEST(Weather, RainWetsQuicklyAndItDriesSlowly)
{
    Weather w;
    w.force(Kind::Rain, true);
    run(w, 5.0f);
    EXPECT_FLOAT_EQ(w.wet(), 1.0f);
    EXPECT_FLOAT_EQ(w.puddles(), 1.0f);
    w.force(Kind::Sunny, false);
    run(w, 20.0f);
    const float wet20 = w.wet();
    EXPECT_GT(wet20, 0.3f);   // still wet after 20 s
    EXPECT_GT(w.puddles(), 0.5f);
    run(w, 300.0f);
    EXPECT_LT(w.wet(), wet20);
    EXPECT_FLOAT_EQ(w.wet(), 0.0f);
    EXPECT_LT(w.puddles(), 0.5f);
}

TEST(Weather, ARainbowAfterTheRain)
{
    Weather w;
    w.force(Kind::Rain, true);
    w.force(Kind::Clearing, false);   // after the rain
    float best = 0.0f;
    for (int i = 0; i < 600; ++i) {
        w.update(kDt);
        best = std::max(best, w.rainbow());
    }
    EXPECT_GT(best, 0.5f);
    run(w, 120.0f);
    EXPECT_LT(w.rainbow(), 0.05f);   // and it fades
}

TEST(Weather, NoRainbowWithoutRainBefore)
{
    Weather w;
    w.force(Kind::Clearing, false);
    run(w, 60.0f);
    EXPECT_FLOAT_EQ(w.rainbow(), 0.0f);
}

TEST(Weather, LightningStrikesInAThunderstorm)
{
    Weather w;
    w.force(Kind::Rain, true, true);
    int strikes = 0;
    bool flashed = false;
    for (int i = 0; i < 600; ++i) {
        w.update(kDt);
        if (w.takeStrike()) {
            ++strikes;
            EXPECT_FALSE(w.takeStrike());   // once per strike
            EXPECT_GT(w.flash(), 0.5f);
            flashed = true;
        }
    }
    EXPECT_GE(strikes, 3);   // every 5 to 15 s
    EXPECT_LE(strikes, 13);
    EXPECT_TRUE(flashed);
}

TEST(Weather, TheFlashFadesAfterAStrike)
{
    Weather w;
    w.force(Kind::Rain, true, true);
    while (!w.takeStrike()) w.update(0.01f);
    // A flash, a short gap, a second flash, then it fades out within a second.
    float minAfter = 1.0f;
    for (int i = 0; i < 20; ++i) {
        w.update(0.01f);
        minAfter = std::min(minAfter, w.flash());
    }
    EXPECT_LT(minAfter, 0.5f);
    for (int i = 0; i < 110 && !w.takeStrike(); ++i) w.update(0.01f);
    EXPECT_LT(w.flash(), 0.05f);
}

TEST(Weather, NoLightningWithoutStorm)
{
    Weather w;
    w.force(Kind::Rain, true, false);
    for (int i = 0; i < 2000; ++i) {
        w.update(kDt);
        EXPECT_FALSE(w.takeStrike());
        EXPECT_FLOAT_EQ(w.flash(), 0.0f);
    }
}

TEST(Weather, AllValuesStayInRangeOverALongRun)
{
    Weather w;
    for (int season = 0; season < 4; ++season) {
        w.setSeason(season);
        for (int i = 0; i < 6000; ++i) {
            w.update(kDt);
            w.takeStrike();
            expectInRange(w);
        }
    }
}

TEST(Weather, IsDeterministic)
{
    Weather a, b;
    for (int i = 0; i < 5000; ++i) {
        a.update(kDt);
        b.update(kDt);
    }
    EXPECT_EQ(a.kind(), b.kind());
    EXPECT_FLOAT_EQ(a.clouds(), b.clouds());
    EXPECT_FLOAT_EQ(a.timeToChange(), b.timeToChange());
}

// --- Hail and heavy rain --------------------------------------------------------

TEST(Weather, ForcedHailIsThereAtOnceAndIsAHailstorm)
{
    Weather w;
    w.forceHail(true);
    EXPECT_EQ(w.kind(), Kind::Rain);
    EXPECT_TRUE(w.storm());
    EXPECT_FLOAT_EQ(w.hail(), 1.0f);
    EXPECT_STREQ(w.name(), "Hailstorm");
    run(w, 120.0f);
    EXPECT_GT(w.hail(), 0.9f);   // it stays (screenshots)
}

TEST(Weather, ForcingAnotherWeatherStopsTheHail)
{
    Weather w;
    w.forceHail(true);
    w.force(Kind::Rain, true, true);
    EXPECT_FLOAT_EQ(w.hail(), 0.0f);
    run(w, 200.0f);
    EXPECT_FLOAT_EQ(w.hail(), 0.0f);
    EXPECT_STREQ(w.name(), "Thunderstorm");
}

TEST(Weather, HailsOnlyInSummerThunderstorms)
{
    for (int season : { 0, 2, 3 }) {
        Weather w;
        w.setSeason(season);
        for (int i = 0; i < 30000; ++i) {
            w.update(kDt);
            ASSERT_FLOAT_EQ(w.hail(), 0.0f) << season;
        }
    }
    Weather w;
    w.setSeason(1);
    float seen = 0.0f;
    for (int i = 0; i < 60000; ++i) {
        w.update(kDt);
        if (w.hail() > 0.05f) {   // (it dies out in a few seconds at the end)
            ASSERT_EQ(w.kind(), Kind::Rain);
            ASSERT_TRUE(w.storm());
        }
        seen = std::max(seen, w.hail());
    }
    EXPECT_GT(seen, 0.9f);   // it does hail, now and then
}

TEST(Weather, HailIsRareAndLastsAboutAMinute)
{
    Weather w;
    w.setSeason(1);
    int storms = 0, hailstorms = 0;
    float run_ = 0.0f;
    std::vector<float> spells;
    bool wasStorm = false;
    for (int i = 0; i < 200000; ++i) {
        w.update(kDt);
        const bool storm = w.kind() == Kind::Rain && w.storm();
        if (storm && !wasStorm) ++storms;
        wasStorm = storm;
        if (w.hail() > 0.5f) {
            run_ += kDt;
        } else if (run_ > 0.0f) {
            spells.push_back(run_);
            ++hailstorms;
            run_ = 0.0f;
        }
    }
    ASSERT_GT(storms, 10);
    EXPECT_GT(hailstorms, 0);
    EXPECT_LT(hailstorms, storms);   // only some summer storms
    for (float s : spells) {
        EXPECT_GT(s, 35.0f);
        EXPECT_LT(s, 85.0f);
    }
}

TEST(Weather, HeavyRainOnlyWhenItPours)
{
    Weather w;
    w.force(Kind::Sunny, true);
    EXPECT_FLOAT_EQ(w.heavyRain(), 0.0f);
    w.force(Kind::Rain, true, true);
    EXPECT_FLOAT_EQ(w.heavyRain(), 1.0f);
    w.force(Kind::Rain, true, false);
    EXPECT_GT(w.heavyRain(), 0.5f);
    EXPECT_LT(w.heavyRain(), 1.0f);   // a plain rain runs off less than a storm
    w.force(Kind::Snow, true);
    EXPECT_FLOAT_EQ(w.heavyRain(), 0.0f);
}

TEST(Weather, SetSnowCoverLaysSnowAtOnce)
{
    Weather w;
    w.setSnowCover(1.0f);
    EXPECT_FLOAT_EQ(w.snowCover(), 1.0f);
    w.setSnowCover(3.0f);
    EXPECT_FLOAT_EQ(w.snowCover(), 1.0f);
}
