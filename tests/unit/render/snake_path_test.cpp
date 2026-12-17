// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/render/snake_path.h (cell helpers, the centre line of the snake, its body mesh).

#include <gtest/gtest.h>

#include <cmath>
#include <random>
#include <vector>

#include "render/snake_path.h"

using namespace render;
using snake::Cell;
using snake::Dir;

namespace {

void expectNear(const glm::vec3& a, const glm::vec3& b, float eps)
{
    EXPECT_NEAR(a.x, b.x, eps);
    EXPECT_NEAR(a.y, b.y, eps);
    EXPECT_NEAR(a.z, b.z, eps);
}

snake::Board flatBoard()
{
    snake::Board b;
    b.makeFlat(18, 18, false);
    return b;
}

snake::Board terraced(unsigned seed)
{
    snake::Board b;
    std::mt19937 rng(seed);
    b.makeTerraced(18, 18, rng);
    return b;
}

// A cell against a wall (not on the ground) of a terraced board.
bool wallCell(const snake::Board& b, Cell* out)
{
    for (const Cell& c : b.nodes())
        if (b.primaryDown(c) != Dir::Sink) {
            *out = c;
            return true;
        }
    return false;
}

// The centre line is continuous: points close in s are close in space.
void expectContinuous(const SnakePath& p, float step = 0.02f)
{
    glm::vec3 last = p.point(0.0f);
    for (float s = step; s <= p.length(); s += step) {
        const glm::vec3 q = p.point(s);
        ASSERT_LT(glm::length(q - last), 5.0f * step + 1e-3f) << "at s = " << s;
        last = q;
    }
}

// A straight snake going up (+y) along column 5, head first.
std::vector<Cell> straight(int n, int x = 5, int head = 10)
{
    std::vector<Cell> cells;
    for (int i = 0; i < n; ++i) cells.push_back(Cell{ x, head - i, 0 });
    return cells;
}

} // namespace

// --- cell helpers -----------------------------------------------------------

TEST(SnakePathCells, CellCenterIsOnTheBoardCentredOnTheOrigin)
{
    snake::GameConfig cfg;
    cfg.width = 18;
    cfg.height = 12;
    EXPECT_EQ(cellCenter(cfg, Cell{ 0, 0, 0 }), glm::vec2(-8.5f, -5.5f));
    EXPECT_EQ(cellCenter(cfg, Cell{ 17, 11, 0 }), glm::vec2(8.5f, 5.5f));
    EXPECT_EQ(cellCenter(cfg, Cell{ 9, 6, 3 }), glm::vec2(0.5f, 0.5f));
}

TEST(SnakePathCells, DirVec3IsTheDirectionAsAUnitVector)
{
    EXPECT_EQ(dirVec3(Dir::Up), glm::vec3(0, 1, 0));
    EXPECT_EQ(dirVec3(Dir::Down), glm::vec3(0, -1, 0));
    EXPECT_EQ(dirVec3(Dir::Left), glm::vec3(-1, 0, 0));
    EXPECT_EQ(dirVec3(Dir::Right), glm::vec3(1, 0, 0));
    EXPECT_EQ(dirVec3(Dir::Rise), glm::vec3(0, 0, 1));
    EXPECT_EQ(dirVec3(Dir::Sink), glm::vec3(0, 0, -1));
}

TEST(SnakePathCells, VoxelCenterIsTheMiddleOfTheCube)
{
    const snake::Board b = flatBoard();
    EXPECT_EQ(voxelCenter(b, Cell{ 0, 0, 0 }), glm::vec3(-8.5f, -8.5f, 0.5f));
    EXPECT_EQ(voxelCenter(b, Cell{ 17, 3, 2 }), glm::vec3(8.5f, -5.5f, 2.5f));
}

