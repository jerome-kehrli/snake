// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/render/particles.h/.cpp (the CPU particle system and its draw, against the fake OpenGL).

#include <gtest/gtest.h>

#include <vector>

#include <glm/glm.hpp>

#include "fake_gl.h"
#include "render/particles.h"
#include "render/shader.h"

using render::Particles;

namespace {

constexpr long long kBytesPerParticle = 9 * sizeof(float);
const glm::vec3 kAt(0.0f, 0.0f, 1.0f);

class ParticlesTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        shader.build("particles", "v", "f");
        particles.init();
        // No pollen unless a test asks for it: only the effects are counted.
        particles.setAmbientDensity(0.0f);
        gl.clear();
    }

    // How many particles are alive (what a draw sends).
    long long alive()
    {
        const long long draws = gl.drawCalls;
        const long long before = gl.drawnElements;
        particles.draw(shader, glm::mat4(1.0f), 100.0f);
        if (gl.drawCalls == draws) return 0;
        EXPECT_EQ(gl.drawCalls, draws + 1);
        EXPECT_EQ(gl.bufferSizes.back(), (gl.drawnElements - before) * kBytesPerParticle);
        return gl.drawnElements - before;
    }

    void run(float seconds, float dt = 0.05f)
    {
        for (float t = 0.0f; t < seconds - 1e-4f; t += dt) particles.update(dt, 9.0f);
    }

    FakeGl gl;
    render::Shader shader;
    Particles particles;
};

} // namespace

TEST_F(ParticlesTest, InitCreatesAVertexArrayAndABuffer)
{
    EXPECT_EQ(gl.live("vertexArrays"), 1);
    EXPECT_EQ(gl.live("buffers"), 1);
}

TEST(Particles, DestructorFreesTheObjects)
{
    FakeGl gl;
    {
        Particles p;
        p.init();
    }
    EXPECT_EQ(gl.liveTotal(), 0);
}

TEST(Particles, UninitialisedMakesNoCall)
{
    FakeGl gl;
    { Particles p; }
    EXPECT_TRUE(gl.calls.empty());
}

TEST_F(ParticlesTest, NothingToDrawMakesNoCall)
{
    particles.draw(shader, glm::mat4(1.0f), 100.0f);
    EXPECT_TRUE(gl.calls.empty());
}

TEST_F(ParticlesTest, EachEffectSpawnsItsNumberOfParticles)
{
    particles.burstApple(kAt);
    EXPECT_EQ(alive(), 40);
    particles.crumble(kAt, 0.2f);
    EXPECT_EQ(alive(), 43);
    particles.explosion(kAt, glm::vec3(1.0f));
    EXPECT_EQ(alive(), 133);
    particles.breath(kAt, glm::vec3(1, 0, 0));
    EXPECT_EQ(alive(), 136);
    particles.seed(kAt);
    EXPECT_EQ(alive(), 137);
    particles.splash(kAt);
    EXPECT_EQ(alive(), 141);
    particles.drip(kAt);
    EXPECT_EQ(alive(), 142);
    particles.leaf(kAt, glm::vec3(0.0f), 1.0f);
    EXPECT_EQ(alive(), 143);
}

TEST_F(ParticlesTest, CountedEffectsSpawnTheCountAsked)
{
    particles.sparkle(kAt, glm::vec3(1.0f), 7, 0.3f);
    EXPECT_EQ(alive(), 7);
    particles.dust(kAt, 11, 0.3f);
    EXPECT_EQ(alive(), 18);
    particles.snowClump(kAt, 5, 0.3f, glm::vec3(1, 0, 0));
    EXPECT_EQ(alive(), 23);
    particles.sparkle(kAt, glm::vec3(1.0f), 0, 0.3f);
    particles.dust(kAt, 0, 0.3f);
    EXPECT_EQ(alive(), 23);
}

TEST_F(ParticlesTest, UpdateFillsTheAmbientMotes)
{
    particles.setAmbientDensity(1.0f);
    particles.update(0.01f, 9.0f);
    EXPECT_EQ(alive(), 45);
    // Kept at that number: the dead ones are replaced at the next update.
    run(30.0f, 0.1f);
    particles.update(0.0f, 9.0f);
    EXPECT_EQ(alive(), 45);
}

TEST_F(ParticlesTest, AmbientDensityScalesTheMotes)
{
    particles.setAmbientDensity(0.5f);
    particles.update(0.01f, 9.0f);
    EXPECT_EQ(alive(), 22);
}

TEST_F(ParticlesTest, ZeroAmbientDensityMeansNoMotes)
{
    particles.update(0.01f, 9.0f);
    EXPECT_EQ(alive(), 0);
}

TEST_F(ParticlesTest, ClearRemovesTheEffectsButKeepsTheMotes)
{
    particles.setAmbientDensity(1.0f);
    particles.update(0.01f, 9.0f);
    particles.burstApple(kAt);
    particles.explosion(kAt, glm::vec3(1.0f));
    EXPECT_EQ(alive(), 45 + 40 + 90);
    particles.clear();
    EXPECT_EQ(alive(), 45);
}

