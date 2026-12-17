// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/game/autopilot.h/.cpp (decisions on small hand-made situations, validity of the plans).

#include <gtest/gtest.h>

#include <algorithm>
#include <random>
#include <vector>

#include "game/autopilot.h"
#include "game/board.h"

using namespace snake;

namespace {

Board flat(int w, int h)
{
    Board b;
    b.makeFlat(w, h, false);
    return b;
}

// A snake on a flat board: body[0] is the head, entered going `heading`.
WorldView world(const Board& b, std::vector<Cell> body, Dir heading)
{
    WorldView w;
    w.board = &b;
    w.head = Pose{ body.front(), Dir::Sink, heading };
    w.body = std::move(body);
    return w;
}

void addFood(WorldView& w, Cell c, int grow = 1, int value = 1)
{
    w.foods.push_back(Food{ c, grow, value });
}

void block(WorldView& w, Cell c)
{
    if (w.blocked.empty()) w.blocked.assign(static_cast<size_t>(w.board->nodeCount()), 0);
    w.blocked[static_cast<size_t>(w.board->id(c))] = 1;
}

bool contains(const std::vector<Cell>& v, Cell c)
{
    return std::find(v.begin(), v.end(), c) != v.end();
}

// The decision is a real move, and the plan a real way: one move after the
// other, never into a rock, never into a body cell before the snake has left it.
void expectValidPlan(const WorldView& w, const AutopilotDecision& d)
{
    const Board& b = *w.board;
    const StepResult first = b.step(w.head, d.dir);
    ASSERT_NE(first.kind, StepKind::Out);
    ASSERT_TRUE(isPerpendicular(d.dir, w.head.down));
    if (w.body.size() > 1) {
        EXPECT_FALSE(isOpposite(d.dir, w.head.heading));
    }
    ASSERT_FALSE(d.path.empty());
    EXPECT_EQ(d.path.front(), first.to.cell);
    std::vector<Cell> nbs;
    Cell prev = w.head.cell;
    const int len = static_cast<int>(w.body.size());
    for (size_t i = 0; i < d.path.size(); ++i) {
        const Cell c = d.path[i];
        b.neighbours(prev, nbs);
        EXPECT_TRUE(contains(nbs, c)) << "step " << i;
        if (!w.blocked.empty()) {
            EXPECT_FALSE(w.blocked[static_cast<size_t>(b.id(c))]) << "step " << i;
        }
        // Body cell j is left after len - j moves (later while growing).
        for (int j = 0; j < len; ++j) {
            if (w.body[static_cast<size_t>(j)] == c && d.kind == AutopilotDecision::Kind::Apple) {
                EXPECT_GE(static_cast<int>(i) + 1, len - j + w.growPending) << "step " << i;
            }
        }
        prev = c;
    }
}

} // namespace

TEST(Autopilot, GoesStraightForAnAppleAhead)
{
    const Board b = flat(8, 8);
    WorldView w = world(b, { { 3, 3, 0 }, { 3, 2, 0 }, { 3, 1, 0 } }, Dir::Up);
    addFood(w, Cell{ 3, 6, 0 });
    const AutopilotDecision d = Autopilot().decide(w, 0);
    EXPECT_EQ(d.kind, AutopilotDecision::Kind::Apple);
    EXPECT_EQ(d.dir, Dir::Up);
    const std::vector<Cell> expected{ { 3, 4, 0 }, { 3, 5, 0 }, { 3, 6, 0 } };
    EXPECT_EQ(d.path, expected);
    expectValidPlan(w, d);
}

TEST(Autopilot, TurnsTowardsAnAppleOnTheSide)
{
    const Board b = flat(8, 8);
    WorldView w = world(b, { { 3, 3, 0 }, { 3, 2, 0 }, { 3, 1, 0 } }, Dir::Up);
    addFood(w, Cell{ 6, 3, 0 });
    const AutopilotDecision d = Autopilot().decide(w, 0);
    EXPECT_EQ(d.kind, AutopilotDecision::Kind::Apple);
    EXPECT_EQ(d.dir, Dir::Right);
    EXPECT_EQ(d.path.size(), 3u);
    EXPECT_EQ(d.path.back(), (Cell{ 6, 3, 0 }));
    expectValidPlan(w, d);
}