TEST(SnakePathCells, OnTheGroundBaseIsTheFloorAndUpIsZ)
{
    const snake::Board b = flatBoard();
    const Cell c{ 4, 7, 0 };
    expectNear(cellBase(b, c), glm::vec3(voxelCenter(b, c).x, voxelCenter(b, c).y, 0.0f), 1e-6f);
    EXPECT_EQ(cellUp(b, c), glm::vec3(0, 0, 1));
    const glm::mat4 f = cellFrame(b, c);
    EXPECT_EQ(glm::vec3(f[0]), glm::vec3(1, 0, 0));
    EXPECT_EQ(glm::vec3(f[1]), glm::vec3(0, 1, 0));
    EXPECT_EQ(glm::vec3(f[2]), glm::vec3(0, 0, 1));
    EXPECT_EQ(glm::vec3(f[3]), cellBase(b, c));
}

TEST(SnakePathCells, OnAWallTheFrameStandsAgainstIt)
{
    const snake::Board b = terraced(3);
    Cell c;
    ASSERT_TRUE(wallCell(b, &c));
    const glm::vec3 up = cellUp(b, c);
    EXPECT_FLOAT_EQ(up.z, 0.0f);
    EXPECT_FLOAT_EQ(glm::length(up), 1.0f);
    // The base is on the face of the wall: half a cell from the centre.
    expectNear(cellBase(b, c), voxelCenter(b, c) - 0.5f * up, 1e-6f);
    // A right-handed orthonormal frame, x up the wall, z out of it.
    const glm::mat4 f = cellFrame(b, c);
    const glm::vec3 x(f[0]), y(f[1]), z(f[2]);
    EXPECT_EQ(x, glm::vec3(0, 0, 1));
    EXPECT_EQ(z, up);
    EXPECT_NEAR(glm::dot(x, y), 0.0f, 1e-6f);
    EXPECT_NEAR(glm::dot(y, z), 0.0f, 1e-6f);
    EXPECT_NEAR(glm::length(y), 1.0f, 1e-6f);
    expectNear(glm::cross(x, y), z, 1e-6f);
}

// --- SnakePath --------------------------------------------------------------

TEST(SnakePath, EmptyPathHasDefaults)
{
    const SnakePath p;
    EXPECT_EQ(p.head(), nullptr);
    EXPECT_FLOAT_EQ(p.length(), 0.0f);
    glm::vec3 dir, up;
    EXPECT_EQ(p.point(1.0f, &dir, &up), glm::vec3(0.0f));
    EXPECT_EQ(dir, glm::vec3(0, 1, 0));
    EXPECT_EQ(up, glm::vec3(0, 0, 1));
}

TEST(SnakePath, StraightLineRunsLiftAboveTheGround)
{
    const snake::Board b = flatBoard();
    SnakePath p;
    p.setCells(b, straight(5), 0.5f, 4.0f, 12.5, 0.0f);
    ASSERT_NE(p.head(), nullptr);
    EXPECT_EQ(p.head()->cell, (Cell{ 5, 10, 0 }));
    EXPECT_EQ(p.head()->out, Dir::Up);
    EXPECT_FLOAT_EQ(p.length(), 4.0f);
    EXPECT_DOUBLE_EQ(p.travelled(), 12.5);
    EXPECT_FLOAT_EQ(p.progress(), 0.5f);
    const float x = voxelCenter(b, Cell{ 5, 10, 0 }).x;
    for (float s = 0.0f; s <= 4.0f; s += 0.25f) {
        glm::vec3 dir, up;
        const glm::vec3 q = p.point(s, &dir, &up);
        EXPECT_NEAR(q.x, x, 1e-5f);
        EXPECT_NEAR(q.z, SnakePath::kLift, 1e-5f);
        EXPECT_NEAR(q.y, voxelCenter(b, Cell{ 5, 10, 0 }).y - s, 1e-4f) << s;   // s cells behind the head
        expectNear(dir, glm::vec3(0, 1, 0), 1e-5f);
        expectNear(up, glm::vec3(0, 0, 1), 1e-5f);
    }
}

TEST(SnakePath, TheHeadIsProgressAlongItsCell)
{
    const snake::Board b = flatBoard();
    SnakePath p;
    const float entry = voxelCenter(b, Cell{ 5, 10, 0 }).y - 0.5f;
    for (float progress : { 0.0f, 0.3f, 1.0f }) {
        p.setCells(b, straight(4), progress, 3.0f, 0.0, 0.0f);
        EXPECT_NEAR(p.point(0.0f).y, entry + progress, 1e-5f);
    }
}

