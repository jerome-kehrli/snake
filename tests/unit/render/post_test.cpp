// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/render/post.h/.cpp (offscreen buffers, bloom chain, composite), against the fake OpenGL.

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

#include "fake_gl.h"
#include "render/post.h"

#include <glm/gtc/matrix_transform.hpp>

using render::PostProcess;
using render::PostSettings;

namespace {

class PostTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        post.init();
        gl.clear();
        gl.textures.clear();
    }

    int liveBuffers() const
    {
        return gl.live("framebuffers") + gl.live("renderbuffers") + gl.live("textures");
    }

    FakeGl gl;
    PostProcess post;
};

// The bloom levels for a size: half, then halved while both sides are >= 4,
// at most 6.
int levelsFor(int w, int h)
{
    int n = 0;
    w = std::max(1, w / 2);
    h = std::max(1, h / 2);
    while (n < 6 && w >= 4 && h >= 4) {
        ++n;
        w /= 2;
        h /= 2;
    }
    return n;
}

} // namespace

TEST(Post, InitBuildsFourProgramsAQuadAndABlackTexture)
{
    FakeGl gl;
    PostProcess post;
    post.init();
    // Bloom down and up, the composite, the temporal anti-aliasing.
    EXPECT_EQ(gl.live("programs"), 4);
    EXPECT_EQ(gl.live("shaders"), 0);
    EXPECT_EQ(gl.live("vertexArrays"), 1);
    EXPECT_EQ(gl.live("textures"), 1);
    ASSERT_EQ(gl.textures.size(), 1u);
    EXPECT_EQ(gl.textures[0].w, 1);
    EXPECT_EQ(gl.textures[0].h, 1);
    EXPECT_EQ(gl.textures[0].internalFormat, static_cast<unsigned>(GL_RGBA8));
    EXPECT_EQ(gl.live("framebuffers"), 0);   // no size yet
}

TEST(Post, InitFailsWhenAShaderDoesNotCompile)
{
    FakeGl gl;
    gl.failCompile = true;
    {
        PostProcess post;
        EXPECT_THROW(post.init(), std::runtime_error);
    }
    EXPECT_EQ(gl.liveTotal(), 0);
}

TEST(Post, UnusedMakesNoCall)
{
    FakeGl gl;
    { PostProcess post; }
    EXPECT_TRUE(gl.calls.empty());
}

TEST_F(PostTest, BeginCreatesTheSceneTheResolveAndTheBloomChain)
{
    const GLuint fbo = post.begin(800, 600);
    EXPECT_NE(fbo, 0u);
    const int levels = levelsFor(800, 600);
    EXPECT_EQ(levels, 6);
    EXPECT_EQ(gl.live("renderbuffers"), 2);              // multisampled colour and depth
    EXPECT_EQ(gl.live("framebuffers"), 2 + levels);      // scene, resolve, levels
    EXPECT_EQ(gl.live("textures"), 1 + 2 + levels);      // black, colour, depth, levels
    EXPECT_EQ(gl.count("glCheckFramebufferStatus"), 2 + levels);
    // The framebuffer bound at the end is the window's.
    EXPECT_EQ(gl.count("glRenderbufferStorageMultisample"), 2);
}

TEST_F(PostTest, BeginTexturesHaveTheRightSizesAndFormats)
{
    post.begin(800, 600);
    ASSERT_EQ(gl.textures.size(), 2u + 6u);
    EXPECT_EQ(gl.textures[0].w, 800);
    EXPECT_EQ(gl.textures[0].h, 600);
    EXPECT_EQ(gl.textures[0].internalFormat, static_cast<unsigned>(GL_RGBA8));
    EXPECT_EQ(gl.textures[1].w, 800);
    EXPECT_EQ(gl.textures[1].internalFormat, static_cast<unsigned>(GL_DEPTH_COMPONENT24));
    int w = 400, h = 300;
    for (size_t i = 2; i < gl.textures.size(); ++i) {
        EXPECT_EQ(gl.textures[i].w, w) << i;
        EXPECT_EQ(gl.textures[i].h, h) << i;
        EXPECT_EQ(gl.textures[i].internalFormat, static_cast<unsigned>(GL_RGBA16F)) << i;
        w /= 2;
        h /= 2;
    }
}

TEST_F(PostTest, SmallSizesHaveFewerBloomLevels)
{
    post.begin(16, 16);
    EXPECT_EQ(gl.live("framebuffers"), 2 + 2);   // 8x8, 4x4
    post.begin(6, 50);
    EXPECT_EQ(gl.live("framebuffers"), 2);       // 3 wide: no level
    post.begin(1, 1);
    EXPECT_EQ(gl.live("framebuffers"), 2);
}

