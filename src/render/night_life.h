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

namespace render {

// The frogs' chorus on rainy nights: a few frogs come out in the grass along
// the walls of the board and croak together, in waves, each one puffing out
// its vocal sac as it croaks. (CPU side only: the renderer draws them.)
class NightChorus
{
public:
    struct Conditions
    {
        float night = 0.0f;               // 0 day .. 1 night
        float rain = 0.0f;                // 0..1
        glm::vec2 boardHalf{ 9.0f };      // half the board, without the walls
        float wall = 0.34f;               // thickness of the walls
        std::function<float(const glm::vec2&)> groundZ;   // height of the ground (may be empty: 0)
        glm::vec3 snakeHead{ 0.0f, 0.0f, -100.0f };
    };

    struct Frog
    {
        glm::vec3 pos{ 0.0f };
        float yaw = 0.0f;
        float sac = 0.0f;                 // 0..1: the vocal sac blown up
        float present = 0.0f;             // 0..1: out of the grass
        float hop = 0.0f;                 // 0..1 a hop in progress (0: sitting)
        glm::vec3 hopFrom{ 0.0f };
        glm::vec3 hopTo{ 0.0f };
        float offset = 0.0f;              // its place in the waves of the chorus
        float period = 0.5f;              // time between two croaks of its own
    };

    void update(float dt, const Conditions& c);
    // The chorus starts now (screenshots), whatever the weather.
    void force();
    // A board of another size: the frogs along the old walls go, and come
    // back along the new ones a little later (if it still rains at night).
    void boardChanged()
    {
        frogs_.clear();
        on_ = false;
        leaving_ = false;
        chorus_ = false;
        startTimer_ = rnd(2.0f, 6.0f);
    }
    bool active() const { return on_; }
    const std::vector<Frog>& frogs() const { return frogs_; }
    // The vocal sac (0..1) of a frog croaking along with the chorus, or on
    // its own in the rain (the frog on the board): `seed` picks its rhythm.
    float sac(float seed, float time) const;
    // A wave of croaks starts: the sound to play (where the frogs are).
    bool takeChorus(glm::vec3* at);
    // 0..1 how far into the current wave (< 0: between two waves).
    float wave() const { return waveT_ < kWave ? waveT_ / kWave : -1.0f; }

    static constexpr float kWave = 2.6f;      // a wave of croaks (as long as the sound)
    static constexpr float kCroak = 0.32f;    // one croak: the sac swells and empties

private:
    float rnd(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng_); }
    void start(const Conditions& c);
    static float croakShape(float u);

    std::mt19937 rng_{ 9191u };
    std::vector<Frog> frogs_;
    bool on_ = false;
    bool forced_ = false;
    bool pending_ = false;   // forced: starts at the next update
    bool leaving_ = false;
    float startTimer_ = 8.0f;
    float waveTimer_ = 1.0f;
    float waveT_ = 99.0f;
    bool chorus_ = false;
    glm::vec3 chorusAt_{ 0.0f };
    Conditions last_;
};

// The owl, between its hunts at night: it sits on a branch of a tree near
// the board, turns its head about, blinks, and takes off from there to hunt
// (the game's eagle, at night, see snake::Game::setOwlPerch). Back from a
// hunt, it flies to its branch again.
class PerchedOwl
{
public:
    // The branch it sits on (the tip, where its feet are) and which way it faces.
    void setPerch(const glm::vec3& at, float yaw)
    {
        perch_ = at;
        yaw_ = yaw;
        hasPerch_ = true;
    }
    bool hasPerch() const { return hasPerch_; }
    const glm::vec3& perch() const { return perch_; }
    float yaw() const { return yaw_; }

    // night: 0..1; hunting: the game's owl is out (it is drawn by the game
    // then); `look`: something moving to watch (the snake's head).
    void update(float dt, float night, bool hunting, const glm::vec3& look);
    // Shown on its branch (or flying back to it).
    bool visible() const { return hasPerch_ && shown_ && !hunting_; }
    float headYaw() const { return headYaw_; }        // relative to its body
    float blink() const { return blink_; }            // 0 open .. 1 closed
    // Flying back to the branch: position, heading, and 0..1 (1 landed).
    bool returning() const { return returnT_ < 1.0f; }
    glm::vec3 position() const;
    float flightYaw() const;
    float time() const { return time_; }

private:
    glm::vec3 perch_{ 0.0f };
    float yaw_ = 0.0f;
    bool hasPerch_ = false;
    bool shown_ = false;
    bool hunting_ = false;
    float time_ = 0.0f;
    float headYaw_ = 0.0f;
    float headTarget_ = 0.0f;
    float headTimer_ = 1.0f;
    float blinkTimer_ = 2.5f;
    float blinkAt_ = -10.0f;
    float blink_ = 0.0f;
    float returnT_ = 1.0f;
    glm::vec3 returnFrom_{ 0.0f };
    std::mt19937 rng_{ 31u };
};

} // namespace render