TEST(SnakePath, ATurnIsAQuarterCircleInsideTheCell)
{
    const snake::Board b = flatBoard();
    // Coming from the left (going right), then turning up at cell (5, 5).
    const std::vector<Cell> cells = { { 5, 7, 0 }, { 5, 6, 0 }, { 5, 5, 0 }, { 4, 5, 0 }, { 3, 5, 0 } };
    SnakePath p;
    p.setCells(b, cells, 0.5f, 4.0f, 0.0, 0.0f);
    expectContinuous(p);
    const glm::vec3 c = voxelCenter(b, Cell{ 5, 5, 0 });
    const glm::vec3 corner(c.x - 0.5f, c.y + 0.5f, SnakePath::kLift);   // between the entry and exit edges
    glm::vec3 dirIn, dirOut;
    // The turning cell is the third one: from s = 1.5 to 2.5 (the head is
    // half way along the first one).
    for (float s = 1.5f; s <= 2.5f; s += 0.05f) {
        const glm::vec3 q = p.point(s);
        EXPECT_NEAR(glm::length(q - corner), 0.5f, 1e-2f) << s;
        EXPECT_NEAR(q.z, SnakePath::kLift, 1e-5f);
    }
    p.point(2.45f, &dirIn);
    p.point(1.55f, &dirOut);
    EXPECT_GT(dirIn.x, 0.9f);    // still going right
    EXPECT_GT(dirOut.y, 0.9f);   // already going up
}

TEST(SnakePath, BeyondTheTailItStaysAtTheLastCell)
{
    const snake::Board b = flatBoard();
    SnakePath p;
    p.setCells(b, straight(3), 0.5f, 2.0f, 0.0, 0.0f);
    const glm::vec3 tail = p.point(2.5f);
    expectNear(p.point(10.0f), tail, 1e-5f);
    expectNear(p.point(100.0f), tail, 1e-5f);
    // Ahead of the head: at most the exit edge of its cell.
    EXPECT_NEAR(p.point(-5.0f).y, voxelCenter(b, Cell{ 5, 10, 0 }).y + 0.5f, 1e-5f);
}

TEST(SnakePath, TheWildSnakeGoesOverTheLowWall)
{
    const snake::Board b = flatBoard();
    // From the forest (outside, x < 0) onto the board, along row 4.
    std::vector<Cell> cells;
    for (int x = 3; x >= -4; --x) cells.push_back(Cell{ x, 4, 0 });
    SnakePath flat, lifted;
    flat.setCells(b, cells, 0.5f, 7.0f, 0.0, 0.0f);
    lifted.setCells(b, cells, 0.5f, 7.0f, 0.0, 0.5f);
    // Over the wall (just outside the edge x = -9) it is raised, far from it not.
    float top = 0.0f;
    for (float s = 0.0f; s <= 7.0f; s += 0.05f) {
        const glm::vec3 a = flat.point(s), q = lifted.point(s);
        EXPECT_NEAR(a.z, SnakePath::kLift, 1e-5f);
        EXPECT_GE(q.z, a.z - 1e-6f);
        if (std::fabs(q.x + 9.0f) < 0.5f) top = std::max(top, q.z);
        if (std::fabs(q.x + 9.0f) > 2.0f) {
            EXPECT_NEAR(q.z, a.z, 0.01f) << q.x;
        }
    }
    // (The lift is applied to the samples of the line only, two per straight
    // cell: the hump is linear between the cell edges and peaks at the edge
    // of the board, exp(-0.17^2 / 0.12) of the full lift.)
    EXPECT_NEAR(top, SnakePath::kLift + 0.5f * std::exp(-0.17f * 0.17f / 0.12f), 0.01f);
    expectContinuous(lifted);
}

