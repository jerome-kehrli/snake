// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/game/game.h/.cpp (the rules: moves, input, eating, deaths, two players, bonuses, animals, weather).

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "game/game.h"

using namespace snake;

namespace {

constexpr float kDt = 1.0f / 60.0f;

// No random extras: no bonuses, no animals, no mushrooms.
GameConfig quiet()
{
    GameConfig c;
    c.bonuses = false;
    c.visitors = false;
    c.maxMushrooms = 0;
    return c;
}

// A game driven by hand, heading straight up from the centre.
void takeControl(Game& g, int k = 0)
{
    g.setAutopilot(k, false);
    g.requestDirection(k, g.trail(k).front().in);   // undo the auto-pilot's first choice
    ASSERT_EQ(g.trail(k).front().out, g.trail(k).front().in);
}

// Plays frames until `done` says so; the events of each frame are passed to it.
bool runUntil(Game& g, const std::function<bool(const GameEvents&)>& done, int maxFrames, float dt = kDt)
{
    for (int i = 0; i < maxFrames; ++i) {
        g.update(dt);
        if (done(g.takeEvents())) return true;
    }
    return false;
}

// Plays frames until the snake has made `steps` moves in all.
bool runSteps(Game& g, uint64_t steps, int k = 0)
{
    return runUntil(g, [&](const GameEvents&) { return g.snake(k).steps >= steps || g.over(); }, 100000)
        && g.snake(k).steps >= steps;
}

bool valid(const Game& g)
{
    std::string why;
    const bool ok = g.checkInvariants(&why);
    EXPECT_TRUE(ok) << why;
    return ok;
}

int manhattan(Cell a, Cell b)
{
    return std::abs(a.x - b.x) + std::abs(a.y - b.y) + std::abs(a.z - b.z);
}

bool adjacent(Cell a, Cell b)
{
    return a.z == b.z && std::abs(a.x - b.x) + std::abs(a.y - b.y) == 1;
}

} // namespace

// --- construction and reset ----------------------------------------------------

TEST(Game, StartsWithASnakeGoingUpFromTheCentre)
{
    Game g(quiet(), 1);
    EXPECT_EQ(g.players(), 1);
    EXPECT_EQ(g.length(), 4);
    ASSERT_EQ(g.trail().size(), 4u);
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ(g.trail()[static_cast<size_t>(i)].cell, (Cell{ 9, 9 - i, 0 }));
        EXPECT_EQ(g.trail()[static_cast<size_t>(i)].in, Dir::Up);
        EXPECT_TRUE(g.isOccupied(Cell{ 9, 9 - i, 0 }));
    }
    EXPECT_EQ(g.state(), GameState::Playing);
    EXPECT_FALSE(g.over());
    EXPECT_EQ(g.score(), 0);
    EXPECT_EQ(g.applesEaten(), 0);
    EXPECT_FLOAT_EQ(g.progress(), 0.0f);
    EXPECT_FLOAT_EQ(g.visualLength(), 3.0f);
    EXPECT_TRUE(g.autopilot());
    EXPECT_EQ(g.loser(), -1);
    EXPECT_FALSE(g.board().terraced());
    valid(g);
}

TEST(Game, TheAppleIsOnAFreeCellOfTheBoard)
{
    for (uint32_t seed = 1; seed <= 10; ++seed) {
        Game g(quiet(), seed);
        EXPECT_TRUE(g.board().walkable(g.apple()));
        EXPECT_FALSE(g.isOccupied(g.apple()));
        EXPECT_FALSE(g.isObstacle(g.apple()));
        EXPECT_FLOAT_EQ(g.appleAge(), 0.0f);
    }
}

TEST(Game, ConstructionRaisesTheResetEventOnce)
{
    Game g(quiet(), 2);
    EXPECT_TRUE(g.takeEvents().reset);
    EXPECT_FALSE(g.takeEvents().reset);
}

TEST(Game, InitialLengthIsAtMostHalfTheHeight)
{
    GameConfig c = quiet();
    c.width = 12;
    c.height = 6;
    c.initialLength = 10;
    Game g(c, 3);
    EXPECT_EQ(g.length(), 3);
    valid(g);
}

TEST(Game, ConfigIsKept)
{
    GameConfig c = quiet();
    c.width = 12;
    c.height = 12;
    c.wrap = true;
    Game g(c, 4);
    EXPECT_EQ(g.config().width, 12);
    EXPECT_EQ(g.board().width(), 12);
    EXPECT_TRUE(g.board().wrap());
    EXPECT_FLOAT_EQ(g.config().maxSpeed(), c.baseSpeed * c.maxSpeedFactor);
}

TEST(GameConfig, EvenHotAndHungryTheSnakeStaysUnderAboutX29)
{
    // The growth top speed, a hot afternoon (+10 %) and hunger (+6 %).
    const GameConfig c;
    EXPECT_LE(c.maxSpeedFactor * 1.10f * 1.06f, 2.95f);
    EXPECT_GE(c.maxSpeedFactor * 1.10f * 1.06f, 2.8f);
}

TEST(Game, ResetBringsBackTheStartAndKeepsTheAutopilotChoice)
{
    Game g(quiet(), 5);
    takeControl(g);
    ASSERT_TRUE(runSteps(g, 2));
    g.takeEvents();
    g.reset();
    EXPECT_TRUE(g.takeEvents().reset);
    EXPECT_FALSE(g.autopilot());
    EXPECT_EQ(g.trail().front().cell, (Cell{ 9, 9, 0 }));
    EXPECT_EQ(g.snake().steps, 0u);
    EXPECT_FLOAT_EQ(g.timeSinceReset(), 0.0f);
    valid(g);
}

TEST(Game, TimersAdvanceWithUpdates)
{
    Game g(quiet(), 6);
    g.update(0.05f);
    g.update(0.05f);
    EXPECT_NEAR(g.timeSinceReset(), 0.1f, 1e-5f);
    EXPECT_NEAR(g.stateTime(), 0.1f, 1e-5f);
    EXPECT_NEAR(g.appleAge(), 0.1f, 1e-5f);
}

// --- speed and movement ---------------------------------------------------------

TEST(Game, SpeedStartsAtTheBaseSpeed)
{
    Game g(quiet(), 7);
    EXPECT_FLOAT_EQ(g.speed(), 2.5f);
}

TEST(Game, SpeedFactorAndSeasonsScaleTheSpeed)
{
    Game g(quiet(), 8);
    g.setSpeedFactor(0.5f);
    EXPECT_FLOAT_EQ(g.speed(), 1.25f);
    g.setSpeedFactor(1.0f);
    g.setSeasonRules(1.0f, 0.0f, false, 0.0f);   // deep winter: 8 % slower
    EXPECT_NEAR(g.speed(), 2.5f * 0.92f, 1e-5f);
    g.setSeasonRules(0.0f, 1.0f, true, 0.0f);    // heat: 10 % faster
    EXPECT_NEAR(g.speed(), 2.5f * 1.1f, 1e-5f);
}

TEST(Game, SpeedGrowsLinearlyWithTheLengthUpToLengthForMaxSpeed)
{
    GameConfig c = quiet();
    c.width = 12;
    c.height = 12;
    c.baseSpeed = 6.0f;
    c.maxSpeedFactor = 3.0f;
    c.lengthForMaxSpeed = 6;   // two cells more than at the start
    Game g(c, 9);
    int maxLength = 0;
    for (int i = 0; i < 6000 && maxLength < 7; ++i) {
        g.update(kDt);
        g.takeEvents();
        if (g.hungry()) continue;
        const float t = std::clamp(static_cast<float>(g.length() - 4) / 2.0f, 0.0f, 1.0f);
        ASSERT_NEAR(g.speed(), 6.0f * (1.0f + 2.0f * t), 1e-4f) << "length " << g.length();
        maxLength = std::max(maxLength, g.length());
    }
    EXPECT_GE(maxLength, 7);   // past lengthForMaxSpeed: clamped to the top speed
}

TEST(Game, ProgressAdvancesAtTheSpeed)
{
    Game g(quiet(), 10);
    takeControl(g);
    g.update(0.1f);
    EXPECT_NEAR(g.progress(), 0.25f, 1e-5f);
    EXPECT_NEAR(g.distanceTravelled(), 0.25, 1e-5);
}

TEST(Game, LongFramesAreClampedToATenthOfASecond)
{
    Game g(quiet(), 11);
    takeControl(g);
    g.update(5.0f);
    EXPECT_NEAR(g.progress(), 0.25f, 1e-5f);
    EXPECT_EQ(g.snake().steps, 0u);
}

