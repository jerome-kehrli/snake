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

namespace snake {

// Same convention as the original game: UP is +y, RIGHT is +x. On the 3D
// map the snake also climbs: RISE is +z, SINK is -z.
enum class Dir : uint8_t { Up, Left, Down, Right, Rise, Sink };

constexpr Dir kAllDirs[4] = { Dir::Up, Dir::Left, Dir::Down, Dir::Right };
constexpr Dir kAllDirs3[6] = { Dir::Up, Dir::Left, Dir::Down, Dir::Right, Dir::Rise, Dir::Sink };

inline int dirX(Dir d) { return d == Dir::Right ? 1 : (d == Dir::Left ? -1 : 0); }
inline int dirY(Dir d) { return d == Dir::Up ? 1 : (d == Dir::Down ? -1 : 0); }
inline int dirZ(Dir d) { return d == Dir::Rise ? 1 : (d == Dir::Sink ? -1 : 0); }
inline bool isVertical(Dir d) { return d == Dir::Rise || d == Dir::Sink; }

inline Dir opposite(Dir d)
{
    switch (d) {
    case Dir::Up:    return Dir::Down;
    case Dir::Down:  return Dir::Up;
    case Dir::Left:  return Dir::Right;
    case Dir::Right: return Dir::Left;
    case Dir::Rise:  return Dir::Sink;
    default:         return Dir::Rise;
    }
}

inline bool isOpposite(Dir a, Dir b) { return opposite(a) == b; }
// Two directions at a right angle.
inline bool isPerpendicular(Dir a, Dir b) { return a != b && !isOpposite(a, b); }

// The direction to the left (side -1) or right (+1) of `heading`, for a snake
// lying against `down`.
inline Dir turned(Dir heading, Dir down, int side)
{
    // up x heading points left (x east, y north, z up).
    const int ux = -dirX(down), uy = -dirY(down), uz = -dirZ(down);
    const int hx = dirX(heading), hy = dirY(heading), hz = dirZ(heading);
    int lx = uy * hz - uz * hy, ly = uz * hx - ux * hz, lz = ux * hy - uy * hx;
    if (side > 0) { lx = -lx; ly = -ly; lz = -lz; }
    if (lx > 0) return Dir::Right;
    if (lx < 0) return Dir::Left;
    if (ly > 0) return Dir::Up;
    if (ly < 0) return Dir::Down;
    return lz > 0 ? Dir::Rise : Dir::Sink;
}

// A cell of the board. On the 3D map it is a cube of air the snake can be
// in: z is its level (0 on the ground).
struct Cell
{
    int x = 0;
    int y = 0;
    int z = 0;

    bool operator==(const Cell& o) const { return x == o.x && y == o.y && z == o.z; }
    bool operator!=(const Cell& o) const { return !(*this == o); }
};

inline Cell step(Cell c, Dir d) { return Cell{ c.x + dirX(d), c.y + dirY(d), c.z + dirZ(d) }; }

// Brings a cell back onto a w x h board whose edges are connected.
inline Cell wrapCell(Cell c, int w, int h)
{
    c.x = ((c.x % w) + w) % w;
    c.y = ((c.y % h) + h) % h;
    return c;
}

} // namespace snake
