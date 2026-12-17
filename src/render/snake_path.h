// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#pragma once

#include <deque>
#include <vector>

#include <glm/glm.hpp>

#include "game/game.h"
#include "render/mesh.h"

namespace render {

// World position of the centre of a board cell (board centred on the origin).
glm::vec2 cellCenter(const snake::GameConfig& cfg, snake::Cell c);
// A direction as a vector.
glm::vec3 dirVec3(snake::Dir d);
// Centre of the cube of a cell, in the world.
glm::vec3 voxelCenter(const snake::Board& b, snake::Cell c);
// Where things lie in a cell: on the ground, or else against its wall.
glm::vec3 cellBase(const snake::Board& b, snake::Cell c);
// The way out of that surface (+z on the ground).
glm::vec3 cellUp(const snake::Board& b, snake::Cell c);
// A frame on that surface: z along cellUp, x and y along the surface.
glm::mat4 cellFrame(const snake::Board& b, snake::Cell c);

// The continuous centre line of the snake.
//
// Inside each cell the snake follows a straight line, a quarter circle (it
// turns), or a curve up a wall (it starts climbing), from the edge it entered
// by to the edge it leaves by, and goes round the edges of the walls in small
// arcs. The line runs kLift above the surfaces. The head is `progress` along
// its cell; any point of the body is addressed by its distance `s` behind the
// head, measured in cells.
class SnakePath
{
public:
    static constexpr float kLift = 0.22f;

    void update(const snake::Game& game, int snake = 0);
    // A body along any cells on the ground, head first (the wild snake: it
    // comes from the forest, so cells may be outside the board; it goes over
    // the low wall, `wallLift` high). Where `ground` gives points for a cell
    // (on the ground, from where it enters the cell to where it leaves it),
    // the body follows them instead (its way in the meadow).
    void setCells(const snake::Board& board, const std::vector<snake::Cell>& cells, float progress, float length,
                  double travelled, float wallLift, const std::vector<std::vector<glm::vec2>>* ground = nullptr);

    // Point at distance s behind the head, the direction of motion, and the
    // way out of the surface the snake lies on there.
    glm::vec3 point(float s, glm::vec3* direction = nullptr, glm::vec3* up = nullptr) const;

    float length() const { return length_; }          // head to tail tip
    double travelled() const { return travelled_; }   // material coordinate of the head
    // The cell of the head (what it lies on, where it goes); null if none.
    const snake::Segment* head() const { return trail_.empty() ? nullptr : &trail_.front(); }
    float progress() const { return progress_; }

private:
    struct Sample
    {
        glm::vec3 p;
        glm::vec3 up;
        float d;   // length from the start of the cell
    };
    void buildCell(size_t k, const glm::vec3& centre, snake::StepKind kind);

    std::deque<snake::Segment> trail_;
    std::vector<std::vector<Sample>> cells_;
    float progress_ = 0.0f;
    float length_ = 0.0f;
    double travelled_ = 0.0;
};

struct BodyStyle
{
    float radius = 0.30f;
    float time = 0.0f;
    float wiggle = 0.05f;            // lateral undulation amplitude
    std::vector<float> bulges;       // swallowed apples, distance from the head
    std::vector<float> bulgeSizes;   // how big each one is (1 an apple)
    float crumble = 0.0f;            // 0..1: part of the body gone (death), from the tail
    float shiver = 0.0f;             // 0..1: cold
    float skid = 0.0f;               // 0..1: wet ground, the body swings wide in the turns (looks only)
    // On the walls of the 3D map.
    float headLift = 0.0f;           // the head and neck move away from the surface (pushing off)
    float climbWave = 0.0f;          // extra undulation near the head (climbing)
    float sag = 0.0f;                // going along a wall, the body hangs a little between its holds
};

// Sweeps an elliptic cross-section along the path: neck, round body, long
// tapering tail. u follows the body (material coordinate), v goes around it
// (0.25 on the back, 0.75 on the belly).
void buildBody(const SnakePath& path, const BodyStyle& style, MeshData& out);

// Radius of the body at distance s behind the head (without bulges).
float bodyRadius(const SnakePath& path, const BodyStyle& style, float s);

} // namespace render