TEST(Game, PausedGameDoesNotChange)
{
    Game g(quiet(), 12);
    g.setPaused(true);
    EXPECT_TRUE(g.paused());
    g.update(0.1f);
    EXPECT_FLOAT_EQ(g.progress(), 0.0f);
    EXPECT_FLOAT_EQ(g.timeSinceReset(), 0.0f);
    g.togglePause();
    EXPECT_FALSE(g.paused());
    g.update(0.1f);
    EXPECT_GT(g.progress(), 0.0f);
}

TEST(Game, ZeroSpeedFactorFreezesTheSnakeButNotTime)
{
    Game g(quiet(), 13);
    g.setSpeedFactor(0.0f);
    for (int i = 0; i < 60; ++i) g.update(kDt);
    EXPECT_FLOAT_EQ(g.progress(), 0.0f);
    EXPECT_EQ(g.trail().front().cell, (Cell{ 9, 9, 0 }));
    EXPECT_NEAR(g.timeSinceReset(), 1.0f, 1e-3f);
}

TEST(Game, OneStepMovesTheHeadAndFreesTheTail)
{
    Game g(quiet(), 14);
    takeControl(g);
    ASSERT_TRUE(runSteps(g, 1));
    EXPECT_EQ(g.trail().front().cell, (Cell{ 9, 10, 0 }));
    EXPECT_EQ(g.trail()[1].cell, (Cell{ 9, 9, 0 }));
    EXPECT_TRUE(g.isOccupied(Cell{ 9, 10, 0 }));
    EXPECT_FALSE(g.isOccupied(Cell{ 9, 6, 0 }));
    EXPECT_EQ(g.length(), 4);
    EXPECT_LT(g.progress(), 1.0f);
    // A little history is kept behind the tail, for the rendering.
    EXPECT_GE(g.trail().size(), 5u);
    EXPECT_LE(static_cast<int>(g.trail().size()), g.length() + 3);
    valid(g);
}

TEST(Game, IsOccupiedIsFalseOutsideTheBoard)
{
    Game g(quiet(), 15);
    EXPECT_FALSE(g.isOccupied(Cell{ -1, 0, 0 }));
    EXPECT_FALSE(g.isOccupied(Cell{ 0, 18, 0 }));
    EXPECT_FALSE(g.isObstacle(Cell{ 18, 0, 0 }));
}

// --- deaths ---------------------------------------------------------------------

TEST(Game, RunningIntoTheOuterWallKills)
{
    Game g(quiet(), 16);
    takeControl(g);
    GameEvents last;
    ASSERT_TRUE(runUntil(g, [&](const GameEvents& e) { last = e; return e.died; }, 2000));
    EXPECT_EQ(g.state(), GameState::Dying);
    EXPECT_TRUE(g.over());
    EXPECT_EQ(g.loser(), 0);
    EXPECT_EQ(last.snake, 0);
    EXPECT_TRUE(g.snake().dead);
    EXPECT_EQ(g.trail().front().cell, (Cell{ 9, 17, 0 }));   // stopped against the wall
    EXPECT_FLOAT_EQ(g.progress(), 1.0f);
    valid(g);
}

TEST(Game, AfterADeathTheGameRestartsByItself)
{
    GameConfig c = quiet();
    c.deathDuration = 0.5f;
    Game g(c, 17);
    takeControl(g);
    ASSERT_TRUE(runUntil(g, [](const GameEvents& e) { return e.died; }, 2000));
    ASSERT_TRUE(runUntil(g, [](const GameEvents& e) { return e.reset; }, 60));
    EXPECT_EQ(g.state(), GameState::Playing);
    EXPECT_FALSE(g.snake().dead);
    EXPECT_EQ(g.loser(), -1);
    EXPECT_EQ(g.trail().front().cell, (Cell{ 9, 9, 0 }));
}

TEST(Game, WithoutAutoRestartTheGameStaysOver)
{
    GameConfig c = quiet();
    c.deathDuration = 0.5f;
    Game g(c, 18);
    g.setAutoRestart(false);
    takeControl(g);
    ASSERT_TRUE(runUntil(g, [](const GameEvents& e) { return e.died; }, 2000));
    EXPECT_FALSE(runUntil(g, [](const GameEvents& e) { return e.reset; }, 120));
    EXPECT_TRUE(g.over());
    g.reset();
    EXPECT_FALSE(g.over());
}

TEST(Game, ControlsAndExtrasAreRefusedWhileDying)
{
    Game g(quiet(), 19);
    g.setAutoRestart(false);
    takeControl(g);
    ASSERT_TRUE(runUntil(g, [](const GameEvents& e) { return e.died; }, 2000));
    const Dir out = g.trail().front().out;
    g.requestDirection(Dir::Left);
    g.requestTurn(0, 1);
    EXPECT_EQ(g.trail().front().out, out);
    EXPECT_TRUE(g.snake().inputQueue.empty());
    EXPECT_TRUE(g.snake().turnQueue.empty());
    Cell where;
    EXPECT_FALSE(g.strikeBoard(&where));
    EXPECT_FALSE(g.sendBonus(FoodKind::Golden));
    EXPECT_FALSE(g.sendVisitor(VisitorKind::Deer));
    EXPECT_FALSE(g.sendWildSnake());
    EXPECT_FALSE(g.sendCrow());
}

TEST(Game, BitingItsOwnBodyKills)
{
    GameConfig c = quiet();
    c.initialLength = 6;
    Game g(c, 20);
    takeControl(g);
    // Right, down, left: into the 4th segment.
    g.requestDirection(Dir::Right);
    g.requestDirection(Dir::Down);
    g.requestDirection(Dir::Left);
    GameEvents last;
    ASSERT_TRUE(runUntil(g, [&](const GameEvents& e) { last = e; return e.died; }, 2000));
    EXPECT_EQ(g.snake().steps, 2u);
    EXPECT_EQ(g.trail().front().cell, (Cell{ 10, 8, 0 }));
    EXPECT_EQ(g.loser(), 0);
}

TEST(Game, TheHeadMayFollowTheTailClosely)
{
    Game g(quiet(), 21);
    takeControl(g);
    // A tight loop into the cell the tail leaves; on the side without the
    // apple (growing would keep the tail there).
    const bool appleRight = g.apple() == Cell{ 10, 9, 0 } || g.apple() == Cell{ 10, 8, 0 };
    const Dir side = appleRight ? Dir::Left : Dir::Right;
    g.requestDirection(side);
    g.requestDirection(Dir::Down);
    g.requestDirection(opposite(side));
    bool died = false;
    ASSERT_TRUE(runUntil(g, [&](const GameEvents& e) { died = died || e.died; return g.snake().steps >= 3; }, 2000));
    EXPECT_FALSE(died);
    EXPECT_EQ(g.trail().front().cell, (Cell{ 9, 8, 0 }));
    valid(g);
}

// --- wrap -------------------------------------------------------------------------

TEST(Game, WrapModeGoesThroughTheEdges)
{
    GameConfig c = quiet();
    c.width = 12;
    c.height = 12;
    c.wrap = true;
    Game g(c, 22);
    takeControl(g);
    // From y = 6 straight up: past y = 11 it comes back at y = 0.
    bool died = false, sawTop = false, sawBottom = false;
    for (int i = 0; i < 4000 && g.snake().steps < 14; ++i) {
        g.update(kDt);
        died = died || g.takeEvents().died;
        const Cell h = g.trail().front().cell;
        sawTop = sawTop || h.y == 11;
        sawBottom = sawBottom || (sawTop && h.y == 0);
        ASSERT_EQ(h.x, 6);
    }
    EXPECT_FALSE(died);
    EXPECT_TRUE(sawTop);
    EXPECT_TRUE(sawBottom);
    valid(g);
}

// --- manual input -------------------------------------------------------------------

TEST(Game, EarlyInTheCellTheWayOutChangesAtOnce)
{
    Game g(quiet(), 23);
    takeControl(g);
    g.requestDirection(Dir::Left);
    EXPECT_EQ(g.trail().front().out, Dir::Left);
    EXPECT_TRUE(g.snake().inputQueue.empty());
    // Still early: it may change its mind.
    g.requestDirection(Dir::Right);
    EXPECT_EQ(g.trail().front().out, Dir::Right);
    ASSERT_TRUE(runSteps(g, 1));
    EXPECT_EQ(g.trail().front().cell, (Cell{ 10, 9, 0 }));
}

TEST(Game, ReversingIsRefused)
{
    Game g(quiet(), 24);
    takeControl(g);
    g.requestDirection(Dir::Down);
    EXPECT_EQ(g.trail().front().out, Dir::Up);
    EXPECT_TRUE(g.snake().inputQueue.empty());
}