TEST(Autopilot, AnAppleBehindIsReachedWithoutReversing)
{
    const Board b = flat(8, 8);
    WorldView w = world(b, { { 3, 3, 0 }, { 3, 2, 0 }, { 3, 1, 0 } }, Dir::Up);
    addFood(w, Cell{ 3, 0, 0 });
    const AutopilotDecision d = Autopilot().decide(w, 0);
    EXPECT_EQ(d.kind, AutopilotDecision::Kind::Apple);
    EXPECT_NE(d.dir, Dir::Down);
    EXPECT_EQ(d.path.back(), (Cell{ 3, 0, 0 }));
    expectValidPlan(w, d);
}

TEST(Autopilot, KeepsOffTheOuterWall)
{
    const Board b = flat(8, 8);
    WorldView w = world(b, { { 3, 7, 0 }, { 3, 6, 0 }, { 3, 5, 0 } }, Dir::Up);
    addFood(w, Cell{ 6, 7, 0 });
    const AutopilotDecision d = Autopilot().decide(w, 0);
    EXPECT_EQ(d.dir, Dir::Right);
    expectValidPlan(w, d);
}

TEST(Autopilot, KeepsOffItsOwnBody)
{
    const Board b = flat(8, 8);
    // The body curls round on the left of the head.
    WorldView w = world(b, { { 3, 3, 0 }, { 3, 2, 0 }, { 2, 2, 0 }, { 2, 3, 0 }, { 2, 4, 0 }, { 2, 5, 0 } }, Dir::Up);
    addFood(w, Cell{ 0, 3, 0 });
    const AutopilotDecision d = Autopilot().decide(w, 0);
    EXPECT_NE(d.dir, Dir::Left);
    EXPECT_EQ(d.kind, AutopilotDecision::Kind::Apple);
    EXPECT_EQ(d.path.back(), (Cell{ 0, 3, 0 }));
    expectValidPlan(w, d);
}

TEST(Autopilot, GoesAroundRocks)
{
    const Board b = flat(8, 8);
    WorldView w = world(b, { { 3, 3, 0 }, { 3, 2, 0 }, { 3, 1, 0 } }, Dir::Up);
    block(w, Cell{ 3, 4, 0 });
    block(w, Cell{ 3, 5, 0 });
    addFood(w, Cell{ 3, 6, 0 });
    const AutopilotDecision d = Autopilot().decide(w, 0);
    EXPECT_EQ(d.kind, AutopilotDecision::Kind::Apple);
    EXPECT_NE(d.dir, Dir::Up);
    EXPECT_EQ(d.path.size(), 5u);   // one cell aside, three up, one back
    expectValidPlan(w, d);
}

TEST(Autopilot, CellsBusyForAWhileAreAvoided)
{
    const Board b = flat(8, 8);
    WorldView w = world(b, { { 3, 3, 0 }, { 3, 2, 0 }, { 3, 1, 0 } }, Dir::Up);
    w.freeAfter.assign(static_cast<size_t>(b.nodeCount()), 0);
    w.freeAfter[static_cast<size_t>(b.id(Cell{ 3, 4, 0 }))] = 10;   // the other snake's body
    addFood(w, Cell{ 3, 6, 0 });
    const AutopilotDecision d = Autopilot().decide(w, 0);
    EXPECT_NE(d.dir, Dir::Up);
    EXPECT_FALSE(contains(d.path, Cell{ 3, 4, 0 }));
    expectValidPlan(w, d);
}

TEST(Autopilot, ABusyCellIsUsedOnceItIsFree)
{
    const Board b = flat(8, 8);
    WorldView w = world(b, { { 3, 3, 0 }, { 3, 2, 0 }, { 3, 1, 0 } }, Dir::Up);
    w.freeAfter.assign(static_cast<size_t>(b.nodeCount()), 0);
    w.freeAfter[static_cast<size_t>(b.id(Cell{ 3, 5, 0 }))] = 2;   // free by the time it gets there
    addFood(w, Cell{ 3, 6, 0 });
    const AutopilotDecision d = Autopilot().decide(w, 0);
    EXPECT_EQ(d.dir, Dir::Up);
    EXPECT_EQ(d.path.size(), 3u);
}

