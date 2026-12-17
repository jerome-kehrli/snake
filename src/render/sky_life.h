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
#include "render/shader.h"

namespace render {

// Life in the sky, now and then:
//  - starlings at dusk in autumn: a murmuration of a few hundred birds,
//    swirling as one, the flock stretching, folding and turning;
//  - a skein of geese passing high up in spring and autumn, in a V, honking;
//  - bats flitting about at night in the warm seasons, around the lamps too.
// They are simulated on the CPU (cheap, field driven rather than with
// neighbours) and drawn in a single instanced draw call: a tiny bird mesh
// whose wings beat in the vertex shader.
class SkyLife
{
public:
    enum class Kind { Starlings, Geese, Bats };

    struct Conditions
    {
        float night = 0.0f;          // 0 day .. 1 night
        float daylight = 1.0f;
        float dusk = 0.0f;           // 0..1: the evening, around sunset
        glm::vec4 season{ 0.0f, 1.0f, 0.0f, 0.0f };   // spring, summer, autumn, winter
        float rain = 0.0f;
        float snow = 0.0f;
        glm::vec3 cameraPos{ 0.0f, -20.0f, 10.0f };
        glm::vec3 cameraForward{ 0.0f, 1.0f, -0.3f };
        glm::vec3 cameraUp{ 0.0f, 0.3f, 1.0f };       // the top of the screen
        float tanHalfFov = 0.45f;                     // vertical
        float extent = 9.0f;         // half the size of the board
        glm::vec3 lamps[4]{};        // the lanterns of the street lamps
        float lampOn[4]{};           // 0..1
        float detail = 1.0f;         // 0..1: fewer starlings at lower quality
    };

    // One bird to draw (also what the tests look at).
    struct Instance
    {
        glm::vec3 pos;
        float scale;
        glm::vec3 forward;           // unit
        float flap;                  // wing beat phase (radians)
        float span;                  // wing span factor
        float neck;                  // neck length factor (geese)
        float flapAmp;               // amplitude of the beat
        float kind;                  // 0 starling, 1 goose, 2 bat
    };

    ~SkyLife();
    void init();
    void update(float dt, const Conditions& c);
    // Starts one now, whatever the hour or the season (screenshots, tests).
    void force(Kind k);
    bool active(Kind k) const;
    bool anyActive() const { return active(Kind::Starlings) || active(Kind::Geese) || active(Kind::Bats); }
    const std::vector<Instance>& instances() const { return instances_; }
    // The geese honk (once in a while, far up): where.
    bool takeHonk(glm::vec3* at);

    struct Light
    {
        glm::vec3 cameraPos{ 0.0f };
        glm::vec3 sunDir{ 0.0f, 0.0f, 1.0f };
        glm::vec3 sunColor{ 1.0f };
        glm::vec3 ambient{ 0.3f };
        glm::vec3 fogColor{ 0.7f };
        float fogDensity = 0.05f;
        float fogStart = 30.0f;
        glm::vec3 lamps[4]{};
        float lampOn[4]{};
        glm::vec3 lampColor{ 0.0f };
    };
    // One instanced draw call; nothing at all when the sky is empty.
    void draw(const glm::mat4& viewProj, const Light& light);

private:
    struct Starling { glm::vec3 pos; glm::vec3 vel; glm::vec3 home; float phase; float rate; bool gone; };
    struct Bat { glm::vec3 pos; glm::vec3 vel; glm::vec3 target; float retarget; float phase; int lamp; };

    float rnd(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng_); }
    // A point in view: that far (horizontally) through the point of the
    // screen at height screenY (-1 bottom .. 1 top), not lower than minZ.
    glm::vec3 aheadPoint(const Conditions& c, float distance, float screenY, float minZ) const;
    // Moves `anchor` round the camera towards aheadPoint (rate: 1/s).
    void followView(glm::vec3& anchor, const Conditions& c, float dist, float screenY, float minZ, float rate, float dt) const;
    void startStarlings(const Conditions& c);
    void startGeese(const Conditions& c);
    void startBats(const Conditions& c);
    void updateStarlings(float dt, const Conditions& c);
    void updateGeese(float dt, const Conditions& c);
    void updateBats(float dt, const Conditions& c);
    void buildInstances();

    std::mt19937 rng_{ 4242u };
    float time_ = 0.0f;
    std::vector<Instance> instances_;
    Conditions last_;
    bool forced_[3]{ false, false, false };
    bool pending_[3]{ false, false, false };   // forced, to start at the next update

    // The murmuration.
    std::vector<Starling> starlings_;
    bool starlingsOn_ = false;
    bool starlingsLeaving_ = false;
    float starlingTimer_ = 12.0f;    // till the flock comes (at dusk)
    float starlingTime_ = 0.0f;      // since it came
    float starlingDuration_ = 70.0f;
    bool starlingsToday_ = false;    // once per evening
    glm::vec3 flockCentre_{ 0.0f };
    glm::vec3 flockAnchor_{ 0.0f };
    glm::vec3 roost_{ 0.0f };
    float swirl_ = 0.0f;             // the flock turns round...
    float swirlSpeed_ = 0.45f;       // ... one way, then the other
    float shapeSeed_ = 0.0f;

    // The skein of geese.
    bool geeseOn_ = false;
    float geeseTimer_ = 40.0f;
    float geeseT_ = 0.0f;            // distance flown
    float geeseLength_ = 120.0f;
    int geeseCount_ = 9;
    glm::vec3 geeseStart_{ 0.0f };
    glm::vec3 geeseMid_{ 0.0f };     // the middle of their way across the view
    float geeseDist_ = 30.0f;
    float geeseY_ = 0.85f;
    glm::vec3 geeseHeading_{ 1.0f, 0.0f, 0.0f };
    float geesePhase_[16]{};
    int honks_ = 0;
    bool honk_ = false;
    glm::vec3 honkAt_{ 0.0f };

    // Bats.
    std::vector<Bat> bats_;
    bool batsOn_ = false;
    bool batsLeaving_ = false;
    float batTimer_ = 6.0f;
    float batTime_ = 0.0f;
    float batDuration_ = 60.0f;

    // GL.
    Shader shader_;
    bool ready_ = false;
    GLuint vao_ = 0;
    GLuint meshVbo_ = 0;
    GLuint instanceVbo_ = 0;
    int meshVertices_ = 0;
};

} // namespace render
