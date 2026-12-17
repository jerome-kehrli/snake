// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// GL tests: src/render/mesh.cpp (upload, draw) and src/render/post.cpp (buffers, composite) on a real driver.

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include <gtest/gtest.h>

#include "gl_context.h"
#include "render/geometry.h"
#include "render/mesh.h"
#include "render/post.h"
#include "render/shader.h"

using render::Mesh;
using render::MeshData;
using render::Vertex;

namespace {

constexpr GLenum kDrawFramebufferBinding = 0x8CA6;   // not in src/render/gl.h

// Positions are taken as clip coordinates (x, y, z), the colour is uColor.
const char* const kFlatVertex = R"(#version 330 core
in vec3 aPosition;
in vec3 aNormal;
in vec2 aUV;
out vec3 vNormal;
out vec2 vUV;
uniform mat4 uMvp;
void main() { vNormal = aNormal; vUV = aUV; gl_Position = uMvp * vec4(aPosition, 1.0); }
)";

const char* const kFlatFragment = R"(#version 330 core
in vec3 vNormal;
in vec2 vUV;
out vec4 fragColor;
uniform vec4 uColor;
uniform int uMode;   // 0 uColor, 1 the normal (as 0.5 + 0.5 n), 2 the uv
void main()
{
    if (uMode == 1) fragColor = vec4(0.5 + 0.5 * vNormal, 1.0);
    else if (uMode == 2) fragColor = vec4(vUV, 0.0, 1.0);
    else fragColor = uColor;
}
)";

struct Rgb
{
    int r, g, b;
};

