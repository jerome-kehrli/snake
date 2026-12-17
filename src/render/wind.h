// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#pragma once

#include <random>

#include <glm/glm.hpp>

namespace render {

// The wind: calm periods and gusts, at random. It bends the grass, carries
// the pollen and the clouds, and drives the wind sound.
class Wind
{
public:
    void update(float dt);
    // Stormy weather: stronger, more frequent gusts (0..1).
    void setBias(float b) { bias_ = b; }
    // A gust starts now (screenshots).
    void gust() { enter(Phase::Rising); }

    float strength() const { return strength_; }        // 0 (calm) .. 1 (strong gust)
    glm::vec2 direction() const { return direction_; }  // unit, horizontal
    // Distance travelled by the gust pattern: grass waves move with it.
    glm::vec2 scroll() const { return scroll_; }

private:
    enum class Phase { Calm, Rising, Blowing, Falling };

    float random(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng_); }
    void enter(Phase p);

    Phase phase_ = Phase::Calm;
    float phaseTime_ = 0.0f;
    float phaseLength_ = 3.0f;
    float from_ = 0.15f;
    float to_ = 0.15f;
    float strength_ = 0.15f;
    float base_ = 0.15f;      // the strength of the phases, before flutter and bias
    float angle_ = 0.6f;
    float targetAngle_ = 0.6f;
    float flutter_ = 0.0f;
    float bias_ = 0.0f;
    glm::vec2 direction_{ 0.8253356f, 0.5646425f };   // the direction of angle_ (no jump at the start)
    glm::vec2 scroll_{ 0.0f };
    std::mt19937 rng_{ 1999u };
};

} // namespace render
