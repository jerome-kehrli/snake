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
#include <string>
#include <vector>

#include "game/game.h"

namespace snake {

// What the games leave behind, from one session to the next: worn paths
// where the snakes go often, flowers where apples were eaten, moss on the
// walls nobody touches; and the orchard, apple trees grown from the apples
// that were never eaten. Kept for each board size, saved in a small file.
class WorldMemory
{
public:
    struct Marks
    {
        int w = 0, h = 0;
        std::vector<float> wear;      // w*h: how often a head went there
        std::vector<float> flowers;   // w*h: apples eaten there
        std::vector<float> moss;      // (w+2)*(h+2), the ring around the board: 0 bare .. 1 mossy
    };
    // An apple tree: on a side of the board (0 bottom, 1 right, 2 top,
    // 3 left), at "along" (-1..1) of that side, "out" cells beyond the wall.
    struct Tree
    {
        int side = 0;
        float along = 0.0f;
        float out = 2.0f;
        float growth = 0.0f;   // 0 a seedling .. 1 grown, with apples
        uint32_t seed = 1;
    };

    bool load(const std::string& path);
    bool save(const std::string& path) const;

    // Follows a game being played (every frame, with its events).
    void observe(const Game& game, const GameEvents& events, float dt);

    const Marks* marks(int w, int h) const;
    const std::vector<Tree>& orchard() const { return trees_; }
    int matureTrees() const;
    // Changes whenever something visible changes (the renderer refreshes).
    uint32_t version() const { return version_; }

    static float wearShown(float w) { return 1.0f - std::exp(-w / 30.0f); }

private:
    Marks& marksFor(int w, int h);
    void sprout(const Game& game, Cell where);
    void gameOver();

    std::vector<Marks> boards_;
    std::vector<Tree> trees_;
    std::vector<Cell> lastHead_;
    uint32_t version_ = 1;
    std::mt19937 rng_{ 2024u };
};

} // namespace snake
