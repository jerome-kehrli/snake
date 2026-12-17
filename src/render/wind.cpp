// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#include "render/wind.h"

#include <cmath>

namespace render {

namespace {

float smooth(float t) { return t * t * (3.0f - 2.0f * t); }

} // namespace

void Wind::enter(Phase p)
{
    phase_ = p;
    phaseTime_ = 0.0f;
    from_ = base_;   // from where it is now: no jump
    switch (p) {
    case Phase::Calm:
        // Never quite still: a light breeze between the gusts.
        phaseLength_ = random(3.0f, 8.0f);
        to_ = random(0.10f, 0.20f);
        break;
    case Phase::Rising:
        phaseLength_ = random(1.2f, 3.0f);
        to_ = random(0.55f, 1.0f);
        // A gust comes from roughly the same side as the previous one.
        targetAngle_ = angle_ + random(-1.0f, 1.0f);
        break;
    case Phase::Blowing:
        phaseLength_ = random(3.0f, 9.0f);
        to_ = base_;
        break;
    case Phase::Falling:
        phaseLength_ = random(1.5f, 3.5f);
        to_ = random(0.10f, 0.20f);
        break;
    }
}

void Wind::update(float dt)
{
    phaseTime_ += dt;
    if (phaseTime_ >= phaseLength_) {
        switch (phase_) {
        case Phase::Calm: enter(Phase::Rising); break;
        case Phase::Rising: enter(Phase::Blowing); break;
        case Phase::Blowing: enter(random(0.0f, 1.0f) < 0.3f ? Phase::Rising : Phase::Falling); break;
        case Phase::Falling: enter(Phase::Calm); break;
        }
    }

    const float t = smooth(glm::clamp(phaseTime_ / phaseLength_, 0.0f, 1.0f));
    base_ = from_ + (to_ - from_) * t;
    float base = base_;
    // Gusts are never steady.
    flutter_ += dt;
    // Flutter in every phase (it scales with the wind, so it fades with it):
    // switching it off when a gust ends made the strength jump.
    base *= 0.85f + 0.15f * std::sin(flutter_ * 2.3f) * std::sin(flutter_ * 0.71f + 1.0f);
    strength_ = glm::clamp(base * (1.0f + 0.6f * bias_) + 0.3f * bias_, 0.0f, 1.0f);

    angle_ += (targetAngle_ - angle_) * std::min(1.0f, dt * 0.4f);
    direction_ = glm::vec2(std::cos(angle_), std::sin(angle_));
    // The gust pattern travels with the wind: the waves can be followed.
    scroll_ += direction_ * (1.5f + 6.0f * strength_) * dt;
}

} // namespace render
