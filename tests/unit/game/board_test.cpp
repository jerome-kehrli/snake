// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/game/board.h/.cpp (flat, wrapped, terraced and ladder boards; steps, input mapping, starts).

#include <gtest/gtest.h>

#include <algorithm>
#include <random>
#include <set>
#include <tuple>
#include <vector>

#include "game/board.h"

using namespace snake;

namespace {

bool contains(const std::vector<Cell>& v, Cell c)
{
    return std::find(v.begin(), v.end(), c) != v.end();
}

Board terraced(uint32_t seed, bool ladders = false, int w = 18, int h = 18)
{
    std::mt19937 rng(seed);
    Board b;
    b.makeTerraced(w, h, rng, ladders);
    return b;
}

// The level of the quadrant (0 bottom-left, 1 bottom-right, 2 top-left, 3 top-right).
int quadLevel(const Board& b, int q)
{
    return b.level((q & 1) ? b.cutX() : 0, (q & 2) ? b.cutY() : 0);
}

} // namespace

// --- flat boards -------------------------------------------------------------

TEST(Board, DefaultIsFlat18x18WithoutWrap)
{
    Board b;
    EXPECT_EQ(b.width(), 18);
    EXPECT_EQ(b.height(), 18);
    EXPECT_FALSE(b.wrap());
    EXPECT_FALSE(b.terraced());
    EXPECT_FALSE(b.hasLadders());
    EXPECT_EQ(b.maxLevel(), 0);
    EXPECT_EQ(b.nodeCount(), 18 * 18);
}

TEST(Board, MakeFlatSetsSizeWrapAndCuts)
{
    Board b;
    b.makeFlat(12, 9, true);
    EXPECT_EQ(b.width(), 12);
    EXPECT_EQ(b.height(), 9);
    EXPECT_TRUE(b.wrap());
    EXPECT_EQ(b.cutX(), 6);
    EXPECT_EQ(b.cutY(), 4);
    EXPECT_EQ(b.nodeCount(), 12 * 9);
    for (int y = 0; y < 9; ++y)
        for (int x = 0; x < 12; ++x) EXPECT_EQ(b.level(x, y), 0);
}

TEST(Board, FlatNodesAreNumberedInOrderAndIdRoundTrips)
{
    Board b;
    b.makeFlat(5, 4, false);
    ASSERT_EQ(b.nodes().size(), 20u);
    for (int i = 0; i < b.nodeCount(); ++i) {
        const Cell c = b.nodes()[static_cast<size_t>(i)];
        EXPECT_EQ(b.id(c), i);
        EXPECT_EQ(c.y * 5 + c.x, i);
        EXPECT_EQ(c.z, 0);
    }
}

TEST(Board, IdIsMinusOneOutsideTheBoardAndOutOfLevels)
{
    Board b;
    b.makeFlat(5, 5, false);
    EXPECT_EQ(b.id(Cell{ -1, 0, 0 }), -1);
    EXPECT_EQ(b.id(Cell{ 0, -1, 0 }), -1);
    EXPECT_EQ(b.id(Cell{ 5, 0, 0 }), -1);
    EXPECT_EQ(b.id(Cell{ 0, 5, 0 }), -1);
    EXPECT_EQ(b.id(Cell{ 2, 2, -1 }), -1);
    EXPECT_EQ(b.id(Cell{ 2, 2, 1 }), -1);
    EXPECT_FALSE(b.walkable(Cell{ 2, 2, 1 }));
    EXPECT_TRUE(b.walkable(Cell{ 2, 2, 0 }));
}

TEST(Board, InsideXYAndSolidOnAFlatBoard)
{
    Board b;
    b.makeFlat(6, 6, false);
    EXPECT_TRUE(b.insideXY(Cell{ 0, 0, 0 }));
    EXPECT_TRUE(b.insideXY(Cell{ 5, 5, 7 }));   // z is not looked at
    EXPECT_FALSE(b.insideXY(Cell{ 6, 0, 0 }));
    EXPECT_FALSE(b.insideXY(Cell{ 0, -1, 0 }));
    // Level 0 everywhere: the ground is below z = 0.
    EXPECT_FALSE(b.solid(Cell{ 3, 3, 0 }));
    EXPECT_TRUE(b.solid(Cell{ 3, 3, -1 }));
    EXPECT_FALSE(b.solid(Cell{ -1, 3, -1 }));   // never solid outside
}

