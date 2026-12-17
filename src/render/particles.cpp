// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#include "render/particles.h"

#include <algorithm>
#include <cmath>

#include "render/mesh.h"
#include "render/shader.h"

namespace render {

namespace {
constexpr int kFloats = 9;  // position 3, colour 4, size + padding 2
constexpr int kAmbientMotes = 45;
}

Particles::~Particles()
{
    if (vbo_) glDeleteBuffers(1, &vbo_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
}

void Particles::init()
{
    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    const GLsizei stride = kFloats * sizeof(float);
    glEnableVertexAttribArray(kAttribPosition);
    glVertexAttribPointer(kAttribPosition, 3, GL_FLOAT, GL_FALSE, stride, nullptr);
    glEnableVertexAttribArray(kAttribColor);
    glVertexAttribPointer(kAttribColor, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(3 * sizeof(float)));
    glEnableVertexAttribArray(kAttribUV);
    glVertexAttribPointer(kAttribUV, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(7 * sizeof(float)));
    glBindVertexArray(0);
}

void Particles::burstApple(const glm::vec3& at)
{
    for (int i = 0; i < 40; ++i) {
        Particle p;
        const float a = rnd(0.0f, 6.2831f);
        const float up = rnd(1.0f, 3.5f);
        const float out = rnd(0.5f, 2.2f);
        p.pos = at + glm::vec3(0.0f, 0.0f, 0.1f);
        p.vel = glm::vec3(std::cos(a) * out, std::sin(a) * out, up);
        const float k = rnd(0.0f, 1.0f);
        p.color = k < 0.6f ? glm::vec4(1.0f, rnd(0.1f, 0.35f), 0.08f, 0.6f)      // juice
                : k < 0.85f ? glm::vec4(1.0f, 0.85f, 0.35f, 0.0f)               // sparkles
                            : glm::vec4(0.95f, 0.95f, 0.75f, 0.0f);
        p.size = rnd(0.05f, 0.13f);
        p.life = p.maxLife = rnd(0.45f, 0.9f);
        p.gravity = 7.0f;
        p.ambient = false;
        particles_.push_back(p);
    }
}

void Particles::crumble(const glm::vec3& at, float radius)
{
    for (int i = 0; i < 3; ++i) {
        Particle p;
        p.pos = at + glm::vec3(rnd(-radius, radius), rnd(-radius, radius), rnd(0.0f, radius * 1.6f));
        p.vel = glm::vec3(rnd(-0.6f, 0.6f), rnd(-0.6f, 0.6f), rnd(0.4f, 1.6f));
        const float k = rnd(0.0f, 1.0f);
        p.color = k < 0.5f ? glm::vec4(0.45f, 0.55f, 0.18f, 1.0f)
                : k < 0.8f ? glm::vec4(0.85f, 0.80f, 0.45f, 1.0f)
                           : glm::vec4(1.0f, 0.6f, 0.25f, 0.0f);
        p.size = rnd(0.04f, 0.09f);
        p.life = p.maxLife = rnd(0.5f, 1.1f);
        p.gravity = 2.5f;
        p.ambient = false;
        particles_.push_back(p);
    }
}

void Particles::explosion(const glm::vec3& at, const glm::vec3& color)
{
    for (int i = 0; i < 90; ++i) {
        Particle p;
        const float a = rnd(0.0f, 6.2831f);
        const float out = rnd(0.5f, 3.5f);
        p.pos = at + glm::vec3(0.0f, 0.0f, 0.25f);
        p.vel = glm::vec3(std::cos(a) * out, std::sin(a) * out, rnd(1.0f, 4.5f));
        p.color = rnd(0.0f, 1.0f) < 0.5f ? glm::vec4(color, 0.0f) : glm::vec4(1.0f, 0.95f, 0.8f, 0.0f);
        p.size = rnd(0.05f, 0.14f);
        p.life = p.maxLife = rnd(0.6f, 1.4f);
        p.gravity = 5.0f;
        p.ambient = false;
        particles_.push_back(p);
    }
}

void Particles::spawnAmbient(float ext, bool anywhere)
{
    // Pollen / fireflies drifting over the meadow.
    Particle p;
    p.pos = glm::vec3(rnd(-ext - 3.0f, ext + 3.0f), rnd(-ext - 3.0f, ext + 3.0f),
                      anywhere ? rnd(0.2f, 2.5f) : rnd(0.1f, 0.4f));
    p.vel = glm::vec3(rnd(-0.15f, 0.15f), rnd(-0.15f, 0.15f), rnd(0.02f, 0.12f));
    p.color = glm::vec4(1.0f, 0.95f, 0.6f, 0.0f);
    p.size = rnd(0.03f, 0.06f);
    p.life = p.maxLife = rnd(6.0f, 14.0f);
    p.gravity = 0.0f;
    p.ambient = true;
    if (rnd(0.0f, 1.0f) < fireflies_) {
        // A firefly: low over the grass, blinking.
        p.pos.z = rnd(0.15f, 1.2f);
        p.vel = glm::vec3(rnd(-0.25f, 0.25f), rnd(-0.25f, 0.25f), rnd(-0.05f, 0.05f));
        p.size = rnd(0.06f, 0.09f);
        p.blink = rnd(1.5f, 3.0f);
        p.phase = rnd(0.0f, 6.28f);
    }
    particles_.push_back(p);
    ++ambientCount_;
}

void Particles::sparkle(const glm::vec3& at, const glm::vec3& color, int count, float spread)
{
    for (int i = 0; i < count; ++i) {
        Particle p;
        p.pos = at + glm::vec3(rnd(-spread, spread), rnd(-spread, spread), rnd(0.0f, spread * 1.5f));
        p.vel = glm::vec3(rnd(-0.3f, 0.3f), rnd(-0.3f, 0.3f), rnd(0.3f, 1.2f));
        p.color = glm::vec4(color * rnd(0.7f, 1.2f), 0.0f);
        p.size = rnd(0.04f, 0.10f);
        p.life = p.maxLife = rnd(0.4f, 0.9f);
        p.gravity = -0.3f;
        p.ambient = false;
        particles_.push_back(p);
    }
}

void Particles::dust(const glm::vec3& at, int count, float spread)
{
    for (int i = 0; i < count; ++i) {
        Particle p;
        const float a = rnd(0.0f, 6.2831f);
        const float out = rnd(0.2f, 1.0f);
        p.pos = at + glm::vec3(rnd(-spread, spread), rnd(-spread, spread), rnd(0.0f, 0.1f));
        p.vel = glm::vec3(std::cos(a) * out, std::sin(a) * out, rnd(0.2f, 0.9f));
        const float g = rnd(0.55f, 0.8f);
        p.color = glm::vec4(g, g * 0.92f, g * 0.75f, 1.0f);
        p.size = rnd(0.06f, 0.16f);
        p.life = p.maxLife = rnd(0.5f, 1.1f);
        p.gravity = 0.8f;
        p.ambient = false;
        particles_.push_back(p);
    }
}

void Particles::breath(const glm::vec3& at, const glm::vec3& dir)
{
    for (int i = 0; i < 3; ++i) {
        Particle p;
        p.pos = at + dir * (0.03f * static_cast<float>(i));
        p.vel = dir * rnd(0.25f, 0.45f) + glm::vec3(rnd(-0.05f, 0.05f), rnd(-0.05f, 0.05f), rnd(0.04f, 0.12f));
        p.color = glm::vec4(0.88f, 0.90f, 0.95f, 1.0f);
        p.size = rnd(0.04f, 0.07f);
        p.grow = 0.16f;
        p.life = p.maxLife = rnd(0.9f, 1.4f);
        p.gravity = -0.05f;
        p.ambient = false;
        p.floaty = true;
        particles_.push_back(p);
    }
}

void Particles::seed(const glm::vec3& at)
{
    Particle p;
    p.pos = at;
    p.vel = glm::vec3(rnd(-0.2f, 0.2f), rnd(-0.2f, 0.2f), rnd(0.3f, 0.7f));
    p.color = glm::vec4(0.97f, 0.97f, 0.95f, 1.0f);
    p.size = rnd(0.03f, 0.05f);
    p.life = p.maxLife = rnd(5.0f, 9.0f);
    p.gravity = 0.04f;
    p.ambient = false;
    p.floaty = true;
    particles_.push_back(p);
}

void Particles::snowClump(const glm::vec3& at, int count, float spread, const glm::vec3& push)
{
    for (int i = 0; i < count; ++i) {
        Particle p;
        p.pos = at + glm::vec3(rnd(-spread, spread), rnd(-spread, spread), rnd(-0.05f, 0.1f));
        p.vel = push + glm::vec3(rnd(-0.4f, 0.4f), rnd(-0.4f, 0.4f), rnd(0.0f, 0.6f));
        const float g = rnd(0.88f, 0.98f);
        p.color = glm::vec4(g, g, std::min(1.0f, g + 0.04f), 1.0f);
        p.size = rnd(0.05f, 0.12f);
        p.life = p.maxLife = rnd(0.6f, 1.4f);
        p.gravity = 4.0f;
        p.ambient = false;
        particles_.push_back(p);
    }
}

void Particles::splash(const glm::vec3& at)
{
    for (int i = 0; i < 4; ++i) {
        Particle p;
        const float a = rnd(0.0f, 6.2831f);
        p.pos = at;
        p.vel = glm::vec3(std::cos(a) * rnd(0.3f, 0.8f), std::sin(a) * rnd(0.3f, 0.8f), rnd(0.8f, 1.6f));
        p.color = glm::vec4(0.75f, 0.82f, 0.92f, 1.0f);
        p.size = rnd(0.018f, 0.03f);
        p.life = p.maxLife = rnd(0.2f, 0.35f);
        p.gravity = 7.0f;
        p.ambient = false;
        particles_.push_back(p);
    }
}

void Particles::drip(const glm::vec3& at)
{
    Particle p;
    p.pos = at;
    p.vel = glm::vec3(0.0f, 0.0f, -0.2f);
    p.color = glm::vec4(0.70f, 0.80f, 0.92f, 1.0f);
    p.size = rnd(0.025f, 0.035f);
    p.life = p.maxLife = 1.2f;
    p.gravity = 9.0f;
    p.ambient = false;
    particles_.push_back(p);
}

void Particles::leaf(const glm::vec3& at, const glm::vec3& velocity, float autumn)
{
    Particle p;
    p.pos = at;
    p.vel = velocity + glm::vec3(rnd(-0.3f, 0.3f), rnd(-0.3f, 0.3f), rnd(-0.1f, 0.3f));
    const float k = rnd(0.0f, 1.0f);
    if (rnd(0.0f, 1.0f) < autumn) {
        p.color = k < 0.4f ? glm::vec4(0.90f, 0.42f, 0.08f, 1.0f)
                : k < 0.75f ? glm::vec4(0.95f, 0.75f, 0.15f, 1.0f)
                            : glm::vec4(0.70f, 0.15f, 0.06f, 1.0f);
    } else {
        p.color = k < 0.6f ? glm::vec4(0.35f, 0.55f, 0.12f, 1.0f)
                : k < 0.85f ? glm::vec4(0.65f, 0.62f, 0.15f, 1.0f)
                            : glm::vec4(0.75f, 0.45f, 0.12f, 1.0f);
    }
    p.size = rnd(0.07f, 0.11f);
    p.life = p.maxLife = rnd(3.0f, 5.0f);
    p.gravity = 0.0f;
    p.ambient = false;
    p.leaf = true;
    particles_.push_back(p);
}

void Particles::smoke(const glm::vec3& at, float shade, float opacity)
{
    Particle p;
    p.pos = at + glm::vec3(rnd(-0.06f, 0.06f), rnd(-0.06f, 0.06f), 0.0f);
    p.vel = glm::vec3(rnd(-0.05f, 0.05f), rnd(-0.05f, 0.05f), rnd(0.35f, 0.55f));
    const float g = shade * rnd(0.9f, 1.08f);
    p.color = glm::vec4(g * opacity, g * opacity, std::min(1.0f, g * 1.04f) * opacity, opacity);
    p.size = rnd(0.32f, 0.44f);
    p.grow = 0.32f;
    p.life = p.maxLife = rnd(6.0f, 8.5f);
    p.gravity = -0.02f;
    p.ambient = false;
    p.floaty = true;
    p.phase = rnd(0.0f, 6.28f);
    particles_.push_back(p);
}

void Particles::clear()
{
    particles_.erase(std::remove_if(particles_.begin(), particles_.end(), [](const Particle& p) { return !p.ambient; }),
                     particles_.end());
}

void Particles::update(float dt, float ext, const glm::vec2& wind)
{
    time_ += dt;
    // The first motes are spread everywhere, the next ones rise from the grass.
    const bool firstFill = ambientCount_ == 0 && particles_.empty();
    const int wanted = static_cast<int>(static_cast<float>(kAmbientMotes) * ambientDensity_);
    while (ambientCount_ < wanted) spawnAmbient(ext, firstFill);

    for (Particle& p : particles_) {
        p.life -= dt;
        p.vel.z -= p.gravity * dt;
        if (p.ambient) {
            p.vel.x += std::sin(p.pos.y * 1.7f + p.life) * 0.05f * dt;
            p.vel.y += std::cos(p.pos.x * 1.3f + p.life) * 0.05f * dt;
            // Carried by the wind.
            const float k = std::min(1.0f, dt * 1.5f);
            p.vel.x += (wind.x - p.vel.x) * k * 0.5f;
            p.vel.y += (wind.y - p.vel.y) * k * 0.5f;
        }
        if (p.floaty) {
            // Drifting with the wind.
            const float k = std::min(1.0f, dt * 1.2f);
            p.vel.x += (wind.x * 0.8f - p.vel.x) * k * 0.6f;
            p.vel.y += (wind.y * 0.8f - p.vel.y) * k * 0.6f;
            p.vel.z += std::sin(time_ * 2.0f + p.phase) * 0.1f * dt;
        }
        p.size += p.grow * dt;
        if (p.blink > 0.0f) {
            const float b = 0.5f + 0.5f * std::sin(time_ * p.blink + p.phase);
            const float k = 0.08f + 1.6f * b * b * b * b * b * b;
            p.color = glm::vec4(0.75f * k, 1.0f * k, 0.3f * k, 0.0f);
            p.vel.x += std::sin(time_ * 0.7f + p.phase) * 0.3f * dt;
            p.vel.y += std::cos(time_ * 0.6f + p.phase * 2.0f) * 0.3f * dt;
            p.vel.z += (0.6f - p.pos.z) * 0.2f * dt;
            if (lureStrength_ > 0.0f) {
                // Drawn to the snake lying still: they circle round it.
                const glm::vec3 to = lure_ + glm::vec3(std::cos(p.phase * 3.0f + time_ * 0.4f), std::sin(p.phase * 3.0f + time_ * 0.4f), 0.0f)
                                                 * (0.6f + 0.5f * std::sin(p.phase * 5.0f)) + glm::vec3(0.0f, 0.0f, 0.4f + 0.3f * std::sin(p.phase * 7.0f)) - p.pos;
                const float d = glm::length(to);
                if (d < 14.0f) p.vel += to * (lureStrength_ * 0.9f * dt / std::max(1.0f, d * 0.3f));
                p.vel *= 1.0f - std::min(1.0f, dt * 1.5f * lureStrength_);
                p.life = std::max(p.life, 2.0f * lureStrength_);
            }
        }
        if (p.settled) {
            p.vel = glm::vec3(0.0f);
        } else if (p.leaf) {
            // Falls slowly, swinging from side to side.
            p.vel.z += (-0.45f - p.vel.z) * std::min(1.0f, dt * 2.0f);
            p.vel.x += std::sin(p.life * 6.0f) * 1.5f * dt;
            p.vel.y += std::cos(p.life * 5.0f) * 1.5f * dt;
        }
        p.pos += p.vel * dt;
        if (p.pos.z < 0.02f && !p.ambient) {
            if (p.leaf) {
                // Leaves stay on the ground a while.
                p.pos.z = 0.03f;
                p.settled = true;
                p.life = std::max(p.life, 20.0f);
                p.color *= 0.8f;
                p.color.a = 1.0f;
            } else {
                // Bounce and settle on the grass.
                p.pos.z = 0.02f;
                p.vel *= glm::vec3(0.5f, 0.5f, -0.3f);
            }
        }
    }
    auto dead = [this](const Particle& p) {
        if (p.life > 0.0f) return false;
        if (p.ambient) --ambientCount_;
        return true;
    };
    particles_.erase(std::remove_if(particles_.begin(), particles_.end(), dead), particles_.end());
}

void Particles::draw(Shader& shader, const glm::mat4& viewProj, float pointScale)
{
    if (particles_.empty()) return;
    buffer_.clear();
    for (const Particle& p : particles_) {
        const float t = p.life / p.maxLife;
        // Fade in and out.
        const float fade = p.ambient ? std::min(1.0f, std::min(t * 4.0f, (1.0f - t) * 4.0f)) * 0.7f
                                     : std::min(1.0f, t * 2.5f);
        const float flicker = p.ambient ? 0.6f + 0.4f * std::sin(p.life * 7.0f + p.pos.x * 13.0f) : 1.0f;
        const float a = fade * flicker;
        buffer_.insert(buffer_.end(), { p.pos.x, p.pos.y, p.pos.z,
                                        p.color.r * a, p.color.g * a, p.color.b * a, p.color.a * a,
                                        p.size * (p.ambient ? 1.0f : (0.6f + 0.4f * t)), 0.0f });
    }

    shader.use();
    shader.set("uViewProj", viewProj);
    shader.set("uPointScale", pointScale);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(buffer_.size() * sizeof(float)), buffer_.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_POINTS, 0, static_cast<GLsizei>(buffer_.size() / kFloats));
    glBindVertexArray(0);
}

} // namespace render
