// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#include "render/weather.h"

#include <algorithm>
#include <cmath>

namespace render {

const char* Weather::name() const { return hail_ > 0.3f ? "Hailstorm" : kindName(kind_, storm_); }

const char* Weather::kindName(Kind k, bool storm)
{
    switch (k) {
    case Kind::Sunny: return "Sunny";
    case Kind::Cloudy: return "Cloudy";
    case Kind::Windy: return "Windy";
    case Kind::Rain: return storm ? "Thunderstorm" : "Rain";
    case Kind::Snow: return "Snow";
    default: return "Clearing up";
    }
}

void Weather::targets(Kind k, float* clouds, float* rain, float* snow, float* wind) const
{
    *clouds = 0.12f;
    *rain = 0.0f;
    *snow = 0.0f;
    *wind = 0.0f;
    switch (k) {
    case Kind::Sunny: *clouds = 0.12f; break;
    case Kind::Cloudy: *clouds = 0.62f; break;
    case Kind::Windy: *clouds = 0.68f; *wind = 0.6f; break;
    case Kind::Rain: *clouds = 0.97f; *rain = 1.0f; *wind = storm_ ? 0.55f : 0.3f; break;
    case Kind::Snow: *clouds = 0.9f; *snow = 1.0f; *wind = 0.1f; break;
    case Kind::Clearing: *clouds = 0.35f; break;
    }
}

void Weather::enter(Kind k, bool followSeason)
{
    // In winter the rain comes down as snow; in summer it never snows.
    if (followSeason && k == Kind::Rain && season_ == 3 && random(0.0f, 1.0f) < 0.7f) k = Kind::Snow;
    if (followSeason && k == Kind::Snow && season_ == 1) k = Kind::Rain;
    if (k == Kind::Clearing && kind_ == Kind::Rain) rainbowTimer_ = random(35.0f, 55.0f);
    kind_ = k;
    time_ = 0.0f;
    if (k == Kind::Rain) storm_ = random(0.0f, 1.0f) < 0.6f;
    strikeTimer_ = random(3.0f, 8.0f);
    switch (k) {
    case Kind::Sunny: length_ = random(45.0f, 90.0f); break;
    case Kind::Cloudy: length_ = random(30.0f, 60.0f); break;
    case Kind::Windy: length_ = random(25.0f, 45.0f); break;
    case Kind::Rain: length_ = random(35.0f, 60.0f); break;
    case Kind::Snow: length_ = random(45.0f, 75.0f); break;
    case Kind::Clearing: length_ = random(30.0f, 45.0f); break;
    }
    planHail();
    decideNext();
}

void Weather::planHail()
{
    // Rarely, a summer thunderstorm turns to hail for a minute or so, once
    // it pours; the storm lasts long enough for it.
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    const float roll = u(hailRng_);
    hailPlanned_ = false;
    if (kind_ != Kind::Rain || !storm_ || season_ != 1) return;
    hailPlanned_ = roll < 0.3f;
    hailStart_ = 12.0f + 10.0f * u(hailRng_);
    hailLength_ = 45.0f + 30.0f * u(hailRng_);
    if (hailPlanned_) length_ = std::max(length_, hailStart_ + hailLength_ + 12.0f);
}

void Weather::forceHail(bool instant)
{
    force(Kind::Rain, instant, true);
    hailPlanned_ = true;
    hailStart_ = 0.0f;
    hailLength_ = 1e9f;
    if (instant) hail_ = 1.0f;
}

void Weather::decideNext()
{
    const float r = random(0.0f, 1.0f);
    Kind k = Kind::Sunny;
    switch (kind_) {
    case Kind::Sunny: k = Kind::Cloudy; break;
    case Kind::Cloudy: k = r < 0.25f ? Kind::Sunny : (r < 0.7f ? Kind::Windy : Kind::Rain); break;
    case Kind::Windy: k = r < 0.55f ? Kind::Rain : (r < 0.85f ? Kind::Snow : Kind::Clearing); break;
    case Kind::Rain: {
        const float snowChance = season_ == 3 ? 0.75f : (season_ == 2 ? 0.3f : (season_ == 0 ? 0.15f : 0.0f));
        k = r < snowChance ? Kind::Snow : Kind::Clearing;
        break;
    }
    case Kind::Snow: k = Kind::Clearing; break;
    case Kind::Clearing: k = Kind::Sunny; break;
    }
    // In winter the rain comes down as snow; in summer it never snows.
    if (k == Kind::Rain && season_ == 3 && random(0.0f, 1.0f) < 0.7f) k = Kind::Snow;
    if (k == Kind::Snow && season_ == 1) k = Kind::Rain;
    nextKind_ = k;
    nextStorm_ = k == Kind::Rain && random(0.0f, 1.0f) < 0.6f;
}

void Weather::next()
{
    // What the forecast said (the season may have turned meanwhile).
    Kind k = nextKind_;
    if (k == Kind::Snow && season_ == 1) k = Kind::Rain;
    const bool storm = nextStorm_;
    enter(k, false);
    if (k == Kind::Rain && storm_ != storm) {
        storm_ = storm;
        planHail();
    }
}

void Weather::force(Kind k, bool instant, bool storm)
{
    enter(k, false);
    hailPlanned_ = false;
    hail_ = 0.0f;
    if (k == Kind::Rain) storm_ = storm;
    changing_ = false;
    if (!instant) return;
    targets(k, &clouds_, &rain_, &snow_, &windBias_);
    snowCover_ = k == Kind::Snow ? 1.0f : 0.0f;
    wet_ = k == Kind::Rain ? 1.0f : 0.0f;
    puddles_ = k == Kind::Rain ? 1.0f : 0.0f;
    if (k == Kind::Clearing) {
        // Just after the rain: wet, with a rainbow.
        rainbowTimer_ = 60.0f;
        rainbow_ = 1.0f;
        wet_ = 0.8f;
        puddles_ = 0.8f;
    }
}

void Weather::update(float dt)
{
    time_ += dt;
    if (changing_ && time_ >= length_) next();

    float clouds, rain, snow, wind;
    targets(kind_, &clouds, &rain, &snow, &wind);
    // Clouds come slowly; rain and snow start once the sky is grey enough.
    const float k = std::min(1.0f, dt / 9.0f);
    clouds_ += (clouds - clouds_) * k;
    windBias_ += (wind - windBias_) * k;
    const float ready = std::clamp((clouds_ - 0.7f) / 0.2f, 0.0f, 1.0f);
    rain_ += (rain * ready - rain_) * std::min(1.0f, dt / 5.0f);
    snow_ += (snow * ready - snow_) * std::min(1.0f, dt / 5.0f);

    // Snow piles up while it falls, and melts afterwards (faster in the sun
    // and in the rain).
    if (snow_ > 0.05f) {
        snowCover_ = std::min(1.0f, snowCover_ + dt * snow_ / 30.0f);
    } else {
        const float melt = (0.4f + 1.2f * (1.0f - clouds_) + 2.0f * rain_) / 40.0f;
        const float before = snowCover_;
        snowCover_ = std::max(0.0f, snowCover_ - dt * melt);
        // Melting snow leaves the ground wet.
        if (before > snowCover_) wet_ = std::max(wet_, std::min(1.0f, snowCover_ * 1.5f + 0.3f));
    }

    // Hail, while the storm pours (it comes and goes quickly).
    {
        const bool hailing = hailPlanned_ && kind_ == Kind::Rain && storm_ && rain_ > 0.5f && time_ >= hailStart_
                             && time_ < hailStart_ + hailLength_;
        hail_ += ((hailing ? 1.0f : 0.0f) - hail_) * std::min(1.0f, dt / 2.5f);
        if (hail_ < 1e-3f) hail_ = 0.0f;
    }

    // Thunderstorm: lightning now and then, while it pours.
    sinceStrike_ += dt;
    if (kind_ == Kind::Rain && storm_ && rain_ > 0.6f) {
        strikeTimer_ -= dt;
        if (strikeTimer_ <= 0.0f) {
            strikeTimer_ = random(5.0f, 15.0f);
            sinceStrike_ = 0.0f;
            strikeEvent_ = true;
        }
    }
    // A strike flickers: a flash, a short dark gap, a second flash, fading.
    {
        const float t = sinceStrike_;
        flash_ = t < 0.07f ? 1.0f : t < 0.14f ? 0.25f : t < 0.22f ? 0.85f : std::exp(-(t - 0.22f) * 9.0f) * 0.6f;
        if (t > 1.0f) flash_ = 0.0f;
    }

    // Puddles fill in the rain and dry slowly; a rainbow after the rain,
    // once the sun is back.
    if (rain_ > 0.05f) puddles_ = std::min(1.0f, puddles_ + dt * rain_ / 30.0f);
    else puddles_ = std::max(0.0f, puddles_ - dt * (0.4f + (1.0f - clouds_)) / 120.0f);
    rainbowTimer_ = std::max(0.0f, rainbowTimer_ - dt);
    const float rainbowTarget = rainbowTimer_ > 0.0f && clouds_ < 0.6f && rain_ < 0.1f ? 1.0f : 0.0f;
    rainbow_ += (rainbowTarget - rainbow_) * std::min(1.0f, dt / 4.0f);

    // Rain wets everything quickly; it dries slowly, faster in the sun.
    if (rain_ > 0.05f) wet_ = std::min(1.0f, wet_ + dt * rain_ / 8.0f);
    else wet_ = std::max(0.0f, wet_ - dt * (0.3f + (1.0f - clouds_)) / 45.0f);
}

} // namespace render