TEST(Board, FlatCellsAreOpenTopsLyingOnTheGround)
{
    Board b;
    b.makeFlat(6, 6, false);
    for (const Cell& c : b.nodes()) {
        EXPECT_TRUE(b.onTop(c));
        EXPECT_FALSE(b.againstWall(c));
        EXPECT_TRUE(b.openTop(c));
        EXPECT_EQ(b.primaryDown(c), Dir::Sink);
    }
}

TEST(Board, RevisionChangesWithEveryNewBoard)
{
    Board a;
    const unsigned r0 = a.revision();
    a.makeFlat(10, 10, false);
    const unsigned r1 = a.revision();
    EXPECT_NE(r0, r1);
    std::mt19937 rng(3);
    a.makeTerraced(18, 18, rng);
    EXPECT_NE(a.revision(), r1);
    Board other;
    EXPECT_NE(other.revision(), a.revision());
}

TEST(Board, FlatStepGoesStraightAlongTheGround)
{
    Board b;
    b.makeFlat(8, 8, false);
    for (Dir d : kAllDirs) {
        const StepResult r = b.step(Pose{ Cell{ 4, 4, 0 }, Dir::Sink, Dir::Up }, d);
        EXPECT_EQ(r.kind, StepKind::Flat);
        EXPECT_EQ(r.to.cell, (Cell{ 4 + dirX(d), 4 + dirY(d), 0 }));
        EXPECT_EQ(r.to.down, Dir::Sink);
        EXPECT_EQ(r.to.heading, d);
    }
}

TEST(Board, FlatStepOffTheEdgeIsOutWithoutWrap)
{
    Board b;
    b.makeFlat(8, 8, false);
    EXPECT_EQ(b.step(Pose{ Cell{ 0, 3, 0 }, Dir::Sink, Dir::Left }, Dir::Left).kind, StepKind::Out);
    EXPECT_EQ(b.step(Pose{ Cell{ 7, 3, 0 }, Dir::Sink, Dir::Right }, Dir::Right).kind, StepKind::Out);
    EXPECT_EQ(b.step(Pose{ Cell{ 3, 0, 0 }, Dir::Sink, Dir::Down }, Dir::Down).kind, StepKind::Out);
    EXPECT_EQ(b.step(Pose{ Cell{ 3, 7, 0 }, Dir::Sink, Dir::Up }, Dir::Up).kind, StepKind::Out);
}

TEST(Board, FlatStepOffTheEdgeWrapsAroundWithWrap)
{
    Board b;
    b.makeFlat(8, 6, true);
    StepResult r = b.step(Pose{ Cell{ 0, 3, 0 }, Dir::Sink, Dir::Left }, Dir::Left);
    EXPECT_EQ(r.kind, StepKind::Flat);
    EXPECT_EQ(r.to.cell, (Cell{ 7, 3, 0 }));
    r = b.step(Pose{ Cell{ 7, 3, 0 }, Dir::Sink, Dir::Right }, Dir::Right);
    EXPECT_EQ(r.to.cell, (Cell{ 0, 3, 0 }));
    r = b.step(Pose{ Cell{ 2, 5, 0 }, Dir::Sink, Dir::Up }, Dir::Up);
    EXPECT_EQ(r.to.cell, (Cell{ 2, 0, 0 }));
    r = b.step(Pose{ Cell{ 2, 0, 0 }, Dir::Sink, Dir::Down }, Dir::Down);
    EXPECT_EQ(r.to.cell, (Cell{ 2, 5, 0 }));
    EXPECT_EQ(r.to.heading, Dir::Down);
}

TEST(Board, NeighboursOnAFlatBoard)
{
    Board b;
    b.makeFlat(6, 6, false);
    std::vector<Cell> out{ Cell{ 9, 9, 9 } };   // cleared first
    b.neighbours(Cell{ 2, 2, 0 }, out);
    ASSERT_EQ(out.size(), 4u);
    for (Dir d : kAllDirs) EXPECT_TRUE(contains(out, Cell{ 2 + dirX(d), 2 + dirY(d), 0 }));
    b.neighbours(Cell{ 0, 0, 0 }, out);
    ASSERT_EQ(out.size(), 2u);
    EXPECT_TRUE(contains(out, (Cell{ 1, 0, 0 })));
    EXPECT_TRUE(contains(out, (Cell{ 0, 1, 0 })));
    b.neighbours(Cell{ 5, 3, 0 }, out);
    EXPECT_EQ(out.size(), 3u);
}