TEST(Autopilot, ABonusIsWorthADetour)
{
    const Board b = flat(10, 10);
    WorldView w = world(b, { { 3, 3, 0 }, { 3, 2, 0 }, { 3, 1, 0 } }, Dir::Up);
    addFood(w, Cell{ 3, 8, 0 });              // the apple: 5 moves
    addFood(w, Cell{ 5, 7, 0 }, 2, 3);        // golden: 6 moves, worth 3
    const AutopilotDecision d = Autopilot().decide(w, 0);
    EXPECT_EQ(d.kind, AutopilotDecision::Kind::Apple);
    EXPECT_EQ(d.path.back(), (Cell{ 5, 7, 0 }));
    expectValidPlan(w, d);
}

TEST(Autopilot, TheNearestOfEqualFoodsFirst)
{
    const Board b = flat(10, 10);
    WorldView w = world(b, { { 3, 3, 0 }, { 3, 2, 0 }, { 3, 1, 0 } }, Dir::Up);
    addFood(w, Cell{ 3, 8, 0 });
    addFood(w, Cell{ 1, 4, 0 });
    const AutopilotDecision d = Autopilot().decide(w, 0);
    EXPECT_EQ(d.path.back(), (Cell{ 1, 4, 0 }));
    EXPECT_EQ(d.path.size(), 3u);
}

namespace {

// The apple sits in a dead end (the corner, closed by a rock): once eaten,
// the snake could not reach its tail any more.
WorldView trap(const Board& b)
{
    WorldView w = world(b, { { 0, 3, 0 }, { 0, 4, 0 }, { 0, 5, 0 }, { 1, 5, 0 } }, Dir::Down);
    block(w, Cell{ 1, 0, 0 });
    addFood(w, Cell{ 0, 0, 0 });
    return w;
}

} // namespace

TEST(Autopilot, AnAppleInATrapIsLeftForLater)
{
    const Board b = flat(6, 6);
    const WorldView w = trap(b);
    const AutopilotDecision d = Autopilot().decide(w, 0);
    EXPECT_EQ(d.kind, AutopilotDecision::Kind::FollowTail);
    expectValidPlan(w, d);
}

TEST(Autopilot, AfterAgesWithoutAnAppleItTakesTheRisk)
{
    const Board b = flat(6, 6);
    const WorldView w = trap(b);
    const AutopilotDecision d = Autopilot().decide(w, 4 * b.nodeCount() + 1);
    EXPECT_EQ(d.kind, AutopilotDecision::Kind::Apple);
    EXPECT_EQ(d.dir, Dir::Down);
    EXPECT_EQ(d.path.back(), (Cell{ 0, 0, 0 }));
}

TEST(Autopilot, WithoutFoodItFollowsItsTail)
{
    const Board b = flat(6, 6);
    const WorldView w = world(b, { { 2, 2, 0 }, { 2, 1, 0 }, { 1, 1, 0 }, { 1, 2, 0 } }, Dir::Up);
    const AutopilotDecision d = Autopilot().decide(w, 0);
    EXPECT_EQ(d.kind, AutopilotDecision::Kind::FollowTail);
    expectValidPlan(w, d);
    // The plan ends on the tail as it will be after the first move.
    EXPECT_EQ(d.path.back(), (Cell{ 1, 1, 0 }));
}

namespace {

// A 5x5 board cut in two by a column of rocks. The head (0, 2), come from
// the right, has its body all along below it: the only free move is up, into
// a pocket from where the tail cannot be reached.
WorldView pocket(const Board& b)
{
    WorldView w = world(b, { { 0, 2, 0 }, { 1, 2, 0 }, { 1, 1, 0 }, { 0, 1, 0 }, { 0, 0, 0 }, { 1, 0, 0 } }, Dir::Left);
    for (int y = 0; y < 5; ++y) block(w, Cell{ 2, y, 0 });
    return w;
}

} // namespace

