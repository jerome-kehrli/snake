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

// Simple CPU particle system drawn as point sprites.
class Particles
{
public:
    ~Particles();

    void init();

    // Juice burst when an apple is eaten.
    void burstApple(const glm::vec3& at);
    // A puff of fragments where the body vanishes.
    void crumble(const glm::vec3& at, float radius);
    // Big burst when the snake dies or wins.
    void explosion(const glm::vec3& at, const glm::vec3& color);
    // A few twinkling lights (golden apple, new bonus).
    void sparkle(const glm::vec3& at, const glm::vec3& color, int count, float spread);
    // A puff of dust (a mouse running away, a shed skin).
    void dust(const glm::vec3& at, int count, float spread);
    // A leaf blown away by the wind: it flutters down slowly.
    void leaf(const glm::vec3& at, const glm::vec3& velocity, float autumn = 0.0f);
    // A puff of breath on a cold morning, out of a nose going `dir`.
    void breath(const glm::vec3& at, const glm::vec3& dir);
    // A dandelion seed, carried away by the wind.
    void seed(const glm::vec3& at);
    // Clumps of snow: off a tree in the wind, or pushed ahead by the snake.
    void snowClump(const glm::vec3& at, int count, float spread, const glm::vec3& push = glm::vec3(0.0f));
    // A raindrop splashing on something.
    void splash(const glm::vec3& at);
    // A drop of water falling off a leaf or a rung, after the rain.
    void drip(const glm::vec3& at);
    // A puff of chimney smoke: it rises, swells and drifts with the wind.
    // `shade`: its grey (lit by the day), `opacity` 0..1.
    void smoke(const glm::vec3& at, float shade, float opacity);

    // `wind` is the wind velocity: the pollen drifts with it.
    void update(float dt, float boardExtent, const glm::vec2& wind = glm::vec2(0.0f));
    void clear();
    // Fewer pollen motes in the rain and the snow (0..1).
    void setAmbientDensity(float d) { ambientDensity_ = d; }
    // 0..1: how many of the motes are fireflies (warm nights).
    void setFireflies(float f) { fireflies_ = f; }
    // The fireflies gather round this point (the snake lying still), 0..1.
    void setFireflyLure(const glm::vec3& at, float strength) { lure_ = at; lureStrength_ = strength; }
    void draw(Shader& shader, const glm::mat4& viewProj, float pointScale);

private:
    struct Particle
    {
        glm::vec3 pos;
        glm::vec3 vel;
        glm::vec4 color;     // display colour; alpha 0 = additive, 1 = opaque
        float size;
        float life;
        float maxLife;
        float gravity;
        bool ambient;
        bool leaf = false;
        bool settled = false;    // a leaf lying on the ground
        float blink = 0.0f;      // > 0: a firefly, blinking at that rate
        float phase = 0.0f;
        float grow = 0.0f;       // the size grows (breath)
        bool floaty = false;     // carried by the wind (seeds, breath)
    };

    float rnd(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng_); }
    void spawnAmbient(float boardExtent, bool anywhere);

    std::vector<Particle> particles_;
    std::mt19937 rng_{ 1234u };
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    std::vector<float> buffer_;
    int ambientCount_ = 0;
    float ambientDensity_ = 1.0f;
    float fireflies_ = 0.0f;
    glm::vec3 lure_{ 0.0f };
    float lureStrength_ = 0.0f;
    float time_ = 0.0f;
};

} // namespace render