TEST(Board, NeighboursWrapAroundTheEdges)
{
    Board b;
    b.makeFlat(6, 6, true);
    std::vector<Cell> out;
    b.neighbours(Cell{ 0, 0, 0 }, out);
    ASSERT_EQ(out.size(), 4u);
    EXPECT_TRUE(contains(out, (Cell{ 5, 0, 0 })));
    EXPECT_TRUE(contains(out, (Cell{ 0, 5, 0 })));
    EXPECT_TRUE(contains(out, (Cell{ 1, 0, 0 })));
    EXPECT_TRUE(contains(out, (Cell{ 0, 1, 0 })));
}

// --- input mapping --------------------------------------------------------------

TEST(Board, MapInputOnTheGroundIsTheKey)
{
    for (Dir key : kAllDirs3) {
        EXPECT_EQ(Board::mapInput(key, Dir::Sink), key);
        EXPECT_EQ(Board::mapInput(key, Dir::Rise), key);
    }
}

TEST(Board, MapInputOnAWallClimbsTowardsItAndGoesDownAwayFromIt)
{
    for (Dir down : kAllDirs) {
        EXPECT_EQ(Board::mapInput(down, down), Dir::Rise);
        EXPECT_EQ(Board::mapInput(opposite(down), down), Dir::Sink);
        for (Dir key : kAllDirs)
            if (isPerpendicular(key, down)) { EXPECT_EQ(Board::mapInput(key, down), key); }
        EXPECT_EQ(Board::mapInput(Dir::Rise, down), Dir::Rise);
        EXPECT_EQ(Board::mapInput(Dir::Sink, down), Dir::Sink);
    }
}

// --- start poses ------------------------------------------------------------------

TEST(Board, FlatStartPoseIsTheCentreGoingUp)
{
    Board b;
    b.makeFlat(18, 18, false);
    const Pose p = b.startPose(4);
    EXPECT_EQ(p.cell, (Cell{ 9, 9, 0 }));
    EXPECT_EQ(p.down, Dir::Sink);
    EXPECT_EQ(p.heading, Dir::Up);
    const Pose same = b.startPose(4, 0, 1);
    EXPECT_EQ(same.cell, p.cell);
}

TEST(Board, FlatTwoPlayerStartsFaceOppositeWaysApart)
{
    Board b;
    b.makeFlat(18, 18, false);
    const Pose a = b.startPose(4, 0, 2);
    const Pose c = b.startPose(4, 1, 2);
    EXPECT_EQ(a.cell, (Cell{ 6, 9, 0 }));
    EXPECT_EQ(a.heading, Dir::Up);
    EXPECT_EQ(c.cell, (Cell{ 11, 8, 0 }));
    EXPECT_EQ(c.heading, Dir::Down);
    EXPECT_EQ(c.down, Dir::Sink);
}

// --- terraced boards ------------------------------------------------------------

TEST(BoardTerraced, CutsStayAwayFromTheBorders)
{
    for (uint32_t seed = 1; seed <= 40; ++seed) {
        const Board b = terraced(seed);
        EXPECT_TRUE(b.terraced());
        EXPECT_FALSE(b.wrap());
        // lo = max(3, (3n+5)/10) = 5, hi = min(n-3, (7n+5)/10) = 13 for 18.
        EXPECT_GE(b.cutX(), 5);
        EXPECT_LE(b.cutX(), 13);
        EXPECT_GE(b.cutY(), 5);
        EXPECT_LE(b.cutY(), 13);
    }
}

TEST(BoardTerraced, FourRectanglesOneOnTheGroundOthersOnDistinctLevels)
{
    for (uint32_t seed = 1; seed <= 40; ++seed) {
        const Board b = terraced(seed);
        std::set<int> levels;
        int grounds = 0;
        for (int q = 0; q < 4; ++q) {
            const int l = quadLevel(b, q);
            levels.insert(l);
            grounds += l == 0 ? 1 : 0;
        }
        EXPECT_EQ(grounds, 1) << "seed " << seed;
        EXPECT_EQ(levels.size(), 4u) << "seed " << seed;
        EXPECT_EQ(b.maxLevel(), *levels.rbegin());
        // Every column has the level of its rectangle.
        for (int y = 0; y < b.height(); ++y)
            for (int x = 0; x < b.width(); ++x) {
                const int q = (x >= b.cutX() ? 1 : 0) + (y >= b.cutY() ? 2 : 0);
                ASSERT_EQ(b.level(x, y), quadLevel(b, q));
            }
    }
}