TEST(Game, LateInTheCellKeysAreQueuedWithRules)
{
    Game g(quiet(), 25);
    takeControl(g);
    for (int i = 0; i < 9; ++i) g.update(kDt);   // progress > 0.3
    ASSERT_GT(g.progress(), 0.3f);
    ASSERT_LT(g.progress(), 1.0f);
    const auto& q = g.snake().inputQueue;
    g.requestDirection(Dir::Up);      // already going there
    g.requestDirection(Dir::Down);    // reverse
    EXPECT_TRUE(q.empty());
    g.requestDirection(Dir::Left);
    ASSERT_EQ(q.size(), 1u);
    EXPECT_EQ(g.trail().front().out, Dir::Up);   // too late for this cell
    g.requestDirection(Dir::Left);    // same as the last one
    g.requestDirection(Dir::Right);   // reverse of the last one
    EXPECT_EQ(q.size(), 1u);
    g.requestDirection(Dir::Up);
    g.requestDirection(Dir::Left);
    EXPECT_EQ(q.size(), 3u);
    g.requestDirection(Dir::Up);      // full
    ASSERT_EQ(q.size(), 3u);
    EXPECT_EQ(q[0], Dir::Left);
    EXPECT_EQ(q[1], Dir::Up);
    EXPECT_EQ(q[2], Dir::Left);
}

TEST(Game, QueuedKeysAreUsedOnePerCell)
{
    Game g(quiet(), 26);
    takeControl(g);
    for (int i = 0; i < 9; ++i) g.update(kDt);
    g.requestDirection(Dir::Left);
    g.requestDirection(Dir::Up);
    ASSERT_TRUE(runSteps(g, 1));
    EXPECT_EQ(g.trail().front().cell, (Cell{ 9, 10, 0 }));
    EXPECT_EQ(g.trail().front().out, Dir::Left);
    ASSERT_TRUE(runSteps(g, 2));
    EXPECT_EQ(g.trail().front().cell, (Cell{ 8, 10, 0 }));
    EXPECT_EQ(g.trail().front().out, Dir::Up);
    ASSERT_TRUE(runSteps(g, 3));
    EXPECT_EQ(g.trail().front().cell, (Cell{ 8, 11, 0 }));
    EXPECT_EQ(g.trail().front().out, Dir::Up);   // then straight on
    EXPECT_TRUE(g.snake().inputQueue.empty());
}

TEST(Game, ASnakeOfOneCellMayReverse)
{
    GameConfig c = quiet();
    c.initialLength = 1;
    Game g(c, 27);
    takeControl(g);
    g.requestDirection(Dir::Down);
    EXPECT_EQ(g.trail().front().out, Dir::Down);
}

TEST(Game, TurnEventWhenTheHeadLeavesACellAnotherWay)
{
    Game g(quiet(), 28);
    takeControl(g);
    g.requestDirection(Dir::Left);
    GameEvents e;
    ASSERT_TRUE(runUntil(g, [&](const GameEvents& ev) { e = ev; return g.snake().steps >= 1; }, 1000));
    EXPECT_TRUE(e.turned);
    ASSERT_TRUE(runUntil(g, [&](const GameEvents& ev) { e = ev; return g.snake().steps >= 2; }, 1000));
    EXPECT_FALSE(e.turned);
}

TEST(Game, RequestTurnEarlyTurnsOutOfThisCell)
{
    Game g(quiet(), 29);
    takeControl(g);
    g.requestTurn(0, -1);
    EXPECT_EQ(g.trail().front().out, Dir::Left);   // left of up
    Game h(quiet(), 29);
    takeControl(h);
    h.requestTurn(0, 1);
    EXPECT_EQ(h.trail().front().out, Dir::Right);
}

TEST(Game, RequestTurnQueuesLaterTurnsUpToThree)
{
    Game g(quiet(), 30);
    takeControl(g);
    g.requestTurn(0, 0);   // no side: ignored
    EXPECT_EQ(g.trail().front().out, Dir::Up);
    g.requestTurn(0, -1);
    const auto& q = g.snake().turnQueue;
    EXPECT_TRUE(q.empty());
    g.requestTurn(0, 1);
    g.requestTurn(0, 1);
    g.requestTurn(0, -1);
    g.requestTurn(0, -1);
    ASSERT_EQ(q.size(), 3u);
    EXPECT_EQ(q[0], 1);
    EXPECT_EQ(q[1], 1);
    EXPECT_EQ(q[2], -1);
}

TEST(Game, TurnsAreRelativeToTheHeadingThen)
{
    Game g(quiet(), 31);
    takeControl(g);
    g.requestTurn(0, -1);   // left: now going left
    g.requestTurn(0, 1);    // then right of left: up
    ASSERT_TRUE(runSteps(g, 1));
    EXPECT_EQ(g.trail().front().cell, (Cell{ 8, 9, 0 }));
    EXPECT_EQ(g.trail().front().out, Dir::Up);
    ASSERT_TRUE(runSteps(g, 2));
    EXPECT_EQ(g.trail().front().cell, (Cell{ 8, 10, 0 }));
}

TEST(Game, KeysAndTurnsClearEachOthersQueues)
{
    Game g(quiet(), 32);
    takeControl(g);
    for (int i = 0; i < 9; ++i) g.update(kDt);
    g.requestDirection(Dir::Left);
    ASSERT_EQ(g.snake().inputQueue.size(), 1u);
    g.requestTurn(0, 1);
    EXPECT_TRUE(g.snake().inputQueue.empty());
    EXPECT_EQ(g.snake().turnQueue.size(), 1u);
    g.requestDirection(Dir::Right);
    EXPECT_TRUE(g.snake().turnQueue.empty());
    EXPECT_EQ(g.snake().inputQueue.size(), 1u);
}

// --- auto-pilot ---------------------------------------------------------------------

TEST(Game, TheAutopilotEatsApplesAndTheSnakeGrows)
{
    GameConfig c = quiet();
    c.baseSpeed = 8.0f;
    Game g(c, 33);
    EXPECT_FALSE(g.plannedPath().empty());
    GameEvents e;
    const Cell apple = g.apple();
    ASSERT_TRUE(runUntil(g, [&](const GameEvents& ev) { e = ev; valid(g); return ev.ate || ev.died; }, 3000));
    ASSERT_TRUE(e.ate);
    EXPECT_EQ(e.ateKind, FoodKind::Apple);
    EXPECT_EQ(e.ateAt, apple);
    EXPECT_EQ(g.trail().front().cell, apple);
    EXPECT_EQ(g.score(), 1);
    EXPECT_EQ(g.applesEaten(), 1);
    EXPECT_EQ(g.snake().growPending, 1);
    EXPECT_EQ(g.snake().stepsSinceApple, 0);
    EXPECT_NE(g.apple(), apple);
    EXPECT_FALSE(g.isOccupied(g.apple()));
    EXPECT_FLOAT_EQ(g.appleAge(), 0.0f);
    EXPECT_EQ(g.best(), 1);
    // It grows during the next move.
    const uint64_t s = g.snake().steps;
    ASSERT_TRUE(runSteps(g, s + 1));
    EXPECT_EQ(g.length(), 5);
    EXPECT_EQ(g.snake().growPending, 0);
    valid(g);
}

TEST(Game, TheAutopilotPlansAPathThatStartsNextToTheHead)
{
    Game g(quiet(), 34);
    const std::vector<Cell>& path = g.plannedPath();
    ASSERT_FALSE(path.empty());
    EXPECT_EQ(g.plannedKind(), AutopilotDecision::Kind::Apple);
    EXPECT_EQ(path.back(), g.apple());
    const StepResult r = g.board().step(Pose{ g.trail().front().cell, Dir::Sink, g.trail().front().in }, g.trail().front().out);
    EXPECT_EQ(path.front(), r.to.cell);
    for (size_t i = 1; i < path.size(); ++i) EXPECT_TRUE(adjacent(path[i - 1], path[i]));
}

TEST(Game, TurningTheAutopilotOffClearsThePlan)
{
    Game g(quiet(), 35);
    ASSERT_FALSE(g.plannedPath().empty());
    g.setAutopilot(false);
    EXPECT_FALSE(g.autopilot());
    EXPECT_TRUE(g.plannedPath().empty());
    g.setAutopilot(true);
    EXPECT_TRUE(g.autopilot());
    g.setAutopilot(3, false);   // no such snake: ignored
    g.setAutopilot(-1, false);
    EXPECT_TRUE(g.autopilot());
}

