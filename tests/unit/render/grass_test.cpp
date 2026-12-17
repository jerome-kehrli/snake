// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/render/grass.h/.cpp (instanced grass blades and the trail pressed in it, against the fake OpenGL).

#include <gtest/gtest.h>

#include <random>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "fake_gl.h"
#include "game/game.h"
#include "render/grass.h"
#include "render/snake_path.h"

using render::Grass;
using render::Trail;

namespace {

constexpr long long kBytesPerBlade = 8 * sizeof(float);
constexpr int kVerticesPerBlade = 7;

snake::Board flatBoard(int w, int h)
{
    snake::Board b;
    b.makeFlat(w, h, false);
    return b;
}

// Sees everything (the meadow is less than 100 units wide).
glm::mat4 seeAll() { return glm::scale(glm::mat4(1.0f), glm::vec3(1.0f / 1000.0f)); }

// Sees nothing: everything is far to the right of the view.
glm::mat4 seeNothing() { return glm::translate(glm::mat4(1.0f), glm::vec3(1.0e3f, 0.0f, 0.0f)) * seeAll(); }

} // namespace

TEST(Grass, NewGrassHasNoBladeAndMakesNoCall)
{
    FakeGl gl;
    {
        Grass g;
        EXPECT_EQ(g.bladeCount(), 0);
        g.draw(seeAll());
    }
    EXPECT_TRUE(gl.calls.empty());
}

TEST(Grass, BuildUploadsEveryBladeOnce)
{
    FakeGl gl;
    Grass g;
    g.build(flatBoard(4, 4), 0.5f, {});
    EXPECT_GT(g.bladeCount(), 0);
    EXPECT_EQ(gl.live("vertexArrays"), 1);
    EXPECT_EQ(gl.live("buffers"), 1);
    ASSERT_EQ(gl.bufferSizes.size(), 1u);
    EXPECT_EQ(gl.bufferSizes[0], g.bladeCount() * kBytesPerBlade);
    // Two attributes per instance.
    EXPECT_EQ(gl.count("glVertexAttribDivisor"), 2);
}

TEST(Grass, ZeroDensityGrowsNothing)
{
    FakeGl gl;
    Grass g;
    g.build(flatBoard(6, 6), 0.0f, {});
    EXPECT_EQ(g.bladeCount(), 0);
    gl.clear();
    g.draw(seeAll());
    EXPECT_EQ(gl.drawCalls, 0);
}

TEST(Grass, MoreDensityMoreBlades)
{
    FakeGl gl;
    Grass g;
    g.build(flatBoard(6, 6), 0.3f, {});
    const int low = g.bladeCount();
    g.build(flatBoard(6, 6), 0.6f, {});
    const int medium = g.bladeCount();
    g.build(flatBoard(6, 6), 1.0f, {});
    const int high = g.bladeCount();
    EXPECT_LT(low, medium);
    EXPECT_LT(medium, high);
}

TEST(Grass, BuildIsDeterministic)
{
    FakeGl gl;
    Grass a, b;
    a.build(flatBoard(5, 7), 0.4f, {});
    b.build(flatBoard(5, 7), 0.4f, {});
    EXPECT_EQ(a.bladeCount(), b.bladeCount());
}

TEST(Grass, FortyBladesPerCellOnTheBoardAtFullDensity)
{
    // A rock over the whole meadow leaves only the grass of the board.
    FakeGl gl;
    Grass g;
    g.build(flatBoard(4, 3), 1.0f, { glm::vec3(0.0f, 0.0f, 1000.0f) });
    EXPECT_EQ(g.bladeCount(), 4 * 3 * 40);
}

TEST(Grass, NoGrassUnderTheRocks)
{
    FakeGl gl;
    Grass g;
    g.build(flatBoard(4, 4), 0.5f, {});
    const int open = g.bladeCount();
    g.build(flatBoard(4, 4), 0.5f, { glm::vec3(10.0f, 0.0f, 6.0f), glm::vec3(-10.0f, -10.0f, 4.0f) });
    const int rocky = g.bladeCount();
    EXPECT_LT(rocky, open);
    EXPECT_GE(rocky, 4 * 4 * 20);   // the board itself keeps its grass
}

TEST(Grass, RebuildReusesTheObjects)
{
    FakeGl gl;
    Grass g;
    g.build(flatBoard(4, 4), 0.3f, {});
    g.build(flatBoard(8, 8), 0.6f, {});
    g.build(flatBoard(3, 3), 0.2f, {});
    EXPECT_EQ(gl.created("vertexArrays"), 1);
    EXPECT_EQ(gl.created("buffers"), 1);
    EXPECT_EQ(gl.bufferSizes.back(), g.bladeCount() * kBytesPerBlade);
}

