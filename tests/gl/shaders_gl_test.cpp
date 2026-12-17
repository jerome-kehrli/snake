// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// GL tests: every GLSL program of the game (src/render/shaders.h) compiles and links on a real driver.

#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "gl_context.h"
#include "render/shader.h"
#include "render/shaders.h"

namespace sh = render::shaders;

namespace {

// Enums the game's loader (src/render/gl.h) does not define.
constexpr GLenum kCurrentProgram = 0x8B8D;
constexpr GLenum kMajorVersion = 0x821B;
constexpr GLenum kMinorVersion = 0x821C;
constexpr GLenum kInvalidValue = 0x0501;

// True if `id` names a live, linked program (glIsProgram is not loaded).
bool linkedProgram(GLuint id)
{
    GLint linked = 0;
    glGetProgramiv(id, GL_LINK_STATUS, &linked);
    const std::vector<GLenum> errors = glErrors();
    return errors.empty() && linked == GL_TRUE;
}

// A program of the game: the name the renderer gives it, and its sources.
struct Program
{
    const char* name;
    const char* vertex;
    const char* fragment;
};

// Every program built by Renderer::init (renderer.cpp) and PostProcess::init (post.cpp).
std::vector<Program> gamePrograms()
{
    return {
        { "lit", sh::kLitVertex, sh::kLitFragment() },
        { "grass", sh::kGrassVertex(), sh::kGrassFragment() },
        { "precipitation", sh::kParticleVertex, sh::kPrecipFragment },
        { "shadow", sh::kShadowVertex, sh::kShadowFragment },
        { "sky", sh::kSkyVertex, sh::kSkyFragment() },
        { "overlay", sh::kOverlayVertex, sh::kOverlayFragment },
        { "particles", sh::kParticleVertex, sh::kParticleFragment },
        { "hud", sh::kHudVertex, sh::kHudFragment },
        { "bloom down", sh::kPostVertex, sh::kDownsampleFragment },
        { "bloom up", sh::kPostVertex, sh::kUpsampleFragment },
        { "composite", sh::kPostVertex, sh::kCompositeFragment },
        { "water", sh::kWaterFxVertex, sh::kWaterFxFragment },
        { "lit + water", sh::kLitVertexFx(sh::kFxWater), sh::kLitFragment(sh::kFxWater) },
        { "lit + fog", sh::kLitVertexFx(sh::kFxFog), sh::kLitFragment(sh::kFxFog) },
        { "lit + water + fog", sh::kLitVertexFx(sh::kFxWater | sh::kFxFog), sh::kLitFragment(sh::kFxWater | sh::kFxFog) },
        { "grass + fog", sh::kGrassVertex(sh::kFxFog), sh::kGrassFragment() },
    };
}

GLint currentProgram()
{
    GLint p = 0;
    glGetIntegerv(kCurrentProgram, &p);
    return p;
}

void buildAndCheck(const Program& p)
{
    SCOPED_TRACE(p.name);
    glErrors();
    render::Shader s;
    try {
        s.build(p.name, p.vertex, p.fragment);
    } catch (const std::exception& e) {
        FAIL() << e.what();
    }
    EXPECT_TRUE(glErrors().empty());
    s.use();
    const GLint prog = currentProgram();
    EXPECT_NE(prog, 0);
    EXPECT_TRUE(linkedProgram(static_cast<GLuint>(prog)));
    glUseProgram(0);
    EXPECT_TRUE(glErrors().empty());
}

const char* const kGoodVertex = R"(#version 330 core
layout(location = 0) in vec3 aPosition;
void main() { gl_Position = vec4(aPosition, 1.0); }
)";

const char* const kGoodFragment = R"(#version 330 core
out vec4 fragColor;
uniform vec4 uColor;
void main() { fragColor = uColor; }
)";

} // namespace

