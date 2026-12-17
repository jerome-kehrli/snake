// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#include "render/clock.h"

#include <algorithm>
#include <cmath>

namespace render {

namespace {
constexpr float kPi = 3.14159265358979f;
// Real seconds per game hour: slower by day, faster by night.
constexpr float kDayHour = 25.0f;
constexpr float kNightHour = 12.0f;
constexpr float kSeasonDays = Clock::kSeasonDays;

float smooth(float e0, float e1, float x)
{
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
}

void Clock::update(float dt)
{
    if (dayCycle_) {
        const bool day = hour_ >= sunrise() && hour_ < sunset();
        const float hours = dt / (day ? kDayHour : kNightHour);
        hour_ += hours;
        if (hour_ >= 24.0f) hour_ -= 24.0f;
        if (seasonCycle_) season_ += hours / (24.0f * kSeasonDays);
    } else if (seasonCycle_) {
        season_ += dt / (kDayHour * 24.0f * kSeasonDays);
    }
    if (season_ >= 4.0f) season_ -= 4.0f;
}

void Clock::skipHours(float h)
{
    hour_ = std::fmod(hour_ + h, 24.0f);
}

void Clock::nextSeason()
{
    season_ = std::floor(season_) + 1.5f;
    if (season_ >= 4.0f) season_ -= 4.0f;
}

const char* Clock::seasonName() const
{
    switch (season()) {
    case Spring: return "Spring";
    case Summer: return "Summer";
    case Autumn: return "Autumn";
    default: return "Winter";
    }
}

glm::vec4 Clock::seasonWeights() const
{
    // Each season fully itself in its middle, blending over the last fifth.
    glm::vec4 w(0.0f);
    const int s = static_cast<int>(season_) % 4;
    const float f = season_ - std::floor(season_);
    const float blend = smooth(0.8f, 1.0f, f);
    w[s] = 1.0f - blend;
    w[(s + 1) % 4] += blend;
    return w;
}

float Clock::sunrise() const
{
    const glm::vec4 w = seasonWeights();
    return 6.5f * w.x + 5.5f * w.y + 7.0f * w.z + 8.0f * w.w;
}

float Clock::sunset() const
{
    const glm::vec4 w = seasonWeights();
    return 19.5f * w.x + 21.0f * w.y + 18.5f * w.z + 17.0f * w.w;
}

glm::vec3 Clock::sunDirection() const
{
    // Rises in the east (+x), highest in the south, sets in the west; the
    // days are long and the sun high in summer, short and low in winter.
    const float rise = sunrise();
    const float set = sunset();
    float a;
    if (hour_ >= rise && hour_ < set) {
        a = (hour_ - rise) / (set - rise) * kPi;
    } else {
        const float night = 24.0f - (set - rise);
        const float since = hour_ >= set ? hour_ - set : hour_ + 24.0f - set;
        a = kPi + since / night * kPi;
    }
    const glm::vec4 w = seasonWeights();
    const float maxElevation = glm::radians(48.0f * w.x + 62.0f * w.y + 42.0f * w.z + 30.0f * w.w);
    return glm::normalize(glm::vec3(std::cos(a), -std::sin(a) * std::cos(maxElevation), std::sin(a) * std::sin(maxElevation)));
}

glm::vec3 Clock::moonDirection() const
{
    const glm::vec3 s = sunDirection();
    return glm::normalize(glm::vec3(-s.x * 0.8f, -s.y * 0.8f + 0.25f, std::max(-s.z, 0.0f) + 0.25f));
}

float Clock::daylight() const
{
    return smooth(-0.12f, 0.12f, sunElevation());
}

} // namespace render
