// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#include "render/night_life.h"

#include <algorithm>
#include <cmath>

namespace render {

namespace {

constexpr float kPi = 3.14159265358979f;

float smooth(float e0, float e1, float x)
{
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float wrapAngle(float a)
{
    while (a > kPi) a -= 2.0f * kPi;
    while (a < -kPi) a += 2.0f * kPi;
    return a;
}

} // namespace

// --- the frogs' chorus ------------------------------------------------------------------

float NightChorus::croakShape(float u)
{
    // The sac swells fast, holds a moment, and empties.
    if (u <= 0.0f || u >= 1.0f) return 0.0f;
    return u < 0.35f ? smooth(0.0f, 0.35f, u) : 1.0f - smooth(0.55f, 1.0f, u);
}

void NightChorus::force()
{
    forced_ = true;
    pending_ = true;
}

void NightChorus::start(const Conditions& c)
{
    on_ = true;
    leaving_ = false;
    frogs_.clear();
    const int count = 6 + static_cast<int>(rng_() % 4u);
    for (int tries = 0; tries < 200 && static_cast<int>(frogs_.size()) < count; ++tries) {
        // In the grass along a wall, outside the board, facing it.
        const int side = static_cast<int>(rng_() % 4u);
        const bool alongX = side < 2;
        const float sgn = side % 2 == 0 ? 1.0f : -1.0f;
        const float along = rnd(-0.9f, 0.9f) * (alongX ? c.boardHalf.x : c.boardHalf.y);
        const float out = (alongX ? c.boardHalf.y : c.boardHalf.x) + c.wall + rnd(0.35f, 1.3f);
        const glm::vec2 p = alongX ? glm::vec2(along, sgn * out) : glm::vec2(sgn * out, along);
        bool clear = true;
        for (const Frog& f : frogs_)
            if (glm::length(glm::vec2(f.pos) - p) < 0.9f) clear = false;
        if (!clear) continue;
        Frog f;
        f.pos = glm::vec3(p, c.groundZ ? c.groundZ(p) : 0.0f);
        const glm::vec2 in = alongX ? glm::vec2(0.0f, -sgn) : glm::vec2(-sgn, 0.0f);
        f.yaw = std::atan2(in.y, in.x) + rnd(-0.6f, 0.6f);
        f.offset = rnd(0.0f, 0.9f);
        f.period = rnd(0.42f, 0.62f);
        frogs_.push_back(f);
    }
    waveTimer_ = rnd(0.5f, 2.0f);
    waveT_ = 99.0f;
}

float NightChorus::sac(float seed, float time) const
{
    const float offset = (seed * 0.618f - std::floor(seed * 0.618f)) * 0.9f;
    if (on_ && waveT_ < kWave) {
        const float tw = waveT_ - offset;
        if (tw < 0.0f) return 0.0f;
        const float period = 0.45f + 0.15f * (seed * 0.37f - std::floor(seed * 0.37f));
        return croakShape(std::fmod(tw, period) / kCroak);
    }
    // On its own: "rib-bit" now and then.
    const float t = std::fmod(time + seed * 1.7f, 3.2f);
    return std::max(croakShape(t / kCroak), croakShape((t - 0.38f) / kCroak));
}

bool NightChorus::takeChorus(glm::vec3* at)
{
    if (!chorus_) return false;
    chorus_ = false;
    if (at) *at = chorusAt_;
    return true;
}

void NightChorus::update(float dt, const Conditions& c)
{
    last_ = c;
    const bool weather = c.night > 0.55f && c.rain > 0.25f;
    if (pending_) {
        pending_ = false;
        start(c);
        waveTimer_ = 0.0f;
    }
    if (!on_) {
        if (!weather) return;
        startTimer_ -= dt;
        if (startTimer_ > 0.0f) return;
        startTimer_ = rnd(5.0f, 25.0f);
        start(c);
    }
    if (!forced_ && !weather) leaving_ = true;

    waveT_ += dt;
    if (!leaving_) {
        waveTimer_ -= dt;
        if (waveTimer_ <= 0.0f && !frogs_.empty()) {
            waveTimer_ = kWave + rnd(2.5f, 7.0f);
            waveT_ = 0.0f;
            chorus_ = true;
            glm::vec3 sum(0.0f);
            for (const Frog& f : frogs_) sum += f.pos;
            chorusAt_ = sum / static_cast<float>(frogs_.size());
        }
    }
    bool anyLeft = false;
    for (Frog& f : frogs_) {
        f.present = std::clamp(f.present + (leaving_ ? -dt / 1.5f : dt / 1.0f), 0.0f, 1.0f);
        if (f.present > 0.0f) anyLeft = true;
        if (f.hop > 0.0f) {
            // A hop: an arc, and it sits again.
            f.hop += dt / 0.45f;
            const float h = std::min(f.hop, 1.0f);
            f.pos = glm::mix(f.hopFrom, f.hopTo, h) + glm::vec3(0.0f, 0.0f, 0.3f * std::sin(kPi * h));
            if (f.hop >= 1.0f) {
                f.hop = 0.0f;
                f.pos = f.hopTo;
            }
            f.sac = 0.0f;
            continue;
        }
        // The snake comes close: it hops away (and stops croaking).
        const glm::vec2 d = glm::vec2(f.pos) - glm::vec2(c.snakeHead);
        const float dl = glm::length(d);
        if (dl < 1.3f && f.present > 0.5f) {
            const glm::vec2 away = dl > 1e-3f ? d / dl : glm::vec2(std::cos(f.yaw + kPi), std::sin(f.yaw + kPi));
            const glm::vec2 to = glm::vec2(f.pos) + away * 0.9f;
            f.hopFrom = f.pos;
            f.hopTo = glm::vec3(to, c.groundZ ? c.groundZ(to) : 0.0f);
            f.hop = 1e-3f;
            f.yaw = std::atan2(away.y, away.x);
            continue;
        }
        // Croaking with the others, in waves; breathing in between.
        float sac = 0.06f * (0.5f + 0.5f * std::sin(waveT_ * 3.0f + f.offset * 7.0f));
        const float tw = waveT_ - f.offset;
        if (waveT_ < kWave && tw >= 0.0f) sac = std::max(sac, croakShape(std::fmod(tw, f.period) / kCroak));
        f.sac = sac * f.present;
    }
    if (leaving_ && !anyLeft) {
        on_ = false;
        forced_ = false;
        frogs_.clear();
    }
}

// --- the owl on its branch -------------------------------------------------------------

void PerchedOwl::update(float dt, float night, bool hunting, const glm::vec3& look)
{
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    time_ += dt;
    const bool was = hunting_;
    hunting_ = hunting;
    shown_ = night > 0.5f;
    if (was && !hunting && shown_ && hasPerch_) {
        // Back from the hunt: it comes from afar, gliding down to the branch.
        const glm::vec3 out(-std::cos(yaw_), -std::sin(yaw_), 0.0f);
        returnFrom_ = perch_ + out * 22.0f + glm::vec3(0.0f, 0.0f, 6.0f);
        returnT_ = 0.0f;
    }
    if (!shown_) returnT_ = 1.0f;
    if (returnT_ < 1.0f) returnT_ = std::min(1.0f, returnT_ + dt / 4.5f);

    // The head: it swivels quickly, holds, swivels again; often towards
    // what moves on the board.
    headTimer_ -= dt;
    if (headTimer_ <= 0.0f) {
        headTimer_ = 1.2f + 2.8f * u(rng_);
        const float r = u(rng_);
        if (r < 0.45f) {
            const glm::vec3 d = look - perch_;
            headTarget_ = std::clamp(wrapAngle(std::atan2(d.y, d.x) - yaw_), -2.4f, 2.4f);
        } else if (r < 0.6f) {
            headTarget_ = (u(rng_) < 0.5f ? -1.0f : 1.0f) * (2.2f + 0.4f * u(rng_));   // looking right behind it
        } else {
            headTarget_ = (u(rng_) - 0.5f) * 2.4f;
        }
    }
    headYaw_ += (headTarget_ - headYaw_) * std::min(1.0f, dt * 7.0f);
    // A slow blink now and then.
    blinkTimer_ -= dt;
    if (blinkTimer_ <= 0.0f) {
        blinkTimer_ = 2.0f + 4.0f * u(rng_);
        blinkAt_ = time_;
    }
    const float b = (time_ - blinkAt_) / 0.35f;
    blink_ = b >= 0.0f && b <= 1.0f ? std::sin(kPi * b) : 0.0f;
}

glm::vec3 PerchedOwl::position() const
{
    if (returnT_ >= 1.0f) return perch_;
    const float t = 1.0f - (1.0f - returnT_) * (1.0f - returnT_);
    return glm::mix(returnFrom_, perch_, t) + glm::vec3(0.0f, 0.0f, 0.8f * std::sin(kPi * t));
}

float PerchedOwl::flightYaw() const
{
    const glm::vec3 d = perch_ - returnFrom_;
    return std::atan2(d.y, d.x);
}

} // namespace render
