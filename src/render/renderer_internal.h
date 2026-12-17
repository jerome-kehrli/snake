// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#pragma once

// Helpers shared by the parts of the renderer (renderer*.cpp).

#include <algorithm>
#include <cmath>

#include <glm/glm.hpp>

#include "game/game.h"

namespace render {

namespace {


constexpr float kPi = 3.14159265358979f;
// The low walls around the board: as thick as they are high.
constexpr float kWallHeight = 0.34f;
constexpr float kWallThickness = kWallHeight;

// Lighting setup: warm afternoon sun, cool sky.
const glm::vec3 kSunDir = glm::normalize(glm::vec3(0.55f, -0.62f, 0.62f));
const glm::vec3 kSunColor = glm::vec3(1.0f, 0.92f, 0.80f) * 2.35f;
const glm::vec3 kFillDir = glm::normalize(glm::vec3(-0.6f, 0.5f, 0.35f));
const glm::vec3 kFillColor = glm::vec3(0.22f, 0.30f, 0.45f);
const glm::vec3 kSkyColor = glm::vec3(0.42f, 0.53f, 0.72f) * 0.8f;
const glm::vec3 kGroundColor = glm::vec3(0.24f, 0.30f, 0.14f) * 0.6f;
const glm::vec3 kFogColor = glm::vec3(0.66f, 0.77f, 0.90f);
const glm::vec3 kZenithColor = glm::vec3(0.16f, 0.33f, 0.70f);

const glm::vec3 kTongueColor(0.70f, 0.10f, 0.20f);

inline float smoothstep(float e0, float e1, float x)
{
    float t = glm::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline float easeOutBack(float t)
{
    const float c1 = 1.70158f;
    const float c3 = c1 + 1.0f;
    const float u = t - 1.0f;
    return 1.0f + c3 * u * u * u + c1 * u * u;
}

inline glm::mat3 normalMatrix(const glm::mat4& m) { return glm::mat3(glm::transpose(glm::inverse(m))); }

// Mice and frogs come out of a hole in the ground and go back into one:
// how far under the ground they are, and how open the hole is (0..1).
inline float burrow(const snake::Bonus& b, float* open)
{
    float t;
    bool coming;
    if (b.age < snake::kBurrowTime) {
        t = b.age / snake::kBurrowTime;
        coming = true;
    } else if (b.timeLeft() < snake::kBurrowTime) {
        t = 1.0f - std::max(0.0f, b.timeLeft()) / snake::kBurrowTime;
        coming = false;
    } else {
        *open = 0.0f;
        return 0.0f;
    }
    *open = smoothstep(0.0f, 0.22f, t) * (1.0f - smoothstep(0.78f, 1.0f, t));
    const float up = coming ? smoothstep(0.25f, 0.75f, t) : 1.0f - smoothstep(0.25f, 0.75f, t);
    return -0.34f * (1.0f - up);
}

// Head local frame: +x forward, +z up, origin at the neck joint.
const glm::vec3 kEyeLocal(0.17f, 0.168f, 0.08f);
const float kEyeRadius = 0.058f;
const glm::vec3 kSnoutLocal(0.42f, 0.0f, -0.035f);

// Can anything of this box show through viewProj? False only when the whole
// box is beyond one side of the view (so that skipping it changes nothing).
inline bool boxVisible(const glm::mat4& viewProj, const glm::vec3& lo, const glm::vec3& hi)
{
    int outside[6] = { 0, 0, 0, 0, 0, 0 };
    for (int c = 0; c < 8; ++c) {
        const glm::vec4 p = viewProj * glm::vec4((c & 1) ? hi.x : lo.x, (c & 2) ? hi.y : lo.y, (c & 4) ? hi.z : lo.z, 1.0f);
        if (p.x < -p.w) ++outside[0];
        if (p.x > p.w) ++outside[1];
        if (p.y < -p.w) ++outside[2];
        if (p.y > p.w) ++outside[3];
        if (p.z < -p.w) ++outside[4];
        if (p.z > p.w) ++outside[5];
    }
    for (int k : outside)
        if (k == 8) return false;
    return true;
}

} // namespace

} // namespace render
