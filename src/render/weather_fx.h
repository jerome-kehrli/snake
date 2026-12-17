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

#include "game/board.h"
#include "render/gl.h"

namespace render {

class Shader;

// Water and weather on the board:
// - in heavy rain, thin waterfalls pour off the edges of the levels (3D and
//   half 3D maps), with foam at their foot, and water streams down the
//   ladders; they start one after the other and dry up after the rain;
// - hail: white pellets falling fast, bouncing on the board, the walls and
//   the snake, lying a moment before they melt;
// - spindrift: in winter, the gusts blow the snow off the wall tops in plumes;
// - frost that grows on cold clear nights and melts after sunrise;
// - fog banks rolling in from the forest on some mornings.
// The state is plain CPU logic (unit tested); init() and draw() need OpenGL.
class WeatherFx
{
public:
    // What the weather, the sky and the wind are doing.
    struct Conditions
    {
        float rain = 0.0f;         // 0..1 falling rain
        float heavy = 0.0f;        // 0..1 heavy rain (runs off the levels)
        float hail = 0.0f;         // 0..1
        float snow = 0.0f;         // 0..1 falling snow
        float snowCover = 0.0f;    // 0..1 snow on the ground
        float clouds = 0.0f;       // 0 clear .. 1 overcast
        glm::vec4 season{ 0.0f, 1.0f, 0.0f, 0.0f };   // weights of spring, summer, autumn, winter
        float daylight = 1.0f;     // 0 night .. 1 day
        float sunElevation = 0.5f; // z of the direction of the sun
        float hour = 12.0f;
        float sunrise = 6.0f;
        glm::vec2 windDir{ 1.0f, 0.0f };
        float wind = 0.0f;         // 0..1 strength of the wind (gusts)
    };
    // A ball in the way of the hail (the snake's body).
    struct Obstacle
    {
        glm::vec3 centre;
        float radius;
    };

    // A thin waterfall off the edge of a level.
    struct Fall
    {
        glm::vec3 top;           // the lip, on the edge (middle of the stream)
        glm::vec2 out;           // horizontal, from the wall towards the lower side
        float drop = 1.0f;       // height down to the level below
        float width = 0.2f;
        float threshold = 0.3f;  // how heavy the rain must be for it to run
        float dryTime = 20.0f;   // seconds it takes to dry up
        float phase = 0.0f;
        float flow = 0.0f;       // 0 dry .. 1 full
    };
    // Water streaming down a ladder rail.
    struct Stream
    {
        glm::vec3 bottom;
        float top = 1.0f;        // z of the top of the wall
        glm::vec2 in;            // towards the wall
        float width = 0.1f;
        bool rail = false;       // down a rail (else down the rock behind the rungs)
        float phase = 0.0f;
        float flow = 0.0f;
    };
    struct Pellet
    {
        glm::vec3 pos;
        glm::vec3 vel;
        float size;
        float life;              // lying: seconds before it has melted
        int bounces = 0;
        bool lying = false;
    };
    struct Mote
    {
        glm::vec3 pos;
        glm::vec3 vel;
        float life;
        float maxLife;
        float size;
    };

    WeatherFx() = default;
    ~WeatherFx();
    WeatherFx(const WeatherFx&) = delete;
    WeatherFx& operator=(const WeatherFx&) = delete;

    void init();
    // A new board: where the waterfalls, the ladder streams and the wall tops are.
    void setBoard(const snake::Board& board, float wallThickness, float wallHeight);
    // The snake's body, for the hail to bounce on (this frame).
    void setObstacles(const std::vector<Obstacle>& obstacles) { obstacles_ = obstacles; }
    void update(float dt, const Conditions& c);

    // Screenshots: the fog banks are there at once; the frost has grown.
    void forceFog() { fogForced_ = true; fogMorning_ = true; fog_ = 1.0f; fogTravel_ = radius_ + 26.0f; }
    void forceFrost() { frostForced_ = true; frost_ = 1.0f; }