TEST(SnakePath, FollowsTheGame)
{
    snake::Game game(snake::GameConfig(), 7);
    SnakePath p;
    for (int frame = 0; frame < 600; ++frame) {
        game.update(1.0f / 60.0f);
        p.update(game);
        ASSERT_NE(p.head(), nullptr);
        EXPECT_EQ(p.head()->cell, game.trail().front().cell);
        EXPECT_FLOAT_EQ(p.length(), game.visualLength());
        EXPECT_FLOAT_EQ(p.progress(), game.progress());
        EXPECT_DOUBLE_EQ(p.travelled(), game.distanceTravelled());
        // The head is in its cell, kLift above the ground.
        const glm::vec3 h = p.point(0.0f);
        const glm::vec3 c = voxelCenter(game.board(), game.trail().front().cell);
        EXPECT_LE(std::fabs(h.x - c.x), 0.5f + 1e-4f);
        EXPECT_LE(std::fabs(h.y - c.y), 0.5f + 1e-4f);
        EXPECT_NEAR(h.z, SnakePath::kLift, 1e-4f);
        if (frame % 60 == 0) expectContinuous(p);
    }
}

TEST(SnakePath, StaysContinuousAcrossConnectedEdges)
{
    snake::GameConfig cfg;
    cfg.wrap = true;
    snake::Game game(cfg, 3);
    game.setAutopilot(false);
    SnakePath p;
    // Straight up, through the top edge and back in at the bottom.
    for (int frame = 0; frame < 60 * 12; ++frame) {
        game.update(1.0f / 60.0f);
        p.update(game);
        if (frame % 20 == 0) expectContinuous(p);
    }
}

TEST(SnakePath, ClimbsTheWallsOfThe3DMap)
{
    snake::GameConfig cfg;
    cfg.terrain = true;
    snake::Game game(cfg, 11);
    SnakePath p;
    bool onWall = false;
    for (int frame = 0; frame < 60 * 90 && !game.over(); ++frame) {
        game.update(1.0f / 60.0f);
        p.update(game);
        if (frame % 10 != 0) continue;
        expectContinuous(p);
        for (float s = 0.0f; s <= p.length(); s += 0.25f) {
            glm::vec3 dir, up;
            p.point(s, &dir, &up);
            ASSERT_NEAR(glm::length(up), 1.0f, 1e-4f);
            ASSERT_NEAR(glm::length(dir), 1.0f, 1e-4f);
            if (std::fabs(up.z) < 0.5f) onWall = true;
        }
    }
    EXPECT_TRUE(onWall);
}

// --- body -------------------------------------------------------------------

TEST(SnakeBody, RadiusHasANeckAndATaperingTail)
{
    const snake::Board b = flatBoard();
    SnakePath p;
    p.setCells(b, straight(8), 0.5f, 7.0f, 0.0, 0.0f);
    BodyStyle st;
    EXPECT_NEAR(bodyRadius(p, st, 0.0f), 0.86f * st.radius, 1e-5f);
    EXPECT_NEAR(bodyRadius(p, st, 2.0f), st.radius, 1e-5f);
    EXPECT_NEAR(bodyRadius(p, st, 7.0f), 0.07f * st.radius, 1e-5f);   // the tip of the tail
    float last = bodyRadius(p, st, 2.0f);
    for (float s = 2.0f; s <= 7.0f; s += 0.1f) {
        const float r = bodyRadius(p, st, s);
        EXPECT_LE(r, last + 1e-6f);
        last = r;
    }
}

TEST(SnakeBody, CrumblesFromTheTail)
{
    const snake::Board b = flatBoard();
    SnakePath p;
    p.setCells(b, straight(8), 0.5f, 7.0f, 0.0, 0.0f);
    BodyStyle st;
    st.crumble = 0.5f;
    EXPECT_FLOAT_EQ(bodyRadius(p, st, 6.5f), 0.0f);
    EXPECT_NEAR(bodyRadius(p, st, 0.5f), bodyRadius(p, BodyStyle(), 0.5f), 1e-6f);
    st.crumble = 1.0f;
    EXPECT_NEAR(bodyRadius(p, st, 0.0f), 0.0f, 1e-6f);
}

TEST(SnakeBody, NothingForAnEmptyPath)
{
    MeshData m;
    m.vertices.resize(3);
    buildBody(SnakePath(), BodyStyle(), m);
    EXPECT_TRUE(m.vertices.empty());
    EXPECT_TRUE(m.indices.empty());
}

