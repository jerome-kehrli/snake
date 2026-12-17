// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/render/mesh.h/.cpp (CPU mesh data, normals, GPU upload and draw against the fake OpenGL).

#include <gtest/gtest.h>

#include <cmath>
#include <type_traits>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "fake_gl.h"
#include "render/mesh.h"

using render::Mesh;
using render::MeshData;
using render::Vertex;

namespace {

Vertex vtx(float x, float y, float z)
{
    Vertex v;
    v.position = glm::vec3(x, y, z);
    v.normal = glm::vec3(0.0f);
    return v;
}

// A unit quad in the z = 0 plane, counter-clockwise seen from +z.
MeshData quad()
{
    MeshData d;
    d.vertices = { vtx(0, 0, 0), vtx(1, 0, 0), vtx(1, 1, 0), vtx(0, 1, 0) };
    d.indices = { 0, 1, 2, 0, 2, 3 };
    return d;
}

// A cube centred on the origin, 4 vertices per face (24, like UV seams),
// the faces counter-clockwise seen from outside.
MeshData cube()
{
    MeshData d;
    const glm::vec3 normals[6] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
    for (const glm::vec3& n : normals) {
        // Two axes on the face, with u x v = n.
        const glm::vec3 u = std::fabs(n.x) > 0.5f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0);
        const glm::vec3 v = glm::cross(n, u);
        const uint32_t base = static_cast<uint32_t>(d.vertices.size());
        for (const glm::vec2& c : { glm::vec2(-1, -1), glm::vec2(1, -1), glm::vec2(1, 1), glm::vec2(-1, 1) }) {
            const glm::vec3 p = n + u * c.x + v * c.y;
            d.vertices.push_back(vtx(p.x, p.y, p.z));
        }
        d.indices.insert(d.indices.end(), { base, base + 1, base + 2, base, base + 2, base + 3 });
    }
    return d;
}

void expectVec(const glm::vec3& a, const glm::vec3& b, float eps = 1e-5f)
{
    EXPECT_NEAR(a.x, b.x, eps);
    EXPECT_NEAR(a.y, b.y, eps);
    EXPECT_NEAR(a.z, b.z, eps);
}

} // namespace

TEST(MeshData, VertexDefaultsAndLayout)
{
    const Vertex v;
    expectVec(v.position, glm::vec3(0.0f));
    expectVec(v.normal, glm::vec3(0, 0, 1));
    expectVec(v.tangent, glm::vec3(1, 0, 0));
    // The stride given to glVertexAttribPointer: 3 + 3 + 2 + 3 floats.
    EXPECT_EQ(sizeof(Vertex), 11 * sizeof(float));
}

TEST(MeshData, ComputeNormalsOfAFlatQuadPointUp)
{
    MeshData d = quad();
    d.computeNormals();
    for (const Vertex& v : d.vertices) expectVec(v.normal, glm::vec3(0, 0, 1));
}

TEST(MeshData, ComputeNormalsFollowTheWindingOrder)
{
    MeshData d = quad();
    d.indices = { 0, 2, 1, 0, 3, 2 };   // clockwise seen from +z
    d.computeNormals();
    for (const Vertex& v : d.vertices) expectVec(v.normal, glm::vec3(0, 0, -1));
}

TEST(MeshData, ComputeNormalsOfACubePointOutwardAndAreUnit)
{
    MeshData d = cube();
    d.computeNormals();
    for (const Vertex& v : d.vertices) {
        EXPECT_NEAR(glm::length(v.normal), 1.0f, 1e-5f);
        // A corner: every component goes the way of the corner.
        for (int k = 0; k < 3; ++k) EXPECT_GT(v.normal[k] * v.position[k], 0.0f);
    }
}

TEST(MeshData, ComputeNormalsWeldTheSeams)
{
    MeshData d = cube();
    d.computeNormals();
    // The vertices of the three faces meeting at a corner share one normal.
    for (const Vertex& a : d.vertices)
        for (const Vertex& b : d.vertices)
            if (glm::length(a.position - b.position) < 1e-6f) expectVec(a.normal, b.normal);
}

