// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#pragma once

#include <algorithm>
#include <random>

namespace render {

// The weather goes round, at random: sun, clouds, wind, rain or snow, then
// the sky clears, the snow melts, and it starts again. Every value eases
// towards its target, so the changes are slow and smooth.
class Weather
{
public:
    enum class Kind { Sunny, Cloudy, Windy, Rain, Snow, Clearing };

    void update(float dt);
    void next();                     // skip to the next kind of weather
    void force(Kind k, bool instant, bool storm = false);  // this weather, at once if `instant`
    void setChanging(bool on) { changing_ = on; }
    bool changing() const { return changing_; }

    Kind kind() const { return kind_; }
    const char* name() const;
    static const char* kindName(Kind k, bool storm);
    // The forecast: what comes next (decided in advance, so it comes true),
    // and in how long (seconds; negative when the weather does not change).
    Kind nextKind() const { return nextKind_; }
    bool nextStorm() const { return nextStorm_; }
    float timeToChange() const { return changing_ ? std::max(0.0f, length_ - time_) : -1.0f; }
    bool storm() const { return storm_; }
    // Hail: now and then a summer thunderstorm turns to hail for a minute or
    // so (0..1, how hard it hails).
    float hail() const { return hail_; }
    // A hailstorm, at once if `instant`, that stays (screenshots).
    void forceHail(bool instant);
    // Snow lying on the ground at once (screenshots).
    void setSnowCover(float c) { snowCover_ = std::clamp(c, 0.0f, 1.0f); }

    // Lightning: true once per strike. flash() is the light of the strikes
    // (0..1, flickering).
    bool takeStrike()
    {
        const bool s = strikeEvent_;
        strikeEvent_ = false;
        return s;
    }
    float flash() const { return flash_; }

    float clouds() const { return clouds_; }        // 0 clear .. 1 overcast
    float rain() const { return rain_; }            // 0..1 falling rain
    float snow() const { return snow_; }            // 0..1 falling snow
    float snowCover() const { return snowCover_; }  // 0..1 snow on the ground
    float wet() const { return wet_; }              // 0..1 wet surfaces
    float windBias() const { return windBias_; }    // 0..1 extra wind
    float puddles() const { return puddles_; }      // 0..1 water in the hollows
    float rainbow() const { return rainbow_; }      // 0..1 after the rain
    // 0..1: rain heavy enough to run off the levels (a downpour or a storm).
    float heavyRain() const { return std::clamp((rain_ - 0.55f) / 0.35f, 0.0f, 1.0f) * (storm_ ? 1.0f : 0.8f); }
    // 0 spring, 1 summer, 2 autumn, 3 winter: snow in winter, never in summer.
    void setSeason(int s) { season_ = s; }

private:
    float random(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng_); }
    void enter(Kind k, bool followSeason = true);
    void targets(Kind k, float* clouds, float* rain, float* snow, float* wind) const;
    void decideNext();
    void planHail();
    Kind nextKind_ = Kind::Cloudy;
    bool nextStorm_ = false;

    Kind kind_ = Kind::Sunny;
    bool changing_ = true;
    float time_ = 0.0f;
    float length_ = 60.0f;
    float clouds_ = 0.12f;
    float rain_ = 0.0f;
    float snow_ = 0.0f;
    float snowCover_ = 0.0f;
    float wet_ = 0.0f;
    float windBias_ = 0.0f;
    bool storm_ = false;
    int season_ = 1;
    float puddles_ = 0.0f;
    float rainbow_ = 0.0f;
    float rainbowTimer_ = 0.0f;
    float strikeTimer_ = 4.0f;
    float sinceStrike_ = 100.0f;
    bool strikeEvent_ = false;
    float flash_ = 0.0f;
    std::mt19937 rng_{ 31u };
    // Hail during this storm: from hailStart_ for hailLength_ seconds.
    bool hailPlanned_ = false;
    float hailStart_ = 0.0f;
    float hailLength_ = 0.0f;
    float hail_ = 0.0f;
    std::mt19937 hailRng_{ 1717u };   // its own, so that hail does not shift the rest of the weather
};

} // namespace render