TEST(BoardTerraced, SameSeedGivesTheSameBoard)
{
    const Board a = terraced(77);
    const Board b = terraced(77);
    EXPECT_EQ(a.cutX(), b.cutX());
    EXPECT_EQ(a.cutY(), b.cutY());
    EXPECT_EQ(a.nodeCount(), b.nodeCount());
    for (int q = 0; q < 4; ++q) EXPECT_EQ(quadLevel(a, q), quadLevel(b, q));
}

TEST(BoardTerraced, NodesAreTopsOrCellsAgainstAWallAndNeverInsideTheGround)
{
    const Board b = terraced(5);
    int tops = 0;
    for (int i = 0; i < b.nodeCount(); ++i) {
        const Cell c = b.nodes()[static_cast<size_t>(i)];
        EXPECT_EQ(b.id(c), i);
        EXPECT_FALSE(b.solid(c));
        EXPECT_TRUE(b.onTop(c) || b.againstWall(c));
        tops += b.onTop(c) ? 1 : 0;
    }
    // One top per column, plus the cells on the walls.
    EXPECT_EQ(tops, b.width() * b.height());
    EXPECT_GT(b.nodeCount(), tops);
    // Air cells that touch nothing are not part of the board.
    for (int z = 0; z <= b.maxLevel(); ++z)
        for (int y = 0; y < b.height(); ++y)
            for (int x = 0; x < b.width(); ++x) {
                const Cell c{ x, y, z };
                const bool expected = !b.solid(c) && (b.onTop(c) || b.againstWall(c));
                ASSERT_EQ(b.walkable(c), expected) << x << "," << y << "," << z;
            }
}

TEST(BoardTerraced, SolidBelowTheLevelOnly)
{
    const Board b = terraced(9);
    for (int y = 0; y < b.height(); ++y)
        for (int x = 0; x < b.width(); ++x) {
            const int l = b.level(x, y);
            if (l > 0) { EXPECT_TRUE(b.solid(Cell{ x, y, l - 1 })); }
            EXPECT_FALSE(b.solid(Cell{ x, y, l }));
            EXPECT_TRUE(b.solid(Cell{ x, y, -1 }));
        }
}

TEST(BoardTerraced, PrimaryDownIsTheGroundOnTopsAndTheWallOnWalls)
{
    const Board b = terraced(11);
    int walls = 0;
    for (const Cell& c : b.nodes()) {
        const Dir d = b.primaryDown(c);
        if (b.onTop(c)) {
            EXPECT_EQ(d, Dir::Sink);
        } else {
            ++walls;
            ASSERT_NE(d, Dir::Sink);
            EXPECT_TRUE(b.solid(snake::step(c, d)));
        }
    }
    EXPECT_GT(walls, 0);
}

// Every move from a top, in every direction, lands where the shape says.
TEST(BoardTerraced, StepsFromTopsFollowTheShapeOfTheGround)
{
    for (uint32_t seed : { 2u, 13u, 21u, 34u }) {
        const Board b = terraced(seed);
        std::set<StepKind> seen;
        for (const Cell& c : b.nodes()) {
            if (!b.onTop(c)) continue;
            for (Dir d : kAllDirs) {
                const StepResult r = b.step(Pose{ c, Dir::Sink, d }, d);
                const Cell n{ c.x + dirX(d), c.y + dirY(d), 0 };
                seen.insert(r.kind);
                if (!b.insideXY(n)) {
                    EXPECT_EQ(r.kind, StepKind::Out);
                    continue;
                }
                const int h = b.level(n.x, n.y) - c.z;
                if (h == 0) {
                    EXPECT_EQ(r.kind, StepKind::Flat);
                    EXPECT_EQ(r.to.cell, (Cell{ n.x, n.y, c.z }));
                } else if (h == 1) {
                    EXPECT_EQ(r.kind, StepKind::ConcaveConvex);
                    EXPECT_EQ(r.to.cell, (Cell{ n.x, n.y, c.z + 1 }));
                    EXPECT_EQ(r.to.down, Dir::Sink);
                    EXPECT_EQ(r.to.heading, d);
                } else if (h > 1) {
                    EXPECT_EQ(r.kind, StepKind::Concave);
                    EXPECT_EQ(r.to.cell, (Cell{ c.x, c.y, c.z + 1 }));
                    EXPECT_EQ(r.to.down, d);
                    EXPECT_EQ(r.to.heading, Dir::Rise);
                } else {
                    EXPECT_EQ(r.kind, StepKind::Convex);
                    EXPECT_EQ(r.to.cell, (Cell{ n.x, n.y, c.z - 1 }));
                    EXPECT_EQ(r.to.down, opposite(d));
                    EXPECT_EQ(r.to.heading, Dir::Sink);
                }
                if (r.kind != StepKind::Out) { EXPECT_TRUE(b.walkable(r.to.cell)); }
            }
        }
        EXPECT_TRUE(seen.count(StepKind::Flat));
        EXPECT_TRUE(seen.count(StepKind::Concave));
        EXPECT_TRUE(seen.count(StepKind::Convex));
        EXPECT_TRUE(seen.count(StepKind::Out));
    }
}