TEST_F(PostTest, BeginWithTheSameSizeReusesTheBuffers)
{
    const GLuint a = post.begin(640, 480);
    gl.clear();
    const GLuint b = post.begin(640, 480);
    EXPECT_EQ(a, b);
    EXPECT_TRUE(gl.calls.empty());
}

TEST_F(PostTest, ResizeRecreatesWithoutLeaks)
{
    post.begin(800, 600);
    const int live = liveBuffers();
    for (int i = 0; i < 5; ++i) {
        post.begin(300 + i * 10, 200);
        post.begin(800, 600);
    }
    EXPECT_EQ(liveBuffers(), live);
    post.begin(1920, 1080);
    EXPECT_EQ(gl.live("framebuffers"), 2 + levelsFor(1920, 1080));
    EXPECT_EQ(gl.live("renderbuffers"), 2);
}

TEST(Post, DestructorFreesEverything)
{
    FakeGl gl;
    {
        PostProcess post;
        post.init();
        post.begin(800, 600);
        post.begin(1024, 768);
    }
    EXPECT_EQ(gl.liveTotal(), 0);
}

TEST_F(PostTest, IncompleteFramebufferThrows)
{
    gl.framebufferStatus = 0;
    try {
        post.begin(800, 600);
        FAIL() << "begin should throw";
    } catch (const std::runtime_error& e) {
        EXPECT_NE(std::string(e.what()).find("multisampled scene"), std::string::npos) << e.what();
    }
}

TEST(Post, IncompleteFramebufferLeaksNothing)
{
    FakeGl gl;
    {
        PostProcess post;
        post.init();
        gl.framebufferStatus = 0;
        EXPECT_THROW(post.begin(800, 600), std::runtime_error);
    }
    EXPECT_EQ(gl.liveTotal(), 0);
}

// A failed size is not remembered: asking for it again builds it again.
TEST_F(PostTest, AfterAFailureTheSameSizeIsTriedAgain)
{
    gl.framebufferStatus = 0;
    EXPECT_THROW(post.begin(800, 600), std::runtime_error);
    EXPECT_THROW(post.begin(800, 600), std::runtime_error);
    gl.framebufferStatus = GL_FRAMEBUFFER_COMPLETE;
    EXPECT_NE(post.begin(800, 600), 0u);
}

TEST_F(PostTest, FinishWithoutBloomIsOneCompositeDraw)
{
    post.begin(800, 600);
    gl.clear();
    PostSettings s;
    post.finish(0, s);
    EXPECT_EQ(gl.drawCalls, 1);
    EXPECT_EQ(gl.drawnElements, 3);   // a full screen triangle
    EXPECT_EQ(gl.count("glBlitFramebuffer"), 1);   // the colour only
    EXPECT_EQ(gl.uniforms["uBloomStrength"], std::vector<float>{ 0.0f });
}

TEST_F(PostTest, FinishWithBloomGoesDownAndUpTheChain)
{
    post.begin(800, 600);
    gl.clear();
    PostSettings s;
    s.bloom = 0.4f;
    post.finish(0, s);
    const int levels = 6;
    EXPECT_EQ(gl.drawCalls, levels + (levels - 1) + 1);
    ASSERT_EQ(gl.uniforms["uBloomStrength"].size(), 1u);
    EXPECT_FLOAT_EQ(gl.uniforms["uBloomStrength"][0], 0.4f * 1.5f);
    EXPECT_EQ(gl.uniforms["uThreshold"], std::vector<float>{ s.bloomThreshold });
    // The blending of the up pass is switched off again.
    EXPECT_EQ(gl.enabled.count(GL_BLEND), 0u);
}

TEST_F(PostTest, BloomWithoutLevelsIsSkipped)
{
    post.begin(6, 6);
    gl.clear();
    PostSettings s;
    s.bloom = 1.0f;
    post.finish(0, s);
    EXPECT_EQ(gl.drawCalls, 1);
    EXPECT_EQ(gl.uniforms["uBloomStrength"], std::vector<float>{ 0.0f });
}

TEST_F(PostTest, DepthIsResolvedOnlyWhenAnEffectReadsIt)
{
    post.begin(320, 200);
    PostSettings none;
    gl.clear();
    post.finish(0, none);
    EXPECT_EQ(gl.count("glBlitFramebuffer"), 1);

    PostSettings dof;
    dof.dof = true;
    PostSettings ao;
    ao.ao = 0.5f;
    PostSettings heat;
    heat.heat = 0.2f;
    PostSettings sun;
    sun.sunScreen = glm::vec3(0.5f, 0.5f, 1.0f);
    for (const PostSettings* s : { &dof, &ao, &heat, &sun }) {
        gl.clear();
        post.finish(0, *s);
        EXPECT_EQ(gl.count("glBlitFramebuffer"), 2);
    }
}

