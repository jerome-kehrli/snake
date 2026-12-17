// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/game/memory.h/.cpp (worn paths, flowers, moss, the orchard; saving and loading them).

#include <gtest/gtest.h>

#include <cmath>
#include <fstream>
#include <string>

#include "game/memory.h"
#include "temp_dir.h"

using namespace snake;

namespace {

GameConfig quiet(int w = 18, int h = 18)
{
    GameConfig c;
    c.width = w;
    c.height = h;
    c.bonuses = false;
    c.visitors = false;
    c.maxMushrooms = 0;
    return c;
}

size_t at(const WorldMemory::Marks& m, int x, int y)
{
    return static_cast<size_t>(y * m.w + x);
}

size_t ringAt(const WorldMemory::Marks& m, int rx, int ry)
{
    return static_cast<size_t>(ry * (m.w + 2) + rx);
}

GameEvents ate(FoodKind kind, Cell where)
{
    GameEvents e;
    e.ate = true;
    e.ateKind = kind;
    e.ateAt = where;
    return e;
}

GameEvents windfallGone(Cell where)
{
    GameEvents e;
    e.bonusGone = true;
    e.bonusGoneKind = FoodKind::Windfall;
    e.bonusGoneAt = where;
    return e;
}

void writeFile(const std::string& path, const std::string& text)
{
    std::ofstream out(path);
    out << text;
}

// Many windfalls left on the ground, all around the board.
void plantMany(WorldMemory& m, const Game& g, int rounds)
{
    for (int i = 0; i < rounds; ++i) {
        const int k = i % 18;
        const Cell where = (i / 18) % 4 == 0 ? Cell{ 0, k, 0 }
                         : (i / 18) % 4 == 1 ? Cell{ 17, k, 0 }
                         : (i / 18) % 4 == 2 ? Cell{ k, 0, 0 } : Cell{ k, 17, 0 };
        m.observe(g, windfallGone(where), 0.0f);
    }
}

} // namespace

TEST(WorldMemory, StartsEmpty)
{
    const WorldMemory m;
    EXPECT_EQ(m.marks(18, 18), nullptr);
    EXPECT_TRUE(m.orchard().empty());
    EXPECT_EQ(m.matureTrees(), 0);
    EXPECT_EQ(m.version(), 1u);
}

TEST(WorldMemory, ObservingAGameKeepsMarksForItsBoardSize)
{
    WorldMemory m;
    Game g(quiet(), 1);
    m.observe(g, GameEvents(), 0.0f);
    const WorldMemory::Marks* k = m.marks(18, 18);
    ASSERT_NE(k, nullptr);
    EXPECT_EQ(k->w, 18);
    EXPECT_EQ(k->h, 18);
    EXPECT_EQ(k->wear.size(), 18u * 18u);
    EXPECT_EQ(k->flowers.size(), 18u * 18u);
    EXPECT_EQ(k->moss.size(), 20u * 20u);
    EXPECT_EQ(m.marks(12, 12), nullptr);
    Game small(quiet(12, 10), 2);
    m.observe(small, GameEvents(), 0.0f);
    ASSERT_NE(m.marks(12, 10), nullptr);
    EXPECT_NE(m.marks(18, 18), nullptr);
}

TEST(WorldMemory, TheHeadWearsEachCellItEntersOnce)
{
    WorldMemory m;
    Game g(quiet(), 3);
    g.setAutopilot(false);
    g.requestDirection(Dir::Up);
    const uint32_t v0 = m.version();
    m.observe(g, GameEvents(), 0.0f);
    m.observe(g, GameEvents(), 0.0f);   // same cell: no more wear
    const WorldMemory::Marks* k = m.marks(18, 18);
    ASSERT_NE(k, nullptr);
    EXPECT_FLOAT_EQ(k->wear[at(*k, 9, 9)], 1.0f);
    EXPECT_EQ(m.version(), v0 + 1);
    while (g.snake().steps < 1) g.update(1.0f / 60.0f);
    m.observe(g, GameEvents(), 0.0f);
    EXPECT_FLOAT_EQ(k->wear[at(*k, 9, 10)], 1.0f);
    EXPECT_FLOAT_EQ(k->wear[at(*k, 9, 9)], 1.0f);
    EXPECT_EQ(m.version(), v0 + 2);
    float total = 0.0f;
    for (float w : k->wear) total += w;
    EXPECT_FLOAT_EQ(total, 2.0f);
}