TEST(Grass, DestructorFreesTheObjects)
{
    FakeGl gl;
    {
        Grass g;
        g.build(flatBoard(4, 4), 0.3f, {});
    }
    EXPECT_EQ(gl.liveTotal(), 0);
}

TEST(Grass, DrawInViewIsOneInstancedDrawOfEveryBlade)
{
    FakeGl gl;
    Grass g;
    g.build(flatBoard(4, 4), 0.3f, {});
    gl.clear();
    g.draw(seeAll());
    EXPECT_EQ(gl.drawCalls, 1);
    EXPECT_EQ(gl.count("glDrawArraysInstanced"), 1);
    EXPECT_EQ(gl.drawnElements, static_cast<long long>(g.bladeCount()) * kVerticesPerBlade);
}

TEST(Grass, DrawOutOfViewDrawsNothing)
{
    FakeGl gl;
    Grass g;
    g.build(flatBoard(4, 4), 0.3f, {});
    gl.clear();
    g.draw(seeNothing());
    EXPECT_EQ(gl.drawCalls, 0);
}

TEST(Grass, DrawSkipsTheTilesOutOfView)
{
    FakeGl gl;
    Grass g;
    g.build(flatBoard(4, 4), 0.3f, {});
    gl.clear();
    // A view of the middle of the meadow only: +-6 units.
    g.draw(glm::scale(glm::mat4(1.0f), glm::vec3(1.0f / 6.0f, 1.0f / 6.0f, 1.0f / 100.0f)));
    EXPECT_GE(gl.drawCalls, 1);
    EXPECT_GT(gl.drawnElements, 4 * 4 * 12 * kVerticesPerBlade);
    EXPECT_LT(gl.drawnElements, static_cast<long long>(g.bladeCount()) * kVerticesPerBlade / 4);
}

TEST(Trail, InitCreatesOneRedTextureOfSixteenTexelsPerCell)
{
    FakeGl gl;
    Trail t;
    snake::GameConfig cfg;
    cfg.width = 10;
    cfg.height = 7;
    t.init(cfg);
    EXPECT_EQ(gl.live("textures"), 1);
    ASSERT_EQ(gl.textures.size(), 1u);
    EXPECT_EQ(gl.textures[0].w, 160);
    EXPECT_EQ(gl.textures[0].h, 112);
    EXPECT_EQ(gl.textures[0].internalFormat, static_cast<unsigned>(GL_R8));
}

TEST(Trail, InitAgainReusesTheTexture)
{
    FakeGl gl;
    Trail t;
    snake::GameConfig cfg;
    t.init(cfg);
    cfg.width = 30;
    t.init(cfg);
    EXPECT_EQ(gl.created("textures"), 1);
    ASSERT_EQ(gl.textures.size(), 2u);
    EXPECT_EQ(gl.textures[1].w, 30 * 16);
}

TEST(Trail, UpdateBeforeInitDoesNothing)
{
    FakeGl gl;
    snake::Game game;
    render::SnakePath path;
    path.update(game);
    Trail t;
    gl.clear();
    t.update(0.1f, path, render::BodyStyle());
    EXPECT_TRUE(gl.calls.empty());
}

TEST(Trail, UpdateSendsTheWholeTexture)
{
    FakeGl gl;
    snake::GameConfig cfg;
    snake::Game game(cfg, 1);
    render::SnakePath path;
    path.update(game);
    Trail t;
    t.init(cfg);
    gl.clear();
    for (int i = 0; i < 3; ++i) {
        game.update(1.0f / 30.0f);
        path.update(game);
        t.update(1.0f / 30.0f, path, render::BodyStyle());
    }
    EXPECT_EQ(gl.count("glTexSubImage2D"), 3);
    EXPECT_EQ(gl.count("glTexImage2D"), 0);   // no reallocation
    EXPECT_EQ(gl.created("textures"), 1);
}

TEST(Trail, ClearMakesNoCall)
{
    FakeGl gl;
    Trail t;
    t.init(snake::GameConfig());
    gl.clear();
    t.clear();
    EXPECT_TRUE(gl.calls.empty());
}

TEST(Trail, BindSelectsTheUnitThenTheTexture)
{
    FakeGl gl;
    Trail t;
    t.init(snake::GameConfig());
    gl.clear();
    t.bind(3);
    ASSERT_EQ(gl.calls.size(), 2u);
    EXPECT_EQ(gl.calls[0], "glActiveTexture");
    EXPECT_EQ(gl.calls[1], "glBindTexture");
}

TEST(Trail, DestructorFreesTheTexture)
{
    FakeGl gl;
    {
        Trail t;
        t.init(snake::GameConfig());
    }
    EXPECT_EQ(gl.liveTotal(), 0);
}
