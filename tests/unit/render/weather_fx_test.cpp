// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

// The water and weather effects: waterfalls and ladder streams in heavy rain,
// hail, spindrift, growing frost, fog banks (the CPU side).

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <random>

#include "render/weather_fx.h"

using render::WeatherFx;

namespace {

constexpr float kDt = 1.0f / 30.0f;

snake::Board terraced(unsigned seed, bool ladders, int size = 18)
{
    snake::Board b;
    std::mt19937 rng(seed);
    b.makeTerraced(size, size, rng, ladders);
    return b;
}

snake::Board flat(int size = 18)
{
    snake::Board b;
    b.makeFlat(size, size, false);
    return b;
}

WeatherFx::Conditions summerDay()
{
    WeatherFx::Conditions c;
    c.season = glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
    c.hour = 15.0f;
    c.sunrise = 5.5f;
    c.daylight = 1.0f;
    c.sunElevation = 0.6f;
    return c;
}

void run(WeatherFx& fx, const WeatherFx::Conditions& c, float seconds)
{
    for (float t = 0.0f; t < seconds; t += kDt) fx.update(kDt, c);
}

float levelAt(const snake::Board& b, const glm::vec2& p)
{
    const int x = static_cast<int>(std::floor(p.x + 0.5f * static_cast<float>(b.width())));
    const int y = static_cast<int>(std::floor(p.y + 0.5f * static_cast<float>(b.height())));
    return static_cast<float>(b.level(std::clamp(x, 0, b.width() - 1), std::clamp(y, 0, b.height() - 1)));
}

} // namespace

// --- Water running off the levels ------------------------------------------------

TEST(WeatherFx, NoWaterfallsNorStreamsOnTheFlatBoard)
{
    WeatherFx fx;
    fx.setBoard(flat(), 0.34f, 0.34f);
    EXPECT_TRUE(fx.falls().empty());
    EXPECT_TRUE(fx.streams().empty());
    EXPECT_FALSE(fx.wallTops().empty());   // (the low wall around it, for the spindrift)
}

TEST(WeatherFx, AFewWaterfallsOnTheEdgesOfTheLevels)
{
    for (unsigned seed = 1; seed <= 12; ++seed) {
        const snake::Board b = terraced(seed, seed % 2 == 0);
        WeatherFx fx;
        fx.setBoard(b, 0.34f, 0.34f);
        ASSERT_GE(fx.falls().size(), 3u) << seed;
        ASSERT_LE(fx.falls().size(), 6u) << seed;
        for (const WeatherFx::Fall& f : fx.falls()) {
            // On the edge: the higher level behind the lip, the lower one in front of it.
            const glm::vec2 lip(f.top);
            EXPECT_FLOAT_EQ(levelAt(b, lip - f.out * 0.25f), f.top.z) << seed;
            EXPECT_FLOAT_EQ(levelAt(b, lip + f.out * 0.25f), f.top.z - f.drop) << seed;
            EXPECT_GE(f.drop, 1.0f);
            EXPECT_GT(f.width, 0.05f);
            EXPECT_LT(f.width, 0.35f);
            for (const WeatherFx::Fall& g : fx.falls())
                if (&g != &f) {
                    EXPECT_GE(glm::length(glm::vec2(g.top) - lip), 3.0f) << seed;
                }
        }
    }
}

TEST(WeatherFx, TheWaterfallsChangeWithTheBoard)
{
    WeatherFx a, b;
    a.setBoard(terraced(3, false), 0.34f, 0.34f);
    b.setBoard(terraced(4, false), 0.34f, 0.34f);
    ASSERT_FALSE(a.falls().empty());
    ASSERT_FALSE(b.falls().empty());
    EXPECT_NE(a.falls().front().top, b.falls().front().top);
}

TEST(WeatherFx, WaterRunsDownEveryLadder)
{
    const snake::Board b = terraced(7, true);
    ASSERT_FALSE(b.ladders().empty());
    WeatherFx fx;
    fx.setBoard(b, 0.34f, 0.34f);
    int behindRungs = 0;
    for (const WeatherFx::Stream& s : fx.streams()) {
        if (!s.rail) ++behindRungs;
        EXPECT_GT(s.top, s.bottom.z + 0.9f);
    }
    EXPECT_EQ(behindRungs, static_cast<int>(b.ladders().size()));
}

TEST(WeatherFx, NoWaterWithoutHeavyRain)
{
    WeatherFx fx;
    fx.setBoard(terraced(5, true), 0.34f, 0.34f);
    WeatherFx::Conditions c = summerDay();
    c.rain = 0.5f;   // a light rain does not run off
    run(fx, c, 30.0f);
    EXPECT_FLOAT_EQ(fx.flow(), 0.0f);
}