TEST(MeshData, ComputeNormalsOfAnOctahedronPointToItsVertices)
{
    // Every vertex is in four faces of the same area, all turned outwards:
    // the smooth normal is the direction of the vertex itself.
    MeshData d;
    d.vertices = { vtx(1, 0, 0), vtx(-1, 0, 0), vtx(0, 1, 0), vtx(0, -1, 0), vtx(0, 0, 1), vtx(0, 0, -1) };
    d.indices.clear();
    for (uint32_t x : { 0u, 1u })
        for (uint32_t y : { 2u, 3u })
            for (uint32_t z : { 4u, 5u }) {
                const glm::vec3 c = d.vertices[x].position + d.vertices[y].position + d.vertices[z].position;
                const glm::vec3 n = glm::cross(d.vertices[y].position - d.vertices[x].position,
                                               d.vertices[z].position - d.vertices[x].position);
                if (glm::dot(n, c) > 0.0f) d.indices.insert(d.indices.end(), { x, y, z });
                else d.indices.insert(d.indices.end(), { x, z, y });
            }
    d.computeNormals();
    for (const Vertex& v : d.vertices) expectVec(v.normal, v.position);
}

TEST(MeshData, ComputeNormalsLeaveVerticesWithoutTrianglesAlone)
{
    MeshData d = quad();
    d.vertices.push_back(vtx(5, 5, 5));
    d.vertices.back().normal = glm::vec3(0, 1, 0);
    d.computeNormals();
    expectVec(d.vertices.back().normal, glm::vec3(0, 1, 0));
}

TEST(MeshData, ComputeNormalsIgnoreDegenerateTriangles)
{
    MeshData d;
    d.vertices = { vtx(0, 0, 0), vtx(1, 0, 0), vtx(2, 0, 0) };   // collinear
    for (Vertex& v : d.vertices) v.normal = glm::vec3(1, 0, 0);
    d.indices = { 0, 1, 2 };
    d.computeNormals();
    for (const Vertex& v : d.vertices) expectVec(v.normal, glm::vec3(1, 0, 0));
}

TEST(MeshData, ComputeNormalsOnEmptyDataDoesNothing)
{
    MeshData d;
    d.computeNormals();
    EXPECT_TRUE(d.vertices.empty());
    EXPECT_TRUE(d.indices.empty());
}

TEST(MeshData, AppendOffsetsTheIndices)
{
    MeshData d = quad();
    d.append(quad(), glm::mat4(1.0f));
    ASSERT_EQ(d.vertices.size(), 8u);
    ASSERT_EQ(d.indices.size(), 12u);
    for (size_t i = 0; i < 6; ++i) EXPECT_EQ(d.indices[i + 6], d.indices[i] + 4);
}

TEST(MeshData, AppendTransformsPositionsNormalsAndTangents)
{
    MeshData src;
    Vertex v;
    v.position = glm::vec3(1, 0, 0);
    v.normal = glm::vec3(0, 0, 1);
    v.tangent = glm::vec3(1, 0, 0);
    src.vertices.push_back(v);
    // Turn a quarter round z, scale by 2 (non uniform), move.
    const glm::mat4 m = glm::scale(glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(10, 0, 0)),
                                               glm::radians(90.0f), glm::vec3(0, 0, 1)),
                                   glm::vec3(2, 2, 4));
    MeshData d;
    d.append(src, m);
    ASSERT_EQ(d.vertices.size(), 1u);
    expectVec(d.vertices[0].position, glm::vec3(10, 2, 0));
    expectVec(d.vertices[0].normal, glm::vec3(0, 0, 1));    // renormalised
    expectVec(d.vertices[0].tangent, glm::vec3(0, 1, 0));   // renormalised
}

TEST(MeshData, AppendKeepsNormalsPerpendicularUnderNonUniformScale)
{
    MeshData src;
    Vertex v;
    v.normal = glm::normalize(glm::vec3(1, 1, 0));   // the normal of the plane x + y = c
    src.vertices.push_back(v);
    MeshData d;
    d.append(src, glm::scale(glm::mat4(1.0f), glm::vec3(2, 1, 1)));
    // The plane x + y = c becomes x / 2 + y = c: normal (1, 2, 0).
    expectVec(d.vertices[0].normal, glm::normalize(glm::vec3(1, 2, 0)));
}