// Up a wall of height h, from its foot to its top, in exactly h moves; and
// back down in h moves too.
TEST(BoardTerraced, ClimbingAWallAndComingBackDown)
{
    const Board b = terraced(4);
    int climbed = 0;
    for (const Cell& c : b.nodes()) {
        if (!b.onTop(c)) continue;
        for (Dir d : kAllDirs) {
            const Cell n{ c.x + dirX(d), c.y + dirY(d), 0 };
            if (!b.insideXY(n)) continue;
            const int h = b.level(n.x, n.y) - c.z;
            if (h < 2) continue;
            // Up.
            Pose p{ c, Dir::Sink, d };
            Dir move = d;
            for (int i = 0; i < h; ++i) {
                const StepResult r = b.step(p, move);
                ASSERT_NE(r.kind, StepKind::Out);
                p = r.to;
                move = p.heading;
            }
            EXPECT_EQ(p.cell, (Cell{ n.x, n.y, c.z + h }));
            EXPECT_EQ(p.down, Dir::Sink);
            EXPECT_EQ(p.heading, d);
            // And down again, the other way.
            p.heading = opposite(d);
            move = opposite(d);
            for (int i = 0; i < h; ++i) {
                const StepResult r = b.step(p, move);
                ASSERT_NE(r.kind, StepKind::Out);
                p = r.to;
                move = p.heading;
            }
            // At the foot of the wall, still lying against it, going down:
            // one more move puts it back on the ground, away from the wall.
            EXPECT_EQ(p.cell, c);
            EXPECT_EQ(p.down, d);
            EXPECT_EQ(p.heading, Dir::Sink);
            const StepResult last = b.step(p, Dir::Sink);
            EXPECT_EQ(last.kind, StepKind::Concave);
            EXPECT_EQ(last.to.cell, (Cell{ c.x - dirX(d), c.y - dirY(d), c.z }));
            EXPECT_EQ(last.to.down, Dir::Sink);
            EXPECT_EQ(last.to.heading, opposite(d));
            ++climbed;
        }
    }
    EXPECT_GT(climbed, 0);
}

TEST(BoardTerraced, OnAWallTheSnakeMovesSidewaysAlongIt)
{
    const Board b = terraced(6);
    int checked = 0;
    for (const Cell& c : b.nodes()) {
        if (b.onTop(c)) continue;
        const Dir down = b.primaryDown(c);
        for (Dir d : kAllDirs) {
            if (!isPerpendicular(d, down)) continue;
            const StepResult r = b.step(Pose{ c, down, d }, d);
            if (r.kind != StepKind::Flat) continue;
            EXPECT_EQ(r.to.cell, (Cell{ c.x + dirX(d), c.y + dirY(d), c.z }));
            EXPECT_EQ(r.to.down, down);
            ++checked;
        }
    }
    EXPECT_GT(checked, 0);
}