TEST(WorldMemory, NothingWearsOrGrowsWhilePaused)
{
    WorldMemory m;
    Game g(quiet(), 4);
    g.setPaused(true);
    m.observe(g, GameEvents(), 100.0f);
    const WorldMemory::Marks* k = m.marks(18, 18);
    ASSERT_NE(k, nullptr);
    for (float w : k->wear) EXPECT_FLOAT_EQ(w, 0.0f);
    for (float v : k->moss) EXPECT_FLOAT_EQ(v, 0.0f);
}

TEST(WorldMemory, MossSlowlyCoversTheWalls)
{
    WorldMemory m;
    Game g(quiet(), 5);
    m.observe(g, GameEvents(), 450.0f);   // half of the 15 minutes
    const WorldMemory::Marks* k = m.marks(18, 18);
    ASSERT_NE(k, nullptr);
    EXPECT_NEAR(k->moss[ringAt(*k, 0, 0)], 0.5f, 1e-5f);
    m.observe(g, GameEvents(), 10000.0f);
    for (float v : k->moss) EXPECT_FLOAT_EQ(v, 1.0f);
}

TEST(WorldMemory, TheSnakeRubsTheMossOffAlongTheWall)
{
    // A board one cell wide: the head (0, 2) touches both side walls.
    GameConfig c = quiet(1, 4);
    c.initialLength = 2;
    Game g(c, 6);
    ASSERT_EQ(g.trail().front().cell, (Cell{ 0, 2, 0 }));
    WorldMemory m;
    m.observe(g, GameEvents(), 900.0f);   // all mossy, then rubbed
    const WorldMemory::Marks* k = m.marks(1, 4);
    ASSERT_NE(k, nullptr);
    for (int ry = 0; ry < 6; ++ry)
        for (int rx = 0; rx < 3; ++rx) {
            const bool ring = rx == 0 || rx == 2 || ry == 0 || ry == 5;
            const bool rubbed = ring && ry >= 2 && ry <= 4;
            EXPECT_FLOAT_EQ(k->moss[ringAt(*k, rx, ry)], rubbed ? 0.5f : 1.0f) << rx << "," << ry;
        }
}

TEST(WorldMemory, ApplesEatenLeaveFlowers)
{
    WorldMemory m;
    Game g(quiet(), 7);
    m.observe(g, GameEvents(), 0.0f);
    const WorldMemory::Marks* k = m.marks(18, 18);
    ASSERT_NE(k, nullptr);
    const uint32_t v0 = m.version();
    m.observe(g, ate(FoodKind::Apple, Cell{ 3, 4, 0 }), 0.0f);
    m.observe(g, ate(FoodKind::Golden, Cell{ 3, 4, 0 }), 0.0f);
    m.observe(g, ate(FoodKind::Windfall, Cell{ 5, 6, 0 }), 0.0f);
    EXPECT_FLOAT_EQ(k->flowers[at(*k, 3, 4)], 2.0f);
    EXPECT_FLOAT_EQ(k->flowers[at(*k, 5, 6)], 1.0f);
    EXPECT_EQ(m.version(), v0 + 3);
}

TEST(WorldMemory, NoFlowersForAnimalsOrOffTheGround)
{
    WorldMemory m;
    Game g(quiet(), 8);
    m.observe(g, GameEvents(), 0.0f);
    const uint32_t v0 = m.version();
    m.observe(g, ate(FoodKind::Mouse, Cell{ 3, 4, 0 }), 0.0f);
    m.observe(g, ate(FoodKind::Rabbit, Cell{ 3, 4, 0 }), 0.0f);
    m.observe(g, ate(FoodKind::Apple, Cell{ 3, 4, 1 }), 0.0f);    // not on the ground (on a wall)
    m.observe(g, ate(FoodKind::Apple, Cell{ -1, 4, 0 }), 0.0f);   // outside
    m.observe(g, ate(FoodKind::Apple, Cell{ 3, 18, 0 }), 0.0f);
    const WorldMemory::Marks* k = m.marks(18, 18);
    for (float f : k->flowers) EXPECT_FLOAT_EQ(f, 0.0f);
    EXPECT_EQ(m.version(), v0);
}