TEST(WeatherFx, WaterfallsStartOneAfterTheOtherAndDryUpAfterTheRain)
{
    WeatherFx fx;
    fx.setBoard(terraced(5, true), 0.34f, 0.34f);
    WeatherFx::Conditions c = summerDay();
    c.rain = 1.0f;
    // The rain gets heavier: some run before the others.
    bool someBeforeOthers = false;
    for (float t = 0.0f; t < 20.0f; t += kDt) {
        c.heavy = std::min(1.0f, t / 15.0f);
        fx.update(kDt, c);
        int running = 0;
        for (const WeatherFx::Fall& f : fx.falls()) running += f.flow > 0.2f ? 1 : 0;
        if (running > 0 && running < static_cast<int>(fx.falls().size())) someBeforeOthers = true;
    }
    EXPECT_TRUE(someBeforeOthers);
    run(fx, c, 10.0f);
    for (const WeatherFx::Fall& f : fx.falls()) EXPECT_GT(f.flow, 0.95f);
    for (const WeatherFx::Stream& s : fx.streams()) EXPECT_GT(s.flow, 0.95f);
    // After the rain, they dry up slowly.
    c.rain = 0.0f;
    c.heavy = 0.0f;
    run(fx, c, 5.0f);
    EXPECT_GT(fx.flow(), 0.5f);
    run(fx, c, 60.0f);
    EXPECT_FLOAT_EQ(fx.flow(), 0.0f);
}

// --- Hail ----------------------------------------------------------------------------

TEST(WeatherFx, HailFallsBouncesLiesAndMelts)
{
    WeatherFx fx;
    const snake::Board b = flat();
    fx.setBoard(b, 0.34f, 0.34f);
    WeatherFx::Conditions c = summerDay();
    c.hail = 1.0f;
    c.rain = 0.6f;
    bool bounced = false, lying = false;
    for (float t = 0.0f; t < 4.0f; t += kDt) {
        fx.update(kDt, c);
        for (const WeatherFx::Pellet& p : fx.pellets()) {
            if (!p.lying && p.bounces > 0 && p.vel.z > 0.0f) bounced = true;
            if (p.lying) {
                lying = true;
                EXPECT_GE(p.pos.z, 0.0f);
                EXPECT_LT(p.pos.z, 0.5f);
            }
        }
    }
    EXPECT_GT(fx.pellets().size(), 200u);
    EXPECT_TRUE(bounced);
    EXPECT_TRUE(lying);
    // It stops: what lies melts away.
    c.hail = 0.0f;
    run(fx, c, 8.0f);
    EXPECT_TRUE(fx.pellets().empty());
}

TEST(WeatherFx, NoHailNoPellets)
{
    WeatherFx fx;
    fx.setBoard(flat(), 0.34f, 0.34f);
    WeatherFx::Conditions c = summerDay();
    c.rain = 1.0f;
    run(fx, c, 5.0f);
    EXPECT_TRUE(fx.pellets().empty());
}

TEST(WeatherFx, HailBouncesOffTheSnake)
{
    WeatherFx fx;
    fx.setBoard(flat(12), 0.34f, 0.34f);
    const WeatherFx::Obstacle body{ glm::vec3(0.0f, 0.0f, 2.1f), 2.0f };
    fx.setObstacles({ body });
    WeatherFx::Conditions c = summerDay();
    c.hail = 1.0f;
    int onTop = 0;
    for (float t = 0.0f; t < 3.0f; t += kDt) {
        fx.update(kDt, c);
        for (const WeatherFx::Pellet& p : fx.pellets()) {
            // Never inside the body.
            ASSERT_GE(glm::length(p.pos - body.centre), body.radius - 1e-3f);
            if (p.bounces > 0 && glm::length(glm::vec2(p.pos)) < 1.5f && p.pos.z > 3.0f) ++onTop;
        }
    }
    EXPECT_GT(onTop, 0);   // bounced up off its back
}

