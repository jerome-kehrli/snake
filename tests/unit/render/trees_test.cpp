// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/render/trees.h (the stylized trees: trunk and foliage meshes).

#include <gtest/gtest.h>

#include <cmath>
#include <set>
#include <string>

#include "render/trees.h"

using namespace render;
using geometry::TreeKind;

namespace {

const TreeKind kKinds[2] = { TreeKind::Round, TreeKind::Conifer };

std::string nameOf(TreeKind k) { return k == TreeKind::Round ? "round" : "conifer"; }

struct Bounds
{
    glm::vec3 lo{ 1e9f };
    glm::vec3 hi{ -1e9f };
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

// Flat shaded: three vertices per triangle, all with the face normal.
void expectFlatShaded(const MeshData& m, const std::string& what)
{
    ASSERT_FALSE(m.indices.empty()) << what;
    ASSERT_EQ(m.indices.size() % 3, 0u) << what;
    EXPECT_EQ(m.vertices.size(), m.indices.size()) << what;
    for (uint32_t i : m.indices) ASSERT_LT(i, m.vertices.size()) << what;
    for (size_t t = 0; t + 2 < m.indices.size(); t += 3) {
        const Vertex& a = m.vertices[m.indices[t]];
        const Vertex& b = m.vertices[m.indices[t + 1]];
        const Vertex& c = m.vertices[m.indices[t + 2]];
        ASSERT_TRUE(std::isfinite(a.position.x) && std::isfinite(a.position.y) && std::isfinite(a.position.z)) << what;
        EXPECT_NEAR(glm::length(a.normal), 1.0f, 1e-4f) << what;
        EXPECT_NEAR(glm::length(a.tangent), 1.0f, 1e-4f) << what;
        EXPECT_EQ(a.normal, b.normal) << what;
        EXPECT_EQ(a.normal, c.normal) << what;
        const glm::vec3 n = glm::normalize(glm::cross(b.position - a.position, c.position - a.position));
        EXPECT_GT(glm::dot(n, a.normal), 0.999f) << what;
    }
}

bool samePositions(const MeshData& a, const MeshData& b)
{
    if (a.vertices.size() != b.vertices.size()) return false;
    for (size_t i = 0; i < a.vertices.size(); ++i)
        if (a.vertices[i].position != b.vertices[i].position) return false;
    return true;
}

// The foliage centroid weighted by the triangle area, minus the tree's
// centre, should point outwards from each face on average: the foliage is
// wound to face outwards.
float outwardFraction(const MeshData& m, const glm::vec3& centre)
{
    int good = 0, total = 0;
    for (size_t t = 0; t + 2 < m.indices.size(); t += 3) {
        const glm::vec3 c = (m.vertices[m.indices[t]].position + m.vertices[m.indices[t + 1]].position
                             + m.vertices[m.indices[t + 2]].position) / 3.0f;
        ++total;
        if (glm::dot(m.vertices[m.indices[t]].normal, c - centre) > 0.0f) ++good;
    }
    return static_cast<float>(good) / static_cast<float>(total);
}

} // namespace

TEST(Trees, BothKindsAreFlatShadedValidMeshes)
{
    for (TreeKind k : kKinds)
        for (unsigned seed = 0; seed < 6; ++seed) {
            const geometry::TreeMeshes t = geometry::tree(k, seed);
            const std::string what = nameOf(k) + " " + std::to_string(seed);
            expectFlatShaded(t.trunk, what + " trunk");
            expectFlatShaded(t.foliage, what + " foliage");
        }
}

TEST(Trees, StandOnTheOriginGrowingUp)
{
    for (TreeKind k : kKinds)
        for (unsigned seed = 0; seed < 6; ++seed) {
            const geometry::TreeMeshes t = geometry::tree(k, seed);
            const std::string what = nameOf(k) + " " + std::to_string(seed);
            const Bounds trunk = boundsOf(t.trunk);
            EXPECT_NEAR(trunk.lo.z, 0.0f, 0.05f) << what;
            // The trunk is thin and near the axis.
            EXPECT_LT(std::max(std::max(-trunk.lo.x, trunk.hi.x), std::max(-trunk.lo.y, trunk.hi.y)), 0.7f) << what;
            const Bounds foliage = boundsOf(t.foliage);
            EXPECT_GT(foliage.lo.z, 0.2f) << what;      // the leaves are above the ground
            EXPECT_GT(foliage.hi.z, trunk.hi.z) << what;
        }
}

TEST(Trees, HeightIsTheTopOfTheFoliage)
{
    for (unsigned seed = 0; seed < 8; ++seed) {
        const geometry::TreeMeshes c = geometry::tree(TreeKind::Conifer, seed);
        EXPECT_NEAR(boundsOf(c.foliage).hi.z, c.height, 1e-4f) << seed;   // the tip of the top cone
        EXPECT_GE(c.height, 2.4f);
        EXPECT_LE(c.height, 3.2f);
        const geometry::TreeMeshes r = geometry::tree(TreeKind::Round, seed);
        // The lumpy crown: about the height.
        EXPECT_NEAR(boundsOf(r.foliage).hi.z, r.height, 0.2f * r.height) << seed;
        EXPECT_GE(r.height, 1.0f + 0.75f * 1.9f - 1e-4f);
        EXPECT_LE(r.height, 1.4f + 0.95f * 1.9f + 1e-4f);
    }
}

TEST(Trees, UvsGiveTheRelativeHeightAndAColourPerClump)
{
    for (TreeKind k : kKinds) {
        const geometry::TreeMeshes t = geometry::tree(k, 3);
        for (const Vertex& v : t.foliage.vertices) EXPECT_NEAR(v.uv.x, v.position.z / t.height, 1e-4f) << nameOf(k);
        // (the trunk: the height of its centre line)
        for (const Vertex& v : t.trunk.vertices) EXPECT_NEAR(v.uv.x, v.position.z / t.height, 0.15f / t.height) << nameOf(k);
        std::set<float> variations;
        for (const Vertex& v : t.foliage.vertices) {
            EXPECT_GE(v.uv.y, 0.0f);
            EXPECT_LE(v.uv.y, 1.0f);
            variations.insert(v.uv.y);
        }
        if (k == TreeKind::Conifer) {
            EXPECT_EQ(variations.size(), 4u);   // four tiers
        } else {
            EXPECT_GE(variations.size(), 4u);   // 4 to 6 clumps
            EXPECT_LE(variations.size(), 6u);
        }
    }
}

TEST(Trees, FoliageFacesOutwards)
{
    for (unsigned seed = 0; seed < 4; ++seed) {
        const geometry::TreeMeshes r = geometry::tree(TreeKind::Round, seed);
        const Bounds b = boundsOf(r.foliage);
        EXPECT_GT(outwardFraction(r.foliage, 0.5f * (b.lo + b.hi)), 0.85f) << seed;
    }
}

TEST(Trees, ConiferIsNarrowerAtTheTop)
{
    const geometry::TreeMeshes t = geometry::tree(TreeKind::Conifer, 5);
    float lowR = 0.0f, highR = 0.0f;
    for (const Vertex& v : t.foliage.vertices) {
        const float r = glm::length(glm::vec2(v.position));
        if (v.position.z < 0.4f * t.height) lowR = std::max(lowR, r);
        if (v.position.z > 0.75f * t.height) highR = std::max(highR, r);
    }
    EXPECT_GT(lowR, highR);
    EXPECT_GT(lowR, 0.7f);
}

TEST(Trees, AreDeterministicPerSeedAndDifferBetweenSeeds)
{
    for (TreeKind k : kKinds) {
        const geometry::TreeMeshes a = geometry::tree(k, 11);
        const geometry::TreeMeshes b = geometry::tree(k, 11);
        EXPECT_TRUE(samePositions(a.trunk, b.trunk));
        EXPECT_TRUE(samePositions(a.foliage, b.foliage));
        EXPECT_FLOAT_EQ(a.height, b.height);
        const geometry::TreeMeshes c = geometry::tree(k, 12);
        EXPECT_FALSE(samePositions(a.foliage, c.foliage)) << nameOf(k);
        EXPECT_NE(a.height, c.height) << nameOf(k);
    }
}

TEST(Trees, TheTwoKindsDiffer)
{
    const geometry::TreeMeshes r = geometry::tree(TreeKind::Round, 1);
    const geometry::TreeMeshes c = geometry::tree(TreeKind::Conifer, 1);
    EXPECT_NE(r.foliage.vertices.size(), c.foliage.vertices.size());
    // The round tree forks: its trunk has the two branches too.
    EXPECT_GT(r.trunk.vertices.size(), c.trunk.vertices.size());
}