TEST(WorldMemory, EveryGameOverFadesTheMarksALittle)
{
    WorldMemory m;
    Game g(quiet(), 9);
    m.observe(g, ate(FoodKind::Apple, Cell{ 2, 2, 0 }), 0.0f);
    const WorldMemory::Marks* k = m.marks(18, 18);
    ASSERT_FLOAT_EQ(k->wear[at(*k, 9, 9)], 1.0f);
    const uint32_t v0 = m.version();
    GameEvents died;
    died.died = true;
    m.observe(g, died, 0.0f);
    EXPECT_NEAR(k->wear[at(*k, 9, 9)], 0.985f, 1e-6f);
    EXPECT_NEAR(k->flowers[at(*k, 2, 2)], 0.97f, 1e-6f);
    EXPECT_GT(m.version(), v0);
    GameEvents won;
    won.won = true;
    m.observe(g, won, 0.0f);
    EXPECT_NEAR(k->wear[at(*k, 9, 9)], 0.985f * 0.985f, 1e-6f);
}

TEST(WorldMemory, UneatenWindfallsGrowIntoTreesOnTheNearestSide)
{
    WorldMemory m;
    Game g(quiet(), 10);
    for (int i = 0; i < 60; ++i) m.observe(g, windfallGone(Cell{ 0, 9, 0 }), 0.0f);
    ASSERT_FALSE(m.orchard().empty());
    for (const WorldMemory::Tree& t : m.orchard()) {
        EXPECT_EQ(t.side, 3);   // the left side
        EXPECT_LE(std::fabs(t.along), 0.21f);
        EXPECT_GE(t.out, 1.6f);
        EXPECT_LE(t.out, 3.0f);
        EXPECT_FLOAT_EQ(t.growth, 0.0f);
    }
    // Two trees on a side keep apart.
    for (size_t i = 0; i < m.orchard().size(); ++i)
        for (size_t j = i + 1; j < m.orchard().size(); ++j)
            EXPECT_GE(std::fabs(m.orchard()[i].along - m.orchard()[j].along), 0.22f);
}

TEST(WorldMemory, SidesFollowWhereTheAppleWas)
{
    WorldMemory m;
    Game g(quiet(), 11);
    for (int i = 0; i < 40; ++i) m.observe(g, windfallGone(Cell{ 9, 0, 0 }), 0.0f);
    for (int i = 0; i < 40; ++i) m.observe(g, windfallGone(Cell{ 17, 9, 0 }), 0.0f);
    for (int i = 0; i < 40; ++i) m.observe(g, windfallGone(Cell{ 9, 17, 0 }), 0.0f);
    bool sides[4] = { false, false, false, false };
    for (const WorldMemory::Tree& t : m.orchard()) sides[t.side] = true;
    EXPECT_TRUE(sides[0]);   // bottom
    EXPECT_TRUE(sides[1]);   // right
    EXPECT_TRUE(sides[2]);   // top
    EXPECT_FALSE(sides[3]);
}

TEST(WorldMemory, TheOrchardHasAtMostEightTrees)
{
    WorldMemory m;
    Game g(quiet(), 12);
    plantMany(m, g, 720);
    EXPECT_EQ(m.orchard().size(), 8u);
}

TEST(WorldMemory, TreesBearApplesAfterLongPlay)
{
    WorldMemory m;
    Game g(quiet(), 13);
    plantMany(m, g, 200);
    ASSERT_FALSE(m.orchard().empty());
    m.observe(g, GameEvents(), 20.0f * 60.0f);   // half way
    EXPECT_EQ(m.matureTrees(), 0);
    for (const WorldMemory::Tree& t : m.orchard()) EXPECT_NEAR(t.growth, 0.5f, 1e-5f);
    m.observe(g, GameEvents(), 20.0f * 60.0f);
    EXPECT_EQ(m.matureTrees(), static_cast<int>(m.orchard().size()));
    m.observe(g, GameEvents(), 1e6f);
    for (const WorldMemory::Tree& t : m.orchard()) EXPECT_FLOAT_EQ(t.growth, 1.0f);
}