TEST(WeatherFx, HailBouncesOnTheLevelsAndOffTheWalls)
{
    const snake::Board b = terraced(9, false);
    WeatherFx fx;
    fx.setBoard(b, 0.34f, 0.34f);
    WeatherFx::Conditions c = summerDay();
    c.hail = 1.0f;
    const float hw = 0.5f * static_cast<float>(b.width());
    for (float t = 0.0f; t < 4.0f; t += kDt) {
        fx.update(kDt, c);
        for (const WeatherFx::Pellet& p : fx.pellets()) {
            if (std::fabs(p.pos.x) > hw - 0.05f || std::fabs(p.pos.y) > hw - 0.05f) continue;
            // Never inside the rock: on or above the ground of its cell.
            const glm::vec2 xy(p.pos);
            const float frac = std::fabs(xy.x + hw - std::round(xy.x + hw)) + std::fabs(xy.y + hw - std::round(xy.y + hw));
            if (frac < 0.02f) continue;   // (exactly on an edge between two cells)
            ASSERT_GE(p.pos.z, levelAt(b, xy) - 1e-3f);
            if (p.lying) {
                EXPECT_NEAR(p.pos.z, levelAt(b, xy), 0.01f);
            }
        }
    }
}

// --- Spindrift -------------------------------------------------------------------

TEST(WeatherFx, SpindriftOnlyInWinterGustsWithSnowLying)
{
    auto motesAfter = [](const WeatherFx::Conditions& c) {
        WeatherFx fx;
        fx.setBoard(terraced(2, false), 0.34f, 0.34f);
        run(fx, c, 3.0f);
        return fx.motes().size();
    };
    WeatherFx::Conditions c;
    c.season = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
    c.snowCover = 1.0f;
    c.wind = 0.9f;
    c.windDir = glm::vec2(1.0f, 0.0f);
    EXPECT_GT(motesAfter(c), 100u);
    WeatherFx::Conditions calm = c;
    calm.wind = 0.2f;
    EXPECT_EQ(motesAfter(calm), 0u);
    WeatherFx::Conditions bare = c;
    bare.snowCover = 0.0f;
    EXPECT_EQ(motesAfter(bare), 0u);
    WeatherFx::Conditions summer = c;
    summer.season = glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
    EXPECT_EQ(motesAfter(summer), 0u);
}

TEST(WeatherFx, SpindriftStreamsAwayWithTheWindFromTheWallTops)
{
    WeatherFx fx;
    fx.setBoard(terraced(2, false), 0.34f, 0.34f);
    WeatherFx::Conditions c;
    c.season = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
    c.snowCover = 1.0f;
    c.wind = 1.0f;
    c.windDir = glm::normalize(glm::vec2(0.0f, -1.0f));
    run(fx, c, 2.0f);
    ASSERT_FALSE(fx.motes().empty());
    float along = 0.0f;
    for (const WeatherFx::Mote& m : fx.motes()) along += glm::dot(glm::vec2(m.vel), c.windDir);
    EXPECT_GT(along / static_cast<float>(fx.motes().size()), 1.0f);
    // The youngest ones are still close to a wall top.
    for (const WeatherFx::Mote& m : fx.motes()) {
        if (m.maxLife - m.life > 0.05f) continue;
        float best = 1e9f;
        for (const glm::vec4& w : fx.wallTops()) best = std::min(best, glm::length(glm::vec3(w) - m.pos));
        EXPECT_LT(best, 0.6f);
    }
}

// --- Frost ---------------------------------------------------------------------------

namespace {

WeatherFx::Conditions winterNight()
{
    WeatherFx::Conditions c;
    c.season = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
    c.hour = 2.0f;
    c.sunrise = 8.0f;
    c.daylight = 0.0f;
    c.sunElevation = -0.4f;
    c.clouds = 0.1f;
    return c;
}

} // namespace

TEST(WeatherFx, FrostGrowsOverMinutesOnColdClearNights)
{
    WeatherFx fx;
    fx.setBoard(flat(), 0.34f, 0.34f);
    const WeatherFx::Conditions c = winterNight();
    run(fx, c, 30.0f);
    EXPECT_GT(fx.frost(), 0.1f);
    EXPECT_LT(fx.frost(), 0.4f);   // progressively
    run(fx, c, 200.0f);
    EXPECT_FLOAT_EQ(fx.frost(), 1.0f);
}

TEST(WeatherFx, NoFrostUnderCloudsNorInSummer)
{
    WeatherFx::Conditions cloudy = winterNight();
    cloudy.clouds = 0.9f;
    WeatherFx a;
    a.setBoard(flat(), 0.34f, 0.34f);
    run(a, cloudy, 120.0f);
    EXPECT_FLOAT_EQ(a.frost(), 0.0f);
    WeatherFx::Conditions summer = winterNight();
    summer.season = glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
    WeatherFx b;
    b.setBoard(flat(), 0.34f, 0.34f);
    run(b, summer, 120.0f);
    EXPECT_FLOAT_EQ(b.frost(), 0.0f);
}