Rgb at(const std::vector<unsigned char>& px, int w, int x, int y)
{
    const size_t i = (static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 3;
    return { px[i], px[i + 1], px[i + 2] };
}

bool near(const Rgb& c, int r, int g, int b, int tol = 3)
{
    return std::abs(c.r - r) <= tol && std::abs(c.g - g) <= tol && std::abs(c.b - b) <= tol;
}

int countColor(const std::vector<unsigned char>& px, int r, int g, int b, int tol = 3)
{
    int n = 0;
    for (size_t i = 0; i + 2 < px.size(); i += 3)
        if (near({ px[i], px[i + 1], px[i + 2] }, r, g, b, tol)) ++n;
    return n;
}

// An axis aligned quad in the z = `z` plane, from (x0, y0) to (x1, y1).
MeshData quad(float x0, float y0, float x1, float y1, float z = 0.0f)
{
    MeshData m;
    const glm::vec2 corners[4] = { { x0, y0 }, { x1, y0 }, { x1, y1 }, { x0, y1 } };
    const glm::vec2 uvs[4] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    for (int i = 0; i < 4; ++i) {
        Vertex v;
        v.position = glm::vec3(corners[i], z);
        v.uv = uvs[i];
        m.vertices.push_back(v);
    }
    m.indices = { 0, 1, 2, 0, 2, 3 };
    return m;
}

// The test program, a target, and the state to draw into it.
class MeshGl : public ::testing::Test
{
protected:
    static constexpr int kSize = 64;

    void SetUp() override
    {
        if (!GlContext::get()) GTEST_SKIP() << "no OpenGL 3.3 context: " << GlContext::whyNot();
        glErrors();
        shader_.build("flat", kFlatVertex, kFlatFragment);
        target_ = std::make_unique<Target>(kSize, kSize);
        ASSERT_TRUE(target_->complete());
        begin();
    }

    void TearDown() override
    {
        if (!GlContext::get()) return;   // skipped: there is no GL to call
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glUseProgram(0);
        glDisable(GL_DEPTH_TEST);
        target_.reset();
        EXPECT_TRUE(glErrors().empty());
    }

    void begin()
    {
        glBindFramebuffer(GL_FRAMEBUFFER, target_->fbo());
        glViewport(0, 0, kSize, kSize);
        glDisable(GL_BLEND);
        glDisable(GL_CULL_FACE);
        glDisable(GL_DEPTH_TEST);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        shader_.use();
        shader_.set("uMvp", glm::mat4(1.0f));
        shader_.set("uMode", 0);
        shader_.set("uColor", glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
    }

    render::Shader shader_;
    std::unique_ptr<Target> target_;
};

} // namespace

TEST_F(MeshGl, QuadCoversExactlyItsArea)
{
    Mesh m;
    m.upload(quad(-0.5f, -0.5f, 0.5f, 0.5f));
    EXPECT_FALSE(m.empty());
    m.draw();
    const std::vector<unsigned char> px = target_->read();
    // Clip [-0.5, 0.5] is pixels [16, 48) on a 64 pixels target.
    EXPECT_EQ(countColor(px, 255, 0, 0), 32 * 32);
    for (int y = 0; y < kSize; ++y)
        for (int x = 0; x < kSize; ++x) {
            const bool inside = x >= 16 && x < 48 && y >= 16 && y < 48;
            const Rgb c = at(px, kSize, x, y);
            ASSERT_TRUE(inside ? near(c, 255, 0, 0) : near(c, 0, 0, 0)) << x << "," << y;
        }
}

TEST_F(MeshGl, QuadInACornerLandsInThatCorner)
{
    // Rows are bottom first: the lower left quarter of clip space.
    Mesh m;
    m.upload(quad(-1.0f, -1.0f, 0.0f, 0.0f));
    shader_.set("uColor", glm::vec4(0.0f, 1.0f, 0.0f, 1.0f));
    m.draw();
    const std::vector<unsigned char> px = target_->read();
    EXPECT_TRUE(near(at(px, kSize, 1, 1), 0, 255, 0));
    EXPECT_TRUE(near(at(px, kSize, 31, 31), 0, 255, 0));
    EXPECT_TRUE(near(at(px, kSize, 32, 32), 0, 0, 0));
    EXPECT_TRUE(near(at(px, kSize, 62, 1), 0, 0, 0));
    EXPECT_TRUE(near(at(px, kSize, 1, 62), 0, 0, 0));
}

TEST_F(MeshGl, NormalAttributeReachesTheShader)
{
    MeshData d = quad(-1.0f, -1.0f, 1.0f, 1.0f);
    for (Vertex& v : d.vertices) v.normal = glm::vec3(1.0f, 0.0f, 0.0f);
    Mesh m;
    m.upload(d);
    shader_.set("uMode", 1);
    m.draw();
    const std::vector<unsigned char> px = target_->read();
    EXPECT_TRUE(near(at(px, kSize, 32, 32), 255, 128, 128, 2));
}

TEST_F(MeshGl, UvAttributeIsInterpolatedAcrossTheQuad)
{
    Mesh m;
    m.upload(quad(-1.0f, -1.0f, 1.0f, 1.0f));
    shader_.set("uMode", 2);
    m.draw();
    const std::vector<unsigned char> px = target_->read();
    // u grows to the right, v upwards (rows are bottom first).
    const Rgb ll = at(px, kSize, 0, 0), lr = at(px, kSize, kSize - 1, 0), ul = at(px, kSize, 0, kSize - 1);
    EXPECT_LT(ll.r, 8);
    EXPECT_LT(ll.g, 8);
    EXPECT_GT(lr.r, 247);
    EXPECT_LT(lr.g, 8);
    EXPECT_LT(ul.r, 8);
    EXPECT_GT(ul.g, 247);
    const Rgb mid = at(px, kSize, 32, 32);
    EXPECT_NEAR(mid.r, 128, 4);
    EXPECT_NEAR(mid.g, 128, 4);
}

TEST_F(MeshGl, DynamicReuploadReplacesTheGeometry)
{
    Mesh m;
    m.upload(quad(-1.0f, -1.0f, 1.0f, 1.0f), true);
    m.upload(quad(-0.25f, -0.25f, 0.25f, 0.25f), true);
    m.draw();
    // Only the second, small quad: 16 x 16 pixels.
    EXPECT_EQ(countColor(target_->read(), 255, 0, 0), 16 * 16);
}

TEST_F(MeshGl, ReuploadWithMoreVerticesGrowsTheBuffers)
{
    Mesh m;
    m.upload(quad(-0.25f, -0.25f, 0.25f, 0.25f));
    MeshData two = quad(-1.0f, -1.0f, -0.5f, -0.5f);
    two.append(quad(0.5f, 0.5f, 1.0f, 1.0f), glm::mat4(1.0f));
    two.append(quad(-0.25f, -0.25f, 0.25f, 0.25f), glm::mat4(1.0f));
    m.upload(two);
    m.draw();
    EXPECT_EQ(countColor(target_->read(), 255, 0, 0), 3 * 16 * 16);
}

TEST_F(MeshGl, EmptyMeshDrawsNothing)
{
    Mesh never;
    EXPECT_TRUE(never.empty());
    never.draw();
    Mesh cleared;
    cleared.upload(quad(-1.0f, -1.0f, 1.0f, 1.0f));
    cleared.upload(MeshData());
    EXPECT_TRUE(cleared.empty());
    cleared.draw();
    EXPECT_EQ(countColor(target_->read(), 0, 0, 0), kSize * kSize);
}

TEST_F(MeshGl, IndicesSelectTheTriangles)
{
    // Only the first triangle (lower right half of the square).
    MeshData d = quad(-1.0f, -1.0f, 1.0f, 1.0f);
    d.indices = { 0, 1, 2 };
    Mesh m;
    m.upload(d);
    m.draw();
    const std::vector<unsigned char> px = target_->read();
    EXPECT_TRUE(near(at(px, kSize, 60, 3), 255, 0, 0));
    EXPECT_TRUE(near(at(px, kSize, 3, 60), 0, 0, 0));
    const int n = countColor(px, 255, 0, 0);
    EXPECT_NEAR(n, kSize * kSize / 2, kSize);
}

TEST_F(MeshGl, DepthTestKeepsTheNearerQuad)
{
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    Mesh nearQuad, farQuad;
    nearQuad.upload(quad(-0.5f, -0.5f, 0.5f, 0.5f, -0.5f));
    farQuad.upload(quad(-1.0f, -1.0f, 1.0f, 1.0f, 0.5f));
    shader_.set("uColor", glm::vec4(0.0f, 0.0f, 1.0f, 1.0f));
    nearQuad.draw();
    shader_.set("uColor", glm::vec4(0.0f, 1.0f, 0.0f, 1.0f));
    farQuad.draw();   // drawn after, but behind
    const std::vector<unsigned char> px = target_->read();
    EXPECT_EQ(countColor(px, 0, 0, 255), 32 * 32);
    EXPECT_EQ(countColor(px, 0, 255, 0), kSize * kSize - 32 * 32);
}

TEST_F(MeshGl, SphereCoversADisc)
{
    Mesh m;
    m.upload(render::geometry::sphere(0.5f, 32, 16));
    m.draw();
    // Orthographic: a disc of radius 16 pixels, pi r^2 ~ 804 (a little less: facets).
    const int n = countColor(target_->read(), 255, 0, 0);
    EXPECT_GT(n, 740);
    EXPECT_LT(n, 830);
}

TEST_F(MeshGl, BoxProjectsToItsFootprint)
{
    Mesh m;
    m.upload(render::geometry::box(glm::vec3(1.0f, 0.5f, 0.5f)));
    m.draw();
    // 1 x 0.5 in clip space: 32 x 16 pixels, centred.
    const int n = countColor(target_->read(), 255, 0, 0);
    EXPECT_NEAR(n, 32 * 16, 40);
}

TEST_F(MeshGl, GameMeshesUploadAndDrawWithoutErrors)
{
    // Scaled down into the clip box: every mesh lights some pixels.
    const MeshData meshes[] = { render::geometry::apple(),     render::geometry::leaf(),      render::geometry::snakeHead(),
                                render::geometry::tongue(),    render::geometry::rock(3),     render::geometry::mouseBody(),
                                render::geometry::mouseEar(),  render::geometry::mouseTail(), render::geometry::frogBody(),
                                render::geometry::torus(0.6f, 0.1f, 24, 8), render::geometry::cylinder(0.3f, 0.5f, 12),
                                render::geometry::plane(0.5f) };
    int index = 0;
    for (const MeshData& d : meshes) {
        SCOPED_TRACE(index++);
        ASSERT_FALSE(d.indices.empty());
        // Fit the bounding box into [-0.8, 0.8], seen from above (looking down
        // z) then from the side (looking along y): a tube is a thin ring from
        // its end, a plane a line from its side.
        glm::vec3 lo(1e9f), hi(-1e9f);
        for (const Vertex& v : d.vertices) {
            lo = glm::min(lo, v.position);
            hi = glm::max(hi, v.position);
        }
        const glm::vec3 scale = 1.6f / glm::max(hi - lo, glm::vec3(1e-3f));
        glm::mat4 fit(1.0f);
        fit[0][0] = scale.x;
        fit[1][1] = scale.y;
        fit[2][2] = scale.z;
        fit[3] = glm::vec4(-(lo + hi) * 0.5f * scale, 1.0f);
        glm::mat4 side(1.0f);   // (x, y, z) -> (x, z, y)
        side[1] = glm::vec4(0.0f, 0.0f, 1.0f, 0.0f);
        side[2] = glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
        Mesh m;
        m.upload(d);
        int lit = 0;
        for (const glm::mat4& view : { glm::mat4(1.0f), side }) {
            begin();
            shader_.set("uMvp", view * fit);
            m.draw();
            lit += countColor(target_->read(), 255, 0, 0);
        }
        EXPECT_GT(lit, 100);
        EXPECT_TRUE(glErrors().empty());
    }
}

TEST_F(MeshGl, ManyMeshesAreIndependent)
{
    Mesh a, b;
    a.upload(quad(-1.0f, -1.0f, 0.0f, 1.0f));
    b.upload(quad(0.0f, -1.0f, 1.0f, 1.0f));
    shader_.set("uColor", glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
    a.draw();
    shader_.set("uColor", glm::vec4(0.0f, 0.0f, 1.0f, 1.0f));
    b.draw();
    const std::vector<unsigned char> px = target_->read();
    EXPECT_EQ(countColor(px, 255, 0, 0), kSize * kSize / 2);
    EXPECT_EQ(countColor(px, 0, 0, 255), kSize * kSize / 2);
}

TEST_F(MeshGl, DrawLeavesNoVertexArrayBound)
{
    Mesh m;
    m.upload(quad(-0.5f, -0.5f, 0.5f, 0.5f));
    m.draw();
    GLint vao = -1;
    glGetIntegerv(0x85B5 /* GL_VERTEX_ARRAY_BINDING */, &vao);
    EXPECT_EQ(vao, 0);
}

// --- PostProcess --------------------------------------------------------------

namespace {

class PostGl : public ::testing::Test
{
protected:
    void SetUp() override
    {
        if (!GlContext::get()) GTEST_SKIP() << "no OpenGL 3.3 context: " << GlContext::whyNot();
        glErrors();
        post_.init();
        EXPECT_TRUE(glErrors().empty());
    }

    void TearDown() override
    {
        if (!GlContext::get()) return;   // skipped: there is no GL to call
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        EXPECT_TRUE(glErrors().empty());
    }

    // The scene buffer of that size, cleared to `color`.
    GLuint scene(int w, int h, const glm::vec3& color)
    {
        const GLuint fbo = post_.begin(w, h);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, w, h);
        glDepthMask(GL_TRUE);
        glClearColor(color.r, color.g, color.b, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        return fbo;
    }

    static double mean(const std::vector<unsigned char>& px, int channel)
    {
        double s = 0.0;
        for (size_t i = static_cast<size_t>(channel); i < px.size(); i += 3) s += px[i];
        return s / static_cast<double>(px.size() / 3);
    }

    render::PostProcess post_;
};

} // namespace

TEST_F(PostGl, SceneFramebufferIsCompleteAtManySizes)
{
    const int sizes[][2] = { { 1, 1 }, { 2, 2 }, { 7, 5 }, { 8, 8 }, { 320, 180 }, { 333, 77 }, { 1280, 720 }, { 1920, 1080 } };
    for (const auto& s : sizes) {
        SCOPED_TRACE(testing::Message() << s[0] << "x" << s[1]);
        GLuint fbo = 0;
        ASSERT_NO_THROW(fbo = post_.begin(s[0], s[1]));
        EXPECT_NE(fbo, 0u);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        EXPECT_EQ(glCheckFramebufferStatus(GL_FRAMEBUFFER), static_cast<GLenum>(GL_FRAMEBUFFER_COMPLETE));
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        EXPECT_TRUE(glErrors().empty());
    }
}

TEST_F(PostGl, SameSizeKeepsTheBuffers)
{
    const GLuint a = post_.begin(64, 32);
    const GLuint b = post_.begin(64, 32);
    EXPECT_EQ(a, b);
    // begin() leaves the default framebuffer bound when it does create.
    post_.begin(32, 32);
    GLint bound = -1;
    glGetIntegerv(kDrawFramebufferBinding, &bound);
    EXPECT_EQ(bound, 0);
}

TEST_F(PostGl, CompositeWithNeutralSettingsCopiesTheScene)
{
    const int w = 48, h = 32;
    scene(w, h, glm::vec3(0.2f, 0.4f, 0.6f));
    Target t(w, h);
    ASSERT_TRUE(t.complete());
    post_.finish(t.fbo(), render::PostSettings());
    const std::vector<unsigned char> px = t.read();
    EXPECT_EQ(countColor(px, 51, 102, 153, 2), w * h);
}

TEST_F(PostGl, ResizedBuffersStillComposite)
{
    // After a change of size, the new buffers are used (no stale size).
    scene(16, 16, glm::vec3(1.0f, 0.0f, 0.0f));
    const int w = 40, h = 24;
    scene(w, h, glm::vec3(0.0f, 1.0f, 0.0f));
    Target t(w, h);
    post_.finish(t.fbo(), render::PostSettings());
    EXPECT_EQ(countColor(t.read(), 0, 255, 0, 2), w * h);
}

TEST_F(PostGl, GradeTintScalesTheColours)
{
    const int w = 16, h = 16;
    scene(w, h, glm::vec3(0.8f, 0.8f, 0.8f));
    Target t(w, h);
    render::PostSettings p;
    p.gradeTint = glm::vec3(1.0f, 0.5f, 0.25f);
    post_.finish(t.fbo(), p);
    EXPECT_EQ(countColor(t.read(), 204, 102, 51, 2), w * h);
}

TEST_F(PostGl, ZeroSaturationGivesGrey)
{
    const int w = 16, h = 16;
    scene(w, h, glm::vec3(0.9f, 0.1f, 0.1f));
    Target t(w, h);
    render::PostSettings p;
    p.gradeSat = 0.0f;
    post_.finish(t.fbo(), p);
    const Rgb c = at(t.read(), w, 8, 8);
    EXPECT_NEAR(c.r, c.g, 1);
    EXPECT_NEAR(c.g, c.b, 1);
}

TEST_F(PostGl, VignetteDarkensTheCornersNotTheCentre)
{
    const int w = 64, h = 64;
    scene(w, h, glm::vec3(0.8f, 0.8f, 0.8f));
    Target t(w, h);
    render::PostSettings p;
    p.vignette = 1.0f;
    post_.finish(t.fbo(), p);
    const std::vector<unsigned char> px = t.read();
    EXPECT_TRUE(near(at(px, w, 32, 32), 204, 204, 204, 2));
    EXPECT_LT(at(px, w, 0, 0).r, 150);
    EXPECT_LT(at(px, w, w - 1, h - 1).r, 150);
}

TEST_F(PostGl, BloomSpreadsLightAroundABrightSpot)
{
    const int w = 128, h = 128;
    const GLuint fbo = scene(w, h, glm::vec3(0.0f));
    // A white square in the middle (scissor-free: a clear of a sub-framebuffer
    // is not possible, so draw it).
    render::Shader s;
    s.build("flat", kFlatVertex, kFlatFragment);
    Mesh m;
    m.upload(quad(-0.1f, -0.1f, 0.1f, 0.1f));
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glDisable(GL_DEPTH_TEST);
    s.use();
    s.set("uMvp", glm::mat4(1.0f));
    s.set("uMode", 0);
    s.set("uColor", glm::vec4(1.0f));
    m.draw();

    Target plain(w, h), bloomed(w, h);
    post_.finish(plain.fbo(), render::PostSettings());
    render::PostSettings p;
    p.bloom = 1.0f;
    post_.finish(bloomed.fbo(), p);
    const std::vector<unsigned char> a = plain.read(), b = bloomed.read();
    // Just outside the square: black without bloom, lit with it.
    const int x = 64 + 12, y = 64;   // the square spans 6.4 pixels each side of the centre
    EXPECT_LT(at(a, w, x, y).r, 3);
    EXPECT_GT(at(b, w, x, y).r, at(a, w, x, y).r + 5);
    EXPECT_GT(mean(b, 0), mean(a, 0));
    // Far away, in the corner, nearly nothing.
    EXPECT_LT(at(b, w, 0, 0).r, 20);
}

TEST_F(PostGl, OffsetDrawsIntoTheRightHalfOnly)
{
    // Split screen: the second view goes to x = half.
    const int half = 32, h = 32;
    scene(half, h, glm::vec3(0.0f, 0.0f, 1.0f));
    Target t(2 * half, h);
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo());
    glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    post_.finish(t.fbo(), render::PostSettings(), half);
    const std::vector<unsigned char> px = t.read();
    for (int y = 0; y < h; y += 5) {
        EXPECT_TRUE(near(at(px, 2 * half, 5, y), 255, 0, 0));
        EXPECT_TRUE(near(at(px, 2 * half, half + 5, y), 0, 0, 255));
    }
    EXPECT_EQ(countColor(px, 0, 0, 255), half * h);
}

TEST_F(PostGl, EffectsThatReadTheDepthRunWithoutErrors)
{
    // Depth of field, ambient occlusion, heat haze, sun glare, lens rain and
    // snow: the depth is blitted and sampled. A cleared scene stays plausible.
    const int w = 64, h = 48;
    scene(w, h, glm::vec3(0.5f));
    Target t(w, h);
    render::PostSettings p;
    p.dof = true;
    p.ao = 1.0f;
    p.heat = 1.0f;
    p.sunScreen = glm::vec3(0.5f, 0.5f, 1.0f);
    p.lensRain = 1.0f;
    p.lensSnow = 1.0f;
    p.time = 3.0f;
    p.bloom = 0.5f;
    post_.finish(t.fbo(), p);
    EXPECT_TRUE(glErrors().empty());
    const std::vector<unsigned char> px = t.read();
    // A flat grey, a little brightened by the glare, the bloom and the flakes.
    EXPECT_GT(mean(px, 0), 120.0);
    EXPECT_LT(mean(px, 0), 255.0);
}