TEST(Game, ManualSnakeKeepsStraightWithoutInput)
{
    Game g(quiet(), 36);
    takeControl(g);
    ASSERT_TRUE(runSteps(g, 3));
    EXPECT_EQ(g.trail().front().cell, (Cell{ 9, 12, 0 }));
    EXPECT_TRUE(g.plannedPath().empty());
}

TEST(Game, TheAutopilotPlaysSafelyForAWhile)
{
    GameConfig c = quiet();
    c.width = 12;
    c.height = 12;
    c.baseSpeed = 10.0f;
    Game g(c, 37);
    int eaten = 0;
    for (int i = 0; i < 1500; ++i) {
        g.update(kDt);
        const GameEvents e = g.takeEvents();
        eaten += e.ate ? 1 : 0;
        if (!valid(g)) break;
    }
    EXPECT_GE(eaten, 5);
}

// --- winning, best score -------------------------------------------------------------

namespace {

// A board one cell wide, wrapped: going straight up, the snake eats every
// apple and fills it.
GameConfig tinyColumn()
{
    GameConfig c = quiet();
    c.width = 1;
    c.height = 4;
    c.wrap = true;
    c.initialLength = 2;
    c.winDuration = 0.5f;
    return c;
}

} // namespace

TEST(Game, FillingTheBoardWins)
{
    Game g(tinyColumn(), 38);
    takeControl(g);
    g.setBest(1);
    bool newBest = false;
    GameEvents e;
    ASSERT_TRUE(runUntil(g, [&](const GameEvents& ev) { e = ev; newBest = newBest || ev.newBest; return ev.won || ev.died; }, 3000));
    ASSERT_TRUE(e.won);
    EXPECT_EQ(g.state(), GameState::Won);
    EXPECT_TRUE(g.over());
    EXPECT_EQ(g.length(), 4);
    EXPECT_EQ(g.score(), 3);
    EXPECT_EQ(g.best(), 3);
    EXPECT_TRUE(newBest);
    valid(g);
    // Then a new game.
    ASSERT_TRUE(runUntil(g, [](const GameEvents& ev) { return ev.reset; }, 60));
    EXPECT_EQ(g.state(), GameState::Playing);
    EXPECT_EQ(g.score(), 0);
    EXPECT_EQ(g.best(), 3);
}

TEST(Game, NoNewBestWithoutAPreviousBest)
{
    Game g(tinyColumn(), 39);
    takeControl(g);
    bool newBest = false;
    ASSERT_TRUE(runUntil(g, [&](const GameEvents& ev) { newBest = newBest || ev.newBest; return ev.won || ev.died; }, 3000));
    EXPECT_FALSE(newBest);
    EXPECT_EQ(g.best(), 3);
}

// --- two players ------------------------------------------------------------------------

TEST(GameTwoPlayers, SnakesStartApartGoingOppositeWays)
{
    GameConfig c = quiet();
    c.players = 2;
    Game g(c, 40);
    ASSERT_EQ(g.players(), 2);
    EXPECT_EQ(g.trail(0).front().cell, (Cell{ 6, 9, 0 }));
    EXPECT_EQ(g.trail(0).front().in, Dir::Up);
    EXPECT_EQ(g.trail(1).front().cell, (Cell{ 11, 8, 0 }));
    EXPECT_EQ(g.trail(1).front().in, Dir::Down);
    for (int i = 0; i < 4; ++i) {
        EXPECT_TRUE(g.isOccupied(Cell{ 6, 9 - i, 0 }));
        EXPECT_TRUE(g.isOccupied(Cell{ 11, 8 + i, 0 }));
    }
    EXPECT_FALSE(g.isOccupied(g.apple()));
    valid(g);
}

TEST(GameTwoPlayers, PlayersAreCappedToTwo)
{
    GameConfig c = quiet();
    c.players = 5;
    Game g(c, 41);
    EXPECT_EQ(g.players(), 2);
    c.players = 0;
    Game h(c, 41);
    EXPECT_EQ(h.players(), 1);
}

TEST(GameTwoPlayers, EachSnakeHasItsOwnControls)
{
    GameConfig c = quiet();
    c.players = 2;
    Game g(c, 42);
    g.setAutopilot(1, false);
    EXPECT_TRUE(g.autopilot(0));
    EXPECT_FALSE(g.autopilot(1));
    g.requestDirection(1, g.trail(1).front().in);
    g.requestDirection(1, Dir::Right);
    EXPECT_EQ(g.trail(1).front().out, Dir::Right);
    g.requestDirection(7, Dir::Left);   // no such snake: ignored
    g.requestTurn(7, 1);
    g.reset();
    EXPECT_FALSE(g.autopilot(1));       // kept from game to game
    EXPECT_TRUE(g.autopilot(0));
}

TEST(GameTwoPlayers, RunningIntoTheOtherSnakeLoses)
{
    GameConfig c = quiet();
    c.players = 2;
    Game g(c, 43);
    takeControl(g, 0);
    takeControl(g, 1);
    g.requestDirection(0, Dir::Right);   // along y = 9
    g.requestDirection(1, Dir::Left);    // along y = 8
    // When snake 0 reaches x = 9 it turns down, into snake 1's body.
    ASSERT_TRUE(runUntil(g, [&](const GameEvents&) { return g.trail(0).front().cell == Cell{ 9, 9, 0 }; }, 2000));
    g.requestDirection(0, Dir::Down);
    GameEvents e;
    ASSERT_TRUE(runUntil(g, [&](const GameEvents& ev) { e = ev; return ev.died; }, 2000));
    EXPECT_EQ(e.snake, 0);
    EXPECT_EQ(g.loser(), 0);
    EXPECT_TRUE(g.snake(0).dead);
    EXPECT_FALSE(g.snake(1).dead);
}

TEST(GameTwoPlayers, BothAutopilotsPlayWithoutBreakingTheRules)
{
    GameConfig c = quiet();
    c.players = 2;
    c.baseSpeed = 8.0f;
    Game g(c, 44);
    for (int i = 0; i < 900; ++i) {
        g.update(kDt);
        const GameEvents e = g.takeEvents();
        if (e.ate) {
            EXPECT_TRUE(e.snake == 0 || e.snake == 1);
        }
        if (!valid(g)) break;
    }
}

// --- obstacles, mushrooms, lightning ---------------------------------------------------

TEST(Game, RocksAreApartOnOpenGroundAndLeaveTheWayClear)
{
    for (uint32_t seed = 1; seed <= 5; ++seed) {
        GameConfig c = quiet();
        c.obstacles = 6;
        Game g(c, seed);
        const auto& rocks = g.obstacles();
        EXPECT_GT(rocks.size(), 0u);
        EXPECT_LE(rocks.size(), 6u);
        for (size_t i = 0; i < rocks.size(); ++i) {
            EXPECT_TRUE(g.isObstacle(rocks[i]));
            EXPECT_TRUE(g.board().openTop(rocks[i]));
            EXPECT_FALSE(g.isOccupied(rocks[i]));
            EXPECT_NE(rocks[i], g.apple());
            // Not right in front of the snake.
            EXPECT_FALSE(rocks[i].x == 9 && rocks[i].y >= 9 && rocks[i].y <= 14);
            for (size_t j = i + 1; j < rocks.size(); ++j)
                EXPECT_TRUE(std::abs(rocks[i].x - rocks[j].x) > 1 || std::abs(rocks[i].y - rocks[j].y) > 1);
        }
        valid(g);
    }
}

TEST(Game, RocksAreLimitedToASixthOfTheBoard)
{
    GameConfig c = quiet();
    c.width = 6;
    c.height = 6;
    c.obstacles = 100;
    Game g(c, 45);
    EXPECT_LE(g.obstacles().size(), 6u);
    valid(g);
}

TEST(Game, MushroomsBlockLikeRocks)
{
    for (uint32_t seed = 1; seed <= 8; ++seed) {
        GameConfig c = quiet();
        c.maxMushrooms = 3;
        Game g(c, seed);
        EXPECT_LE(g.mushrooms().size(), 3u);
        for (const Cell& m : g.mushrooms()) {
            EXPECT_TRUE(g.isObstacle(m));
            EXPECT_FALSE(g.isOccupied(m));
        }
        EXPECT_TRUE(g.obstacles().empty());
        valid(g);
    }
}

