// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/render/hud.h/.cpp (the 2D overlay: rectangles, panels, text), against the fake OpenGL.

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "fake_gl.h"
#include "render/hud.h"
#include "render/shader.h"

using render::Hud;

namespace {

constexpr long long kBytesPerVertex = 7 * sizeof(float);
const glm::vec4 kWhite(1.0f);

class HudTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        shader.build("hud", "v", "f");
        hud.init();
        gl.clear();
    }

    // Vertices drawn by end() (0 when nothing is drawn).
    long long end()
    {
        const int draws = gl.drawCalls;
        const long long before = gl.drawnElements;
        hud.end(shader);
        if (gl.drawCalls == draws) return 0;
        EXPECT_EQ(gl.drawCalls, draws + 1);
        const long long n = gl.drawnElements - before;
        EXPECT_EQ(gl.bufferSizes.back(), n * kBytesPerVertex);
        return n;
    }

    long long textVertices(const std::string& s, float scale, bool shadow)
    {
        hud.begin(800.0f, 600.0f);
        hud.text(10.0f, 10.0f, s, scale, kWhite, shadow);
        return end();
    }

    FakeGl gl;
    render::Shader shader;
    Hud hud;
};

} // namespace

TEST_F(HudTest, InitCreatesAVertexArrayAndABuffer)
{
    EXPECT_EQ(gl.live("vertexArrays"), 1);
    EXPECT_EQ(gl.live("buffers"), 1);
}

TEST(Hud, DestructorFreesTheObjects)
{
    FakeGl gl;
    {
        Hud h;
        h.init();
    }
    EXPECT_EQ(gl.liveTotal(), 0);
}

TEST(Hud, UninitialisedMakesNoCall)
{
    FakeGl gl;
    { Hud h; }
    EXPECT_TRUE(gl.calls.empty());
}

TEST_F(HudTest, NothingToDrawMakesNoCall)
{
    hud.begin(800.0f, 600.0f);
    hud.end(shader);
    EXPECT_TRUE(gl.calls.empty());
}

TEST_F(HudTest, RectIsTwoTriangles)
{
    hud.begin(800.0f, 600.0f);
    hud.rect(1.0f, 2.0f, 30.0f, 40.0f, kWhite);
    EXPECT_EQ(end(), 6);
}

TEST_F(HudTest, PanelIsABackgroundAndFourBorders)
{
    hud.begin(800.0f, 600.0f);
    hud.panel(10.0f, 10.0f, 200.0f, 100.0f);
    EXPECT_EQ(end(), 5 * 6);
}

TEST_F(HudTest, EverythingIsDrawnAtOnce)
{
    hud.begin(800.0f, 600.0f);
    hud.rect(0.0f, 0.0f, 1.0f, 1.0f, kWhite);
    hud.panel(10.0f, 10.0f, 200.0f, 100.0f, 0.3f);
    hud.text(5.0f, 5.0f, "Score 12", 2.0f, kWhite);
    gl.clear();
    end();
    EXPECT_EQ(gl.drawCalls, 1);
    EXPECT_EQ(gl.count("glBufferData"), 1);
}

TEST_F(HudTest, BeginStartsAFreshFrame)
{
    hud.begin(800.0f, 600.0f);
    hud.rect(0.0f, 0.0f, 1.0f, 1.0f, kWhite);
    hud.rect(0.0f, 0.0f, 1.0f, 1.0f, kWhite);
    hud.begin(800.0f, 600.0f);
    hud.rect(0.0f, 0.0f, 1.0f, 1.0f, kWhite);
    EXPECT_EQ(end(), 6);
}

TEST_F(HudTest, EndSendsTheScreenSize)
{
    hud.begin(1024.0f, 768.0f);
    hud.rect(0.0f, 0.0f, 1.0f, 1.0f, kWhite);
    end();
    EXPECT_EQ(gl.count("glUseProgram"), 1);
    EXPECT_EQ(gl.uniforms["uScreen"], (std::vector<float>{ 1024.0f, 768.0f }));
}

TEST_F(HudTest, TextIsQuadsAndTheShadowDoublesThem)
{
    const long long plain = textVertices("Hello", 2.0f, false);
    EXPECT_GT(plain, 0);
    EXPECT_EQ(plain % 6, 0);
    EXPECT_EQ(textVertices("Hello", 2.0f, true), 2 * plain);
}

TEST_F(HudTest, TextScaleDoesNotChangeTheGeometryCount)
{
    EXPECT_EQ(textVertices("snake", 1.0f, false), textVertices("snake", 3.5f, false));
}

TEST_F(HudTest, LongerTextMoreQuads)
{
    EXPECT_LT(textVertices("ab", 1.0f, false), textVertices("abcdef", 1.0f, false));
}

TEST_F(HudTest, EmptyTextAndSpacesDrawNothing)
{
    EXPECT_EQ(textVertices("", 2.0f, true), 0);
    EXPECT_EQ(textVertices("   ", 2.0f, true), 0);
}

TEST_F(HudTest, TextWidthScalesLinearly)
{
    const float w1 = hud.textWidth("Game over", 1.0f);
    EXPECT_GT(w1, 0.0f);
    EXPECT_FLOAT_EQ(hud.textWidth("Game over", 2.5f), 2.5f * w1);
}

TEST_F(HudTest, TextWidthGrowsWithTheText)
{
    EXPECT_FLOAT_EQ(hud.textWidth("", 2.0f), 0.0f);
    EXPECT_LT(hud.textWidth("ab", 2.0f), hud.textWidth("abcd", 2.0f));
    EXPECT_LT(hud.textWidth("i", 1.0f), hud.textWidth("W", 1.0f) + 1e-3f);
}

TEST_F(HudTest, TextWidthMakesNoGlCall)
{
    hud.textWidth("whatever", 1.0f);
    EXPECT_TRUE(gl.calls.empty());
}

TEST_F(HudTest, LineHeightIsTenPixelsPerScale)
{
    EXPECT_FLOAT_EQ(hud.lineHeight(1.0f), 10.0f);
    EXPECT_FLOAT_EQ(hud.lineHeight(2.5f), 25.0f);
}

TEST_F(HudTest, RepeatedFramesReuseTheBuffer)
{
    for (int i = 0; i < 4; ++i) {
        hud.begin(800.0f, 600.0f);
        hud.text(0.0f, 0.0f, "frame " + std::to_string(i), 2.0f, kWhite);
        end();
    }
    EXPECT_EQ(gl.created("buffers"), 1);
    EXPECT_EQ(gl.created("vertexArrays"), 1);
}
