// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

// Headless self test of the game rules and of the auto-pilot.
//
//  - plays games with the auto-pilot and checks the game invariants at
//    every frame,
//  - plays games with random manual input and checks the invariants too,
//  - reports how well the auto-pilot does.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>

#include "game/game.h"

using namespace snake;

namespace {

int failures = 0;

void check(bool ok, const char* what, const std::string& detail = std::string())
{
    if (!ok) {
        ++failures;
        std::printf("FAILED: %s %s\n", what, detail.c_str());
    }
}

struct Stats
{
    int games = 0;
    int totalScore = 0;
    int bestScore = 0;
    int totalLength = 0;
    int wins = 0;
    int bonusesSpawned = 0;
    int bonusesEaten = 0;
    int turnsThroughEdges = 0;
    int levelChanges = 0;      // moves up or down a wall
    int visitors = 0;          // animals from the forest
    int rabbitsEaten = 0;
    int animalCrashes = 0;
    int eagles = 0;
    int eagleCatches = 0;
};

// Plays until `games` games are over (or the time budget is exhausted).
Stats play(const GameConfig& cfg, bool autopilot, int games, uint32_t seed, int maxFramesPerGame, bool storm = false)
{
    Game game(cfg, seed);
    game.setRaining(storm);
    game.setAutopilot(autopilot);
    std::mt19937 rng(seed * 7u + 1u);

    Stats stats;
    const float dt = 1.0f / 60.0f;
    int frame = 0;
    int lastScore = 0;
    int lastLength = 0;
    std::string why;

    while (stats.games < games) {
        if (!autopilot && rng() % 20 == 0) game.requestDirection(kAllDirs[rng() % 4]);
        if (!autopilot && game.players() > 1 && rng() % 20 == 0) game.requestDirection(1, kAllDirs[rng() % 4]);

        const Cell headBefore = game.trail().front().cell;
        if (storm && frame % 400 == 0) {
            game.setSpeedFactor(frame % 800 == 0 ? 0.85f : 1.0f);   // snow now and then
            Cell hit;
            if (game.strikeBoard(&hit)
                && std::abs(hit.x - headBefore.x) + std::abs(hit.y - headBefore.y) + std::abs(hit.z - headBefore.z) < 4)
                check(false, "lightning strikes next to the head");
        }
        game.update(dt);
        ++frame;
        lastScore = std::max(lastScore, game.score());
        lastLength = std::max(lastLength, game.length());
        const Cell headAfter = game.trail().front().cell;
        if (std::abs(headAfter.x - headBefore.x) > 1 || std::abs(headAfter.y - headBefore.y) > 1)
            ++stats.turnsThroughEdges;
        if (headAfter.z != headBefore.z) ++stats.levelChanges;

        if (!game.checkInvariants(&why)) {
            check(false, "invariant", why);
            return stats;
        }
        if (!storm && game.length() >= cfg.lengthForMaxSpeed
            && std::fabs(game.speed() / (game.hungry() ? 1.06f : 1.0f) - cfg.maxSpeed()) > 1e-3f) {
            check(false, "top speed reached at the configured length");
            return stats;
        }

        const GameEvents e = game.takeEvents();
        if (e.bonusSpawned) ++stats.bonusesSpawned;
        if (e.visitorComing) ++stats.visitors;
        if (e.ate && e.ateKind == FoodKind::Rabbit) ++stats.rabbitsEaten;
        if (e.hitVisitor) ++stats.animalCrashes;
        if (e.eagleComing) ++stats.eagles;
        if (e.eagleCaught) ++stats.eagleCatches;
        if (e.ate && e.ateKind != FoodKind::Apple) ++stats.bonusesEaten;
        if (e.died || e.won || frame > maxFramesPerGame) {
            ++stats.games;
            stats.totalScore += lastScore;
            stats.totalLength += lastLength;
            stats.bestScore = std::max(stats.bestScore, lastScore);
            if (e.won) ++stats.wins;
            lastScore = 0;
            lastLength = 0;
            frame = 0;
            game.reset();
            game.takeEvents();
        }
    }
    return stats;
}

// Chase camera controls: turns to the snake's own left and right.
void testTurns()
{
    check(turned(Dir::Up, Dir::Sink, -1) == Dir::Left && turned(Dir::Up, Dir::Sink, 1) == Dir::Right, "turn on the ground");
    check(turned(Dir::Left, Dir::Sink, -1) == Dir::Down, "second left turn");
    check(turned(Dir::Rise, Dir::Right, -1) == Dir::Up && turned(Dir::Rise, Dir::Right, 1) == Dir::Down, "turn on a wall");
    GameConfig cfg;
    Game game(cfg, 3);
    game.setAutopilot(0, false);
    game.setAutoRestart(false);
    game.reset();
    for (int side : { -1, -1, 1, 1 }) {
        game.requestTurn(0, side);
        for (int i = 0; i < 100; ++i) game.update(1.0f / 60.0f);
    }
    check(game.state() == GameState::Playing && game.snake().trail.front().in == Dir::Up, "left, left, right, right ends heading the same way");
}

void testBasics()
{
    GameConfig cfg;
    Game game(cfg, 42);
    check(game.length() == cfg.initialLength, "initial length");
    check(game.state() == GameState::Playing, "initial state");
    check(!game.isOccupied(game.apple()), "apple on a free cell");

    // A manual snake going straight up dies against the top wall.
    game.setAutopilot(false);
    game.reset();
    game.setAutopilot(false);
    bool died = false;
    for (int i = 0; i < 60 * 20 && !died; ++i) {
        game.update(1.0f / 60.0f);
        died = game.takeEvents().died;
    }
    check(died, "manual snake dies against the wall");

    // Reversing is ignored.
    game.reset();
    game.setAutopilot(false);
    game.update(0.5f / game.speed());   // head in the middle of its cell
    game.requestDirection(Dir::Down);   // opposite of Up: ignored
    check(game.trail().front().out == Dir::Up, "reversal ignored");

    // Speed: base speed at first, top speed at the configured score.
    check(std::fabs(game.speed() - cfg.baseSpeed) < 1e-4f, "initial speed");

    // With connected edges, the same snake goes on for ever.
    GameConfig wrapCfg;
    wrapCfg.wrap = true;
    Game wrapped(wrapCfg, 42);
    wrapped.setAutopilot(false);
    wrapped.reset();
    bool wrapDied = false;
    bool crossed = false;
    for (int i = 0; i < 60 * 20 && !wrapDied; ++i) {
        const Cell before = wrapped.trail().front().cell;
        wrapped.update(1.0f / 60.0f);
        wrapDied = wrapped.takeEvents().died;
        crossed = crossed || wrapped.trail().front().cell.y < before.y;
        std::string why;
        if (!wrapped.checkInvariants(&why)) {
            check(false, "wrap invariant", why);
            break;
        }
    }
    check(!wrapDied && crossed, "snake goes through the edges");

    // Obstacles: placed, never on the snake, and deadly.
    GameConfig rockCfg;
    rockCfg.obstacles = 20;
    for (uint32_t seed = 1; seed <= 30; ++seed) {
        Game g(rockCfg, seed);
        check(static_cast<int>(g.obstacles().size()) >= 10, "enough obstacles placed");
        std::string why;
        check(g.checkInvariants(&why), "obstacle layout", why);
    }
}

// The 3D map: every move can be made backwards, and every cell is reachable.
void testTerrain()
{
    for (uint32_t seed = 1; seed <= 40; ++seed) {
        std::mt19937 rng(seed);
        Board b;
        const int size = 12 + static_cast<int>(seed % 3) * 6;
        const bool ladders = seed % 2 == 0;
        b.makeTerraced(size, size, rng, ladders);
        if (ladders) {
            check(!b.ladders().empty(), "half 3D has ladders");
            // Off the ladders, the walls have no cells.
            for (const Cell& c : b.nodes())
                if (!b.onTop(c)) {
                    bool on = false;
                    for (Dir d : kAllDirs)
                        if (b.solid(step(c, d)) && b.ladderAt(c.x, c.y, d)) on = true;
                    check(on, "wall cell on a ladder");
                }
        }
        check(b.nodeCount() > size * size, "3D map has wall cells");
        int moves = 0;
        for (const Cell& c : b.nodes()) {
            for (Dir down : kAllDirs3) {
                if (down == Dir::Rise) continue;
                const Cell support = step(c, down);
                if (!b.solid(support) && !(down == Dir::Sink && support.z < 0)) continue;
                for (Dir d : kAllDirs3) {
                    if (!isPerpendicular(d, down)) continue;
                    const StepResult r = b.step(Pose{ c, down, d }, d);
                    if (r.kind == StepKind::Out) continue;
                    ++moves;
                    const Dir back = opposite(r.to.heading);
                    const StepResult rb = b.step(Pose{ r.to.cell, r.to.down, back }, back);
                    // (In an inner corner the snake may come back lying against the other wall.)
                    if (rb.kind == StepKind::Out || rb.to.cell != c) {
                        check(false, "3D move cannot be made backwards");
                        return;
                    }
                    if (!isPerpendicular(r.to.heading, r.to.down)) check(false, "3D move leaves the surface");
                }
            }
        }
        check(moves > 0, "3D moves");
        // Connected.
        std::vector<uint8_t> seen(static_cast<size_t>(b.nodeCount()), 0);
        std::vector<Cell> stack{ b.nodes().front() }, nbs;
        seen[0] = 1;
        int reached = 0;
        while (!stack.empty()) {
            const Cell c = stack.back();
            stack.pop_back();
            ++reached;
            b.neighbours(c, nbs);
            for (const Cell& n : nbs)
                if (!seen[static_cast<size_t>(b.id(n))]) {
                    seen[static_cast<size_t>(b.id(n))] = 1;
                    stack.push_back(n);
                }
        }
        check(reached == b.nodeCount(), "3D map connected");
    }

    // Animals cross the ground level, and go back to the forest.
    for (uint32_t seed = 1; seed <= 20; ++seed) {
        GameConfig cfg;
        cfg.terrain = seed % 2 == 0;
        cfg.visitors = false;
        Game g(cfg, seed);
        g.setAutopilot(true);
        const bool sent = g.sendVisitor(static_cast<VisitorKind>(seed % 3));
        check(sent, "an animal can be sent");
        if (!sent) continue;
        for (const Cell& c : g.visitor().path) check(c.z == 0 && g.board().onTop(c), "animals stay on the ground level");
        bool left = false;
        // (from far in the forest and back there: a slow bear takes a while)
        for (int i = 0; i < 60 * 200 && !left; ++i) {
            g.update(1.0f / 60.0f);
            std::string why;
            if (!g.checkInvariants(&why)) {
                check(false, "visitor invariant", why);
                break;
            }
            left = !g.visitor().active || g.state() != GameState::Playing;
            g.takeEvents();
        }
        check(left, "the animal goes away (or is eaten)");
    }
    // The eagle: it comes for a mouse, and often gets it.
    {
        int caught = 0;
        for (uint32_t seed = 1; seed <= 20; ++seed) {
            GameConfig cfg;
            cfg.visitors = false;
            Game g(cfg, seed);
            g.setAutopilot(false);
            g.setAutoRestart(false);
            if (!g.sendBonus(FoodKind::Mouse) || !g.sendEagle()) {
                check(false, "the eagle comes for the mouse");
                continue;
            }
            for (int i = 0; i < 60 * 30 && g.eagle().active; ++i) {
                // Keep the snake out of the way: going round in a square.
                if (i % 30 == 0) g.requestDirection(kAllDirs[(i / 30) % 4]);
                g.update(1.0f / 60.0f);
                caught += g.takeEvents().eagleCaught ? 1 : 0;
            }
        }
        std::printf("eagle: caught the mouse %d times out of 20\n", caught);
        check(caught > 0, "the eagle catches a mouse now and then");
    }
    // The wild snake: it comes out of the forest, often takes the apple,
    // never overlaps the snake, and goes back.
    {
        int ate = 0, sent = 0;
        for (uint32_t seed = 1; seed <= 20; ++seed) {
            GameConfig cfg;
            cfg.terrain = seed % 2 == 0;
            cfg.ladders = seed % 4 == 0;
            cfg.visitors = false;
            Game g(cfg, seed);
            g.setAutopilot(true);
            if (!g.sendWildSnake()) continue;
            ++sent;
            for (const Cell& c : g.wildSnake().path) check(c.z == 0 && g.board().onTop(c), "the wild snake stays on the ground level");
            bool gone = false;
            for (int i = 0; i < 60 * 180 && !gone; ++i) {
                g.update(1.0f / 60.0f);
                std::string why;
                if (!g.checkInvariants(&why)) {
                    check(false, "wild snake invariant", why);
                    break;
                }
                const GameEvents e = g.takeEvents();
                ate += e.wildSnakeAte ? 1 : 0;
                gone = !g.wildSnake().active || g.state() != GameState::Playing;
            }
            check(gone, "the wild snake goes back to the forest");
        }
        std::printf("wild snake: sent %d times, took the apple %d times\n", sent, ate);
        check(sent >= 15, "the wild snake can be sent");
    }
    // A long downpour floods the ground level of the 3D map, then it drains.
    for (uint32_t seed = 1; seed <= 6; ++seed) {
        GameConfig cfg;
        cfg.terrain = true;
        cfg.ladders = seed % 2 == 0;
        cfg.visitors = false;
        Game g(cfg, seed);
        g.setAutopilot(true);
        // The water is what is tested: the snake stays put (a crash would
        // start a new board, without the flood).
        g.setSpeedFactor(0.0f);
        g.setRaining(true);
        g.setDownpour(true);
        bool rose = false, gone = false;
        for (int i = 0; i < 60 * 70; ++i) {
            g.update(1.0f / 60.0f);
            rose = rose || g.takeEvents().floodRising;
        }
        check(rose && g.flood() > 0.9f, "a long downpour floods the ground level");
        g.setRaining(false);
        g.setDownpour(false);
        for (int i = 0; i < 60 * 60; ++i) {
            g.update(1.0f / 60.0f);
            gone = gone || g.takeEvents().floodGone;
            std::string why;
            if (!g.checkInvariants(&why)) {
                check(false, "flood invariant", why);
                break;
            }
        }
        check(gone && g.flood() < 0.05f, "the flood drains");
    }
    // Every mouse and frog is taken by an eagle (an owl at night) after a
    // while, unless a snake eats it first.
    {
        int taken = 0, eaten = 0, owls = 0, total = 0;
        for (uint32_t seed = 1; seed <= 40; ++seed) {
            GameConfig cfg;
            cfg.visitors = false;
            Game g(cfg, seed);
            g.setAutopilot(false);
            g.setAutoRestart(false);
            g.setNight(seed > 20);
            g.setSpeedFactor(0.02f);   // the snake (almost) keeps still: the birds do the rest
            if (!g.sendBonus(seed % 2 ? FoodKind::Mouse : FoodKind::Frog)) continue;
            ++total;
            bool done = false;
            for (int i = 0; i < 60 * 45 && !done; ++i) {
                g.update(1.0f / 60.0f);
                const GameEvents e = g.takeEvents();
                if (e.eagleComing && g.eagle().owl) ++owls;
                if (e.eagleCaught) { ++taken; done = true; }
                if (e.ate && (e.ateKind == FoodKind::Mouse || e.ateKind == FoodKind::Frog)) { ++eaten; done = true; }
                if (e.died) done = true;
            }
        }
        std::printf("hunting: %d mice and frogs, %d taken by a bird (%d owl flights), %d eaten by the snake\n", total, taken, owls, eaten);
        check(taken + eaten >= total - 2, "every mouse and frog is taken by a bird (or eaten)");
        check(owls > 0, "at night the hunter is an owl");
    }
    // Mushrooms: never more than the maximum, on open cells.
    for (uint32_t seed = 1; seed <= 30; ++seed) {
        GameConfig cfg;
        cfg.terrain = seed % 2 == 0;
        Game g(cfg, seed);
        check(static_cast<int>(g.mushrooms().size()) <= cfg.maxMushrooms, "at most 3 mushrooms");
        for (const Cell& c : g.mushrooms()) check(g.board().openTop(c), "mushrooms on open cells");
    }

    // Climbing: on a wall, the arrow towards the wall goes up.
    check(Board::mapInput(Dir::Up, Dir::Up) == Dir::Rise, "push towards the wall climbs");
    check(Board::mapInput(Dir::Down, Dir::Up) == Dir::Sink, "push away from the wall goes down");
    check(Board::mapInput(Dir::Left, Dir::Up) == Dir::Left, "sideways on a wall");
    check(Board::mapInput(Dir::Left, Dir::Sink) == Dir::Left, "on the ground");
}

} // namespace