TEST(Game, LightningLeavesARockAwayFromTheHeadThatCrumbles)
{
    GameConfig c = quiet();
    c.scorchTime = 1.0f;
    Game g(c, 46);
    g.setSpeedFactor(0.0f);
    Cell where{ -1, -1, -1 };
    ASSERT_TRUE(g.strikeBoard(&where));
    EXPECT_TRUE(g.isObstacle(where));
    EXPECT_GE(manhattan(where, g.trail().front().cell), 4);
    EXPECT_NE(where, g.apple());
    ASSERT_EQ(g.scorched().size(), 1u);
    EXPECT_EQ(g.scorched()[0].cell, where);
    valid(g);
    GameEvents e;
    ASSERT_TRUE(runUntil(g, [&](const GameEvents& ev) { e = ev; return ev.scorchGone; }, 120));
    EXPECT_EQ(e.scorchGoneAt, where);
    EXPECT_FALSE(g.isObstacle(where));
    EXPECT_TRUE(g.scorched().empty());
    EXPECT_TRUE(g.strikeBoard(nullptr));
}

// --- bonuses -----------------------------------------------------------------------

TEST(GameBonus, OnlyBonusKindsCanBeSent)
{
    Game g(quiet(), 47);
    EXPECT_FALSE(g.sendBonus(FoodKind::Apple));
    EXPECT_FALSE(g.sendBonus(FoodKind::Rabbit));
}

TEST(GameBonus, AGoldenAppleAppearsOnAFreeCellAndVanishes)
{
    GameConfig c = quiet();
    c.goldenLife = 2.0f;
    Game g(c, 48);
    g.setSpeedFactor(0.0f);
    g.takeEvents();
    ASSERT_TRUE(g.sendBonus(FoodKind::Golden));
    const GameEvents e = g.takeEvents();
    EXPECT_TRUE(e.bonusSpawned);
    EXPECT_EQ(e.bonusKind, FoodKind::Golden);
    const Bonus& b = g.golden();
    ASSERT_TRUE(b.active);
    EXPECT_EQ(b.cell, e.bonusAt);
    EXPECT_NE(b.cell, g.apple());
    EXPECT_FALSE(g.isOccupied(b.cell));
    EXPECT_FLOAT_EQ(b.life, 2.0f);
    valid(g);
    const Cell at = b.cell;
    GameEvents gone;
    ASSERT_TRUE(runUntil(g, [&](const GameEvents& ev) { gone = ev; return ev.bonusGone; }, 200));
    EXPECT_EQ(gone.bonusGoneKind, FoodKind::Golden);
    EXPECT_EQ(gone.bonusGoneAt, at);
    EXPECT_FALSE(g.golden().active);
    EXPECT_FALSE(gone.burrow);   // golden apples do not go underground
}

TEST(GameBonus, TheAutopilotEatsAGoldenAppleForThreePoints)
{
    GameConfig c = quiet();
    c.goldenLife = 1000.0f;
    c.baseSpeed = 8.0f;
    Game g(c, 49);
    ASSERT_TRUE(g.sendBonus(FoodKind::Golden));
    const Cell golden = g.golden().cell;
    int before = g.score();
    GameEvents e;
    const bool ok = runUntil(g, [&](const GameEvents& ev) {
        e = ev;
        if (ev.ate && ev.ateKind == FoodKind::Golden) return true;
        before = g.score();
        return ev.died;
    }, 6000);
    ASSERT_TRUE(ok);
    ASSERT_TRUE(e.ate);
    EXPECT_EQ(e.ateKind, FoodKind::Golden);
    EXPECT_EQ(e.ateAt, golden);
    EXPECT_EQ(g.score(), before + 3);
    EXPECT_GE(g.snake().growPending, 2);
    EXPECT_FALSE(g.golden().active);
}

TEST(GameBonus, AMouseComesOutOnOpenGroundAndRunsAbout)
{
    Game g(quiet(), 50);
    g.setSpeedFactor(0.0f);
    ASSERT_TRUE(g.sendBonus(FoodKind::Mouse));
    const Bonus& m = g.mouse();
    ASSERT_TRUE(m.active);
    EXPECT_EQ(m.kind, FoodKind::Mouse);
    EXPECT_TRUE(g.board().openTop(m.cell));
    EXPECT_GE(m.huntAt, 8.0f);
    EXPECT_LE(m.huntAt, 15.0f);
    EXPECT_FLOAT_EQ(m.life, 60.0f);
    const Cell start = m.cell;
    int moves = 0;
    Cell last = start;
    for (int i = 0; i < 6 * 60; ++i) {
        g.update(kDt);
        g.takeEvents();
        ASSERT_TRUE(g.mouse().active);
        if (g.mouse().cell != last) {
            EXPECT_TRUE(adjacent(last, g.mouse().cell));
            EXPECT_TRUE(g.board().openTop(g.mouse().cell));
            EXPECT_FALSE(g.isOccupied(g.mouse().cell));
            EXPECT_NE(g.mouse().cell, g.apple());
            last = g.mouse().cell;
            ++moves;
        }
    }
    EXPECT_GT(moves, 0);
    valid(g);
}

TEST(GameBonus, AHedgehogCurlsUpWhenASnakeComesClose)
{
    Game g(quiet(), 51);
    g.setSpeedFactor(0.0f);
    ASSERT_TRUE(g.sendBonus(FoodKind::Hedgehog));
    ASSERT_TRUE(g.hedgehog().active);
    EXPECT_FLOAT_EQ(g.hedgehog().life, 25.0f);
    const int d = manhattan(g.hedgehog().cell, g.trail().front().cell);
    EXPECT_EQ(g.hedgehogCurled(), d <= 2);
}

TEST(GameBonus, NoHedgehogNoCurl)
{
    Game g(quiet(), 52);
    EXPECT_FALSE(g.hedgehog().active);
    EXPECT_FALSE(g.hedgehogCurled());
}

TEST(GameBonus, AWindfallLandsNearTheEdge)
{
    Game g(quiet(), 53);
    ASSERT_TRUE(g.sendBonus(FoodKind::Windfall));
    const Cell c = g.windfall().cell;
    EXPECT_TRUE(g.windfall().active);
    EXPECT_LE(std::min({ c.x, c.y, 17 - c.x, 17 - c.y }), 1);
    EXPECT_TRUE(g.board().openTop(c));
}

TEST(GameBonus, AFrogComesOutAndIsHuntedLater)
{
    Game g(quiet(), 54);
    ASSERT_TRUE(g.sendBonus(FoodKind::Frog));
    EXPECT_TRUE(g.frog().active);
    EXPECT_EQ(g.frog().kind, FoodKind::Frog);
    EXPECT_GE(g.frog().huntAt, 8.0f);
    EXPECT_TRUE(g.board().openTop(g.frog().cell));
}

// --- the eagle ------------------------------------------------------------------------

TEST(GameEagle, NoEagleWithoutPrey)
{
    Game g(quiet(), 55);
    EXPECT_FALSE(g.sendEagle());
    EXPECT_FALSE(g.eagle().active);
}

TEST(GameEagle, SentForAMouseItCatchesItAndFliesAway)
{
    Game g(quiet(), 56);
    g.setSpeedFactor(0.0f);
    ASSERT_TRUE(g.sendBonus(FoodKind::Mouse));
    g.takeEvents();
    ASSERT_TRUE(g.sendEagle(&g.mouse()));
    EXPECT_TRUE(g.takeEvents().eagleComing);
    EXPECT_TRUE(g.eagle().active);
    EXPECT_TRUE(g.eagle().hunting);
    EXPECT_EQ(g.eagle().target, FoodKind::Mouse);
    EXPECT_FALSE(g.eagle().owl);
    EXPECT_FALSE(g.sendEagle());   // one at a time
    bool dived = false;
    GameEvents e;
    ASSERT_TRUE(runUntil(g, [&](const GameEvents& ev) { e = ev; dived = dived || ev.eagleDives; return ev.eagleCaught; }, 30 * 60));
    EXPECT_TRUE(dived);
    EXPECT_FALSE(g.mouse().active);
    EXPECT_TRUE(g.eagle().carrying);
    EXPECT_EQ(g.eagle().state, Eagle::State::Leaving);
    ASSERT_TRUE(runUntil(g, [&](const GameEvents&) { return !g.eagle().active; }, 30 * 60));
}