TEST(MeshData, ClearEmptiesBoth)
{
    MeshData d = quad();
    d.clear();
    EXPECT_TRUE(d.vertices.empty());
    EXPECT_TRUE(d.indices.empty());
}

TEST(Mesh, NewMeshIsEmptyAndMakesNoCall)
{
    FakeGl gl;
    {
        Mesh m;
        EXPECT_TRUE(m.empty());
        m.draw();
    }
    EXPECT_TRUE(gl.calls.empty());
}

TEST(Mesh, UploadCreatesAVertexArrayAndTwoBuffers)
{
    FakeGl gl;
    Mesh m;
    m.upload(quad());
    EXPECT_EQ(gl.live("vertexArrays"), 1);
    EXPECT_EQ(gl.live("buffers"), 2);
    EXPECT_FALSE(m.empty());
}

TEST(Mesh, UploadSendsTheVerticesAndTheIndices)
{
    FakeGl gl;
    Mesh m;
    const MeshData d = cube();
    m.upload(d);
    ASSERT_EQ(gl.bufferSizes.size(), 2u);
    EXPECT_EQ(gl.bufferSizes[0], static_cast<long long>(d.vertices.size() * sizeof(Vertex)));
    EXPECT_EQ(gl.bufferSizes[1], static_cast<long long>(d.indices.size() * sizeof(uint32_t)));
}

TEST(Mesh, UploadDescribesTheFourVertexAttributes)
{
    FakeGl gl;
    Mesh m;
    m.upload(quad());
    EXPECT_EQ(gl.count("glEnableVertexAttribArray"), 4);
    EXPECT_EQ(gl.count("glVertexAttribPointer"), 4);
    // The vertex array is unbound afterwards.
    ASSERT_FALSE(gl.calls.empty());
    EXPECT_EQ(gl.calls.back(), "glBindVertexArray");
}

TEST(Mesh, DrawIssuesOneDrawOfAllTheIndices)
{
    FakeGl gl;
    Mesh m;
    const MeshData d = cube();
    m.upload(d);
    gl.clear();
    m.draw();
    EXPECT_EQ(gl.drawCalls, 1);
    EXPECT_EQ(gl.count("glDrawElements"), 1);
    EXPECT_EQ(gl.drawnElements, static_cast<long long>(d.indices.size()));
}

TEST(Mesh, ReuploadReusesTheObjects)
{
    FakeGl gl;
    Mesh m;
    m.upload(quad());
    gl.clear();
    m.upload(cube(), true);
    EXPECT_EQ(gl.created("vertexArrays"), 1);
    EXPECT_EQ(gl.created("buffers"), 2);
    EXPECT_EQ(gl.count("glVertexAttribPointer"), 0);   // the layout is kept
    ASSERT_EQ(gl.bufferSizes.size(), 4u);
    EXPECT_EQ(gl.bufferSizes[3], static_cast<long long>(36 * sizeof(uint32_t)));
    m.draw();
    EXPECT_EQ(gl.drawnElements, 36);
}

TEST(Mesh, UploadingNothingMakesItEmpty)
{
    FakeGl gl;
    Mesh m;
    m.upload(quad());
    m.upload(MeshData());
    EXPECT_TRUE(m.empty());
    gl.clear();
    m.draw();
    EXPECT_EQ(gl.drawCalls, 0);
}

TEST(Mesh, DestructorFreesEverything)
{
    FakeGl gl;
    {
        Mesh a, b;
        a.upload(quad());
        b.upload(cube());
        for (int i = 0; i < 5; ++i) a.upload(cube(), true);
        EXPECT_EQ(gl.liveTotal(), 6);
    }
    EXPECT_EQ(gl.liveTotal(), 0);
    EXPECT_EQ(gl.deleted("buffers"), 4);
    EXPECT_EQ(gl.deleted("vertexArrays"), 2);
}

TEST(Mesh, NeitherCopyableNorMovable)
{
    // A Mesh owns GL objects: it lives in place (or in a unique_ptr).
    static_assert(!std::is_copy_constructible<Mesh>::value, "");
    static_assert(!std::is_copy_assignable<Mesh>::value, "");
    static_assert(!std::is_move_constructible<Mesh>::value, "");
    SUCCEED();
}

