// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/render/geometry.h (the procedural meshes, on the CPU side).

#include <gtest/gtest.h>

#include <cmath>
#include <map>
#include <string>
#include <tuple>
#include <utility>

#include "render/geometry.h"

using namespace render;

namespace {

struct Bounds
{
    glm::vec3 lo{ 1e9f };
    glm::vec3 hi{ -1e9f };
    glm::vec3 size() const { return hi - lo; }
};

Bounds boundsOf(const MeshData& m)
{
    Bounds b;
    for (const Vertex& v : m.vertices) {
        b.lo = glm::min(b.lo, v.position);
        b.hi = glm::max(b.hi, v.position);
    }
    return b;
}

bool finite(const glm::vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

// Triangles, valid indices, finite data, unit normals and tangents.
void expectWellFormed(const MeshData& m, const std::string& what)
{
    ASSERT_FALSE(m.vertices.empty()) << what;
    ASSERT_FALSE(m.indices.empty()) << what;
    EXPECT_EQ(m.indices.size() % 3, 0u) << what;
    for (uint32_t i : m.indices) ASSERT_LT(i, m.vertices.size()) << what;
    for (const Vertex& v : m.vertices) {
        ASSERT_TRUE(finite(v.position)) << what;
        ASSERT_TRUE(finite(v.normal)) << what;
        ASSERT_TRUE(std::isfinite(v.uv.x) && std::isfinite(v.uv.y)) << what;
        EXPECT_NEAR(glm::length(v.normal), 1.0f, 1e-3f) << what;
        EXPECT_NEAR(glm::length(v.tangent), 1.0f, 1e-3f) << what;
    }
}

// Sum of the area vectors of the triangles: zero for a closed surface.
glm::vec3 areaVector(const MeshData& m)
{
    glm::vec3 s(0.0f);
    for (size_t t = 0; t + 2 < m.indices.size(); t += 3) {
        const glm::vec3& a = m.vertices[m.indices[t]].position;
        const glm::vec3& b = m.vertices[m.indices[t + 1]].position;
        const glm::vec3& c = m.vertices[m.indices[t + 2]].position;
        s += 0.5f * glm::cross(b - a, c - a);
    }
    return s;
}

float area(const MeshData& m)
{
    float s = 0.0f;
    for (size_t t = 0; t + 2 < m.indices.size(); t += 3) {
        const glm::vec3& a = m.vertices[m.indices[t]].position;
        const glm::vec3& b = m.vertices[m.indices[t + 1]].position;
        const glm::vec3& c = m.vertices[m.indices[t + 2]].position;
        s += 0.5f * glm::length(glm::cross(b - a, c - a));
    }
    return s;
}

// Signed volume (divergence theorem): > 0 when the triangles face outwards.
float volume(const MeshData& m)
{
    float v = 0.0f;
    for (size_t t = 0; t + 2 < m.indices.size(); t += 3) {
        const glm::vec3& a = m.vertices[m.indices[t]].position;
        const glm::vec3& b = m.vertices[m.indices[t + 1]].position;
        const glm::vec3& c = m.vertices[m.indices[t + 2]].position;
        v += glm::dot(a, glm::cross(b, c)) / 6.0f;
    }
    return v;
}

void expectClosedAndOutwards(const MeshData& m, const std::string& what)
{
    EXPECT_LT(glm::length(areaVector(m)), 1e-3f * area(m)) << what << ": not closed";
    EXPECT_GT(volume(m), 0.0f) << what << ": faces inwards";
}

// Fraction of the (non degenerate) triangles whose winding agrees with their
// vertex normals.
float windingAgreement(const MeshData& m)
{
    int good = 0, total = 0;
    for (size_t t = 0; t + 2 < m.indices.size(); t += 3) {
        const Vertex& a = m.vertices[m.indices[t]];
        const Vertex& b = m.vertices[m.indices[t + 1]];
        const Vertex& c = m.vertices[m.indices[t + 2]];
        const glm::vec3 n = glm::cross(b.position - a.position, c.position - a.position);
        if (glm::length(n) < 1e-6f) continue;   // (near) degenerate: poles
        ++total;
        if (glm::dot(n, a.normal + b.normal + c.normal) > 0.0f) ++good;
    }
    return total > 0 ? static_cast<float>(good) / static_cast<float>(total) : 0.0f;
}

bool samePositions(const MeshData& a, const MeshData& b)
{
    if (a.vertices.size() != b.vertices.size() || a.indices != b.indices) return false;
    for (size_t i = 0; i < a.vertices.size(); ++i)
        if (a.vertices[i].position != b.vertices[i].position) return false;
    return true;
}

} // namespace

// --- sphere -----------------------------------------------------------------

TEST(GeometrySphere, IsWellFormedWithTheExpectedCounts)
{
    const MeshData m = geometry::sphere(2.0f, 16, 8);
    expectWellFormed(m, "sphere");
    EXPECT_EQ(m.vertices.size(), static_cast<size_t>(17 * 9));
    EXPECT_EQ(m.indices.size(), static_cast<size_t>(16 * 8 * 6));
}

TEST(GeometrySphere, AllVerticesLieAtTheRadius)
{
    const MeshData m = geometry::sphere(1.5f, 20, 10);
    for (const Vertex& v : m.vertices) EXPECT_NEAR(glm::length(v.position), 1.5f, 1e-4f);
    const Bounds b = boundsOf(m);
    EXPECT_NEAR(b.hi.z, 1.5f, 1e-4f);
    EXPECT_NEAR(b.lo.z, -1.5f, 1e-4f);
}

TEST(GeometrySphere, NormalsPointOutwards)
{
    const MeshData m = geometry::sphere(1.0f, 24, 12);
    for (const Vertex& v : m.vertices) EXPECT_GT(glm::dot(v.normal, v.position), 0.98f);
    EXPECT_GT(windingAgreement(m), 0.999f);
}

TEST(GeometrySphere, IsClosedWithTheVolumeOfABall)
{
    const MeshData m = geometry::sphere(1.0f, 48, 32);
    expectClosedAndOutwards(m, "sphere");
    EXPECT_NEAR(volume(m), 4.0f / 3.0f * 3.14159265f, 0.05f);
}

TEST(GeometrySphere, UvsCoverTheUnitSquare)
{
    const MeshData m = geometry::sphere(1.0f, 8, 4);
    float uMax = 0.0f, vMax = 0.0f;
    for (const Vertex& v : m.vertices) {
        EXPECT_GE(v.uv.x, 0.0f);
        EXPECT_LE(v.uv.x, 1.0f + 1e-5f);
        EXPECT_GE(v.uv.y, 0.0f);
        EXPECT_LE(v.uv.y, 1.0f + 1e-5f);
        uMax = std::max(uMax, v.uv.x);
        vMax = std::max(vMax, v.uv.y);
    }
    EXPECT_NEAR(uMax, 1.0f, 1e-5f);
    EXPECT_NEAR(vMax, 1.0f, 1e-5f);
}

// --- box --------------------------------------------------------------------

TEST(GeometryBox, HasSixFacesOfFourVertices)
{
    const MeshData m = geometry::box({ 1.0f, 2.0f, 3.0f });
    expectWellFormed(m, "box");
    EXPECT_EQ(m.vertices.size(), 24u);
    EXPECT_EQ(m.indices.size(), 36u);
}

TEST(GeometryBox, IsCentredWithTheGivenSize)
{
    const MeshData m = geometry::box({ 1.0f, 2.0f, 3.0f });
    const Bounds b = boundsOf(m);
    EXPECT_NEAR(b.lo.x, -0.5f, 1e-6f);
    EXPECT_NEAR(b.hi.x, 0.5f, 1e-6f);
    EXPECT_NEAR(b.lo.y, -1.0f, 1e-6f);
    EXPECT_NEAR(b.hi.y, 1.0f, 1e-6f);
    EXPECT_NEAR(b.lo.z, -1.5f, 1e-6f);
    EXPECT_NEAR(b.hi.z, 1.5f, 1e-6f);
}

TEST(GeometryBox, FacesAreFlatWithAxisNormals)
{
    const glm::vec3 size(1.0f, 2.0f, 3.0f);
    const MeshData m = geometry::box(size);
    for (const Vertex& v : m.vertices) {
        // Each vertex lies on the face its normal names.
        EXPECT_NEAR(glm::dot(v.position, v.normal), glm::dot(glm::abs(v.normal), size * 0.5f), 1e-6f);
        EXPECT_NEAR(glm::dot(v.normal, v.tangent), 0.0f, 1e-6f);
    }
}

TEST(GeometryBox, IsClosedOutwardsWithTheRightVolume)
{
    const MeshData m = geometry::box({ 1.0f, 2.0f, 3.0f });
    expectClosedAndOutwards(m, "box");
    EXPECT_NEAR(volume(m), 6.0f, 1e-4f);
    EXPECT_NEAR(area(m), 2.0f * (2.0f + 3.0f + 6.0f), 1e-4f);
    EXPECT_FLOAT_EQ(windingAgreement(m), 1.0f);
}

// --- plane ------------------------------------------------------------------

TEST(GeometryPlane, IsASquareAtZeroFacingUp)
{
    const MeshData m = geometry::plane(3.0f);
    expectWellFormed(m, "plane");
    EXPECT_EQ(m.vertices.size(), 4u);
    EXPECT_EQ(m.indices.size(), 6u);
    for (const Vertex& v : m.vertices) {
        EXPECT_FLOAT_EQ(v.position.z, 0.0f);
        EXPECT_FLOAT_EQ(std::fabs(v.position.x), 3.0f);
        EXPECT_FLOAT_EQ(std::fabs(v.position.y), 3.0f);
        EXPECT_EQ(v.normal, glm::vec3(0, 0, 1));
        // World UVs: one unit per cell.
        EXPECT_EQ(v.uv, glm::vec2(v.position.x, v.position.y));
    }
    EXPECT_NEAR(areaVector(m).z, 36.0f, 1e-4f);
    EXPECT_FLOAT_EQ(windingAgreement(m), 1.0f);
}

// --- cylinder ---------------------------------------------------------------

TEST(GeometryCylinder, IsAnOpenTubeAlongZ)
{
    const MeshData m = geometry::cylinder(0.5f, 2.0f, 12);
    expectWellFormed(m, "cylinder");
    EXPECT_EQ(m.vertices.size(), static_cast<size_t>(2 * 13));
    EXPECT_EQ(m.indices.size(), static_cast<size_t>(12 * 6));
    for (const Vertex& v : m.vertices) {
        EXPECT_NEAR(glm::length(glm::vec2(v.position)), 0.5f, 1e-5f);
        EXPECT_TRUE(v.position.z == 0.0f || v.position.z == 2.0f);
        EXPECT_NEAR(v.normal.z, 0.0f, 1e-6f);
        EXPECT_GT(glm::dot(glm::vec2(v.normal), glm::vec2(v.position)), 0.0f);
    }
    // No caps: the side areas cancel out, nothing faces up or down.
    EXPECT_NEAR(areaVector(m).z, 0.0f, 1e-5f);
    EXPECT_FLOAT_EQ(windingAgreement(m), 1.0f);
}

// --- torus ------------------------------------------------------------------

TEST(GeometryTorus, VerticesLieOnTheTube)
{
    const MeshData m = geometry::torus(2.0f, 0.4f, 24, 12);
    expectWellFormed(m, "torus");
    for (const Vertex& v : m.vertices) {
        const glm::vec2 ring = glm::normalize(glm::vec2(v.position)) * 2.0f;
        EXPECT_NEAR(glm::length(v.position - glm::vec3(ring, 0.0f)), 0.4f, 1e-4f);
    }
    const Bounds b = boundsOf(m);
    EXPECT_NEAR(b.hi.x, 2.4f, 1e-4f);
    EXPECT_NEAR(b.hi.z, 0.4f, 1e-2f);
    EXPECT_NEAR(b.lo.z, -0.4f, 1e-2f);
}

TEST(GeometryTorus, IsClosedAndConsistentlyWound)
{
    const MeshData m = geometry::torus(2.0f, 0.4f, 48, 24);
    EXPECT_LT(glm::length(areaVector(m)), 1e-3f * area(m));
    EXPECT_GT(windingAgreement(m), 0.999f);
    // 2 pi^2 R r^2
    EXPECT_NEAR(std::fabs(volume(m)), 2.0f * 9.8696f * 2.0f * 0.16f, 0.1f);
}

// --- walls ------------------------------------------------------------------

TEST(GeometryWalls, SurroundTheBoardWithoutEnteringIt)
{
    const int W = 18, H = 12;
    const float t = 0.3f, h = 0.34f;
    const MeshData m = geometry::walls(W, H, t, h);
    expectWellFormed(m, "walls");
    EXPECT_EQ(m.vertices.size(), 4u * 24u);   // four boxes
    const Bounds b = boundsOf(m);
    EXPECT_NEAR(b.lo.x, -9.0f - t, 1e-5f);
    EXPECT_NEAR(b.hi.x, 9.0f + t, 1e-5f);
    EXPECT_NEAR(b.lo.y, -6.0f - t, 1e-5f);
    EXPECT_NEAR(b.hi.y, 6.0f + t, 1e-5f);
    EXPECT_NEAR(b.lo.z, 0.0f, 1e-6f);
    EXPECT_NEAR(b.hi.z, h, 1e-6f);
    for (const Vertex& v : m.vertices) {
        const float outside = std::max(std::fabs(v.position.x) - 9.0f, std::fabs(v.position.y) - 6.0f);
        EXPECT_GE(outside, -1e-5f);
        EXPECT_LE(outside, t + 1e-5f);
    }
}

TEST(GeometryWalls, AreClosedBoxes)
{
    const MeshData m = geometry::walls(10, 10, 0.25f, 0.5f);
    expectClosedAndOutwards(m, "walls");
    // 2 long walls (10.5 x 0.25) + 2 short ones (10 x 0.25), 0.5 high.
    EXPECT_NEAR(volume(m), (2.0f * 10.5f + 2.0f * 10.0f) * 0.25f * 0.5f, 1e-3f);
}

// --- apple, leaf ------------------------------------------------------------

TEST(GeometryApple, IsAClosedRoundShapeOfRadiusAboutOne)
{
    const MeshData m = geometry::apple();
    expectWellFormed(m, "apple");
    expectClosedAndOutwards(m, "apple");
    const Bounds b = boundsOf(m);
    EXPECT_GT(b.hi.x, 0.9f);
    EXPECT_LT(b.hi.x, 1.15f);
    EXPECT_NEAR(b.lo.x, -b.hi.x, 0.1f);    // (lobes)
    EXPECT_LT(b.lo.z, -0.7f);
    EXPECT_GT(b.lo.z, -0.95f);
    // Flattened top and bottom (the dimples): lower than it is wide.
    EXPECT_LT(b.size().z, b.size().x);
    EXPECT_GT(windingAgreement(m), 0.99f);
}

TEST(GeometryApple, HasDimplesAtThePoles)
{
    const MeshData m = geometry::apple();
    // The first vertex is the top pole: below the highest point of the shoulder.
    EXPECT_LT(m.vertices.front().position.z, boundsOf(m).hi.z - 0.05f);
    EXPECT_NEAR(m.vertices.front().position.x, 0.0f, 1e-5f);
}

namespace {

// The leaf without its tip (the last `rows` rows of vertices: see
// LeafTipIsFinite; the row next to the tip gets no normal either).
MeshData leafWithoutTip(size_t rows = 1)
{
    MeshData m = geometry::leaf();
    const size_t row = 5;
    const uint32_t keep = static_cast<uint32_t>(m.vertices.size() - rows * row);
    MeshData out;
    out.vertices.assign(m.vertices.begin(), m.vertices.begin() + keep);
    for (size_t t = 0; t + 2 < m.indices.size(); t += 3)
        if (m.indices[t] < keep && m.indices[t + 1] < keep && m.indices[t + 2] < keep)
            out.indices.insert(out.indices.end(), { m.indices[t], m.indices[t + 1], m.indices[t + 2] });
    return out;
}

} // namespace

TEST(GeometryLeaf, IsAThinLeafOfLengthOneAlongX)
{
    const MeshData full = geometry::leaf();
    EXPECT_EQ(full.vertices.size(), static_cast<size_t>(13 * 5));
    EXPECT_EQ(full.indices.size(), static_cast<size_t>(12 * 4 * 6));
    const MeshData m = leafWithoutTip();
    expectWellFormed(m, "leaf");
    const Bounds b = boundsOf(m);
    EXPECT_NEAR(b.lo.x, 0.0f, 1e-6f);
    EXPECT_NEAR(b.hi.x, 11.0f / 12.0f, 1e-5f);
    EXPECT_LE(b.hi.y, 0.22f + 1e-5f);
    EXPECT_NEAR(b.lo.y, -b.hi.y, 1e-5f);
    EXPECT_LT(b.size().z, 0.25f);
    // It curves down towards the tip.
    EXPECT_LT(m.vertices.back().position.z, -0.1f);
}

TEST(GeometryLeaf, NormalsAreAllOnTheSameSideOfTheLeaf)
{
    const MeshData m = leafWithoutTip(2);
    const float side = m.vertices.front().normal.z;
    ASSERT_GT(std::fabs(side), 0.5f);
    for (const Vertex& v : m.vertices) EXPECT_GT(v.normal.z * side, 0.0f);
    EXPECT_GT(windingAgreement(m), 0.999f);
}

// sin(kPi) is a tiny negative number in float: std::pow of it at the tip
// of the leaf must not give NaN.
TEST(GeometryLeaf, LeafTipIsFinite)
{
    const MeshData m = geometry::leaf();
    expectWellFormed(m, "leaf");
    EXPECT_GT(windingAgreement(m), 0.999f);
}

// --- snake head, tongue -----------------------------------------------------

TEST(GeometrySnakeHead, LooksTowardsPlusXFromTheNeck)
{
    const MeshData m = geometry::snakeHead();
    expectWellFormed(m, "snakeHead");
    expectClosedAndOutwards(m, "snakeHead");
    const Bounds b = boundsOf(m);
    EXPECT_NEAR(b.hi.x, 0.45f, 0.01f);    // the snout
    EXPECT_NEAR(b.lo.x, -0.26f, 0.01f);   // behind the neck joint
    EXPECT_NEAR(b.lo.y, -b.hi.y, 1e-4f);  // symmetric
    EXPECT_LT(b.hi.y, 0.35f);
    EXPECT_LT(b.size().z, b.size().y);    // flat
}

TEST(GeometrySnakeHead, UsesTheBodyUvConvention)
{
    const MeshData m = geometry::snakeHead();
    for (const Vertex& v : m.vertices) {
        EXPECT_FLOAT_EQ(v.uv.x, v.position.x);
        EXPECT_GE(v.uv.y, 0.0f);
        EXPECT_LE(v.uv.y, 1.0f + 1e-5f);
    }
}

TEST(GeometryTongue, IsAThinForkedStripAbout022Long)
{
    const MeshData m = geometry::tongue();
    expectWellFormed(m, "tongue");
    expectClosedAndOutwards(m, "tongue");
    EXPECT_EQ(m.vertices.size(), 3u * 24u);   // the stem and the two prongs
    const Bounds b = boundsOf(m);
    EXPECT_NEAR(b.lo.x, 0.0f, 1e-5f);
    EXPECT_GT(b.hi.x, 0.2f);
    EXPECT_LT(b.hi.x, 0.25f);
    EXPECT_NEAR(b.size().z, 0.008f, 1e-5f);
    // Forked: the tips spread apart more than the stem is wide.
    EXPECT_GT(b.size().y, 0.05f);
}

// --- rocks ------------------------------------------------------------------

TEST(GeometryRock, EveryKindIsWellFormedAndFlatShaded)
{
    for (unsigned seed = 0; seed < 10; ++seed) {
        const MeshData m = geometry::rock(seed);
        const std::string what = "rock " + std::to_string(seed);
        expectWellFormed(m, what);
        // Every triangle its own three vertices, sharing its face normal.
        EXPECT_EQ(m.vertices.size(), m.indices.size()) << what;
        for (size_t t = 0; t + 2 < m.indices.size(); t += 3) {
            const Vertex& a = m.vertices[m.indices[t]];
            const Vertex& b = m.vertices[m.indices[t + 1]];
            const Vertex& c = m.vertices[m.indices[t + 2]];
            EXPECT_EQ(a.normal, b.normal);
            EXPECT_EQ(a.normal, c.normal);
            const glm::vec3 n = glm::normalize(glm::cross(b.position - a.position, c.position - a.position));
            EXPECT_GT(glm::dot(n, a.normal), 0.999f) << what;
        }
    }
}

TEST(GeometryRock, IsClosedAndSitsOnTheGround)
{
    for (unsigned seed = 0; seed < 10; ++seed) {
        const MeshData m = geometry::rock(seed);
        const std::string what = "rock " + std::to_string(seed);
        // (see IsWatertight)
        EXPECT_LT(glm::length(areaVector(m)), 2e-2f * area(m)) << what;
        EXPECT_GT(volume(m), 0.0f) << what;
        const Bounds b = boundsOf(m);
        // Mostly above the ground: only a little sunk into it.
        EXPECT_GT(b.hi.z, 0.25f) << what;
        EXPECT_LT(b.lo.z, 0.0f) << what;
        EXPECT_GT(b.lo.z, -0.35f) << what;
        EXPECT_GT(b.hi.z, -2.0f * b.lo.z) << what;
        // About radius 1.
        EXPECT_LT(std::max(std::max(-b.lo.x, b.hi.x), std::max(-b.lo.y, b.hi.y)), 1.5f) << what;
        EXPECT_LT(b.hi.z, 1.4f) << what;
    }
}

// The roughness follows the direction, not the grid of the sphere: no crack
// along the seam, no hole at the poles.
TEST(GeometryRock, IsWatertight)
{
    for (unsigned seed = 0; seed < 10; ++seed) {
        const MeshData m = geometry::rock(seed);
        auto key = [](const glm::vec3& p) {
            return std::make_tuple(std::lround(p.x * 1e4f), std::lround(p.y * 1e4f), std::lround(p.z * 1e4f));
        };
        std::map<std::pair<std::tuple<long, long, long>, std::tuple<long, long, long>>, int> edges;
        for (size_t t = 0; t + 2 < m.indices.size(); t += 3)
            for (int k = 0; k < 3; ++k) {
                auto a = key(m.vertices[m.indices[t + k]].position);
                auto b = key(m.vertices[m.indices[t + (k + 1) % 3]].position);
                if (b < a) std::swap(a, b);
                ++edges[{ a, b }];
            }
        int open = 0;
        for (const auto& e : edges) open += e.second % 2;
        EXPECT_EQ(open, 0) << "rock " << seed;
    }
}

TEST(GeometryRock, IsDeterministicPerSeed)
{
    for (unsigned seed : { 0u, 3u, 17u, 1234u }) EXPECT_TRUE(samePositions(geometry::rock(seed), geometry::rock(seed))) << seed;
    // Same kind (seed % 5), other seed: another rock.
    EXPECT_FALSE(samePositions(geometry::rock(2), geometry::rock(7)));
    EXPECT_FALSE(samePositions(geometry::rock(0), geometry::rock(5)));
}

TEST(GeometryRock, TheFiveKindsHaveDifferentShapes)
{
    // 0 boulder, 1 flat slab, 2 standing stone, 3 cracked block (three
    // pieces), 4 crag (two pieces).
    Bounds b[5];
    size_t triangles[5];
    for (unsigned k = 0; k < 5; ++k) {
        const MeshData m = geometry::rock(10 + k);
        b[k] = boundsOf(m);
        triangles[k] = m.indices.size() / 3;
    }
    auto ratio = [](const Bounds& x) { return x.size().z / std::max(x.size().x, x.size().y); };
    EXPECT_LT(ratio(b[1]), 0.45f);                 // the slab is flat
    EXPECT_LT(ratio(b[1]), ratio(b[0]));
    EXPECT_GT(ratio(b[2]), 1.0f);                  // the standing stone is tall
    EXPECT_GT(ratio(b[2]), ratio(b[0]));
    EXPECT_GT(triangles[3], triangles[0] * 2);     // block + chunk + pebble
    EXPECT_GT(triangles[4], triangles[0]);         // two blocks
    EXPECT_GT(b[3].size().x, b[0].size().x);       // the chunk lies beside it
}

// --- mouse, frog ------------------------------------------------------------

TEST(GeometryMouse, BodyIsAboutHalfACellLongLookingTowardsPlusX)
{
    const MeshData m = geometry::mouseBody();
    expectWellFormed(m, "mouseBody");
    expectClosedAndOutwards(m, "mouseBody");
    const Bounds b = boundsOf(m);
    EXPECT_GT(b.size().x, 0.4f);
    EXPECT_LT(b.size().x, 0.6f);
    EXPECT_GT(b.hi.x, -b.lo.x);       // the head is in front
    EXPECT_NEAR(b.lo.z, 0.0f, 1e-3f); // standing on z = 0
    EXPECT_NEAR(b.lo.y, -b.hi.y, 1e-4f);
}

TEST(GeometryMouse, EarIsSmallAndThin)
{
    const MeshData m = geometry::mouseEar();
    expectWellFormed(m, "mouseEar");
    expectClosedAndOutwards(m, "mouseEar");
    const Bounds b = boundsOf(m);
    EXPECT_NEAR(b.size().x, 0.028f, 1e-3f);
    EXPECT_NEAR(b.size().y, 0.09f, 1e-3f);
    EXPECT_NEAR(b.size().z, 0.10f, 1e-3f);
}

TEST(GeometryMouse, TailGoesBackwardsFromTheOriginAndTapers)
{
    const MeshData m = geometry::mouseTail();
    expectWellFormed(m, "mouseTail");
    const Bounds b = boundsOf(m);
    EXPECT_NEAR(b.hi.x, 0.0f, 0.02f);
    EXPECT_NEAR(b.lo.x, -0.34f, 0.02f);
    // The first ring (at the body) is thicker than the last one (the tip).
    const size_t ring = 9;
    auto radius = [&](size_t first) {
        glm::vec3 c(0.0f);
        for (size_t j = 0; j < ring - 1; ++j) c += m.vertices[first + j].position;
        c /= static_cast<float>(ring - 1);
        return glm::length(m.vertices[first].position - c);
    };
    EXPECT_NEAR(radius(0), 0.014f, 1e-3f);
    EXPECT_NEAR(radius(m.vertices.size() - ring), 0.014f * 0.25f, 1e-3f);
    EXPECT_GT(windingAgreement(m), 0.999f);
}

TEST(GeometryFrog, BodyIsAboutAThirdOfACellSittingOnTheGround)
{
    const MeshData m = geometry::frogBody();
    expectWellFormed(m, "frogBody");
    expectClosedAndOutwards(m, "frogBody");
    const Bounds b = boundsOf(m);
    EXPECT_GT(b.size().x, 0.3f);
    EXPECT_LT(b.size().x, 0.42f);
    EXPECT_NEAR(b.lo.z, 0.0f, 1e-3f);
    EXPECT_NEAR(b.lo.y, -b.hi.y, 1e-3f);   // symmetric legs
    EXPECT_LT(b.hi.z, 0.2f);
}