TEST_F(ParticlesTest, ShortLivedEffectsDie)
{
    particles.burstApple(kAt);    // < 0.9 s
    particles.splash(kAt);        // < 0.35 s
    particles.explosion(kAt, glm::vec3(1.0f));   // < 1.4 s
    run(0.5f);
    const long long half = alive();
    EXPECT_LT(half, 134);
    EXPECT_GT(half, 0);
    run(1.0f);
    EXPECT_EQ(alive(), 0);
}

TEST_F(ParticlesTest, DripLivesExactlyItsLife)
{
    particles.drip(kAt);
    run(1.0f);
    EXPECT_EQ(alive(), 1);
    run(0.3f);
    EXPECT_EQ(alive(), 0);
}

TEST_F(ParticlesTest, ChimneySmokeLivesSeveralSeconds)
{
    // A puff lives 6 to 8.5 s, drifting with the wind (it never lands).
    particles.smoke(glm::vec3(0.0f, 0.0f, 4.0f), 0.7f, 0.5f);
    for (int i = 0; i < 55; ++i) particles.update(0.1f, 9.0f, glm::vec2(2.0f, 0.0f));
    EXPECT_EQ(alive(), 1);
    for (int i = 0; i < 40; ++i) particles.update(0.1f, 9.0f, glm::vec2(2.0f, 0.0f));
    EXPECT_EQ(alive(), 0);
}

TEST_F(ParticlesTest, UpdateWithoutTimeKillsNothing)
{
    particles.burstApple(kAt);
    for (int i = 0; i < 10; ++i) particles.update(0.0f, 9.0f);
    EXPECT_EQ(alive(), 40);
}

TEST_F(ParticlesTest, LeavesSettleOnTheGroundAndStayLonger)
{
    // A leaf lives 3 to 5 s in the air; once on the ground at least 20 s.
    particles.leaf(glm::vec3(0.0f, 0.0f, 0.1f), glm::vec3(0.0f, 0.0f, -1.0f));
    particles.seed(glm::vec3(0.0f, 0.0f, 0.1f));   // 5 to 9 s, never settles
    run(10.0f, 0.1f);
    EXPECT_EQ(alive(), 1);
    run(15.0f, 0.1f);
    EXPECT_EQ(alive(), 0);
}

TEST_F(ParticlesTest, AmbientMotesDieAndAreReplaced)
{
    particles.setAmbientDensity(1.0f);
    bool someDied = false;
    for (int i = 0; i < 400 && !someDied; ++i) {
        particles.update(0.1f, 9.0f);
        someDied = alive() < 45;
    }
    EXPECT_TRUE(someDied);
    particles.update(0.0f, 9.0f);
    EXPECT_EQ(alive(), 45);
}

TEST_F(ParticlesTest, FirefliesLuredAroundTheSnakeStayAlive)
{
    // With full fireflies and a full lure, the motes are kept alive: none
    // ever disappears between two updates, even over a long night.
    particles.setAmbientDensity(1.0f);
    particles.setFireflies(1.0f);
    particles.setFireflyLure(glm::vec3(0.0f), 1.0f);
    for (int i = 0; i < 400; ++i) {
        particles.update(0.1f, 9.0f);
        ASSERT_EQ(alive(), 45) << "step " << i;
    }
}

TEST_F(ParticlesTest, DrawSendsTheMatrixAndThePointScale)
{
    particles.burstApple(kAt);
    glm::mat4 vp(1.0f);
    vp[3][0] = 4.0f;
    particles.draw(shader, vp, 321.0f);
    EXPECT_EQ(gl.count("glUseProgram"), 1);
    ASSERT_EQ(gl.uniforms["uViewProj"].size(), 16u);
    EXPECT_EQ(gl.uniforms["uViewProj"][12], 4.0f);
    EXPECT_EQ(gl.uniforms["uPointScale"], std::vector<float>{ 321.0f });
    EXPECT_EQ(gl.count("glDrawArrays"), 1);
}

TEST_F(ParticlesTest, DrawReusesItsBuffer)
{
    particles.burstApple(kAt);
    for (int i = 0; i < 5; ++i) {
        particles.update(0.01f, 9.0f);
        alive();
    }
    EXPECT_EQ(gl.created("buffers"), 1);
    EXPECT_EQ(gl.created("vertexArrays"), 1);
}

TEST_F(ParticlesTest, SameCallsGiveTheSameParticles)
{
    // Fixed seed: two systems fed alike stay alike.
    Particles other;
    other.init();
    other.setAmbientDensity(0.0f);
    for (Particles* p : { &particles, &other }) {
        p->burstApple(kAt);
        p->explosion(kAt, glm::vec3(1.0f));
        for (int i = 0; i < 12; ++i) p->update(0.08f, 9.0f);
    }
    const long long a = alive();
    const long long before = gl.drawnElements;
    other.draw(shader, glm::mat4(1.0f), 1.0f);
    EXPECT_EQ(gl.drawnElements - before, a);
}