TEST_F(PostTest, FinishDrawsIntoTheTargetAtItsPlace)
{
    post.begin(640, 720);
    post.finish(7, PostSettings(), 640);
    EXPECT_EQ(gl.viewport[0], 640);
    EXPECT_EQ(gl.viewport[1], 0);
    EXPECT_EQ(gl.viewport[2], 640);
    EXPECT_EQ(gl.viewport[3], 720);
    EXPECT_EQ(gl.enabled.count(GL_DEPTH_TEST), 0u);
}

TEST_F(PostTest, FinishSendsTheSettings)
{
    post.begin(500, 250);
    PostSettings s;
    s.dof = true;
    s.focus = 3.0f;
    s.dofRange = 4.0f;
    s.dofSharp = 0.5f;
    s.maxBlur = 7.0f;
    s.nearPlane = 0.2f;
    s.farPlane = 150.0f;
    s.vignette = 0.3f;
    s.ao = 0.6f;
    s.projScale = 700.0f;
    s.heat = 0.1f;
    s.time = 12.5f;
    s.gradeTint = glm::vec3(1.0f, 0.9f, 0.8f);
    s.gradeSat = 1.2f;
    s.gradeContrast = 0.9f;
    s.sunScreen = glm::vec3(0.25f, 0.75f, 0.5f);
    s.lensRain = 0.4f;
    s.lensSnow = 0.6f;
    post.finish(0, s);
    auto& u = gl.uniforms;
    EXPECT_EQ(u["uScene"], std::vector<float>{ 0.0f });
    EXPECT_EQ(u["uDepth"], std::vector<float>{ 1.0f });
    EXPECT_EQ(u["uBloom"], std::vector<float>{ 2.0f });
    EXPECT_EQ(u["uTexel"], (std::vector<float>{ 1.0f / 500.0f, 1.0f / 250.0f }));
    EXPECT_EQ(u["uDof"], std::vector<float>{ 1.0f });
    EXPECT_EQ(u["uFocus"], std::vector<float>{ 3.0f });
    EXPECT_EQ(u["uDofRange"], std::vector<float>{ 4.0f });
    EXPECT_EQ(u["uDofSharp"], std::vector<float>{ 0.5f });
    EXPECT_EQ(u["uMaxBlur"], std::vector<float>{ 7.0f });
    EXPECT_EQ(u["uNear"], std::vector<float>{ 0.2f });
    EXPECT_EQ(u["uFar"], std::vector<float>{ 150.0f });
    EXPECT_EQ(u["uVignette"], std::vector<float>{ 0.3f });
    EXPECT_EQ(u["uAO"], std::vector<float>{ 0.6f });
    EXPECT_EQ(u["uProjScale"], std::vector<float>{ 700.0f });
    EXPECT_EQ(u["uHeat"], std::vector<float>{ 0.1f });
    EXPECT_EQ(u["uTime"], std::vector<float>{ 12.5f });
    EXPECT_EQ(u["uGradeTint"], (std::vector<float>{ 1.0f, 0.9f, 0.8f }));
    EXPECT_EQ(u["uGradeSat"], std::vector<float>{ 1.2f });
    EXPECT_EQ(u["uGradeContrast"], std::vector<float>{ 0.9f });
    EXPECT_EQ(u["uSunScreen"], (std::vector<float>{ 0.25f, 0.75f, 0.5f }));
    EXPECT_EQ(u["uLensRain"], std::vector<float>{ 0.4f });
    EXPECT_EQ(u["uLensSnow"], std::vector<float>{ 0.6f });
}

TEST_F(PostTest, FinishLeavesTheDepthMaskOn)
{
    post.begin(320, 200);
    gl.clear();
    post.finish(0, PostSettings());
    ASSERT_FALSE(gl.calls.empty());
    EXPECT_EQ(gl.calls.back(), "glDepthMask");
}

TEST_F(PostTest, FinishCreatesNoObject)
{
    post.begin(320, 200);
    const int live = gl.liveTotal();
    PostSettings s;
    s.bloom = 1.0f;
    s.dof = true;
    for (int i = 0; i < 3; ++i) post.finish(0, s);
    EXPECT_EQ(gl.liveTotal(), live);
}

// --- Temporal anti-aliasing -------------------------------------------------