TEST(Autopilot, TrappedItGoesWhereThereIsMostRoom)
{
    const Board b = flat(5, 5);
    const WorldView w = pocket(b);
    const AutopilotDecision d = Autopilot().decide(w, 0);
    EXPECT_EQ(d.kind, AutopilotDecision::Kind::Survive);
    EXPECT_EQ(d.dir, Dir::Up);
    ASSERT_EQ(d.path.size(), 1u);
    EXPECT_EQ(d.path.front(), (Cell{ 0, 3, 0 }));
}

TEST(Autopilot, WithNoMoveAtAllItKeepsGoingStraight)
{
    const Board b = flat(5, 5);
    WorldView w = pocket(b);
    block(w, Cell{ 0, 3, 0 });
    const AutopilotDecision d = Autopilot().decide(w, 0);
    EXPECT_EQ(d.kind, AutopilotDecision::Kind::Desperate);
    EXPECT_EQ(d.dir, Dir::Left);
    EXPECT_TRUE(d.path.empty());
}

TEST(Autopilot, TheLastFreeCellIsTakenEvenWithoutAWayToTheTail)
{
    // Eating it fills the board: reaching the tail is not needed then.
    const Board b = flat(2, 2);
    WorldView w = world(b, { { 0, 1, 0 }, { 0, 0, 0 }, { 1, 0, 0 } }, Dir::Up);
    w.growPending = 1;
    addFood(w, Cell{ 1, 1, 0 });
    const AutopilotDecision d = Autopilot().decide(w, 0);
    EXPECT_EQ(d.kind, AutopilotDecision::Kind::Apple);
    EXPECT_EQ(d.dir, Dir::Right);
}

TEST(Autopilot, PendingGrowthKeepsTheTailInPlace)
{
    const Board b = flat(8, 8);
    // Head (3, 3) going up, rocks ahead and on the right: the only way is
    // left, into the cell the tail (2, 3) leaves during that very move.
    WorldView w = world(b, { { 3, 3, 0 }, { 3, 2, 0 }, { 2, 2, 0 }, { 2, 3, 0 } }, Dir::Up);
    block(w, Cell{ 3, 4, 0 });
    block(w, Cell{ 4, 3, 0 });
    addFood(w, Cell{ 0, 3, 0 });
    AutopilotDecision d = Autopilot().decide(w, 0);
    EXPECT_EQ(d.dir, Dir::Left);
    EXPECT_EQ(d.kind, AutopilotDecision::Kind::Apple);
    // Growing, the tail stays: the move left is a crash, nothing works.
    w.growPending = 2;
    d = Autopilot().decide(w, 0);
    EXPECT_EQ(d.kind, AutopilotDecision::Kind::Desperate);
}

TEST(Autopilot, ClimbsToAnAppleOnTheHighestLevel)
{
    for (uint32_t seed : { 1u, 2u, 3u }) {
        std::mt19937 rng(seed);
        Board b;
        b.makeTerraced(14, 14, rng);
        const Pose start = b.startPose(3);
        WorldView w;
        w.board = &b;
        w.head = start;
        for (int i = 0; i < 3; ++i) w.body.push_back(Cell{ start.cell.x, start.cell.y - i, start.cell.z });
        // The apple: on the highest top, in a corner.
        Cell apple{ -1, -1, -1 };
        for (const Cell& c : b.nodes())
            if (b.onTop(c) && c.z == b.maxLevel()) {
                apple = c;
                break;
            }
        ASSERT_GE(apple.z, 1);
        if (apple.z == start.cell.z) continue;
        addFood(w, apple);
        const AutopilotDecision d = Autopilot().decide(w, 0);
        EXPECT_EQ(d.kind, AutopilotDecision::Kind::Apple) << "seed " << seed;
        EXPECT_EQ(d.path.back(), apple);
        expectValidPlan(w, d);
    }
}

TEST(Autopilot, DecisionsAreDeterministic)
{
    const Board b = flat(8, 8);
    WorldView w = world(b, { { 3, 3, 0 }, { 3, 2, 0 }, { 3, 1, 0 } }, Dir::Up);
    addFood(w, Cell{ 6, 6, 0 });
    const AutopilotDecision a = Autopilot().decide(w, 0);
    const AutopilotDecision c = Autopilot().decide(w, 0);
    EXPECT_EQ(a.dir, c.dir);
    EXPECT_EQ(a.path, c.path);
    EXPECT_EQ(a.kind, c.kind);
}