TEST(BoardTerraced, NeighboursAreWalkableDistinctAndReachableInOneStep)
{
    const Board b = terraced(8);
    std::vector<Cell> nbs;
    for (const Cell& c : b.nodes()) {
        b.neighbours(c, nbs);
        EXPECT_FALSE(nbs.empty());
        for (size_t i = 0; i < nbs.size(); ++i) {
            EXPECT_TRUE(b.walkable(nbs[i]));
            EXPECT_NE(nbs[i], c);
            for (size_t j = i + 1; j < nbs.size(); ++j) EXPECT_NE(nbs[i], nbs[j]);
            // A neighbour is at most one cell away on each axis.
            EXPECT_LE(std::abs(nbs[i].x - c.x) + std::abs(nbs[i].y - c.y) + std::abs(nbs[i].z - c.z), 2);
        }
    }
}

TEST(BoardTerraced, StartPoseIsOnTopOfTheLargestRectangleWithRoomBehind)
{
    for (uint32_t seed = 1; seed <= 20; ++seed) {
        const Board b = terraced(seed);
        const int len = 4;
        const Pose p = b.startPose(len);
        EXPECT_EQ(p.heading, Dir::Up);
        EXPECT_EQ(p.down, Dir::Sink);
        EXPECT_TRUE(b.onTop(p.cell));
        // The whole body (below the head) lies in the same rectangle.
        for (int i = 0; i < len; ++i) {
            const Cell c{ p.cell.x, p.cell.y - i, p.cell.z };
            ASSERT_TRUE(b.insideXY(c));
            EXPECT_EQ(b.level(c.x, c.y), p.cell.z);
        }
        // The largest rectangle.
        const int qx = p.cell.x >= b.cutX() ? 1 : 0;
        const int qy = p.cell.y >= b.cutY() ? 1 : 0;
        const int area = (qx ? b.width() - b.cutX() : b.cutX()) * (qy ? b.height() - b.cutY() : b.cutY());
        for (int q = 0; q < 4; ++q) {
            const int a = ((q & 1) ? b.width() - b.cutX() : b.cutX()) * ((q & 2) ? b.height() - b.cutY() : b.cutY());
            EXPECT_LE(a, area);
        }
    }
}

TEST(BoardTerraced, TwoPlayerStartsShareALevelAndMirrorEachOther)
{
    for (uint32_t seed = 1; seed <= 20; ++seed) {
        const Board b = terraced(seed);
        const Pose a = b.startPose(4, 0, 2);
        const Pose c = b.startPose(4, 1, 2);
        EXPECT_EQ(a.heading, Dir::Up);
        EXPECT_EQ(c.heading, Dir::Down);
        EXPECT_EQ(a.cell.z, c.cell.z);
        EXPECT_TRUE(b.onTop(a.cell));
        EXPECT_TRUE(b.onTop(c.cell));
        EXPECT_NE(a.cell, c.cell);
        for (int i = 0; i < 4; ++i) {
            EXPECT_EQ(b.level(a.cell.x, a.cell.y - i), a.cell.z);
            EXPECT_EQ(b.level(c.cell.x, c.cell.y + i), c.cell.z);
        }
    }
}

// --- ladders (half 3D) -------------------------------------------------------------

TEST(BoardLadders, FlatAndPlainTerracedBoardsHaveNoLadders)
{
    Board b;
    b.makeFlat(10, 10, false);
    EXPECT_FALSE(b.hasLadders());
    EXPECT_TRUE(b.ladders().empty());
    const Board t = terraced(3);
    EXPECT_FALSE(t.hasLadders());
    EXPECT_TRUE(t.ladders().empty());
}

TEST(BoardLadders, LaddersStandAtTheFootOfAWallAndReachItsTop)
{
    for (uint32_t seed = 1; seed <= 30; ++seed) {
        const Board b = terraced(seed, true);
        ASSERT_TRUE(b.hasLadders());
        EXPECT_GE(b.ladders().size(), 4u);   // at least one per wall
        EXPECT_LE(b.ladders().size(), 8u);   // two per wall at most
        for (const Board::Ladder& l : b.ladders()) {
            ASSERT_TRUE(b.insideXY(Cell{ l.x, l.y, 0 }));
            EXPECT_EQ(b.level(l.x, l.y), l.bottom);
            const int nx = l.x + dirX(l.toward), ny = l.y + dirY(l.toward);
            ASSERT_TRUE(b.insideXY(Cell{ nx, ny, 0 }));
            EXPECT_EQ(b.level(nx, ny), l.top);
            EXPECT_LT(l.bottom, l.top);
            EXPECT_TRUE(b.ladderAt(l.x, l.y, l.toward));
            EXPECT_FALSE(b.ladderAt(l.x, l.y, opposite(l.toward)));
        }
    }
}