    const std::vector<Fall>& falls() const { return falls_; }
    const std::vector<Stream>& streams() const { return streams_; }
    const std::vector<Pellet>& pellets() const { return pellets_; }
    const std::vector<Mote>& motes() const { return motes_; }
    const std::vector<glm::vec4>& wallTops() const { return wallTops_; }
    // How much water runs: the fullest waterfall or stream (0..1).
    float flow() const;
    // 0..1: frost grown over the stones and the puddles.
    float frost() const { return frost_; }
    bool frostyNight() const { return frostyNight_; }
    // The fog banks: how thick (0..1), the drift of their pattern, how far
    // they have come in from the forest (along the wind), how high they lie.
    float fog() const { return fog_; }
    bool fogMorning() const { return fogMorning_; }
    glm::vec2 fogDrift() const { return fogDrift_; }
    glm::vec2 fogDir() const { return fogDir_; }
    float fogFront() const;
    glm::vec2 fogLayer() const;      // base and top of the layer
    // How thick the banks are where they lie (they thin out as they lift).
    float fogDensity() const { return fog_ * (1.0f - 0.7f * fogLift_); }
    float spindrift() const { return spindrift_; }

    // The pattern of the fog banks: tiling noise, size x size bytes, for a
    // texture 64 cells wide (masses of about 9 cells, billowing edges).
    static std::vector<unsigned char> fogBankPattern(int size);
    // The frost crystals, size x size RGBA, tiling over 4 x 4 cells of the
    // surface: r how grown the frost must be to reach a point (0..255 for
    // 0..1), g the crystal lines there (fronds of six branches with barbs).
    static std::vector<unsigned char> frostPattern(int size);

    // `light`: the colour a white thing has in this light (display values).
    void draw(Shader& water, Shader& points, const glm::mat4& viewProj, float pointScale, const glm::vec3& cameraPos,
              const glm::vec3& light, float time);

private:
    float rnd(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng_); }
    float surfaceZ(const glm::vec2& p) const;
    void updateWater(float dt, const Conditions& c);
    void updateHail(float dt, const Conditions& c);
    void updateSpindrift(float dt, const Conditions& c);
    void updateFrost(float dt, const Conditions& c);
    void updateFog(float dt, const Conditions& c);
    void decideNight(const Conditions& c);
    void decideMorning(const Conditions& c);

    std::vector<Fall> falls_;
    std::vector<Stream> streams_;
    std::vector<Pellet> pellets_;
    std::vector<Mote> motes_;           // spindrift
    struct Plume { int source; float left; float strength; };
    std::vector<Plume> plumes_;         // the wall tops the gusts blow the snow off now
    std::vector<Mote> spray_;           // at the foot of the waterfalls
    std::vector<glm::vec4> wallTops_;   // spindrift sources: x, y, z, and the way the top faces (angle)
    std::vector<Obstacle> obstacles_;
    std::vector<int> levels_;
    int width_ = 0;
    int height_ = 0;
    bool terraced_ = false;
    float wallThickness_ = 0.34f;
    float wallHeight_ = 0.34f;
    float radius_ = 9.0f;

    float hailSpawn_ = 0.0f;
    float time_ = 0.0f;
    float spindrift_ = 0.0f;

    float frost_ = 0.0f;
    bool frostyNight_ = false;
    bool frostForced_ = false;
    float fog_ = 0.0f;
    bool fogMorning_ = false;
    bool fogForced_ = false;
    float fogTravel_ = 0.0f;
    float fogLift_ = 0.0f;
    glm::vec2 fogDrift_{ 0.0f };
    glm::vec2 fogDir_{ 1.0f, 0.0f };
    float lastHour_ = -1.0f;

    std::mt19937 rng_{ 6060u };
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    std::vector<float> buffer_;
};

} // namespace render