TEST(WorldMemory, WearShownGrowsTowardsOne)
{
    EXPECT_FLOAT_EQ(WorldMemory::wearShown(0.0f), 0.0f);
    EXPECT_NEAR(WorldMemory::wearShown(30.0f), 1.0f - std::exp(-1.0f), 1e-6f);
    float prev = 0.0f;
    for (float w = 1.0f; w < 300.0f; w += 7.0f) {
        const float s = WorldMemory::wearShown(w);
        EXPECT_GT(s, prev);
        EXPECT_LE(s, 1.0f);
        prev = s;
    }
}

// --- saving and loading ------------------------------------------------------------

TEST(WorldMemoryFile, SaveAndLoadRoundTrip)
{
    TempDir dir;
    const std::string path = dir.file("world.txt");
    WorldMemory a;
    Game g(quiet(), 14);
    Game small(quiet(10, 8), 15);
    a.observe(g, ate(FoodKind::Apple, Cell{ 4, 5, 0 }), 300.0f);
    a.observe(small, GameEvents(), 100.0f);
    plantMany(a, g, 100);
    a.observe(g, GameEvents(), 600.0f);
    ASSERT_TRUE(a.save(path));

    WorldMemory b;
    const uint32_t v0 = b.version();
    ASSERT_TRUE(b.load(path));
    EXPECT_GT(b.version(), v0);
    for (auto size : { std::pair<int, int>{ 18, 18 }, std::pair<int, int>{ 10, 8 } }) {
        const WorldMemory::Marks* x = a.marks(size.first, size.second);
        const WorldMemory::Marks* y = b.marks(size.first, size.second);
        ASSERT_NE(x, nullptr);
        ASSERT_NE(y, nullptr);
        ASSERT_EQ(x->wear.size(), y->wear.size());
        ASSERT_EQ(x->moss.size(), y->moss.size());
        for (size_t i = 0; i < x->wear.size(); ++i) {
            EXPECT_NEAR(x->wear[i], y->wear[i], 0.006f);
            EXPECT_NEAR(x->flowers[i], y->flowers[i], 0.006f);
        }
        for (size_t i = 0; i < x->moss.size(); ++i) EXPECT_NEAR(x->moss[i], y->moss[i], 0.006f);
    }
    ASSERT_EQ(a.orchard().size(), b.orchard().size());
    for (size_t i = 0; i < a.orchard().size(); ++i) {
        const WorldMemory::Tree& s = a.orchard()[i];
        const WorldMemory::Tree& t = b.orchard()[i];
        EXPECT_EQ(s.side, t.side);
        EXPECT_NEAR(s.along, t.along, 1e-4f);
        EXPECT_NEAR(s.out, t.out, 1e-4f);
        EXPECT_NEAR(s.growth, t.growth, 1e-4f);
        EXPECT_EQ(s.seed, t.seed);
    }
    EXPECT_EQ(a.matureTrees(), b.matureTrees());
}

TEST(WorldMemoryFile, AnEmptyMemorySavesAndLoads)
{
    TempDir dir;
    const std::string path = dir.file("empty.txt");
    ASSERT_TRUE(WorldMemory().save(path));
    WorldMemory m;
    EXPECT_TRUE(m.load(path));
    EXPECT_TRUE(m.orchard().empty());
    EXPECT_EQ(m.marks(18, 18), nullptr);
}

TEST(WorldMemoryFile, LoadingAMissingFileFailsAndKeepsWhatIsThere)
{
    TempDir dir;
    WorldMemory m;
    Game g(quiet(), 16);
    m.observe(g, GameEvents(), 0.0f);
    plantMany(m, g, 60);
    const size_t trees = m.orchard().size();
    const uint32_t v = m.version();
    EXPECT_FALSE(m.load(dir.file("nothing-here.txt")));
    EXPECT_NE(m.marks(18, 18), nullptr);
    EXPECT_EQ(m.orchard().size(), trees);
    EXPECT_EQ(m.version(), v);
}

TEST(WorldMemoryFile, SavingWhereItCannotWriteFails)
{
    TempDir dir;
    EXPECT_FALSE(WorldMemory().save(dir.file("no-such-folder/world.txt")));
}

