// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#include "render/precipitation.h"

#include <algorithm>
#include <cmath>

#include "render/mesh.h"
#include "render/shader.h"

namespace render {

namespace {
constexpr int kFloats = 9;   // same layout as the particles: position, colour, size + padding
constexpr float kTop = 12.0f;
}

Precipitation::~Precipitation()
{
    if (vbo_) glDeleteBuffers(1, &vbo_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
}

void Precipitation::init()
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

    rain_.resize(kMaxRain);
    snow_.resize(kMaxSnow);
    for (Drop& d : rain_) respawn(d, true, kTop);
    for (Drop& d : snow_) respawn(d, true, kTop);
}

void Precipitation::respawn(Drop& d, bool anywhere, float top)
{
    const float r = radius_ * std::sqrt(rnd(0.0f, 1.0f));
    const float a = rnd(0.0f, 6.2832f);
    d.pos = glm::vec3(r * std::cos(a), r * std::sin(a), anywhere ? rnd(0.0f, top) : top + rnd(0.0f, 2.0f));
    // Start upwind, so that the wind brings it over the board.
    d.pos -= glm::vec3(wind_ * (d.pos.z / 10.0f), 0.0f);
    d.speed = rnd(0.85f, 1.15f);
    d.phase = rnd(0.0f, 6.2832f);
}

void Precipitation::update(float dt, float rain, float snow, const glm::vec2& wind, float radius)
{
    time_ += dt;
    radius_ = radius;
    wind_ = wind;
    rainCount_ = static_cast<int>(static_cast<float>(kMaxRain) * glm::clamp(rain, 0.0f, 1.0f));
    snowCount_ = static_cast<int>(static_cast<float>(kMaxSnow) * glm::clamp(snow, 0.0f, 1.0f));
    for (int i = 0; i < rainCount_; ++i) {
        Drop& d = rain_[static_cast<size_t>(i)];
        d.pos += glm::vec3(wind * 2.5f, -13.0f) * d.speed * dt;
        if (d.pos.z < 0.0f) respawn(d, false, kTop);
    }
    for (int i = 0; i < snowCount_; ++i) {
        Drop& d = snow_[static_cast<size_t>(i)];
        // Flakes drift with the wind and swing as they fall.
        const glm::vec2 swing(std::sin(time_ * 1.3f + d.phase), std::cos(time_ * 1.1f + d.phase * 1.7f));
        d.pos += glm::vec3(wind * 1.2f + swing * 0.35f, -1.1f) * d.speed * dt;
        if (d.pos.z < 0.0f) respawn(d, false, kTop);
    }
}

void Precipitation::strike(const glm::vec3& ground)
{
    // A jagged channel from high above, with a few forks.
    bolt_.clear();
    std::vector<glm::vec3> main;
    glm::vec3 p = ground + glm::vec3(rnd(-6.0f, 6.0f), rnd(-6.0f, 6.0f), 28.0f);
    // Zigzag: every step goes down and sideways, with a random walk.
    const int steps = 36;
    glm::vec2 offset(0.0f);
    for (int i = 0; i <= steps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        offset += glm::vec2(rnd(-0.9f, 0.9f), rnd(-0.9f, 0.9f));
        offset *= 0.85f;
        const glm::vec3 straight = glm::mix(p, ground, t);
        main.push_back(i == steps ? ground : straight + glm::vec3(offset, 0.0f) * (1.0f - t * 0.5f));
    }
    bolt_.push_back(main);
    for (int b = 0; b < 3; ++b) {
        const size_t from = static_cast<size_t>(3 + rng_() % 12u);
        std::vector<glm::vec3> branch{ main[from] };
        glm::vec3 dir(rnd(-1.0f, 1.0f), rnd(-1.0f, 1.0f), -1.2f);
        for (int i = 0; i < 6; ++i) {
            branch.push_back(branch.back() + dir * rnd(0.8f, 1.6f) + glm::vec3(rnd(-0.5f, 0.5f), rnd(-0.5f, 0.5f), 0.0f));
            if (branch.back().z < 1.0f) break;
        }
        bolt_.push_back(branch);
    }
}

void Precipitation::draw(Shader& shader, const glm::mat4& viewProj, float pointScale, const glm::vec3& cameraPos,
                         float flash)
{
    const bool bolt = flash > 0.15f && !bolt_.empty();
    if (rainCount_ == 0 && snowCount_ == 0 && !bolt) return;
    buffer_.clear();
    auto push = [this](const glm::vec3& p, const glm::vec4& c, float size) {
        buffer_.insert(buffer_.end(), { p.x, p.y, p.z, c.r, c.g, c.b, c.a, size, 0.0f });
    };
    const glm::vec4 rainColor(0.78f, 0.83f, 0.92f, 0.32f);
    for (int i = 0; i < rainCount_; ++i) {
        const Drop& d = rain_[static_cast<size_t>(i)];
        const glm::vec3 v = glm::vec3(wind_ * 2.5f, -13.0f) * d.speed;
        push(d.pos, rainColor, 0.0f);
        push(d.pos - v * 0.035f, glm::vec4(rainColor.r, rainColor.g, rainColor.b, 0.0f), 0.0f);
    }
    for (int i = 0; i < snowCount_; ++i) {
        const Drop& d = snow_[static_cast<size_t>(i)];
        push(d.pos, glm::vec4(0.95f, 0.97f, 1.0f, 0.9f), 0.05f + 0.03f * d.speed);
    }

    // The bolt: ribbons facing the camera, adding light (alpha 0).
    const int boltStart = rainCount_ * 2 + snowCount_;
    int boltVertices = 0;
    if (bolt) {
        for (size_t c = 0; c < bolt_.size(); ++c) {
            const std::vector<glm::vec3>& line = bolt_[c];
            // A faint wide glow, then a thin bright core.
            for (int layer = 0; layer < 2; ++layer) {
                const float width = (c == 0 ? 0.06f : 0.03f) * (layer == 0 ? 2.8f : 1.0f);
                const float k = flash * (layer == 0 ? 0.22f : (c == 0 ? 3.0f : 1.6f));
                const glm::vec4 c4(0.75f * k, 0.82f * k, 1.0f * k, 0.0f);
                for (size_t i = 0; i + 1 < line.size(); ++i) {
                    const glm::vec3 a = line[i];
                    const glm::vec3 b = line[i + 1];
                    const glm::vec3 side = glm::normalize(glm::cross(b - a, cameraPos - a)) * width;
                    for (const glm::vec3& v : { a - side, a + side, b + side, a - side, b + side, b - side }) push(v, c4, 0.0f);
                    boltVertices += 6;
                }
            }
        }
    }

    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(buffer_.size() * sizeof(float)), buffer_.data(), GL_STREAM_DRAW);
    shader.use();
    shader.set("uViewProj", viewProj);
    shader.set("uPointScale", pointScale);
    if (rainCount_ > 0) {
        shader.set("uPoints", 0);
        glDrawArrays(GL_LINES, 0, rainCount_ * 2);
    }
    if (snowCount_ > 0) {
        shader.set("uPoints", 1);
        glDrawArrays(GL_POINTS, rainCount_ * 2, snowCount_);
    }
    if (boltVertices > 0) {
        shader.set("uPoints", 0);
        glDrawArrays(GL_TRIANGLES, boltStart, boltVertices);
    }
    glBindVertexArray(0);
}

} // namespace render
