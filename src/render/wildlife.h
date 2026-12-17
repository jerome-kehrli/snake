// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#pragma once

#include <functional>
#include <random>
#include <vector>

#include <glm/glm.hpp>

#include "render/mesh.h"

namespace render {

// The small animals around the board: butterflies on sunny days, a bird that
// lands on the wall and flies off when the snake comes close, and a hawk
// circling high above (only its shadow is seen).
class Wildlife
{
public:
    struct Conditions
    {
        float daylight = 1.0f;
        float clouds = 0.0f;
        float rain = 0.0f;
        float snow = 0.0f;
        glm::vec4 season{ 0.0f, 1.0f, 0.0f, 0.0f };
        glm::vec3 sunDir{ 0.0f, 0.0f, 1.0f };
        glm::vec2 boardHalf{ 9.0f };
        float wallHeight = 0.34f;
        // Height of the top of the wall around the board at a point of it (3D map).
        std::function<float(const glm::vec2&)> wallTopAt;
        glm::vec3 snakeHead{ 0.0f };
        float wind = 0.0f;           // 0..1: butterflies land on the snake only when it is calm
    };

    // mesh, model, material, colour, casts a shadow
    using DrawFn = std::function<void(const Mesh&, const glm::mat4&, int, const glm::vec3&, bool)>;
    // centre, size (x along, y across), angle, darkness
    using ShadowFn = std::function<void(const glm::vec2&, const glm::vec2&, float, float)>;

    void init();
    void update(float dt, const Conditions& c);
    // A new board: the robin on (or landing on) the old walls flies off.
    void boardChanged();
    void draw(const DrawFn& draw) const;
    void drawShadows(const ShadowFn& shadow) const;

    // Sounds to play: a bird chirping (where), a hawk crying.
    bool takeChirp(glm::vec3* at);
    bool takeCry();

private:
    struct Butterfly { glm::vec3 pos; glm::vec3 vel; glm::vec3 target; glm::vec3 color; float phase; float retarget; };
    enum class BirdState { Away, Arriving, Perched, Leaving };

    float rnd(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng_); }
    glm::vec3 perchPoint(const Conditions& c);

    std::mt19937 rng_{ 555u };
    float time_ = 0.0f;
    std::vector<Butterfly> butterflies_;
    float butterflyPresence_ = 0.0f;
    // One butterfly sometimes rests on the snake's head.
    bool landing_ = false;
    bool landed_ = false;
    float landTime_ = 0.0f;
    float landCooldown_ = 12.0f;
    glm::vec3 lastHead_{ 0.0f };

    BirdState bird_ = BirdState::Away;
    float birdTimer_ = 8.0f;
    float birdT_ = 0.0f;
    glm::vec3 birdFrom_{ 0.0f };
    glm::vec3 birdTo_{ 0.0f };
    glm::vec3 birdPos_{ 0.0f };
    float birdYaw_ = 0.0f;
    float hopTimer_ = 1.0f;
    float peck_ = 0.0f;
    bool chirp_ = false;

    bool hawk_ = false;
    float hawkTimer_ = 30.0f;
    float hawkT_ = 0.0f;
    float hawkDuration_ = 14.0f;
    glm::vec2 hawkCentre_{ 0.0f };
    float hawkRadius_ = 7.0f;
    float hawkAngle_ = 0.0f;
    float hawkFade_ = 0.0f;
    glm::vec3 sunDir_{ 0.0f, 0.0f, 1.0f };
    bool cry_ = false;

    Mesh wing_;
    Mesh body_;
    Mesh ball_;
};

} // namespace render
