// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/render/precipitation.h/.cpp (rain, snow and lightning, against the fake OpenGL).

#include <gtest/gtest.h>

#include <vector>

#include <glm/glm.hpp>

#include "fake_gl.h"
#include "render/precipitation.h"
#include "render/shader.h"

using render::Precipitation;

namespace {

constexpr int kMaxRain = 2200;
constexpr int kMaxSnow = 1600;
constexpr long long kBytesPerVertex = 9 * sizeof(float);
const glm::vec3 kCamera(0.0f, -20.0f, 10.0f);

class PrecipitationTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        shader.build("precipitation", "v", "f");
        precip.init();
        gl.clear();
    }

    struct Frame
    {
        int draws = 0;
        long long vertices = 0;
        long long bytes = 0;
    };
    Frame draw(float flash = 0.0f)
    {
        const int d0 = gl.drawCalls;
        const long long v0 = gl.drawnElements;
        const size_t b0 = gl.bufferSizes.size();
        precip.draw(shader, glm::mat4(1.0f), 300.0f, kCamera, flash);
        Frame f;
        f.draws = gl.drawCalls - d0;
        f.vertices = gl.drawnElements - v0;
        f.bytes = gl.bufferSizes.size() > b0 ? gl.bufferSizes.back() : 0;
        return f;
    }

    FakeGl gl;
    render::Shader shader;
    Precipitation precip;
};

} // namespace

TEST_F(PrecipitationTest, InitCreatesAVertexArrayAndABuffer)
{
    EXPECT_EQ(gl.live("vertexArrays"), 1);
    EXPECT_EQ(gl.live("buffers"), 1);
}

TEST(Precipitation, DestructorFreesTheObjects)
{
    FakeGl gl;
    {
        Precipitation p;
        p.init();
    }
    EXPECT_EQ(gl.liveTotal(), 0);
}

TEST(Precipitation, UninitialisedMakesNoCall)
{
    FakeGl gl;
    { Precipitation p; }
    EXPECT_TRUE(gl.calls.empty());
}

TEST_F(PrecipitationTest, ClearSkyDrawsNothing)
{
    EXPECT_EQ(draw().draws, 0);
    precip.update(0.1f, 0.0f, 0.0f, glm::vec2(0.0f), 20.0f);
    EXPECT_EQ(draw().draws, 0);
    EXPECT_TRUE(gl.calls.empty());
}

TEST_F(PrecipitationTest, FullRainIsOneDrawOfTwoVerticesPerDrop)
{
    precip.update(0.1f, 1.0f, 0.0f, glm::vec2(0.0f), 20.0f);
    const Frame f = draw();
    EXPECT_EQ(f.draws, 1);
    EXPECT_EQ(f.vertices, 2 * kMaxRain);
    EXPECT_EQ(f.bytes, 2 * kMaxRain * kBytesPerVertex);
    // Streaks: lines, not points.
    EXPECT_EQ(gl.uniforms["uPoints"], std::vector<float>{ 0.0f });
}

TEST_F(PrecipitationTest, SnowIsOneDrawOfOnePointPerFlake)
{
    precip.update(0.1f, 0.0f, 0.5f, glm::vec2(0.0f), 20.0f);
    const Frame f = draw();
    EXPECT_EQ(f.draws, 1);
    EXPECT_EQ(f.vertices, kMaxSnow / 2);
    EXPECT_EQ(f.bytes, kMaxSnow / 2 * kBytesPerVertex);
    EXPECT_EQ(gl.uniforms["uPoints"], std::vector<float>{ 1.0f });
}

TEST_F(PrecipitationTest, SleetDrawsRainThenSnowFromOneBuffer)
{
    precip.update(0.1f, 0.25f, 0.25f, glm::vec2(1.0f, 0.0f), 20.0f);
    const Frame f = draw();
    EXPECT_EQ(f.draws, 2);
    EXPECT_EQ(f.vertices, 2 * (kMaxRain / 4) + kMaxSnow / 4);
    EXPECT_EQ(f.bytes, f.vertices * kBytesPerVertex);
    EXPECT_EQ(gl.count("glBufferData"), 1);
}

TEST_F(PrecipitationTest, AmountsAreClamped)
{
    precip.update(0.1f, 3.0f, -1.0f, glm::vec2(0.0f), 20.0f);
    EXPECT_EQ(draw().vertices, 2 * kMaxRain);
    precip.update(0.1f, -2.0f, 7.0f, glm::vec2(0.0f), 20.0f);
    EXPECT_EQ(draw().vertices, kMaxSnow);
}

TEST_F(PrecipitationTest, KeepsFallingForEver)
{
    // Drops that reach the ground start again from the top: the counts stay.
    for (int i = 0; i < 600; ++i) precip.update(1.0f / 30.0f, 0.6f, 0.4f, glm::vec2(2.0f, -1.0f), 25.0f);
    EXPECT_EQ(draw().vertices, 2 * static_cast<int>(kMaxRain * 0.6f) + static_cast<int>(kMaxSnow * 0.4f));
}

TEST_F(PrecipitationTest, DrawSendsTheMatrixAndThePointScale)
{
    precip.update(0.1f, 1.0f, 0.0f, glm::vec2(0.0f), 20.0f);
    draw();
    EXPECT_EQ(gl.uniforms["uViewProj"].size(), 16u);
    EXPECT_EQ(gl.uniforms["uPointScale"], std::vector<float>{ 300.0f });
}

TEST_F(PrecipitationTest, BoltIsDrawnOnlyWhileItFlashes)
{
    precip.strike(glm::vec3(3.0f, 2.0f, 0.0f));
    EXPECT_EQ(draw(0.0f).draws, 0);
    EXPECT_EQ(draw(0.1f).draws, 0);
    const Frame f = draw(1.0f);
    EXPECT_EQ(f.draws, 1);
    // Ribbons of two triangles per segment, in two layers: the main channel
    // has 36 segments, the three forks 1 to 6 each.
    EXPECT_EQ(f.vertices % 12, 0);
    EXPECT_GE(f.vertices, 12 * (36 + 3));
    EXPECT_LE(f.vertices, 12 * (36 + 18));
}

TEST_F(PrecipitationTest, NoBoltWithoutAStrike)
{
    EXPECT_EQ(draw(1.0f).draws, 0);
}

TEST_F(PrecipitationTest, BoltIsDrawnAfterTheRain)
{
    precip.update(0.1f, 1.0f, 0.0f, glm::vec2(0.0f), 20.0f);
    precip.strike(glm::vec3(0.0f));
    const Frame f = draw(0.8f);
    EXPECT_EQ(f.draws, 2);
    EXPECT_EQ(f.bytes, f.vertices * kBytesPerVertex);
    EXPECT_GT(f.vertices, 2 * kMaxRain);
}

TEST_F(PrecipitationTest, NewStrikeReplacesTheOldBolt)
{
    precip.strike(glm::vec3(0.0f));
    precip.strike(glm::vec3(5.0f, 5.0f, 0.0f));
    const Frame f = draw(1.0f);
    EXPECT_LE(f.vertices, 12 * (36 + 18));
}

TEST_F(PrecipitationTest, DrawReusesItsBuffer)
{
    for (int i = 0; i < 5; ++i) {
        precip.update(0.1f, 1.0f, 1.0f, glm::vec2(0.0f), 20.0f);
        draw();
    }
    EXPECT_EQ(gl.created("buffers"), 1);   // the one made by init
    EXPECT_EQ(gl.live("buffers"), 1);
}