TEST(GameEagle, BirdsFlyOverTheRaisedLevelsNotThroughThem)
{
    // On the 3D map: the eagle after a mouse, the crow after the apple. In
    // every frame each is above the ground under it, but right over its prey.
    int checked = 0;
    for (uint32_t seed = 1; seed <= 30; ++seed) {
        GameConfig cfg = quiet();
        cfg.terrain = true;
        Game g(cfg, seed);
        g.setSpeedFactor(0.0f);
        if (!g.sendBonus(FoodKind::Mouse) || !g.sendEagle(&g.mouse())) continue;
        const Cell prey = g.mouse().cell;
        const Cell apple = g.apple();
        const bool crow = g.sendCrow();
        auto above = [&](float x, float y, float z, Cell target, const char* who) {
            const int cx = static_cast<int>(std::floor(x)), cy = static_cast<int>(std::floor(y));
            if (cx < 0 || cy < 0 || cx >= g.board().width() || cy >= g.board().height()) return;
            if (std::hypot(x - (static_cast<float>(target.x) + 0.5f), y - (static_cast<float>(target.y) + 0.5f)) < 0.7f) return;
            // (above it: diving next to a raised level, it may skim its edge)
            EXPECT_GE(z, static_cast<float>(g.board().level(cx, cy)) + 0.2f) << who << " seed " << seed << " at " << x << "," << y;
            ++checked;
        };
        for (int f = 0; f < 60 * 60 && (g.eagle().active || g.crow().active); ++f) {
            g.update(1.0f / 60.0f);
            g.takeEvents();
            if (g.eagle().active) above(g.eagle().x, g.eagle().y, g.eagle().z, prey, "eagle");
            if (crow && g.crow().active) above(g.crow().x, g.crow().y, g.crow().z, apple, "crow");
        }
    }
    EXPECT_GT(checked, 5000);
}

TEST(GameEagle, AtNightItIsAnOwl)
{
    Game g(quiet(), 57);
    g.setNight(true);
    ASSERT_TRUE(g.sendBonus(FoodKind::Frog));
    ASSERT_TRUE(g.sendEagle());
    EXPECT_TRUE(g.eagle().owl);
    EXPECT_FALSE(g.eagle().hunting);
    EXPECT_EQ(g.eagle().target, FoodKind::Frog);
}

// --- animals from the forest --------------------------------------------------------

TEST(GameVisitor, AnAnimalCrossesTheBoardFromEdgeToEdge)
{
    Game g(quiet(), 58);
    g.takeEvents();
    ASSERT_TRUE(g.sendVisitor(VisitorKind::Deer));
    const GameEvents e = g.takeEvents();
    EXPECT_TRUE(e.visitorComing);
    EXPECT_EQ(e.visitorKind, VisitorKind::Deer);
    const Visitor& v = g.visitor();
    ASSERT_TRUE(v.active);
    EXPECT_EQ(v.kind, VisitorKind::Deer);
    EXPECT_EQ(v.length, 2);
    EXPECT_FALSE(v.onBoard());   // still in the forest
    EXPECT_EQ(v.frontIndex(), -1);
    ASSERT_GE(v.path.size(), 1u);
    auto onEdge = [](Cell c) { return c.x == 0 || c.y == 0 || c.x == 17 || c.y == 17; };
    EXPECT_TRUE(onEdge(v.path.front()));
    EXPECT_TRUE(onEdge(v.path.back()));
    for (size_t i = 1; i < v.path.size(); ++i) EXPECT_TRUE(adjacent(v.path[i - 1], v.path[i]));
    for (const Cell& c : v.path) EXPECT_EQ(c.z, 0);
    EXPECT_FALSE(g.sendVisitor(VisitorKind::Rabbit));   // one at a time
}

namespace {

// Does the way of the animal cross the snake (or the cell ahead of its head)?
bool crossesTheSnake(const Game& g, const Visitor& v)
{
    const Segment& h = g.trail().front();
    const StepResult ahead = g.board().step(Pose{ h.cell, h.down, h.in }, h.out);
    for (const Cell& c : v.path)
        if (g.isOccupied(c) || c == ahead.to.cell) return true;
    return false;
}

} // namespace

TEST(GameVisitor, TheAnimalWalksAcrossAndGoesBackIntoTheForest)
{
    for (uint32_t seed = 59; seed < 200; ++seed) {
        Game g(quiet(), seed);
        g.setSpeedFactor(0.0f);
        ASSERT_TRUE(g.sendVisitor(VisitorKind::Rabbit));
        if (crossesTheSnake(g, g.visitor())) continue;
        bool seen = false;
        ASSERT_TRUE(runUntil(g, [&](const GameEvents&) {
            if (g.visitor().onBoard()) {
                seen = true;
                const int f = g.visitor().frontIndex();
                EXPECT_GE(f, 0);
                EXPECT_TRUE(g.visitor().covers(g.visitor().path[static_cast<size_t>(f)]));
            }
            return !g.visitor().active;
        }, 2000, 0.1f));
        EXPECT_TRUE(seen);
        EXPECT_EQ(g.visitor().turns, 0);
        return;
    }
    FAIL() << "no crossing away from the snake";
}

TEST(GameVisitor, AnAnimalWhoseWayIsBlockedTurnsBack)
{
    for (uint32_t seed = 59; seed < 200; ++seed) {
        Game g(quiet(), seed);
        g.setSpeedFactor(0.0f);
        ASSERT_TRUE(g.sendVisitor(VisitorKind::Deer));
        if (!crossesTheSnake(g, g.visitor())) continue;
        for (int i = 0; i < 400 && g.visitor().active; ++i) {
            g.update(0.1f);
            g.takeEvents();
            for (int k = 0; k < g.length(); ++k) ASSERT_FALSE(g.visitor().covers(g.trail()[static_cast<size_t>(k)].cell));
        }
        EXPECT_GE(g.visitor().turns, 1);
        EXPECT_FALSE(g.over());
        return;
    }
    FAIL() << "no crossing over the snake";
}

TEST(GameVisitor, BearsSleepInWinter)
{
    Game g(quiet(), 60);
    g.setWinter(true);
    ASSERT_TRUE(g.sendVisitor(VisitorKind::Bear));
    EXPECT_EQ(g.visitor().kind, VisitorKind::Deer);
}

TEST(GameVisitor, AtNightAFoxFollowsTheRabbit)
{
    Game g(quiet(), 61);
    g.setNight(true);
    g.takeEvents();
    ASSERT_TRUE(g.sendVisitor(VisitorKind::Rabbit));
    EXPECT_TRUE(g.takeEvents().foxComing);
    ASSERT_TRUE(g.fox().active);
    EXPECT_EQ(g.fox().kind, VisitorKind::Fox);
    EXPECT_LT(g.fox().pos, g.visitor().pos);
    EXPECT_EQ(g.fox().path.size(), g.visitor().path.size());
}

TEST(GameVisitor, NoFoxByDay)
{
    Game g(quiet(), 62);
    ASSERT_TRUE(g.sendVisitor(VisitorKind::Rabbit));
    EXPECT_FALSE(g.fox().active);
}

// An animal coming onto the board calls (not only one turning back at the
// edge).
TEST(GameVisitor, EnteringTheBoardRaisesAnEvent)
{
    for (uint32_t seed = 63; seed < 200; ++seed) {
        Game g(quiet(), seed);
        g.setSpeedFactor(0.0f);
        ASSERT_TRUE(g.sendVisitor(VisitorKind::Deer));
        if (crossesTheSnake(g, g.visitor())) continue;
        bool entered = false;
        runUntil(g, [&](const GameEvents& e) { entered = entered || e.visitorEnters; return g.visitor().onBoard(); }, 600, 0.1f);
        ASSERT_TRUE(g.visitor().onBoard());
        EXPECT_TRUE(entered);
        return;
    }
    FAIL() << "no crossing away from the snake";
}

TEST(GameVisitor, TheWildSnakeIsLongAndComesAlone)
{
    Game g(quiet(), 64);
    g.takeEvents();
    ASSERT_TRUE(g.sendWildSnake());
    EXPECT_TRUE(g.takeEvents().wildSnakeComing);
    const Visitor& w = g.wildSnake();
    ASSERT_TRUE(w.active);
    EXPECT_EQ(w.kind, VisitorKind::WildSnake);
    EXPECT_EQ(w.length, 9);
    EXPECT_GE(w.path.size(), 4u);
    for (size_t i = 1; i < w.path.size(); ++i) EXPECT_TRUE(adjacent(w.path[i - 1], w.path[i]));
    EXPECT_FALSE(g.sendWildSnake());
}

// --- the crow ---------------------------------------------------------------------------