TEST(SnakeBody, IsATubeClosedAtTheTail)
{
    const snake::Board b = flatBoard();
    SnakePath p;
    p.setCells(b, straight(6), 0.5f, 5.0f, 3.0, 0.0f);
    MeshData m;
    buildBody(p, BodyStyle(), m);
    const size_t samples = static_cast<size_t>(std::ceil(5.0f / 0.08f)) + 1;
    EXPECT_EQ(m.vertices.size(), samples * 29 + 1);
    EXPECT_EQ(m.indices.size(), (samples - 1) * 28 * 6 + 28 * 3);
    for (uint32_t i : m.indices) ASSERT_LT(i, m.vertices.size());
    for (const Vertex& v : m.vertices) {
        ASSERT_TRUE(std::isfinite(v.position.x) && std::isfinite(v.position.y) && std::isfinite(v.position.z));
        EXPECT_NEAR(glm::length(v.normal), 1.0f, 1e-3f);
        EXPECT_LE(v.uv.x, 0.0f);          // -s: fixed to the body
        EXPECT_GE(v.uv.x, -5.0f - 1e-5f);
        EXPECT_GE(v.uv.y, 0.0f);
        EXPECT_LE(v.uv.y, 1.0f);
    }
    // The tip of the tail closes the tube.
    const glm::vec3 tip = m.vertices.back().normal;
    EXPECT_NEAR(tip.y, -1.0f, 1e-5f);
}

TEST(SnakeBody, LiesOnTheGroundAroundThePath)
{
    const snake::Board b = flatBoard();
    SnakePath p;
    p.setCells(b, straight(6), 0.5f, 5.0f, 3.0, 0.0f);
    BodyStyle st;
    MeshData m;
    buildBody(p, st, m);
    const float x = voxelCenter(b, Cell{ 5, 10, 0 }).x;
    float zMin = 1e9f, zMax = -1e9f;
    for (const Vertex& v : m.vertices) {
        zMin = std::min(zMin, v.position.z);
        zMax = std::max(zMax, v.position.z);
        EXPECT_LT(std::fabs(v.position.x - x), st.radius * 1.2f + st.wiggle);
    }
    EXPECT_NEAR(zMin, 0.005f, 0.01f);   // the belly touches the ground
    EXPECT_LT(zMax, 2.0f * st.radius);
}

TEST(SnakeBody, BulgesWhereAnAppleWasSwallowed)
{
    const snake::Board b = flatBoard();
    SnakePath p;
    p.setCells(b, straight(8), 0.5f, 7.0f, 0.0, 0.0f);
    BodyStyle plain;
    plain.wiggle = 0.0f;
    BodyStyle fed = plain;
    fed.bulges = { 3.0f };
    fed.bulgeSizes = { 1.0f };
    MeshData a, c;
    buildBody(p, plain, a);
    buildBody(p, fed, c);
    ASSERT_EQ(a.vertices.size(), c.vertices.size());
    const float x = voxelCenter(b, Cell{ 5, 10, 0 }).x;
    auto widthAt = [x](const MeshData& m, float s) {
        float w = 0.0f;
        for (const Vertex& v : m.vertices)
            if (std::fabs(-v.uv.x - s) < 0.01f) w = std::max(w, std::fabs(v.position.x - x));
        return w;
    };
    EXPECT_NEAR(widthAt(c, 3.04f) - widthAt(a, 3.04f), 0.11f, 0.02f);
    EXPECT_NEAR(widthAt(c, 6.0f), widthAt(a, 6.0f), 1e-3f);   // far from it: unchanged
}

TEST(SnakeBody, IsDeterministic)
{
    const snake::Board b = flatBoard();
    SnakePath p;
    p.setCells(b, straight(6), 0.3f, 5.0f, 8.0, 0.0f);
    BodyStyle st;
    st.time = 2.0f;
    st.shiver = 0.5f;
    MeshData a, c;
    buildBody(p, st, a);
    buildBody(p, st, c);
    ASSERT_EQ(a.vertices.size(), c.vertices.size());
    for (size_t i = 0; i < a.vertices.size(); ++i) EXPECT_EQ(a.vertices[i].position, c.vertices[i].position);
}
