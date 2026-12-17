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
#include <vector>

#include "game/board.h"
#include "game/types.h"

namespace snake {

// Everything the auto-pilot needs to know about the world. It is a plain
// snapshot so that the auto-pilot can be unit-tested and can simulate moves.
struct Food
{
    Cell cell;
    int grow = 1;            // cells added to the snake when eaten
    int value = 1;           // points
};

struct WorldView
{
    const Board* board = nullptr;  // the shape of the board (flat or 3D)
    std::vector<uint8_t> blocked;  // one per cell of the board: rocks (may be empty)
    std::vector<int> freeAfter;    // one per cell (may be empty): busy for that many moves (the other snake)
    std::vector<Cell> body;  // body[0] is the head
    int growPending = 0;     // number of steps during which the tail stays
    std::vector<Food> foods; // foods[0] is the apple, then the bonus items
    Pose head;               // the head: what it lies on, how it entered its cell
};

struct AutopilotDecision
{
    Dir dir = Dir::Up;       // the way out of the head cell (along what the head lies on)
    std::vector<Cell> path;  // planned path (head excluded), for display
    enum class Kind { Apple, FollowTail, Survive, Desperate } kind = Kind::Desperate;
};

// The auto-pilot.
//
// The original 2010 engine ran Dijkstra towards the apple with costs that keep
// the snake close to its own body. It did not check whether the snake would be
// able to get out after eating, so it trapped itself quickly.
//
// This one keeps the idea of a shortest path towards the apple, but:
//   1. obstacles are time-aware: a body cell becomes free when the tail
//      leaves it, so paths may go through the snake's own tail,
//   2. before following a path, it simulates eating the apple and checks that
//      the snake can still reach its own tail afterwards (a snake that can
//      always reach its tail can never get trapped),
//   3. otherwise it follows its tail, taking the longest safe route,
//   4. if even that is impossible, it moves to the largest free area.
//
// Bonus items (golden apple, mouse) are taken when they are reasonably close
// and just as safe; they are worth more but do not stay long.
class Autopilot
{
public:
    AutopilotDecision decide(const WorldView& world, int stepsSinceLastApple) const;
};

} // namespace snake