TEST(WeatherFx, FrostMeltsAfterSunrise)
{
    WeatherFx fx;
    fx.setBoard(flat(), 0.34f, 0.34f);
    fx.forceFrost();
    WeatherFx::Conditions c = winterNight();
    c.hour = 9.0f;
    c.daylight = 0.8f;
    c.sunElevation = 0.15f;
    run(fx, c, 10.0f);
    EXPECT_GT(fx.frost(), 0.5f);   // not at once
    EXPECT_LT(fx.frost(), 1.0f);
    run(fx, c, 120.0f);
    EXPECT_FLOAT_EQ(fx.frost(), 0.0f);
}

TEST(WeatherFx, SomeSpringAndAutumnNightsFreezeAllWinterOnesNoSummerOnes)
{
    auto frostyNights = [](const glm::vec4& season) {
        WeatherFx fx;
        fx.setBoard(flat(), 0.34f, 0.34f);
        WeatherFx::Conditions c;
        c.season = season;
        int frosty = 0;
        for (int day = 0; day < 100; ++day) {
            c.hour = 11.0f;
            fx.update(kDt, c);
            c.hour = 13.0f;   // noon: tonight is decided
            fx.update(kDt, c);
            frosty += fx.frostyNight() ? 1 : 0;
        }
        return frosty;
    };
    EXPECT_EQ(frostyNights(glm::vec4(0.0f, 0.0f, 0.0f, 1.0f)), 100);
    EXPECT_EQ(frostyNights(glm::vec4(0.0f, 1.0f, 0.0f, 0.0f)), 0);
    for (const glm::vec4& s : { glm::vec4(1.0f, 0.0f, 0.0f, 0.0f), glm::vec4(0.0f, 0.0f, 1.0f, 0.0f) }) {
        const int n = frostyNights(s);
        EXPECT_GT(n, 25);
        EXPECT_LT(n, 75);
    }
}

// --- Fog banks -------------------------------------------------------------------------

namespace {

// A whole day, hour by hour: the most fog seen in the morning and in the afternoon.
void day(WeatherFx& fx, WeatherFx::Conditions c, float* morning, float* afternoon)
{
    *morning = 0.0f;
    *afternoon = 0.0f;
    for (float h = 0.0f; h < 24.0f; h += 0.02f) {
        c.hour = h;
        c.sunElevation = std::sin((h - c.sunrise) / 14.0f * 3.14159f) * 0.8f;
        c.daylight = c.sunElevation > 0.0f ? 1.0f : 0.0f;
        for (int i = 0; i < 15; ++i) fx.update(kDt, c);   // (half a second per step)
        if (h > c.sunrise - 1.0f && h < c.sunrise + 3.0f) *morning = std::max(*morning, fx.fog());
        if (h > c.sunrise + 6.0f && h < 20.0f) *afternoon = std::max(*afternoon, fx.fog());
    }
}

} // namespace

TEST(WeatherFx, FogBanksOnSomeMorningsMoreInAutumn)
{
    auto foggyMornings = [](const glm::vec4& season) {
        WeatherFx fx;
        fx.setBoard(flat(), 0.34f, 0.34f);
        WeatherFx::Conditions c;
        c.season = season;
        c.sunrise = 6.5f;
        c.wind = 0.15f;
        int n = 0;
        for (int d = 0; d < 30; ++d) {
            float morning, afternoon;
            day(fx, c, &morning, &afternoon);
            EXPECT_LT(afternoon, 0.02f);   // gone by the afternoon
            n += morning > 0.5f ? 1 : 0;
        }
        return n;
    };
    const int autumn = foggyMornings(glm::vec4(0.0f, 0.0f, 1.0f, 0.0f));
    const int summer = foggyMornings(glm::vec4(0.0f, 1.0f, 0.0f, 0.0f));
    EXPECT_GT(autumn, 8);
    EXPECT_LT(autumn, 30);   // not every morning
    EXPECT_LT(summer, autumn);
}

TEST(WeatherFx, NoFogBanksInTheRain)
{
    WeatherFx fx;
    fx.setBoard(flat(), 0.34f, 0.34f);
    WeatherFx::Conditions c;
    c.season = glm::vec4(0.0f, 0.0f, 1.0f, 0.0f);
    c.rain = 1.0f;
    for (int d = 0; d < 10; ++d) {
        float morning, afternoon;
        day(fx, c, &morning, &afternoon);
        EXPECT_LT(morning, 0.01f);
    }
}