int main(int argc, char** argv)
{
    const int games = argc > 1 ? std::atoi(argv[1]) : 6;
    // An optional second argument changes the auto-pilot games, to see how
    // much the results vary.
    const uint32_t aiSeed = argc > 2 ? static_cast<uint32_t>(std::atoi(argv[2])) : 4321u;
    const auto t0 = std::chrono::steady_clock::now();

    testBasics();
    testTurns();
    testTerrain();

    GameConfig standard;
    GameConfig wrap;
    wrap.wrap = true;
    GameConfig rocks;
    rocks.obstacles = 19;
    GameConfig small;
    small.width = small.height = 12;
    small.obstacles = 4;
    small.wrap = true;
    GameConfig terrain;
    terrain.terrain = true;
    GameConfig terrainRocks;
    terrainRocks.terrain = true;
    terrainRocks.obstacles = 14;
    GameConfig half;
    half.terrain = true;
    half.ladders = true;
    GameConfig halfRocks = half;
    halfRocks.obstacles = 14;
    GameConfig duel;
    duel.players = 2;
    GameConfig duelHalf = half;
    duelHalf.players = 2;
    GameConfig terrainSmall;
    terrainSmall.terrain = true;
    terrainSmall.width = terrainSmall.height = 12;

    for (const GameConfig* cfg : { &standard, &wrap, &rocks, &small, &terrain, &terrainRocks, &terrainSmall, &half, &halfRocks, &duel, &duelHalf }) {
        const Stats manual = play(*cfg, false, 30, 1234, 60 * 600);
        check(manual.games == 30, "manual games played");
        // (On ladders a random walk rarely climbs: the auto-pilot runs check them.)
        if (cfg->terrain && !cfg->ladders) check(manual.levelChanges > 0, "manual snake climbs");
    }
    std::printf("manual (random input): 330 games on 11 boards (2 of them with two snakes), invariants OK\n");

    // The bars are about 40 to 50% of the median length over many seeds,
    // below the worst seed seen. The games are not the same on every platform (each
    // standard library has its own random distributions), so a bar must
    // hold for any seed, while a broken auto-pilot stays around length 10.
    struct Run { const char* name; const GameConfig* cfg; double minLength; bool storm; };
    const Run runs[] = {
        { "standard", &standard, 100.0, false },
        { "wrap-around", &wrap, 100.0, false },
        { "19 rocks", &rocks, 75.0, false },
        { "12x12 wrap + rocks", &small, 45.0, false },
        { "storm (frogs, lightning)", &standard, 55.0, true },
        { "3D map", &terrain, 75.0, false },
        { "3D map + rocks", &terrainRocks, 70.0, false },
        { "12x12 3D map", &terrainSmall, 40.0, false },
        { "3D map in a storm", &terrain, 80.0, true },
        { "half 3D (ladders)", &half, 60.0, false },
        { "half 3D + rocks", &halfRocks, 40.0, false },
        { "two players", &duel, 12.0, false },
        { "two players, half 3D", &duelHalf, 6.0, false },
    };
    {
        const Stats manual = play(standard, false, 30, 99, 60 * 600, true);
        check(manual.games == 30, "manual games in a storm");
    }
    for (const Run& r : runs) {
        const Stats ai = play(*r.cfg, true, games, aiSeed, 60 * 60 * 30, r.storm);
        const double avgLen = ai.games ? static_cast<double>(ai.totalLength) / ai.games : 0.0;
        const double avgScore = ai.games ? static_cast<double>(ai.totalScore) / ai.games : 0.0;
        std::printf("auto-pilot %-25s %d games, average length %.1f, score %.1f, best %d, "
                    "%d full boards, bonuses %d/%d eaten\n",
                    r.name, ai.games, avgLen, avgScore, ai.bestScore, ai.wins, ai.bonusesEaten, ai.bonusesSpawned);
        // The bars are for an average over several games. A single game (the
        // coverage build plays only one) can be unlucky, so it only has to
        // reach half of it: enough to catch a broken auto-pilot.
        const double bar = games >= 3 ? r.minLength : r.minLength * 0.5;
        check(avgLen >= bar, "auto-pilot average length", r.name);
        check(ai.bonusesSpawned > 0 && ai.bonusesEaten > 0, "bonus items appear and get eaten", r.name);
        std::printf("    animals from the forest: %d, rabbits eaten %d, crashes into a deer or a bear %d; eagles %d, catches %d\n",
                    ai.visitors, ai.rabbitsEaten, ai.animalCrashes, ai.eagles, ai.eagleCatches);
        check(ai.visitors > 0, "animals come out of the forest", r.name);
        if (r.cfg->terrain) {
            std::printf("    %d moves up or down the walls\n", ai.levelChanges);
            check(ai.levelChanges > 0, "auto-pilot climbs", r.name);
        }
        if (r.cfg->wrap) check(ai.turnsThroughEdges > 0, "auto-pilot uses the connected edges", r.name);
    }

    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("%s in %.1f s\n", failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED", secs);
    return failures == 0 ? 0 : 1;
}
