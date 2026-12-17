// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================
#pragma once

#include <cstdint>
#include <random>
#include <vector>

#include "game/types.h"

namespace snake {

// Where the snake is: its cell, the side of the cell it lies against
// ("down": Sink on the ground, towards the wall while it climbs), and the
// direction it goes (always along that surface).
struct Pose
{
    Cell cell;
    Dir down = Dir::Sink;
    Dir heading = Dir::Up;
};

// How a move goes from one cell to the next one.
enum class StepKind : uint8_t
{
    Flat,           // on the same surface
    Concave,        // a wall ahead: the snake climbs it (or reaches the floor at its foot)
    Convex,         // the surface ends: the snake goes over the edge
    ConcaveConvex,  // a step one cell high: up the wall and over its top at once
    Out,            // off the board: the snake hits the outer wall
};

struct StepResult
{
    Pose to;
    StepKind kind = StepKind::Out;
};

// The shape of the board.
//
// The flat board is the original one. The 3D map is cut into four rectangles
// (the cuts change every game), each one at its own level. The walls between
// the levels are made of cells too, and the snake crawls on them: a column of
// ground x, y is solid from the bottom up to level(x, y), and the snake lives
// in the cells of air that touch something solid.
class Board
{
public:
    Board() { makeFlat(18, 18, false); }

    void makeFlat(int width, int height, bool wrap);
    // \p ladders: the "half 3D" map, where the walls can only be climbed on
    // ladders (two per wall).
    void makeTerraced(int width, int height, std::mt19937& rng, bool ladders = false);

    int width() const { return width_; }
    int height() const { return height_; }
    bool wrap() const { return wrap_; }
    bool terraced() const { return terraced_; }
    int maxLevel() const { return maxLevel_; }
    // Changes every time a board is made: the renderer rebuilds the terrain.
    unsigned revision() const { return revision_; }
    int cutX() const { return cutX_; }
    int cutY() const { return cutY_; }

    // A ladder up a wall: it stands on cell x, y (the lower side) and leans
    // against the wall in direction \p toward.
    struct Ladder
    {
        int x = 0;
        int y = 0;
        Dir toward = Dir::Up;
        int bottom = 0;   // level of the ground at its foot
        int top = 0;      // level of the top of the wall
    };
    bool hasLadders() const { return ladderMode_; }
    const std::vector<Ladder>& ladders() const { return ladders_; }
    bool ladderAt(int x, int y, Dir toward) const;

    // Height of the ground of a column of the board (0 on the flat board).
    int level(int x, int y) const { return levels_[static_cast<size_t>(y * width_ + x)]; }
    bool insideXY(Cell c) const { return c.x >= 0 && c.y >= 0 && c.x < width_ && c.y < height_; }
    bool solid(Cell c) const { return insideXY(c) && c.z < level(c.x, c.y); }

    // Cells the snake can be in, numbered from 0.
    int id(Cell c) const
    {
        if (!insideXY(c) || c.z < 0 || c.z > maxLevel_) return -1;
        return index_[static_cast<size_t>((c.z * height_ + c.y) * width_ + c.x)];
    }
    bool walkable(Cell c) const { return id(c) >= 0; }
    int nodeCount() const { return static_cast<int>(nodes_.size()); }
    const std::vector<Cell>& nodes() const { return nodes_; }

    // Lies on top of the ground (and not on a wall).
    bool onTop(Cell c) const { return insideXY(c) && c.z == level(c.x, c.y); }
    // Touches a wall on one of its sides.
    bool againstWall(Cell c) const;
    // An open cell on top of the ground: rocks, mice and frogs go there.
    bool openTop(Cell c) const { return onTop(c) && !againstWall(c); }
    // The surface a cell is drawn against: the ground, or else a wall.
    Dir primaryDown(Cell c) const;

    // One move from pose p in direction d (d along the surface p lies on).
    StepResult step(const Pose& p, Dir d) const;
    // Arrow keys are directions on the map; on a wall, pushing towards the
    // wall climbs it and pushing away from it goes down.
    static Dir mapInput(Dir key, Dir down);
    // The cells reachable in one move from c, whatever it lies on.
    void neighbours(Cell c, std::vector<Cell>& out) const;
    // Where a snake of that length starts: going Up, on a top, with room ahead.
    Pose startPose(int length) const { return startPose(length, 0, 1); }
    // With two snakes: the second one starts elsewhere, going Down.
    Pose startPose(int length, int slot, int snakes) const;

private:
    void buildNodes();
    Cell forward(Cell c, Dir d) const
    {
        const Cell n = snake::step(c, d);
        return wrap_ ? wrapCell(n, width_, height_) : n;
    }

    int width_ = 0;
    int height_ = 0;
    bool wrap_ = false;
    bool terraced_ = false;
    bool ladderMode_ = false;
    std::vector<Ladder> ladders_;
    int maxLevel_ = 0;
    int cutX_ = 0;
    int cutY_ = 0;
    unsigned revision_ = 0;
    std::vector<int> levels_;
    std::vector<int> index_;
    std::vector<Cell> nodes_;
};

} // namespace snake
