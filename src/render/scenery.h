// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#pragma once

// The scenery around the board (CPU side, no OpenGL): a cottage at the edge
// of the forest, a pond in the meadow, the glow of a distant town, the
// weather vane on one of the street lamps, and two fenced paddocks (cows and
// sheep). Where they go changes with every game; they never stand on the
// board nor between it and the cameras.

#include <cstdint>
#include <vector>

#include <glm/glm.hpp>

#include "render/mesh.h"

namespace render::scenery {

// Something already standing around the board (a tree): centre and radius.
struct Obstacle
{
    glm::vec2 pos{ 0.0f };
    float radius = 0.0f;
};

// Size of the cottage (local frame: x along the front, y towards the back,
// the door on the front, at y = -kCottageHalfDepth).
constexpr float kCottageHalfWidth = 1.7f;
constexpr float kCottageHalfDepth = 1.25f;
constexpr float kCottageWallHeight = 1.75f;
constexpr float kCottageRidge = 3.05f;
// Room kept around it (trees and rocks are cleared, the grass does not grow).
constexpr float kCottageClearance = 2.6f;

// A fenced paddock: a rectangle (local x along its long side) turned by
// `yaw` around its centre.
struct Paddock
{
    glm::vec2 centre{ 0.0f };
    glm::vec2 half{ 1.0f };
    float yaw = 0.0f;
    int gate = 1;            // the side with the gate (towards the board): local +y (1) or -y (-1)
};
// The paddocks lie this far beyond the walls (all of them: the orchard grows
// from 1 to 4 cells out), the horses wander in this ring.
constexpr float kPaddockMinEdge = 5.2f;
constexpr float kPaddockMaxEdge = 12.0f;
constexpr float kMeadowMinEdge = 4.8f;
constexpr float kMeadowMaxEdge = 10.5f;

// Where the things go for one game.
struct Layout
{
    bool valid = false;
    glm::vec2 cottage{ 0.0f };   // centre of the cottage
    float cottageYaw = 0.0f;     // radians: local -y (the front) turned towards the board
    int roofKind = 0;            // 0 red tiles, 1 slate, 2 thatch
    int paintKind = 0;           // colour of the door and shutters
    glm::vec2 pond{ 0.0f };      // centre of the pond
    float pondRadius = 2.2f;     // mean radius
    glm::vec4 pondShape{ 0.0f }; // two harmonics of the shore: amplitude, phase, amplitude, phase
    float townAzimuth = 0.0f;    // radians: the direction of the town on the horizon
    int vaneLamp = 0;            // the lamp (0..3) that carries the weather vane
    bool farm = false;           // the paddocks found a place
    Paddock cows;
    Paddock sheep;
    uint32_t seed = 0;
};

// Distance from the board (half size `half`) to a point outside it: how far
// beyond the nearest wall (negative inside).
float edgeDistance(const glm::vec2& p, const glm::vec2& half);

// Picks the places for a game: the cottage at the edge of the forest (trees
// behind it, none on it), the pond in the open meadow, the town anywhere.
Layout place(uint32_t seed, const glm::vec2& boardHalf, const std::vector<Obstacle>& trees);

// The shore of the pond: its radius in the direction `angle` (without the
// small noise the shader adds).
float pondRadiusAt(const Layout& l, float angle);
// > 0 inside the pond (water), < 0 outside, in world units from the shore.
float pondDepth(const Layout& l, const glm::vec2& p);
// True when the point is within `margin` of the cottage's walls.
bool nearCottage(const Layout& l, const glm::vec2& p, float margin);
// A point in the paddock's frame, and back.
glm::vec2 paddockLocal(const Paddock& p, const glm::vec2& world);
glm::vec2 paddockWorld(const Paddock& p, const glm::vec2& local);
// How far inside the fence a point is (negative outside).
float paddockInside(const Paddock& p, const glm::vec2& world);

// What stands in the meadow and the forest besides the scenery: the tree
// trunks and the big rocks (`firm`: never walked through) and the smaller
// rocks (`loose`: gone round when there is a way, stepped over otherwise).
struct MeadowObstacles
{
    std::vector<Obstacle> firm;
    std::vector<Obstacle> loose;
};

// The way of an animal of the forest across the meadow, from the edge of
// the board out into the forest (it comes in along it backwards, and the
// same way when it turns back): straight out with a wavy track, bent round
// the paddocks, the pond, the cottage, the tree trunks and the rocks when
// they are in the way. Planned once: the least detour on a lattice (always
// going away from the board, it may weave between the trees), smoothed,
// then walked at an even pace.
class MeadowWay
{
public:
    // `start`: the cell at the edge of the board, `out`: away from the board
    // (unit), `clearance`: how far it keeps from the fences, the water and
    // the walls, `body`: how far from the trunks and the rocks (half the
    // width of the animal, and some room).
    void plan(const Layout& l, const MeadowObstacles& o, const glm::vec2& start, const glm::vec2& out, float clearance,
              float body);
    // (with nothing but the scenery in the way)
    void plan(const Layout& l, const glm::vec2& start, const glm::vec2& out, float clearance)
    {
        plan(l, MeadowObstacles(), start, out, clearance, 0.0f);
    }
    // The point `s` along it (walked from the board: as long as the walk).
    glm::vec2 at(float s) const;
    // How far it goes aside of its wavy track, at most (0: straight out).
    float shift() const { return shift_; }
    // The smallest distance kept from the paddocks, the pond and the cottage
    // (>= clearance when the way found is clear).
    float margin() const { return margin_; }
    // The smallest distance kept from the firm obstacles (their edge: >=
    // body when clear, >= kTouch * body where it must squeeze past) and from
    // the loose ones (>= body when clear).
    float firmRoom() const { return firmRoom_; }
    float looseRoom() const { return looseRoom_; }
    // Out of sight and beyond, where the animals come from and go (see
    // kOffstage in game.cpp: 60 cells, and the wild snake's length).
    static constexpr float kLength = 72.0f;   // beyond it, straight on
    static constexpr float kStraight = 0.5f;  // straight out to the wall, so far
    // Where it cannot keep `body` from the firm obstacles, it keeps at least
    // this much of it (it brushes past).
    static constexpr float kTouch = 0.6f;

private:
    static constexpr float kStep = 0.1f;
    std::vector<glm::vec2> points_;   // every kStep along the way
    float shift_ = 0.0f;
    float margin_ = 0.0f;
    float firmRoom_ = 0.0f;
    float looseRoom_ = 0.0f;
};

// The cottage, built in its local frame (faceted: flat normals).
struct CottageMeshes
{
    MeshData walls;      // plaster
    MeshData timber;     // corner posts, beams, window frames
    MeshData roof;
    MeshData stone;      // foundation and chimney
    MeshData wood;       // the door and the shutters (painted)
    MeshData glass;      // the window panes (lit at night)
    glm::vec3 chimneyTop{ 0.0f };            // where the smoke comes out
    std::vector<glm::vec3> windows;          // centre of each window, on the wall
    std::vector<glm::vec3> windowNormals;    // out of the wall
};
CottageMeshes buildCottage();

// The weather vane: the fixed part (spindle, arms, the N, E, S, W letters,
// +y being north) and the arrow that turns (pointing along +x, pivot at 0).
MeshData vaneFixed();
MeshData vaneArrow();
constexpr float kVaneArrowHeight = 0.95f;   // above the top of the pole

// The plants of the pond, in its local frame (centre at 0): `group` 0..3 is
// the side of the pond (each side sways on its own).
struct PondPlants
{
    MeshData reeds[4];       // reed blades and cattail stems
    MeshData cattails[4];    // the brown heads
    MeshData pads;           // lily pads
    MeshData petals;         // water lily flowers
    MeshData hearts;         // their yellow centres
    std::vector<glm::vec3> stones;   // x, y (local), size: stones on the shore
};
constexpr float kReedHeight = 1.35f;
PondPlants buildPondPlants(const Layout& l);

// The weather vane turns into the wind with some lag, and swings about in
// the gusts.
struct Vane
{
    float angle = 0.0f;      // radians: where the arrow points
    float velocity = 0.0f;
    float time = 0.0f;
    // `windDir`: where the wind blows to (unit); `strength` 0..1.
    void update(float dt, const glm::vec2& windDir, float strength);
};
// The angle the vane points to in a steady wind: into the wind.
float vaneTarget(const glm::vec2& windDir);
// a - b, wrapped to -pi..pi.
float angleDelta(float a, float b);

// How much the chimney smokes (puffs per second): more in the cold seasons
// and in the evening, less in the rain. `season`: spring, summer, autumn,
// winter weights; `hour` 0..24.
float smokeRate(const glm::vec4& season, float hour, float rain);
// How bright the cottage windows are (0..1): at night and in dark storms.
float windowLight(float night, float clouds, float rain);
// The glow of the town on the horizon (0..1): at night, stronger when
// cloudy (the clouds reflect it).
float townGlow(float night, float clouds, float rain);
// How frozen the pond is (target 0..1): in winter.
float pondFreeze(const glm::vec4& season, float snowCover);
// How far the water has gone down (0..1): late summer and autumn.
float pondDrop(const glm::vec4& season);

} // namespace render::scenery