TEST(ShadersGl, ContextIsOpenGl33OrLater)
{
    SNAKE_REQUIRE_GL();
    GLint major = 0, minor = 0;
    glGetIntegerv(kMajorVersion, &major);
    glGetIntegerv(kMinorVersion, &minor);
    EXPECT_TRUE(major > 3 || (major == 3 && minor >= 3)) << major << "." << minor;
    EXPECT_FALSE(GlContext::get()->description().empty());
}

TEST(ShadersGl, LitProgramCompilesAndLinks) { SNAKE_REQUIRE_GL(); buildAndCheck(gamePrograms()[0]); }
TEST(ShadersGl, GrassProgramCompilesAndLinks) { SNAKE_REQUIRE_GL(); buildAndCheck(gamePrograms()[1]); }
TEST(ShadersGl, PrecipitationProgramCompilesAndLinks) { SNAKE_REQUIRE_GL(); buildAndCheck(gamePrograms()[2]); }
TEST(ShadersGl, ShadowProgramCompilesAndLinks) { SNAKE_REQUIRE_GL(); buildAndCheck(gamePrograms()[3]); }
TEST(ShadersGl, SkyProgramCompilesAndLinks) { SNAKE_REQUIRE_GL(); buildAndCheck(gamePrograms()[4]); }
TEST(ShadersGl, OverlayProgramCompilesAndLinks) { SNAKE_REQUIRE_GL(); buildAndCheck(gamePrograms()[5]); }
TEST(ShadersGl, ParticlesProgramCompilesAndLinks) { SNAKE_REQUIRE_GL(); buildAndCheck(gamePrograms()[6]); }
TEST(ShadersGl, HudProgramCompilesAndLinks) { SNAKE_REQUIRE_GL(); buildAndCheck(gamePrograms()[7]); }
TEST(ShadersGl, BloomDownProgramCompilesAndLinks) { SNAKE_REQUIRE_GL(); buildAndCheck(gamePrograms()[8]); }
TEST(ShadersGl, BloomUpProgramCompilesAndLinks) { SNAKE_REQUIRE_GL(); buildAndCheck(gamePrograms()[9]); }
TEST(ShadersGl, CompositeProgramCompilesAndLinks) { SNAKE_REQUIRE_GL(); buildAndCheck(gamePrograms()[10]); }

TEST(ShadersGl, AllProgramsCoexistWithDistinctIds)
{
    SNAKE_REQUIRE_GL();
    const std::vector<Program> programs = gamePrograms();
    std::vector<render::Shader> shaders(programs.size());
    std::vector<GLint> ids;
    for (size_t i = 0; i < programs.size(); ++i) {
        ASSERT_NO_THROW(shaders[i].build(programs[i].name, programs[i].vertex, programs[i].fragment)) << programs[i].name;
        shaders[i].use();
        ids.push_back(currentProgram());
    }
    glUseProgram(0);
    for (size_t i = 0; i < ids.size(); ++i)
        for (size_t j = i + 1; j < ids.size(); ++j) EXPECT_NE(ids[i], ids[j]);
    EXPECT_TRUE(glErrors().empty());
}

TEST(ShadersGl, SourcesTargetGlsl330)
{
    // Not a GL call, but what makes them build on a 3.3 core context.
    for (const Program& p : gamePrograms()) {
        EXPECT_EQ(std::string(p.vertex).rfind("#version 330", 0), 0u) << p.name;
        EXPECT_EQ(std::string(p.fragment).rfind("#version 330", 0), 0u) << p.name;
    }
}

TEST(ShadersGl, DestructorDeletesTheProgram)
{
    SNAKE_REQUIRE_GL();
    GLint id = 0;
    {
        render::Shader s;
        s.build("tiny", kGoodVertex, kGoodFragment);
        s.use();
        id = currentProgram();
        glUseProgram(0);
        EXPECT_TRUE(linkedProgram(static_cast<GLuint>(id)));
    }
    // A deleted program name is not a program any more: GL_INVALID_VALUE.
    GLint linked = 0;
    glGetProgramiv(static_cast<GLuint>(id), GL_LINK_STATUS, &linked);
    const std::vector<GLenum> errors = glErrors();
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_EQ(errors[0], kInvalidValue);
}

