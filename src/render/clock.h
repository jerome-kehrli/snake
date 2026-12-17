// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#pragma once

#include <cmath>

#include <glm/glm.hpp>

namespace render {

// Time of day and season. A whole day lasts about 8 minutes (the night is
// shorter than the day), a season a day and a half (about 12 minutes: from
// spring to winter in a little over half an hour).
class Clock
{
public:
    enum Season { Spring, Summer, Autumn, Winter };

    void update(float dt);

    void setDayCycle(bool on) { dayCycle_ = on; }
    bool dayCycle() const { return dayCycle_; }
    void setSeasonCycle(bool on) { seasonCycle_ = on; }
    bool seasonCycle() const { return seasonCycle_; }
    void skipHours(float h);
    void setHour(float h) { hour_ = h; }
    void setSeason(Season s) { season_ = static_cast<float>(s) + 0.5f; }
    void nextSeason();

    float hour() const { return hour_; }                // 0..24
    Season season() const { return static_cast<Season>(static_cast<int>(season_) % 4); }
    const char* seasonName() const;
    // Weights of spring, summer, autumn, winter (they blend at the changes).
    glm::vec4 seasonWeights() const;

    glm::vec3 sunDirection() const;    // towards the sun (below the horizon at night)
    glm::vec3 moonDirection() const;
    float daylight() const;            // 0 night .. 1 day
    float sunElevation() const { return sunDirection().z; }
    // Sunrise and sunset, in hours: long days in summer, short in winter.
    float sunrise() const;
    // Days gone by (with the fraction of today), and the phase of the moon
    // (0 new, 0.5 full): a cycle every 8 days.
    static constexpr float kSeasonDays = 1.5f;   // days in a season
    float days() const { return season_ * kSeasonDays + hour_ / 24.0f; }
    float moonPhase() const { const float p = days() / 8.0f; return p - std::floor(p); }
    float sunset() const;

private:
    bool dayCycle_ = true;
    bool seasonCycle_ = true;
    float hour_ = 10.0f;
    float season_ = 1.5f;              // 0..4, middle of summer
};

} // namespace render