TEST(GameCrow, TheCrowEatsALonelyAppleOrIsScaredAway)
{
    Game g(quiet(), 65);
    g.setSpeedFactor(0.0f);
    g.takeEvents();
    ASSERT_TRUE(g.sendCrow());
    EXPECT_TRUE(g.takeEvents().crowComing);
    EXPECT_TRUE(g.crow().active);
    EXPECT_EQ(g.crow().apple, g.apple());
    EXPECT_FALSE(g.sendCrow());
    const Cell apple = g.apple();
    const bool near = manhattan(apple, g.trail().front().cell) <= 3;
    GameEvents e;
    ASSERT_TRUE(runUntil(g, [&](const GameEvents& ev) { e = ev; return ev.crowAte || ev.crowScared; }, 60 * 60));
    if (near) {
        EXPECT_TRUE(e.crowScared);
        EXPECT_EQ(g.apple(), apple);
    } else {
        EXPECT_TRUE(e.crowAte);
        EXPECT_EQ(e.crowAteAt, apple);
        EXPECT_FLOAT_EQ(g.appleBitten(), 0.0f);   // a new apple
        EXPECT_EQ(g.crow().state, Crow::State::Leaving);
    }
}

TEST(GameCrow, PeckingBitesTheApple)
{
    // Look for a start where the apple is away from the head.
    for (uint32_t seed = 66; seed < 100; ++seed) {
        Game g(quiet(), seed);
        if (manhattan(g.apple(), g.trail().front().cell) <= 4) continue;
        g.setSpeedFactor(0.0f);
        ASSERT_TRUE(g.sendCrow());
        ASSERT_TRUE(runUntil(g, [&](const GameEvents&) { return g.crow().state == Crow::State::Pecking; }, 30 * 60));
        for (int i = 0; i < 60; ++i) g.update(kDt);
        EXPECT_GT(g.appleBitten(), 0.05f);
        EXPECT_LT(g.appleBitten(), 1.0f);
        return;
    }
    FAIL() << "no start with the apple away from the head";
}

// --- seasons and weather ------------------------------------------------------------------

TEST(GameWeather, ApplesRotInSummerOnly)
{
    Game g(quiet(), 67);
    g.setSpeedFactor(0.0f);
    for (int i = 0; i < 330; ++i) g.update(0.1f);   // 33 s
    EXPECT_FLOAT_EQ(g.appleRot(), 0.0f);
    g.setSeasonRules(0.0f, 0.5f, true, 0.0f);
    EXPECT_NEAR(g.appleRot(), (g.appleAge() - 28.0f) / 10.0f, 1e-3f);
    for (int i = 0; i < 60; ++i) g.update(0.1f);
    EXPECT_FLOAT_EQ(g.appleRot(), 1.0f);
}

TEST(GameWeather, RainFillsTheHollowsAndTheyDryAfterwards)
{
    Game g(quiet(), 68);
    g.setSpeedFactor(0.0f);
    auto wettest = [&]() {
        float m = 0.0f;
        for (int y = 0; y < 18; ++y)
            for (int x = 0; x < 18; ++x) m = std::max(m, g.puddle(x, y));
        return m;
    };
    auto water = [&]() {
        float sum = 0.0f;
        for (int y = 0; y < 18; ++y)
            for (int x = 0; x < 18; ++x) sum += g.puddle(x, y);
        return sum;
    };
    EXPECT_FLOAT_EQ(wettest(), 0.0f);
    g.setRaining(true);
    for (int i = 0; i < 300; ++i) g.update(0.1f);
    EXPECT_GT(wettest(), 0.3f);
    const float wet = water();
    int puddles = 0;
    for (int y = 0; y < 18; ++y)
        for (int x = 0; x < 18; ++x) {
            const Cell c{ x, y, 0 };
            EXPECT_EQ(g.inPuddle(c), g.puddle(x, y) > 0.3f);
            EXPECT_EQ(g.inHollow(c), g.inPuddle(c));   // no flood on a flat board
            puddles += g.inPuddle(c) ? 1 : 0;
        }
    EXPECT_GT(puddles, 0);
    EXPECT_LT(puddles, 18 * 18);
    EXPECT_FLOAT_EQ(g.puddle(-1, 0), 0.0f);
    EXPECT_FLOAT_EQ(g.puddle(0, 18), 0.0f);
    g.setRaining(false);
    for (int i = 0; i < 300; ++i) g.update(0.1f);
    EXPECT_LT(water(), wet);
}

TEST(GameWeather, FreezingTurnsPuddlesToIce)
{
    Game g(quiet(), 69);
    g.setSpeedFactor(0.0f);
    g.setFreezing(true);
    EXPECT_FALSE(g.frozen());   // nothing to freeze yet
    g.setFreezing(false);
    g.setRaining(true);
    for (int i = 0; i < 300; ++i) g.update(0.1f);
    g.setRaining(false);
    g.setFreezing(true);
    EXPECT_TRUE(g.frozen());
    int ice = 0;
    for (const Cell& c : g.board().nodes()) {
        EXPECT_EQ(g.onIce(c), g.inHollow(c));
        ice += g.onIce(c) ? 1 : 0;
    }
    EXPECT_GT(ice, 0);
}

TEST(GameWeather, NothingFloodsOnAFlatBoard)
{
    Game g(quiet(), 70);
    g.floodNow();
    EXPECT_FLOAT_EQ(g.flood(), 1.0f);
    g.update(kDt);
    EXPECT_FLOAT_EQ(g.flood(), 0.0f);
    EXPECT_FALSE(g.flooded(Cell{ 3, 3, 0 }));
}

TEST(GameWeather, AFloodCoversTheGroundLevelOfThe3DMap)
{
    GameConfig c = quiet();
    c.terrain = true;
    Game g(c, 71);
    g.setSpeedFactor(0.0f);
    g.floodNow();
    int wet = 0, dry = 0;
    for (const Cell& n : g.board().nodes()) {
        const bool low = n.z == 0 && g.board().level(n.x, n.y) == 0;
        EXPECT_EQ(g.flooded(n), low);
        EXPECT_EQ(g.inPuddle(n), low);
        (low ? wet : dry) += 1;
    }
    EXPECT_GT(wet, 0);
    EXPECT_GT(dry, 0);
    // The downpour keeps it up.
    g.setDownpour(true);
    for (int i = 0; i < 50; ++i) g.update(0.1f);
    EXPECT_FLOAT_EQ(g.flood(), 1.0f);
    // When it stops, the water goes down.
    g.setDownpour(false);
    ASSERT_TRUE(runUntil(g, [](const GameEvents& e) { return e.floodGone; }, 400, 0.1f));
    EXPECT_LE(g.flood(), 0.35f);
}

TEST(GameWeather, ALongDownpourFloodsTheGroundLevel)
{
    GameConfig c = quiet();
    c.terrain = true;
    Game g(c, 72);
    g.setSpeedFactor(0.0f);
    g.setDownpour(true);
    for (int i = 0; i < 150; ++i) g.update(0.1f);   // 15 s: not yet
    EXPECT_FLOAT_EQ(g.flood(), 0.0f);
    ASSERT_TRUE(runUntil(g, [](const GameEvents& e) { return e.floodRising; }, 300, 0.1f));
    EXPECT_GT(g.flood(), 0.35f);
}

// --- fish in the flood ------------------------------------------------------------------

namespace {

Game floodedGame(uint32_t seed, GameConfig c = quiet())
{
    c.terrain = true;
    Game g(c, seed);
    g.floodNow();
    g.setDownpour(true);   // the flood stays
    return g;
}

} // namespace

TEST(GameFish, NoFishWithoutAFlood)
{
    GameConfig c = quiet();
    c.terrain = true;
    Game g(c, 81);
    EXPECT_EQ(g.sendFish(), 0);
    EXPECT_TRUE(g.fish().empty());
    // Nor on a flat board, even "flooded".
    Game flat(quiet(), 82);
    flat.floodNow();
    EXPECT_EQ(flat.sendFish(), 0);
}

TEST(GameFish, AFishIsWorthTwoPointsAndGrowsTheSnakeByOne)
{
    EXPECT_EQ(foodValue(FoodKind::Fish), 2);
    EXPECT_EQ(foodGrowth(FoodKind::Fish), 1);
}

TEST(GameFish, TheyDartAboutInTheWaterOnly)
{
    Game g = floodedGame(83);
    g.setSpeedFactor(0.0f);
    ASSERT_EQ(g.sendFish(), g.config().maxFish);
    std::vector<Cell> start;
    for (const Bonus& f : g.fish()) {
        EXPECT_TRUE(f.active);
        EXPECT_EQ(f.kind, FoodKind::Fish);
        EXPECT_TRUE(g.flooded(f.cell));
        start.push_back(f.cell);
    }
    int moved = 0;
    for (int i = 0; i < 20 * 60; ++i) {
        g.update(kDt);
        ASSERT_EQ(static_cast<int>(g.fish().size()), g.config().maxFish);
        for (size_t k = 0; k < g.fish().size(); ++k) {
            const Cell c = g.fish()[k].cell;
            EXPECT_TRUE(g.flooded(c));
            EXPECT_FALSE(g.isOccupied(c));
            EXPECT_FALSE(c == g.apple());
            for (size_t j = 0; j < k; ++j) EXPECT_FALSE(c == g.fish()[j].cell);   // one per cell
        }
    }
    for (size_t k = 0; k < start.size(); ++k)
        if (!(g.fish()[k].cell == start[k])) ++moved;
    EXPECT_GT(moved, 0);
}

