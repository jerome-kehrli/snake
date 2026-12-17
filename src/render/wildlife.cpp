// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#include "render/wildlife.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

#include "render/geometry.h"
#include "render/shaders.h"

namespace render {

namespace {

constexpr float kPi = 3.14159265358979f;

// A flat rounded wing along +y, hinged on the x axis.
MeshData wingMesh()
{
    MeshData m;
    Vertex c;
    c.position = glm::vec3(0.0f, 0.45f, 0.0f);
    m.vertices.push_back(c);
    const int n = 14;
    for (int i = 0; i <= n; ++i) {
        const float a = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(n);
        Vertex v;
        // Wider at the front, rounded at the tip.
        v.position = glm::vec3(std::cos(a) * (std::cos(a) > 0.0f ? 0.55f : 0.4f), 0.5f + std::sin(a) * 0.5f, 0.0f);
        m.vertices.push_back(v);
    }
    for (uint32_t i = 1; i <= static_cast<uint32_t>(n); ++i) m.indices.insert(m.indices.end(), { 0u, i, i + 1 });
    for (Vertex& v : m.vertices) v.normal = glm::vec3(0, 0, 1);
    return m;
}

float smooth(float t) { return t * t * (3.0f - 2.0f * t); }

} // namespace

void Wildlife::init()
{
    wing_.upload(wingMesh());
    body_.upload(geometry::sphere(1.0f, 14, 10));
    ball_.upload(geometry::sphere(1.0f, 10, 8));
    const glm::vec3 colors[5] = { { 0.98f, 0.55f, 0.10f }, { 0.98f, 0.88f, 0.25f }, { 0.35f, 0.55f, 0.95f },
                                  { 0.95f, 0.95f, 0.92f }, { 0.85f, 0.30f, 0.45f } };
    for (int i = 0; i < 12; ++i) {
        Butterfly b;
        b.pos = glm::vec3(rnd(-14.0f, 14.0f), rnd(-14.0f, 14.0f), rnd(0.3f, 1.2f));
        b.vel = glm::vec3(0.0f);
        b.target = b.pos;
        b.color = colors[i % 5];
        b.phase = rnd(0.0f, 6.28f);
        b.retarget = 0.0f;
        butterflies_.push_back(b);
    }
}

void Wildlife::boardChanged()
{
    if (bird_ != BirdState::Arriving && bird_ != BirdState::Perched) return;
    bird_ = BirdState::Leaving;
    birdFrom_ = birdPos_;
    const glm::vec2 away = glm::length(glm::vec2(birdPos_)) > 1e-3f ? glm::normalize(glm::vec2(birdPos_)) : glm::vec2(1.0f, 0.0f);
    birdTo_ = birdPos_ + glm::vec3(away * 16.0f, 10.0f);
    birdYaw_ = std::atan2(away.y, away.x);
    birdT_ = 0.0f;
}

glm::vec3 Wildlife::perchPoint(const Conditions& c)
{
    const float side = rnd(0.0f, 4.0f);
    const float hw = c.boardHalf.x + 0.19f;
    const float hh = c.boardHalf.y + 0.19f;
    const float u = rnd(-0.85f, 0.85f);
    glm::vec2 p;
    if (side < 1.0f) p = glm::vec2(u * hw, hh);
    else if (side < 2.0f) p = glm::vec2(u * hw, -hh);
    else if (side < 3.0f) p = glm::vec2(hw, u * hh);
    else p = glm::vec2(-hw, u * hh);
    return glm::vec3(p, c.wallTopAt ? c.wallTopAt(p) : c.wallHeight);
}

void Wildlife::update(float dt, const Conditions& c)
{
    time_ += dt;
    sunDir_ = c.sunDir;
    const bool fair = c.rain < 0.1f && c.snow < 0.1f;

    // Butterflies: sunny days in spring and summer.
    const float wanted = c.daylight * (1.0f - c.clouds) * (fair ? 1.0f : 0.0f) * (c.season.x + c.season.y + 0.3f * c.season.z);
    butterflyPresence_ += (wanted - butterflyPresence_) * std::min(1.0f, dt / 4.0f);
    const float area = std::max(c.boardHalf.x, c.boardHalf.y) + 6.0f;
    for (Butterfly& b : butterflies_) {
        b.retarget -= dt;
        if (b.retarget <= 0.0f) {
            b.retarget = rnd(1.5f, 4.0f);
            b.target = glm::vec3(rnd(-area, area), rnd(-area, area), rnd(0.25f, 1.3f));
        }
        const glm::vec3 to = b.target - b.pos;
        const glm::vec3 flutter(std::sin(time_ * 3.1f + b.phase), std::cos(time_ * 2.7f + b.phase * 1.3f),
                                std::sin(time_ * 7.0f + b.phase) * 1.5f);
        b.vel += (glm::normalize(to + glm::vec3(1e-3f)) * 0.9f + flutter * 0.6f - b.vel) * std::min(1.0f, dt * 2.0f);
        b.pos += b.vel * dt;
        // (the one coming to the snake may go up to it, on the high levels too)
        const bool toSnake = &b == &butterflies_.front() && (landing_ || landed_);
        b.pos.z = std::clamp(b.pos.z, 0.15f, toSnake ? 30.0f : 1.8f);
    }

    // On calm, sunny days a butterfly comes to rest on the snake's head.
    if (!butterflies_.empty()) {
        Butterfly& b = butterflies_[0];
        const bool calm = c.wind < 0.3f && c.daylight > 0.6f && butterflyPresence_ > 0.5f && fair;
        const glm::vec3 perch = c.snakeHead + glm::vec3(0.0f, 0.0f, 0.2f);
        const glm::vec3 headVel = dt > 0.0f ? (c.snakeHead - lastHead_) / dt : glm::vec3(0.0f);
        lastHead_ = c.snakeHead;
        if (landed_) {
            b.pos = perch;
            if (glm::length(headVel) > 0.05f) b.vel = glm::normalize(headVel) * 0.3f;
            landTime_ -= dt;
            if (landTime_ <= 0.0f || !calm || glm::length(headVel) > 12.0f) {
                landed_ = false;
                landing_ = false;
                landCooldown_ = rnd(20.0f, 40.0f);
                b.vel = glm::vec3(0.0f, 0.0f, 1.2f);
                b.retarget = 0.0f;
            }
        } else {
            landCooldown_ -= dt;
            if (calm && landCooldown_ <= 0.0f) landing_ = true;
            if (!calm) landing_ = false;
            if (landing_) {
                const glm::vec3 to = perch - b.pos;
                const float d = glm::length(to);
                // It keeps up with the head, and closes in.
                b.pos += headVel * dt * (d < 2.0f ? 1.0f : 0.0f) + to * std::min(1.0f, dt * (d < 1.5f ? 5.0f : 1.5f))
                       + glm::vec3(0.0f, 0.0f, 0.05f * std::sin(time_ * 9.0f)) * std::min(1.0f, d);
                b.vel = to / std::max(d, 1e-3f);
                if (d < 0.12f) {
                    landed_ = true;
                    landTime_ = rnd(4.0f, 8.0f);
                }
            }
        }
    }

    // The bird.
    birdTimer_ -= dt;
    const bool birdWeather = c.daylight > 0.5f && c.rain < 0.3f && c.snow < 0.5f;
    switch (bird_) {
    case BirdState::Away:
        if (birdTimer_ <= 0.0f && birdWeather) {
            birdTo_ = perchPoint(c);
            const float a = rnd(0.0f, 6.28f);
            birdFrom_ = birdTo_ + glm::vec3(std::cos(a) * 14.0f, std::sin(a) * 14.0f, 9.0f);
            birdT_ = 0.0f;
            bird_ = BirdState::Arriving;
        }
        break;
    case BirdState::Arriving: {
        birdT_ += dt / 3.0f;
        const float t = smooth(std::min(birdT_, 1.0f));
        const glm::vec3 mid = glm::mix(birdFrom_, birdTo_, 0.5f) + glm::vec3(0, 0, 2.0f);
        birdPos_ = glm::mix(glm::mix(birdFrom_, mid, t), glm::mix(mid, birdTo_, t), t);
        const glm::vec3 d = birdTo_ - birdFrom_;
        birdYaw_ = std::atan2(d.y, d.x);
        if (birdT_ >= 1.0f) {
            bird_ = BirdState::Perched;
            birdTimer_ = rnd(15.0f, 30.0f);
            hopTimer_ = rnd(0.8f, 2.0f);
            chirp_ = true;
        }
        break;
    }
    case BirdState::Perched: {
        hopTimer_ -= dt;
        peck_ = std::max(0.0f, peck_ - dt * 3.0f);
        if (hopTimer_ <= 0.0f) {
            hopTimer_ = rnd(0.8f, 2.5f);
            if (rnd(0.0f, 1.0f) < 0.4f) {
                peck_ = 1.0f;
            } else {
                // A little hop along the wall, and a turn.
                const bool alongX = std::fabs(std::fabs(birdPos_.y) - (c.boardHalf.y + 0.19f)) < 0.01f;
                const float step = rnd(-0.35f, 0.35f);
                if (alongX) birdPos_.x = std::clamp(birdPos_.x + step, -c.boardHalf.x, c.boardHalf.x);
                else birdPos_.y = std::clamp(birdPos_.y + step, -c.boardHalf.y, c.boardHalf.y);
                if (c.wallTopAt) birdPos_.z = c.wallTopAt(glm::vec2(birdPos_));
                birdYaw_ += rnd(-1.5f, 1.5f);
                if (rnd(0.0f, 1.0f) < 0.3f) chirp_ = true;
            }
        }
        const float near = glm::length(glm::vec2(c.snakeHead - birdPos_));
        if (near < 3.0f || birdTimer_ <= 0.0f || !birdWeather) {
            bird_ = BirdState::Leaving;
            birdFrom_ = birdPos_;
            const glm::vec2 away = glm::normalize(glm::vec2(birdPos_) - glm::vec2(c.snakeHead) + glm::vec2(1e-3f));
            birdTo_ = birdPos_ + glm::vec3(away * 16.0f, 10.0f);
            birdYaw_ = std::atan2(away.y, away.x);
            birdT_ = 0.0f;
            chirp_ = near < 3.0f;
        }
        break;
    }
    case BirdState::Leaving:
        birdT_ += dt / 2.5f;
        birdPos_ = glm::mix(birdFrom_, birdTo_, birdT_ * birdT_);
        if (birdT_ >= 1.0f) {
            bird_ = BirdState::Away;
            birdTimer_ = rnd(15.0f, 40.0f);
        }
        break;
    }

    // The hawk: a shadow circling over the board, on clear days.
    hawkTimer_ -= dt;
    if (!hawk_ && hawkTimer_ <= 0.0f) {
        if (c.daylight > 0.7f && c.clouds < 0.5f && fair) {
            hawk_ = true;
            hawkT_ = 0.0f;
            hawkDuration_ = rnd(12.0f, 18.0f);
            hawkCentre_ = glm::vec2(rnd(-4.0f, 4.0f), rnd(-4.0f, 4.0f));
            hawkRadius_ = rnd(5.0f, 9.0f);
            hawkAngle_ = rnd(0.0f, 6.28f);
            cry_ = true;
        } else {
            hawkTimer_ = 10.0f;
        }
    }
    if (hawk_) {
        hawkT_ += dt;
        hawkAngle_ += dt * 0.45f;
        hawkFade_ = std::min(1.0f, std::min(hawkT_, hawkDuration_ - hawkT_) / 2.0f);
        if (std::fabs(hawkT_ - hawkDuration_ * 0.55f) < dt * 0.5f) cry_ = true;
        if (hawkT_ >= hawkDuration_) {
            hawk_ = false;
            hawkTimer_ = rnd(45.0f, 100.0f);
        }
    }
}

void Wildlife::draw(const DrawFn& draw) const
{
    // Butterflies: as many as the season and the sun allow.
    const int shown = static_cast<int>(static_cast<float>(butterflies_.size()) * butterflyPresence_ + 0.5f);
    for (int i = 0; i < shown; ++i) {
        const Butterfly& b = butterflies_[static_cast<size_t>(i)];
        const float yaw = std::atan2(b.vel.y, b.vel.x);
        glm::mat4 m = glm::translate(glm::mat4(1.0f), b.pos);
        m = glm::rotate(m, yaw, glm::vec3(0, 0, 1));
        // (resting on the snake: the wings open and close slowly)
        const float flap = i == 0 && landed_ ? 0.15f + 0.9f * (0.5f + 0.5f * std::sin(time_ * 2.5f))
                                             : 0.2f + 1.1f * (0.5f + 0.5f * std::sin(time_ * 22.0f + b.phase));
        for (float side : { -1.0f, 1.0f }) {
            glm::mat4 w = glm::rotate(m, side * flap, glm::vec3(1, 0, 0));
            w = glm::scale(w, glm::vec3(0.11f, 0.12f * side, 0.11f));
            draw(wing_, w, shaders::kMatPlain, b.color, false);
        }
        draw(ball_, glm::scale(m, glm::vec3(0.05f, 0.012f, 0.012f)), shaders::kMatPlain, glm::vec3(0.08f), false);
    }

    // The bird (a robin).
    if (bird_ != BirdState::Away) {
        const bool flying = bird_ != BirdState::Perched;
        const float hop = flying ? 0.0f : 0.02f * std::max(0.0f, std::sin(hopTimer_ * 12.0f)) * (hopTimer_ < 0.3f ? 1.0f : 0.0f);
        glm::mat4 m = glm::translate(glm::mat4(1.0f), birdPos_ + glm::vec3(0, 0, 0.06f + hop));
        m = glm::rotate(m, birdYaw_, glm::vec3(0, 0, 1));
        m = glm::rotate(m, -0.35f * peck_, glm::vec3(0, 1, 0));
        const glm::vec3 brown(0.42f, 0.30f, 0.20f);
        draw(body_, glm::scale(m, glm::vec3(0.10f, 0.065f, 0.065f)), shaders::kMatPlain, brown, true);
        draw(body_, glm::scale(glm::translate(m, glm::vec3(0.035f, 0.0f, -0.012f)), glm::vec3(0.07f, 0.055f, 0.05f)),
             shaders::kMatPlain, glm::vec3(0.92f, 0.45f, 0.14f), false);
        const glm::mat4 head = glm::translate(m, glm::vec3(0.085f, 0.0f, 0.045f));
        draw(ball_, glm::scale(head, glm::vec3(0.045f)), shaders::kMatPlain, brown, false);
        draw(ball_, glm::scale(glm::translate(head, glm::vec3(0.05f, 0.0f, -0.005f)), glm::vec3(0.025f, 0.008f, 0.008f)),
             shaders::kMatPlain, glm::vec3(0.85f, 0.65f, 0.2f), false);
        for (float side : { -1.0f, 1.0f })
            draw(ball_, glm::scale(glm::translate(head, glm::vec3(0.025f, 0.03f * side, 0.012f)), glm::vec3(0.009f)),
                 shaders::kMatPlain, glm::vec3(0.02f), false);
        // Tail and wings (beating when it flies).
        draw(wing_, glm::scale(glm::rotate(glm::translate(m, glm::vec3(-0.09f, 0.0f, 0.01f)), kPi * 0.5f, glm::vec3(0, 0, 1)),
                               glm::vec3(0.05f, 0.09f, 0.05f)),
             shaders::kMatPlain, brown * 0.8f, false);
        const float beat = flying ? 0.9f * std::sin(time_ * 26.0f) : -1.2f;
        for (float side : { -1.0f, 1.0f }) {
            glm::mat4 w = glm::translate(m, glm::vec3(0.0f, 0.03f * side, 0.03f));
            w = glm::rotate(w, side * beat, glm::vec3(1, 0, 0));
            w = glm::scale(w, glm::vec3(0.08f, (flying ? 0.16f : 0.07f) * side, 0.08f));
            draw(wing_, w, shaders::kMatPlain, brown * 0.75f, false);
        }
    }
}

void Wildlife::drawShadows(const ShadowFn& shadow) const
{
    if (!hawk_ || hawkFade_ <= 0.0f) return;
    // The hawk flies high: its shadow is where the sun's ray meets the ground.
    const glm::vec3 hawk(hawkCentre_ + glm::vec2(std::cos(hawkAngle_), std::sin(hawkAngle_)) * hawkRadius_, 25.0f);
    const glm::vec3 L = glm::normalize(sunDir_);
    if (L.z < 0.15f) return;
    const glm::vec2 ground = glm::vec2(hawk) - glm::vec2(L) * (hawk.z / L.z);
    const float heading = hawkAngle_ + kPi * 0.5f;
    const float k = 0.3f * hawkFade_;
    shadow(ground, glm::vec2(0.7f, 0.22f), heading, k);
    const glm::vec2 across(-std::sin(heading), std::cos(heading));
    for (float side : { -1.0f, 1.0f })
        shadow(ground + across * side * 0.75f - glm::vec2(std::cos(heading), std::sin(heading)) * 0.08f,
               glm::vec2(0.32f, 1.3f), heading + side * 0.12f, k);
}

bool Wildlife::takeChirp(glm::vec3* at)
{
    if (!chirp_) return false;
    chirp_ = false;
    *at = birdPos_;
    return true;
}

bool Wildlife::takeCry()
{
    const bool c = cry_;
    cry_ = false;
    return c;
}

} // namespace render