TEST(ShadersGl, UniformSettersReachTheProgram)
{
    SNAKE_REQUIRE_GL();
    // A full screen triangle coloured by uColor: the pixels show the value set.
    const char* vs = "#version 330 core\n"
                     "void main() { vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);"
                     " gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }\n";
    render::Shader s;
    s.build("tiny", vs, kGoodFragment);
    Target t(8, 8);
    ASSERT_TRUE(t.complete());
    GLuint vao = 0;
    glGenVertexArrays(1, &vao);
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo());
    glViewport(0, 0, 8, 8);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    s.use();
    s.set("uColor", glm::vec4(0.25f, 0.5f, 0.75f, 1.0f));
    // An unknown uniform (location -1) is silently ignored by GL.
    s.set("uNotThere", 1.0f);
    s.set("uNotThere", glm::mat4(1.0f));
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glUseProgram(0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    const std::vector<unsigned char> px = t.read();
    glDeleteVertexArrays(1, &vao);
    for (size_t i = 0; i < px.size(); i += 3) {
        EXPECT_NEAR(px[i], 64, 2);
        EXPECT_NEAR(px[i + 1], 128, 2);
        EXPECT_NEAR(px[i + 2], 191, 2);
    }
    EXPECT_TRUE(glErrors().empty());
}

TEST(ShadersGl, BrokenVertexShaderThrowsWithTheDriverLog)
{
    SNAKE_REQUIRE_GL();
    const char* broken = "#version 330 core\nvoid main() { gl_Position = vec4(undeclaredThing, 1.0); }\n";
    render::Shader s;
    try {
        s.build("broken", broken, kGoodFragment);
        FAIL() << "no exception";
    } catch (const std::runtime_error& e) {
        const std::string what = e.what();
        EXPECT_NE(what.find("Cannot compile broken vertex shader"), std::string::npos) << what;
        // Something after the header line: the driver's log.
        const size_t nl = what.find('\n');
        ASSERT_NE(nl, std::string::npos);
        EXPECT_GT(what.size(), nl + 5) << what;
        EXPECT_NE(what.find("undeclaredThing"), std::string::npos) << what;
    }
    EXPECT_TRUE(glErrors().empty());
}

TEST(ShadersGl, BrokenFragmentShaderThrowsWithTheDriverLog)
{
    SNAKE_REQUIRE_GL();
    const char* broken = "#version 330 core\nout vec4 c;\nvoid main() { c = vec4(1.0) syntax error }\n";
    render::Shader s;
    try {
        s.build("bad frag", kGoodVertex, broken);
        FAIL() << "no exception";
    } catch (const std::runtime_error& e) {
        const std::string what = e.what();
        EXPECT_NE(what.find("Cannot compile bad frag fragment shader"), std::string::npos) << what;
        const size_t nl = what.find('\n');
        ASSERT_NE(nl, std::string::npos);
        EXPECT_GT(what.size(), nl + 5) << what;
    }
    EXPECT_TRUE(glErrors().empty());
}

TEST(ShadersGl, LinkErrorThrowsWithTheProgramName)
{
    SNAKE_REQUIRE_GL();
    // Each stage compiles, but the fragment stage has no main(): the link fails.
    const char* frag = "#version 330 core\nout vec4 c;\nvoid paint() { c = vec4(1.0); }\n";
    render::Shader s;
    try {
        s.build("mismatch", kGoodVertex, frag);
        FAIL() << "no exception";
    } catch (const std::runtime_error& e) {
        EXPECT_NE(std::string(e.what()).find("Cannot link mismatch program"), std::string::npos) << e.what();
    }
    EXPECT_TRUE(glErrors().empty());
}
