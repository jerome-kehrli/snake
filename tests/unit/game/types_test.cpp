// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/game/types.h (directions, cells, turning, wrapping).

#include <gtest/gtest.h>

#include "game/types.h"

using namespace snake;

TEST(Types, DirectionVectorsAreUnitAndAxisAligned)
{
    for (Dir d : kAllDirs3) {
        const int len = std::abs(dirX(d)) + std::abs(dirY(d)) + std::abs(dirZ(d));
        EXPECT_EQ(len, 1) << static_cast<int>(d);
    }
    EXPECT_EQ(dirY(Dir::Up), 1);
    EXPECT_EQ(dirX(Dir::Left), -1);
    EXPECT_EQ(dirY(Dir::Down), -1);
    EXPECT_EQ(dirX(Dir::Right), 1);
    EXPECT_EQ(dirZ(Dir::Rise), 1);
    EXPECT_EQ(dirZ(Dir::Sink), -1);
}

TEST(Types, OppositeIsAnInvolutionAndNegatesTheVector)
{
    for (Dir d : kAllDirs3) {
        const Dir o = opposite(d);
        EXPECT_EQ(opposite(o), d);
        EXPECT_EQ(dirX(o), -dirX(d));
        EXPECT_EQ(dirY(o), -dirY(d));
        EXPECT_EQ(dirZ(o), -dirZ(d));
        EXPECT_TRUE(isOpposite(d, o));
        EXPECT_FALSE(isPerpendicular(d, o));
        EXPECT_FALSE(isPerpendicular(d, d));
    }
}

TEST(Types, OnlyRiseAndSinkAreVertical)
{
    EXPECT_TRUE(isVertical(Dir::Rise));
    EXPECT_TRUE(isVertical(Dir::Sink));
    for (Dir d : kAllDirs) EXPECT_FALSE(isVertical(d));
}

TEST(Types, StepMovesOneCell)
{
    const Cell c{ 3, 4, 1 };
    EXPECT_EQ(step(c, Dir::Up), (Cell{ 3, 5, 1 }));
    EXPECT_EQ(step(c, Dir::Left), (Cell{ 2, 4, 1 }));
    EXPECT_EQ(step(c, Dir::Sink), (Cell{ 3, 4, 0 }));
    for (Dir d : kAllDirs3) EXPECT_EQ(step(step(c, d), opposite(d)), c);
}

TEST(Types, WrapCellBringsAnyCellBackOnTheBoard)
{
    EXPECT_EQ(wrapCell(Cell{ -1, 0, 0 }, 10, 8), (Cell{ 9, 0, 0 }));
    EXPECT_EQ(wrapCell(Cell{ 10, 8, 2 }, 10, 8), (Cell{ 0, 0, 2 }));
    EXPECT_EQ(wrapCell(Cell{ -21, 17, 0 }, 10, 8), (Cell{ 9, 1, 0 }));
    EXPECT_EQ(wrapCell(Cell{ 4, 5, 0 }, 10, 8), (Cell{ 4, 5, 0 }));
}

// The chase camera turns: left of the heading, seen from above the surface.
TEST(Types, TurnedOnTheGround)
{
    EXPECT_EQ(turned(Dir::Up, Dir::Sink, -1), Dir::Left);
    EXPECT_EQ(turned(Dir::Up, Dir::Sink, 1), Dir::Right);
    EXPECT_EQ(turned(Dir::Left, Dir::Sink, -1), Dir::Down);
    EXPECT_EQ(turned(Dir::Down, Dir::Sink, -1), Dir::Right);
    EXPECT_EQ(turned(Dir::Right, Dir::Sink, -1), Dir::Up);
}

TEST(Types, TurnedOnAWall)
{
    // Climbing the east wall (lying against +x), left is north.
    EXPECT_EQ(turned(Dir::Rise, Dir::Right, -1), Dir::Up);
    EXPECT_EQ(turned(Dir::Rise, Dir::Right, 1), Dir::Down);
    // Going down the north wall (lying against +y), left is east.
    EXPECT_EQ(turned(Dir::Sink, Dir::Up, -1), Dir::Right);
}

TEST(Types, TurnedIsAlwaysPerpendicularToHeadingAndSurface)
{
    for (Dir down : kAllDirs3)
        for (Dir heading : kAllDirs3) {
            if (!isPerpendicular(heading, down)) continue;
            for (int side : { -1, 1 }) {
                const Dir t = turned(heading, down, side);
                EXPECT_TRUE(isPerpendicular(t, heading));
                EXPECT_TRUE(isPerpendicular(t, down));
                // Four quarter turns the same way come back to the start.
                Dir h = heading;
                for (int i = 0; i < 4; ++i) h = turned(h, down, side);
                EXPECT_EQ(h, heading);
                // Left then right is straight on.
                EXPECT_EQ(turned(t, down, -side), heading);
            }
        }
}