// --- Frustum culling ---------------------------------------------------------

namespace {
// The planes of a view volume, as the renderer makes them.
void planesOf(const glm::mat4& m, glm::vec4* p)
{
    const glm::vec4 r0(m[0][0], m[1][0], m[2][0], m[3][0]), r1(m[0][1], m[1][1], m[2][1], m[3][1]),
        r2(m[0][2], m[1][2], m[2][2], m[3][2]), r3(m[0][3], m[1][3], m[2][3], m[3][3]);
    p[0] = r3 + r0; p[1] = r3 - r0; p[2] = r3 + r1; p[3] = r3 - r1; p[4] = r3 + r2; p[5] = r3 - r2;
}

render::MeshData unitCube()
{
    render::MeshData d;
    for (int i = 0; i < 8; ++i) {
        render::Vertex v;
        v.position = glm::vec3(i & 1 ? 0.5f : -0.5f, i & 2 ? 0.5f : -0.5f, i & 4 ? 0.5f : -0.5f);
        d.vertices.push_back(v);
    }
    d.indices = { 0, 1, 2 };
    return d;
}
} // namespace

TEST(MeshCulling, InsideAndOutsideTheView)
{
    FakeGl gl;
    render::Mesh m;
    m.upload(unitCube());
    // A camera at the origin looking down -z, 60 degrees.
    const glm::mat4 vp = glm::perspective(glm::radians(60.0f), 1.0f, 0.1f, 100.0f);
    glm::vec4 p[6];
    planesOf(vp, p);
    EXPECT_TRUE(m.inside(glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, -10)), p, 6, 0.0f));
    EXPECT_FALSE(m.inside(glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, 10)), p, 6, 0.0f));   // behind
    EXPECT_FALSE(m.inside(glm::translate(glm::mat4(1.0f), glm::vec3(30, 0, -10)), p, 6, 0.0f)); // far to the side
    EXPECT_FALSE(m.inside(glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, -150)), p, 6, 0.0f)); // past the far plane
}

TEST(MeshCulling, AnythingTouchingTheEdgeIsKept)
{
    FakeGl gl;
    render::Mesh m;
    m.upload(unitCube());
    const glm::mat4 vp = glm::perspective(glm::radians(60.0f), 1.0f, 0.1f, 100.0f);
    glm::vec4 p[6];
    planesOf(vp, p);
    // The side plane at z = -10 is at x = 10 tan(30 deg) = 5.77: a cube whose
    // centre is just outside still pokes in (its corner reaches 0.87).
    EXPECT_TRUE(m.inside(glm::translate(glm::mat4(1.0f), glm::vec3(6.2f, 0, -10)), p, 6, 0.0f));
    // The margin keeps what the vertex shader may move into view.
    EXPECT_FALSE(m.inside(glm::translate(glm::mat4(1.0f), glm::vec3(7.5f, 0, -10)), p, 6, 0.0f));
    EXPECT_TRUE(m.inside(glm::translate(glm::mat4(1.0f), glm::vec3(7.5f, 0, -10)), p, 6, 1.5f));
}

TEST(MeshCulling, ScaleGrowsTheBoundingSphere)
{
    FakeGl gl;
    render::Mesh m;
    m.upload(unitCube());
    const glm::mat4 vp = glm::perspective(glm::radians(60.0f), 1.0f, 0.1f, 100.0f);
    glm::vec4 p[6];
    planesOf(vp, p);
    const glm::mat4 far = glm::translate(glm::mat4(1.0f), glm::vec3(9.0f, 0, -10));
    EXPECT_FALSE(m.inside(far, p, 6, 0.0f));
    EXPECT_TRUE(m.inside(glm::scale(far, glm::vec3(8.0f)), p, 6, 0.0f));
}

TEST(MeshCulling, AnEmptyMeshHasNoSize)
{
    FakeGl gl;
    render::Mesh m;
    m.upload(render::MeshData());
    const glm::mat4 vp = glm::perspective(glm::radians(60.0f), 1.0f, 0.1f, 100.0f);
    glm::vec4 p[6];
    planesOf(vp, p);
    EXPECT_FALSE(m.inside(glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, 10)), p, 6, 0.0f));
}