TEST(Post, TaaJitterStaysWithinHalfAPixelAndVaries)
{
    std::vector<glm::vec2> seen;
    for (unsigned f = 0; f < 8; ++f) {
        const glm::vec2 j = render::taaJitter(f);
        EXPECT_GE(j.x, -0.5f);
        EXPECT_LE(j.x, 0.5f);
        EXPECT_GE(j.y, -0.5f);
        EXPECT_LE(j.y, 0.5f);
        for (const glm::vec2& o : seen) EXPECT_GT(glm::length(o - j), 0.01f);
        seen.push_back(j);
    }
    // The sequence repeats every 8 frames, and is centred on the pixel.
    EXPECT_EQ(render::taaJitter(3), render::taaJitter(11));
    glm::vec2 sum(0.0f);
    for (const glm::vec2& j : seen) sum += j;
    EXPECT_LT(std::fabs(sum.x / 8.0f), 0.1f);
    EXPECT_LT(std::fabs(sum.y / 8.0f), 0.1f);
}

TEST_F(PostTest, TaaAddsOnePassWithTwoHistoryImagesAndTheDepth)
{
    post.begin(320, 200);
    const int live = liveBuffers();
    gl.clear();
    gl.textures.clear();
    const int draws = gl.drawCalls;
    PostSettings s;
    s.taa = true;
    s.sharpen = 0.5f;
    post.finish(0, s);
    EXPECT_EQ(gl.drawCalls - draws, 2);                    // the blend, then the composite
    EXPECT_EQ(gl.count("glBlitFramebuffer"), 2);    // it reads the depth
    EXPECT_EQ(liveBuffers(), live + 4);             // two images, two framebuffers
    int history = 0;
    for (const auto& t : gl.textures)
        if (t.w == 320 && t.h == 200 && t.internalFormat == static_cast<unsigned>(GL_RGBA16F)) ++history;
    EXPECT_EQ(history, 2);
    EXPECT_EQ(gl.uniforms["uSharpen"], std::vector<float>{ 0.5f });
}

TEST_F(PostTest, TaaStartsWithoutHistoryThenUsesIt)
{
    post.begin(320, 200);
    PostSettings s;
    s.taa = true;
    post.finish(0, s);
    EXPECT_EQ(gl.uniforms["uHistoryOn"], std::vector<float>{ 0.0f });
    post.finish(0, s);
    EXPECT_EQ(gl.uniforms["uHistoryOn"], std::vector<float>{ 1.0f });
    // A jump of the view: start again.
    s.resetTaa = true;
    post.finish(0, s);
    EXPECT_EQ(gl.uniforms["uHistoryOn"], std::vector<float>{ 0.0f });
    // A new size: the history goes with the old buffers.
    s.resetTaa = false;
    post.begin(640, 400);
    post.finish(0, s);
    EXPECT_EQ(gl.uniforms["uHistoryOn"], std::vector<float>{ 0.0f });
}

TEST_F(PostTest, TaaSendsTheReprojection)
{
    post.begin(320, 200);
    PostSettings s;
    s.taa = true;
    s.reproject = glm::translate(glm::mat4(1.0f), glm::vec3(0.25f, 0.0f, 0.0f));
    post.finish(0, s);
    const std::vector<float>& m = gl.uniforms["uReproject"];
    ASSERT_EQ(m.size(), 16u);
    EXPECT_FLOAT_EQ(m[12], 0.25f);
    EXPECT_EQ(gl.uniforms["uTexel"], (std::vector<float>{ 1.0f / 320.0f, 1.0f / 200.0f }));
}

TEST_F(PostTest, TaaOffCostsNothingAndLetsTheHistoryGo)
{
    post.begin(320, 200);
    const int live = liveBuffers();
    PostSettings on;
    on.taa = true;
    post.finish(0, on);
    EXPECT_GT(liveBuffers(), live);
    const int draws = gl.drawCalls;
    PostSettings off;
    off.sharpen = 0.5f;   // only with the anti-aliasing
    post.finish(0, off);
    EXPECT_EQ(liveBuffers(), live);
    EXPECT_EQ(gl.drawCalls - draws, 1);
    EXPECT_EQ(gl.uniforms["uSharpen"], std::vector<float>{ 0.0f });
}

TEST_F(PostTest, TaaCreatesNoObjectAfterTheFirstFrame)
{
    post.begin(320, 200);
    PostSettings s;
    s.taa = true;
    post.finish(0, s);
    const int live = gl.liveTotal();
    for (int i = 0; i < 4; ++i) post.finish(0, s);
    EXPECT_EQ(gl.liveTotal(), live);
}