TEST(GameFish, TheyComeByThemselvesInADeepFlood)
{
    GameConfig c = quiet();
    c.bonuses = true;
    Game g = floodedGame(84, c);
    g.setSpeedFactor(0.0f);
    EXPECT_TRUE(g.fish().empty());
    for (int i = 0; i < 300; ++i) g.update(0.1f);
    EXPECT_GT(g.fish().size(), 0u);
    EXPECT_LE(static_cast<int>(g.fish().size()), c.maxFish);
}

TEST(GameFish, TheyOnlyLiveAsLongAsTheFlood)
{
    Game g = floodedGame(85);
    g.setSpeedFactor(0.0f);
    ASSERT_GT(g.sendFish(), 0);
    g.setDownpour(false);
    ASSERT_TRUE(runUntil(g, [](const GameEvents& e) { return e.floodGone; }, 600, 0.1f));
    g.update(0.1f);
    EXPECT_TRUE(g.fish().empty());
    EXPECT_EQ(g.sendFish(), 0);
}

TEST(GameFish, TheSnakeCatchesOneAndTheyFleeFromIt)
{
    // The auto-pilot goes for the fish that come close; they flee from the
    // head, mostly.
    bool caught = false;
    int away = 0, closer = 0;
    for (uint32_t seed = 86; seed < 92 && !caught; ++seed) {
        GameConfig c = quiet();
        c.maxFish = 6;
        Game g = floodedGame(seed, c);
        g.sendFish();
        for (int i = 0; i < 240 * 30 && !caught; ++i) {
            std::vector<std::pair<Cell, int>> before;
            for (const Bonus& f : g.fish()) before.push_back({ f.cell, 0 });
            const Cell head = g.trail().front().cell;
            const int scoreBefore = g.score();
            const int growBefore = g.snake().growPending;
            g.update(1.0f / 30.0f);
            const GameEvents e = g.takeEvents();
            if (e.ate && e.ateKind == FoodKind::Fish) {
                caught = true;
                EXPECT_EQ(g.score() - scoreBefore, 2);
                EXPECT_EQ(g.snake().growPending - growBefore, 1);
                EXPECT_TRUE(g.flooded(e.ateAt));
            }
            if (g.over()) break;
            for (size_t k = 0; k < g.fish().size() && k < before.size(); ++k) {
                const Cell a = before[k].first, b = g.fish()[k].cell;
                if (a == b) continue;
                auto d = [&](Cell x) { return std::abs(x.x - head.x) + std::abs(x.y - head.y) + std::abs(x.z - head.z); };
                if (d(a) > 2) continue;
                (d(b) > d(a) ? away : closer) += 1;
            }
            if (g.fish().empty()) g.sendFish();
        }
    }
    EXPECT_TRUE(caught);
    EXPECT_GT(away, closer);
}

TEST(GameFish, NothingElseComesOutOnAFish)
{
    Game g = floodedGame(92);
    g.setSpeedFactor(0.0f);
    ASSERT_GT(g.sendFish(), 0);
    for (int i = 0; i < 40; ++i) {
        if (g.sendBonus(FoodKind::Golden)) {
            for (const Bonus& f : g.fish()) EXPECT_FALSE(f.cell == g.golden().cell);
        }
        g.update(0.5f);
    }
}

TEST(GameEagle, AtNightTheOwlTakesOffFromItsBranch)
{
    Game g(quiet(), 93);
    g.setNight(true);
    g.setOwlPerch(-4.0f, 6.0f, 1.2f);
    ASSERT_TRUE(g.sendBonus(FoodKind::Mouse));
    ASSERT_TRUE(g.sendEagle(&g.mouse()));
    const Eagle& e = g.eagle();
    EXPECT_TRUE(e.owl);
    EXPECT_TRUE(e.fromPerch);
    EXPECT_FLOAT_EQ(e.x, -4.0f);
    EXPECT_FLOAT_EQ(e.y, 6.0f);
    EXPECT_FLOAT_EQ(e.z, 1.2f);
    // Towards its prey, climbing.
    const float px = static_cast<float>(g.mouse().cell.x) + 0.5f - e.x, py = static_cast<float>(g.mouse().cell.y) + 0.5f - e.y;
    EXPECT_GT(px * e.vx + py * e.vy, 0.0f);
    for (int i = 0; i < 30; ++i) g.update(kDt);
    EXPECT_GT(g.eagle().z, 1.2f);
}

TEST(GameEagle, ByDayTheEagleIgnoresTheOwlsBranch)
{
    Game g(quiet(), 94);
    g.setOwlPerch(-4.0f, 6.0f, 1.2f);
    ASSERT_TRUE(g.sendBonus(FoodKind::Mouse));
    ASSERT_TRUE(g.sendEagle());
    EXPECT_FALSE(g.eagle().owl);
    EXPECT_FALSE(g.eagle().fromPerch);
    // Nor the owl when its branch is too far away.
    Game n(quiet(), 95);
    n.setNight(true);
    n.setOwlPerch(-400.0f, 6.0f, 1.2f);
    ASSERT_TRUE(n.sendBonus(FoodKind::Mouse));
    ASSERT_TRUE(n.sendEagle());
    EXPECT_TRUE(n.eagle().owl);
    EXPECT_FALSE(n.eagle().fromPerch);
}

// --- 3D maps ----------------------------------------------------------------------------

TEST(Game3D, TheSnakeStartsOnATopOfTheTerracedBoard)
{
    GameConfig c = quiet();
    c.terrain = true;
    for (uint32_t seed = 1; seed <= 5; ++seed) {
        Game g(c, seed);
        EXPECT_TRUE(g.board().terraced());
        for (int i = 0; i < g.length(); ++i) EXPECT_TRUE(g.board().onTop(g.trail()[static_cast<size_t>(i)].cell));
        valid(g);
    }
}

TEST(Game3D, TheAutopilotClimbsAndKeepsTheRules)
{
    for (bool ladders : { false, true }) {
        GameConfig c = quiet();
        c.terrain = true;
        c.ladders = ladders;
        c.baseSpeed = 10.0f;
        Game g(c, 73);
        EXPECT_EQ(g.board().hasLadders(), ladders);
        for (int i = 0; i < 900; ++i) {
            g.update(kDt);
            g.takeEvents();
            if (!valid(g)) break;
        }
    }
}

// --- invariants ----------------------------------------------------------------------------

TEST(Game, CheckInvariantsAcceptsANullReason)
{
    Game g(quiet(), 74);
    EXPECT_TRUE(g.checkInvariants(nullptr));
    std::string why = "untouched";
    EXPECT_TRUE(g.checkInvariants(&why));
    EXPECT_EQ(why, "untouched");
}

TEST(Game, HungerComesAfterSeventyMovesWithoutFoodAndSpeedsUp)
{
    GameConfig c = quiet();
    c.width = 12;
    c.height = 12;
    c.wrap = true;
    c.baseSpeed = 10.0f;
    // Round and round column 6 of a wrapped board, away from the apple.
    for (uint32_t seed = 75; seed < 120; ++seed) {
        Game g(c, seed);
        if (g.apple().x == 6) continue;
        takeControl(g);
        EXPECT_FALSE(g.hungry());
        ASSERT_TRUE(runSteps(g, 70));
        EXPECT_EQ(g.snake().stepsSinceApple, 70);
        EXPECT_FALSE(g.hungry());
        EXPECT_FLOAT_EQ(g.speed(), 10.0f);
        ASSERT_TRUE(runSteps(g, 71));
        EXPECT_TRUE(g.hungry());
        EXPECT_NEAR(g.speed(), 10.0f * 1.06f, 1e-4f);
        return;
    }
    FAIL() << "no start with the apple off column 6";
}

// A fleeing fish is clearly slower than the snake swimming (at 60 % of its
// speed in the water), even at its starting speed: it can be caught.
TEST(GameFish, AFleeingFishIsSlowerThanTheSwimmingSnake)
{
    const GameConfig c;
    const float fishCellsPerSecond = 1.0f / (c.fishStepTime * c.fishFleeFactor);
    const float snakeSwimming = c.baseSpeed * 0.6f;
    EXPECT_LT(fishCellsPerSecond, 0.75f * snakeSwimming);
}