TEST(BoardLadders, LaddersOnAWallAreNotSideBySide)
{
    for (uint32_t seed = 1; seed <= 30; ++seed) {
        const Board b = terraced(seed, true);
        const auto& ls = b.ladders();
        for (size_t i = 0; i < ls.size(); ++i)
            for (size_t j = i + 1; j < ls.size(); ++j) {
                if (ls[i].toward != ls[j].toward) continue;
                // On the same wall: the same x (walls along y) or the same y.
                const bool alongY = ls[i].toward == Dir::Left || ls[i].toward == Dir::Right;
                if (alongY ? ls[i].x != ls[j].x : ls[i].y != ls[j].y) continue;
                const int a = alongY ? ls[i].y : ls[i].x;
                const int c = alongY ? ls[j].y : ls[j].x;
                EXPECT_GE(std::abs(a - c), 2) << "seed " << seed;
            }
    }
}

TEST(BoardLadders, OnlyLadderCellsAreWalkableOnTheWalls)
{
    const Board b = terraced(12, true);
    int wallCells = 0;
    for (const Cell& c : b.nodes()) {
        if (b.onTop(c)) continue;
        ++wallCells;
        bool onLadder = false;
        for (Dir d : kAllDirs)
            if (b.solid(snake::step(c, d)) && b.ladderAt(c.x, c.y, d)) onLadder = true;
        EXPECT_TRUE(onLadder);
    }
    EXPECT_GT(wallCells, 0);
    // Fewer cells than the same board without ladders.
    const Board full = terraced(12, false);
    EXPECT_LT(b.nodeCount(), full.nodeCount());
}

TEST(BoardLadders, ClimbingOnlyWhereThereIsALadder)
{
    const Board b = terraced(14, true);
    int with = 0, without = 0;
    for (const Cell& c : b.nodes()) {
        if (!b.onTop(c)) continue;
        for (Dir d : kAllDirs) {
            const Cell n{ c.x + dirX(d), c.y + dirY(d), 0 };
            if (!b.insideXY(n) || b.level(n.x, n.y) - c.z < 2) continue;
            const StepResult r = b.step(Pose{ c, Dir::Sink, d }, d);
            if (b.ladderAt(c.x, c.y, d)) {
                EXPECT_EQ(r.kind, StepKind::Concave);
                ++with;
            } else {
                EXPECT_EQ(r.kind, StepKind::Out);
                ++without;
            }
        }
    }
    EXPECT_GT(with, 0);
    EXPECT_GT(without, 0);
}

TEST(BoardLadders, OnALadderOnlyUpAndDown)
{
    const Board b = terraced(15, true);
    int checked = 0;
    for (const Board::Ladder& l : b.ladders()) {
        if (l.top - l.bottom < 2) continue;
        const Cell rung{ l.x, l.y, l.bottom + 1 };
        ASSERT_TRUE(b.walkable(rung));
        const Pose p{ rung, l.toward, Dir::Rise };
        for (Dir d : kAllDirs)
            if (isPerpendicular(d, l.toward)) { EXPECT_EQ(b.step(p, d).kind, StepKind::Out); }
        EXPECT_NE(b.step(p, Dir::Rise).kind, StepKind::Out);
        EXPECT_NE(b.step(p, Dir::Sink).kind, StepKind::Out);
        ++checked;
    }
    EXPECT_GT(checked, 0);
}

TEST(BoardLadders, GoingOverAnEdgeWithoutALadderIsAFall)
{
    const Board b = terraced(16, true);
    int falls = 0, descents = 0;
    for (const Cell& c : b.nodes()) {
        if (!b.onTop(c)) continue;
        for (Dir d : kAllDirs) {
            const Cell n{ c.x + dirX(d), c.y + dirY(d), 0 };
            if (!b.insideXY(n) || b.level(n.x, n.y) >= c.z) continue;
            const StepResult r = b.step(Pose{ c, Dir::Sink, d }, d);
            // The ladder stands on the lower side, leaning back towards c.
            if (b.ladderAt(n.x, n.y, opposite(d))) {
                EXPECT_EQ(r.kind, StepKind::Convex);
                ++descents;
            } else {
                EXPECT_EQ(r.kind, StepKind::Out);
                ++falls;
            }
        }
    }
    EXPECT_GT(falls, 0);
    EXPECT_GT(descents, 0);
}
