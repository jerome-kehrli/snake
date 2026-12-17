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
#include <vector>

#include <glm/glm.hpp>

#include "render/gl.h"

namespace render {

class Shader;

// Falling rain (streaks) and snow (flakes) over the board and around it.
class Precipitation
{
public:
    Precipitation() = default;
    ~Precipitation();
    Precipitation(const Precipitation&) = delete;
    Precipitation& operator=(const Precipitation&) = delete;

    void init();
    // rain, snow: 0..1 how much falls. wind: the wind velocity.
    void update(float dt, float rain, float snow, const glm::vec2& wind, float radius);
    // A lightning bolt from the clouds down to `ground`.
    void strike(const glm::vec3& ground);
    // `flash` 0..1: how bright the bolt is (it is only seen while it flashes).
    void draw(Shader& shader, const glm::mat4& viewProj, float pointScale, const glm::vec3& cameraPos, float flash);

private:
    struct Drop { glm::vec3 pos; float speed; float phase; };

    float rnd(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng_); }
    void respawn(Drop& d, bool anywhere, float top);

    static constexpr int kMaxRain = 2200;
    static constexpr int kMaxSnow = 1600;
    std::vector<Drop> rain_;
    std::vector<Drop> snow_;
    int rainCount_ = 0;
    int snowCount_ = 0;
    float radius_ = 20.0f;
    glm::vec2 wind_{ 0.0f };
    float time_ = 0.0f;
    std::mt19937 rng_{ 4242u };
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    std::vector<float> buffer_;
    std::vector<std::vector<glm::vec3>> bolt_;   // main channel, then branches
};

} // namespace render