TEST(WorldMemoryFile, GarbageIsIgnoredAndValuesAreClamped)
{
    TempDir dir;
    const std::string path = dir.file("corrupt.txt");
    writeFile(path,
              "snake-world 1\n"
              "complete nonsense\n"
              "wear 1 2 3\n"                // no board yet
              "board 2 2\n"                 // too small: ignored, with its rows
              "wear 5 5 5 5\n"
              "board 100 100\n"             // too large
              "board 4 4\n"
              "wear 1.5 -3 2 oops 7\n"      // stops at the bad value
              "flowers 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"   // too many: the rest is dropped
              "moss 0.25\n"
              "tree 9 0 2 0 1\n"            // no such side
              "tree 1 0.5\n"                // cut short
              "tree 2 5 9 2 77\n"           // out of range: clamped
              "tree 0 -0.3 2 0.9 5\n");
    WorldMemory m;
    ASSERT_TRUE(m.load(path));
    EXPECT_EQ(m.marks(2, 2), nullptr);
    EXPECT_EQ(m.marks(100, 100), nullptr);
    const WorldMemory::Marks* k = m.marks(4, 4);
    ASSERT_NE(k, nullptr);
    ASSERT_EQ(k->wear.size(), 16u);
    EXPECT_FLOAT_EQ(k->wear[0], 1.5f);
    EXPECT_FLOAT_EQ(k->wear[1], 0.0f);   // negative: 0
    EXPECT_FLOAT_EQ(k->wear[2], 2.0f);
    EXPECT_FLOAT_EQ(k->wear[3], 0.0f);
    EXPECT_FLOAT_EQ(k->wear[4], 0.0f);
    for (float f : k->flowers) EXPECT_FLOAT_EQ(f, 1.0f);
    EXPECT_EQ(k->moss.size(), 36u);
    EXPECT_FLOAT_EQ(k->moss[0], 0.25f);
    EXPECT_FLOAT_EQ(k->moss[1], 0.0f);
    ASSERT_EQ(m.orchard().size(), 2u);
    const WorldMemory::Tree& t = m.orchard()[0];
    EXPECT_EQ(t.side, 2);
    EXPECT_FLOAT_EQ(t.along, 1.0f);
    EXPECT_FLOAT_EQ(t.out, 4.0f);
    EXPECT_FLOAT_EQ(t.growth, 1.0f);
    EXPECT_EQ(t.seed, 77u);
    EXPECT_EQ(m.orchard()[1].side, 0);
    EXPECT_EQ(m.matureTrees(), 2);
}

TEST(WorldMemoryFile, LoadingReplacesTheMemory)
{
    TempDir dir;
    const std::string path = dir.file("small.txt");
    writeFile(path, "snake-world 1\nboard 6 6\n");
    WorldMemory m;
    Game g(quiet(), 17);
    m.observe(g, GameEvents(), 0.0f);
    plantMany(m, g, 60);
    ASSERT_TRUE(m.load(path));
    EXPECT_EQ(m.marks(18, 18), nullptr);
    EXPECT_NE(m.marks(6, 6), nullptr);
    EXPECT_TRUE(m.orchard().empty());
}

TEST(WorldMemoryFile, AtMostEightTreesAreLoaded)
{
    TempDir dir;
    const std::string path = dir.file("forest.txt");
    std::string text = "snake-world 1\n";
    for (int i = 0; i < 12; ++i) text += "tree " + std::to_string(i % 4) + " 0 2 0.5 " + std::to_string(i) + "\n";
    writeFile(path, text);
    WorldMemory m;
    ASSERT_TRUE(m.load(path));
    EXPECT_EQ(m.orchard().size(), 8u);
}

TEST(WorldMemoryFile, ManyBoardSizesLoadSafely)
{
    TempDir dir;
    const std::string path = dir.file("sizes.txt");
    std::string text = "snake-world 1\n";
    for (int s = 4; s < 24; ++s) text += "board " + std::to_string(s) + " " + std::to_string(s) + "\nwear 3\n";
    writeFile(path, text);
    WorldMemory m;
    ASSERT_TRUE(m.load(path));
    for (int s = 4; s < 24; ++s) {
        const WorldMemory::Marks* k = m.marks(s, s);
        ASSERT_NE(k, nullptr) << s;
        EXPECT_FLOAT_EQ(k->wear[0], 3.0f) << s;
    }
}