TEST(WeatherFx, FogBanksRollInWithTheWindAndLiftAsTheSunClimbs)
{
    WeatherFx fx;
    fx.setBoard(flat(), 0.34f, 0.34f);
    fx.forceFog();
    WeatherFx::Conditions c;
    c.season = glm::vec4(0.0f, 0.0f, 1.0f, 0.0f);
    c.sunrise = 6.5f;
    c.hour = 6.5f;
    c.windDir = glm::vec2(0.0f, 1.0f);
    c.wind = 0.2f;
    run(fx, c, 20.0f);   // (the drift turns slowly to the wind)
    const float front = fx.fogFront();
    const glm::vec2 drift = fx.fogDrift();
    const glm::vec2 layerAtDawn = fx.fogLayer();
    const float thickAtDawn = fx.fogDensity();
    run(fx, c, 5.0f);
    EXPECT_GT(fx.fogFront(), front);                              // coming in
    EXPECT_GT(glm::dot(fx.fogDrift() - drift, c.windDir), 0.0f);  // with the wind
    EXPECT_GT(fx.fogDir().y, 0.5f);
    c.hour = 9.5f;
    run(fx, c, 1.0f);
    EXPECT_GT(fx.fogLayer().x, layerAtDawn.x);   // lifted
    EXPECT_LT(fx.fogDensity(), thickAtDawn);     // thinner
}

// --- The patterns baked into textures --------------------------------------------------

TEST(WeatherFx, FogBankPatternTilesAndHasBanksAndGaps)
{
    const int n = 128;
    const std::vector<unsigned char> p = WeatherFx::fogBankPattern(n);
    ASSERT_EQ(p.size(), static_cast<size_t>(n * n));
    int banks = 0, gaps = 0;
    for (unsigned char v : p) {
        banks += v > 0.62f * 255.0f ? 1 : 0;
        gaps += v < 0.47f * 255.0f ? 1 : 0;
    }
    EXPECT_GT(banks, n * n / 10);
    EXPECT_GT(gaps, n * n / 10);
    // It wraps: the last column runs on into the first (no seam).
    for (int y = 0; y < n; ++y) {
        EXPECT_LT(std::abs(p[static_cast<size_t>(y * n)] - p[static_cast<size_t>(y * n + n - 1)]), 24) << y;
        EXPECT_LT(std::abs(p[static_cast<size_t>(y)] - p[static_cast<size_t>((n - 1) * n + y)]), 24) << y;
    }
}

TEST(WeatherFx, FrostPatternIsThinCrystalsThatSpreadAsItGrows)
{
    const int n = 256;
    const std::vector<unsigned char> p = WeatherFx::frostPattern(n);
    ASSERT_EQ(p.size(), static_cast<size_t>(n * n * 4));
    int lines = 0, early = 0, late = 0;
    for (size_t i = 0; i < p.size(); i += 4) {
        if (p[i + 1] < 128) continue;
        ++lines;
        if (p[i] < 128) ++early;
        else ++late;
    }
    // Lines, not a white sheet.
    EXPECT_GT(lines, n * n / 30);
    EXPECT_LT(lines, n * n / 2);
    // Some show early (near the seeds), the rest later.
    EXPECT_GT(early, lines / 10);
    EXPECT_GT(late, lines / 10);
    EXPECT_EQ(WeatherFx::frostPattern(n), p);
}

TEST(WeatherFx, IsDeterministic)
{
    WeatherFx a, b;
    const snake::Board board = terraced(4, true);
    a.setBoard(board, 0.34f, 0.34f);
    b.setBoard(board, 0.34f, 0.34f);
    WeatherFx::Conditions c = summerDay();
    c.hail = 1.0f;
    c.heavy = 1.0f;
    c.rain = 1.0f;
    run(a, c, 3.0f);
    run(b, c, 3.0f);
    ASSERT_EQ(a.pellets().size(), b.pellets().size());
    for (size_t i = 0; i < a.pellets().size(); ++i) EXPECT_EQ(a.pellets()[i].pos, b.pellets()[i].pos);
}

// A new board (the 3D map changes every game): nothing of the old one stays,
// neither the hail lying on its levels nor anything in the air above it.
TEST(WeatherFx, ANewBoardTakesAwayWhatLayOnTheOldOne)
{
    WeatherFx fx;
    const snake::Board b = flat();
    fx.setBoard(b, 0.34f, 0.34f);
    WeatherFx::Conditions c = summerDay();
    c.hail = 1.0f;
    c.rain = 0.6f;
    run(fx, c, 3.0f);
    bool lying = false, falling = false;
    for (const WeatherFx::Pellet& p : fx.pellets()) (p.lying ? lying : falling) = true;
    ASSERT_TRUE(lying);
    ASSERT_TRUE(falling);
    fx.setBoard(b, 0.34f, 0.34f);
    EXPECT_TRUE(fx.pellets().empty());
    EXPECT_TRUE(fx.motes().empty());
}
