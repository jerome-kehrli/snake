// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/render/camera.h (the camera modes, framing of the board, chase, fly-over, zoom).

#include <gtest/gtest.h>

#include <cmath>

#include "render/camera.h"

using namespace render;

namespace {

constexpr float kDt = 1.0f / 30.0f;
constexpr float kPi = 3.14159265f;

Camera::Input board(float aspect = 16.0f / 9.0f)
{
    Camera::Input in;
    in.dt = kDt;
    in.boardExtent = 9.0f;
    in.boardHalf = glm::vec2(9.34f);
    in.wallHeight = 0.34f;
    in.aspect = aspect;
    in.head = glm::vec3(0.0f, 0.0f, 0.22f);
    return in;
}

// Where the corners of the board (walls included) land on the screen.
struct Screen { float xMax, yMin, yMax; };

Screen project(const Camera& cam, const Camera::Input& in)
{
    const glm::mat4 vp = cam.projection(in.aspect) * cam.view();
    Screen s{ 0.0f, 1e9f, -1e9f };
    for (int i = 0; i < 8; ++i) {
        const glm::vec4 p((i & 1) ? in.boardHalf.x : -in.boardHalf.x, (i & 2) ? in.boardHalf.y : -in.boardHalf.y,
                          (i & 4) ? in.wallHeight : 0.0f, 1.0f);
        const glm::vec4 c = vp * p;
        EXPECT_GT(c.w, 0.0f);   // in front of the camera
        s.xMax = std::max(s.xMax, std::fabs(c.x / c.w));
        s.yMin = std::min(s.yMin, c.y / c.w);
        s.yMax = std::max(s.yMax, c.y / c.w);
    }
    return s;
}

// The whole board is in the picture, with the margins of the camera.
void expectBoardFits(const Camera& cam, const Camera::Input& in, bool tight)
{
    const Screen s = project(cam, in);
    EXPECT_LE(s.xMax, 0.94f + 0.01f);
    EXPECT_LE(s.yMax, 0.88f + 0.01f);
    EXPECT_GE(s.yMin, -0.88f - 0.01f);
    if (tight) {
        // As big as it can: one of the margins is reached, and it is centred.
        EXPECT_TRUE(s.xMax > 0.92f || s.yMax > 0.86f) << s.xMax << " " << s.yMax;
        EXPECT_NEAR(s.yMin + s.yMax, 0.0f, 0.02f);
    }
}

float horizontalAngle(const glm::vec3& v) { return std::atan2(v.y, v.x); }

float wrapAngle(float a)
{
    while (a > kPi) a -= 2.0f * kPi;
    while (a < -kPi) a += 2.0f * kPi;
    return a;
}

void expectNear(const glm::vec3& a, const glm::vec3& b, float eps)
{
    EXPECT_NEAR(a.x, b.x, eps);
    EXPECT_NEAR(a.y, b.y, eps);
    EXPECT_NEAR(a.z, b.z, eps);
}

} // namespace

// --- modes ------------------------------------------------------------------

TEST(Camera, ModeNames)
{
    EXPECT_STREQ(cameraModeName(CameraMode::Classic), "Classic");
    EXPECT_STREQ(cameraModeName(CameraMode::Chase), "Chase");
    EXPECT_STREQ(cameraModeName(CameraMode::Top), "Top");
    EXPECT_STREQ(cameraModeName(CameraMode::Portrait), "Portrait");
}

TEST(Camera, CycleGoesClassicChaseTopAndSkipsPortrait)
{
    Camera c;
    EXPECT_EQ(c.mode(), CameraMode::Classic);
    c.cycleMode();
    EXPECT_EQ(c.mode(), CameraMode::Chase);
    c.cycleMode();
    EXPECT_EQ(c.mode(), CameraMode::Top);
    c.cycleMode();
    EXPECT_EQ(c.mode(), CameraMode::Classic);
    c.setMode(CameraMode::Portrait);
    c.cycleMode();
    EXPECT_EQ(c.mode(), CameraMode::Classic);
}

TEST(Camera, ProjectionHasTheFieldOfView)
{
    const Camera c;
    EXPECT_FLOAT_EQ(c.fovY(), glm::radians(42.0f));
    const glm::mat4 p = c.projection(2.0f);
    EXPECT_NEAR(p[1][1], 1.0f / std::tan(glm::radians(21.0f)), 1e-5f);
    EXPECT_NEAR(p[0][0] * 2.0f, p[1][1], 1e-5f);
}

TEST(Camera, ViewLooksFromThePositionAtTheTarget)
{
    Camera c;
    c.setMode(CameraMode::Top);
    c.update(board());
    const glm::vec4 eyeInView = c.view() * glm::vec4(c.position(), 1.0f);
    expectNear(glm::vec3(eyeInView), glm::vec3(0.0f), 1e-3f);
    const glm::vec4 t = c.view() * glm::vec4(c.target(), 1.0f);
    EXPECT_NEAR(t.x, 0.0f, 1e-3f);
    EXPECT_NEAR(t.y, 0.0f, 1e-3f);
    EXPECT_LT(t.z, 0.0f);   // in front (-z in view space)
}

// --- board views ------------------------------------------------------------

TEST(CameraTop, LooksDownOnTheWholeBoard)
{
    Camera c;
    c.setMode(CameraMode::Top);
    const Camera::Input in = board();
    c.update(in);
    expectBoardFits(c, in, true);
    const glm::vec3 look = glm::normalize(c.target() - c.position());
    EXPECT_LT(look.z, -0.9f);
    EXPECT_LT(c.position().y, c.target().y);   // a little from the south
}

TEST(CameraTop, FitsWhateverTheAspectOfTheWindow)
{
    for (float aspect : { 0.6f, 1.0f, 4.0f / 3.0f, 21.0f / 9.0f }) {
        Camera c;
        c.setMode(CameraMode::Top);
        const Camera::Input in = board(aspect);
        c.update(in);
        expectBoardFits(c, in, true);
    }
}

TEST(CameraTop, FitsBoardsOfAnySize)
{
    for (float half : { 5.0f, 9.0f, 15.0f }) {
        Camera c;
        c.setMode(CameraMode::Top);
        Camera::Input in = board();
        in.boardExtent = half;
        in.boardHalf = glm::vec2(half + 0.34f, 0.7f * half);
        c.update(in);
        expectBoardFits(c, in, true);
    }
}

TEST(CameraClassic, OrbitsTheBoardKeepingItInView)
{
    Camera c;
    const Camera::Input in = board();
    c.update(in);   // (snaps, the first time)
    expectBoardFits(c, in, false);
    float last = horizontalAngle(c.position());
    float turned = 0.0f;
    for (int i = 0; i < 30 * 30; ++i) {
        c.update(in);
        expectBoardFits(c, in, false);
        const float a = horizontalAngle(c.position());
        const float d = wrapAngle(a - last);
        EXPECT_GE(d, -1e-4f);   // always the same way round
        turned += d;
        last = a;
    }
    EXPECT_NEAR(glm::degrees(turned), 6.0f * 30.0f, 3.0f);   // 6 degrees per second
}

TEST(CameraClassic, StopsTurningWhenPausedOrWithoutRotation)
{
    Camera c;
    Camera::Input in = board();
    c.update(in);
    for (int i = 0; i < 60; ++i) c.update(in);
    in.paused = true;
    glm::vec3 p = c.position();
    for (int i = 0; i < 300; ++i) c.update(in);
    // (it settles where it was going: it lagged a little behind)
    EXPECT_LT(glm::length(c.position() - p), 1.5f);
    p = c.position();
    for (int i = 0; i < 300; ++i) c.update(in);
    EXPECT_LT(glm::length(c.position() - p), 1e-3f);

    in.paused = false;
    c.toggleRotation();
    EXPECT_FALSE(c.rotating());
    for (int i = 0; i < 300; ++i) c.update(in);
    p = c.position();
    for (int i = 0; i < 300; ++i) c.update(in);
    EXPECT_LT(glm::length(c.position() - p), 1e-3f);
    c.toggleRotation();
    EXPECT_TRUE(c.rotating());
}

TEST(CameraClassic, ManualPlayGlidesRoundToTheSouthViewNeverAcross)
{
    Camera c;
    Camera::Input in = board();
    c.update(in);
    // Circle for 25 s: 150 degrees round, now in the north east.
    for (int i = 0; i < 30 * 25; ++i) c.update(in);
    ASSERT_GT(c.position().y, 5.0f);

    in.manual = true;
    float last = horizontalAngle(c.position());
    float sign = 0.0f;
    float minRadius = 1e9f;
    for (int i = 0; i < 30 * 15; ++i) {
        c.update(in);
        const glm::vec3 p = c.position();
        minRadius = std::min(minRadius, glm::length(glm::vec2(p)));
        const float d = wrapAngle(horizontalAngle(p) - last);
        EXPECT_LT(std::fabs(d), glm::radians(5.0f));   // glides, no jump
        if (std::fabs(d) > 1e-4f) {
            if (sign == 0.0f) sign = d > 0.0f ? 1.0f : -1.0f;
            EXPECT_GT(d * sign, -1e-4f);   // always the same way round
        }
        last = horizontalAngle(p);
    }
    // Round the circle, far from the middle of the board all the way.
    EXPECT_GT(minRadius, 10.0f);
    // Now the overview from the south.
    EXPECT_NEAR(c.position().x, 0.0f, 0.3f);
    EXPECT_LT(c.position().y, -5.0f);
    expectBoardFits(c, in, true);
}

TEST(CameraClassic, BackToTheAutopilotItCirclesOnFromWhereItIs)
{
    Camera c;
    Camera::Input in = board();
    in.manual = true;
    c.update(in);
    for (int i = 0; i < 30 * 10; ++i) c.update(in);
    const glm::vec3 south = c.position();
    in.manual = false;
    c.update(in);
    // No jump: it goes on from the south.
    EXPECT_LT(glm::length(c.position() - south), 0.5f);
}

// --- chase ------------------------------------------------------------------

TEST(CameraChase, StartsBehindTheHeadAtItsDistance)
{
    Camera c;
    c.setMode(CameraMode::Chase);
    Camera::Input in = board();
    in.head = glm::vec3(2.0f, 3.0f, 0.22f);
    in.headForward = glm::vec3(0.0f, 1.0f, 0.0f);
    c.update(in);
    expectNear(c.position(), in.head + glm::vec3(0.0f, -14.0f, 8.75f), 1e-4f);
    expectNear(c.target(), in.head + glm::vec3(0.0f, 10.5f, 0.0f), 1e-4f);   // looking well ahead of the head
}

// Tilted up enough that the top of the view shows a strip of sky over the
// horizon (the clouds, the town's glow, the birds).
TEST(CameraChase, TheTopOfTheViewIsAboveTheHorizon)
{
    Camera c;
    c.setMode(CameraMode::Chase);
    Camera::Input in = board();
    in.head = glm::vec3(0.0f, 0.0f, 0.22f);
    in.headForward = glm::vec3(0.0f, 1.0f, 0.0f);
    c.update(in);
    const glm::vec3 look = glm::normalize(c.target() - c.position());
    const float pitch = std::asin(look.z);            // below the horizon: negative
    const float topEdge = pitch + c.fovY() * 0.5f;
    EXPECT_GT(topEdge, glm::radians(1.0f));
    // ... but the snake stays well inside the picture.
    const glm::vec3 toHead = glm::normalize(in.head - c.position());
    EXPECT_GT(std::asin(toHead.z), pitch - c.fovY() * 0.5f + glm::radians(5.0f));
}

TEST(CameraChase, FollowsBehindAndKeepsItsDistance)
{
    Camera c;
    c.setMode(CameraMode::Chase);
    Camera::Input in = board();
    in.headForward = glm::vec3(0.0f, 1.0f, 0.0f);
    for (int i = 0; i < 30 * 10; ++i) {
        in.head.y += 3.0f * kDt;
        c.update(in);
        const glm::vec3 toHead = in.head - c.position();
        EXPECT_GT(toHead.y, 6.0f);                         // behind
        EXPECT_LT(glm::length(glm::vec2(toHead)), 18.5f);  // not left behind
        EXPECT_NEAR(toHead.x, 0.0f, 1e-3f);
        EXPECT_GT(c.position().z, in.head.z + 5.0f);       // above
    }
}

TEST(CameraChase, TurnsSlowlyAfterTheSnake)
{
    Camera c;
    c.setMode(CameraMode::Chase);
    Camera::Input in = board();
    in.headForward = glm::vec3(0.0f, 1.0f, 0.0f);
    c.update(in);
    in.headForward = glm::vec3(1.0f, 0.0f, 0.0f);   // the snake turns right
    for (int i = 0; i < 15; ++i) c.update(in);
    // After half a second: still mostly behind the old direction.
    const glm::vec3 d = in.head - c.position();
    EXPECT_GT(d.y, 8.0f);
    EXPECT_LT(glm::degrees(std::atan2(d.x, d.y)), 20.0f);
    for (int i = 0; i < 30 * 20; ++i) c.update(in);
    // Later: behind the new one.
    const glm::vec3 e = in.head - c.position();
    EXPECT_NEAR(e.x, 14.0f, 0.2f);
    EXPECT_NEAR(e.y, 0.0f, 0.2f);
}

// A fast snake zigzags: the camera follows its average way and swings much
// less than for a slow one; it still ends up behind a lasting turn.
namespace {
float zigzagSwing(float pace)
{
    Camera c;
    c.setMode(CameraMode::Chase);
    Camera::Input in = board();
    in.pace = pace;
    in.headForward = glm::vec3(0.0f, 1.0f, 0.0f);
    c.update(in);
    float lo = 1e9f, hi = -1e9f;
    for (int i = 0; i < 30 * 60; ++i) {
        // Right, up, right, up...: a turn every 1.5 s.
        in.headForward = (i / 45) % 2 ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
        c.update(in);
        if (i > 30 * 54) {   // once settled
            const glm::vec3 d = in.head - c.position();
            const float a = std::atan2(d.x, d.y);
            lo = std::min(lo, a);
            hi = std::max(hi, a);
        }
    }
    return glm::degrees(hi - lo);
}
}

TEST(CameraChase, SwingsLessWhenTheSnakeIsFast)
{
    const float slow = zigzagSwing(1.0f), fast = zigzagSwing(2.8f);
    EXPECT_GT(slow, 4.0f);   // the slow one does swing
    EXPECT_LT(fast, slow * 0.5f);
    EXPECT_LT(fast, 5.0f);
}

TEST(CameraChase, AFastSnakeStillGetsTheCameraBehindIt)
{
    Camera c;
    c.setMode(CameraMode::Chase);
    Camera::Input in = board();
    in.pace = 2.8f;
    in.headForward = glm::vec3(0.0f, 1.0f, 0.0f);
    c.update(in);
    in.headForward = glm::vec3(1.0f, 0.0f, 0.0f);
    for (int i = 0; i < 30 * 40; ++i) c.update(in);
    const glm::vec3 e = in.head - c.position();
    EXPECT_NEAR(e.x, 14.0f, 0.3f);
    EXPECT_NEAR(e.y, 0.0f, 0.3f);
}

// Going down a wall ahead: the camera goes round to face the wall before
// the head gets there, holds on a while after it left, then comes back
// behind.
TEST(CameraChase, FacesAWallTheSnakeIsAboutToGoDown)
{
    Camera c;
    c.setMode(CameraMode::Chase);
    Camera::Input in = board();
    in.headForward = glm::vec3(0.0f, 1.0f, 0.0f);
    c.update(in);
    // The wall is coming, on the far side of the edge: facing it means
    // looking back, from beyond the edge (camera north of the head).
    in.wallToward = glm::vec3(0.0f, -1.0f, 0.0f);
    const float lead = Camera::wallLead(in.pace);
    for (int i = 0; i < static_cast<int>(lead / kDt); ++i) {
        in.wallIn = lead - static_cast<float>(i) * kDt;
        c.update(in);
    }
    in.wallIn = 0.0f;   // now on it
    for (int i = 0; i < 30; ++i) c.update(in);
    EXPECT_GT(c.position().y, in.head.y + 8.0f);
    EXPECT_NEAR(c.position().x, in.head.x, 3.0f);   // within about 15 degrees
    // Off the wall: still facing it for a moment...
    in.wallToward = glm::vec3(0.0f);
    for (int i = 0; i < 30; ++i) c.update(in);
    EXPECT_GT(c.position().y, in.head.y + 8.0f);
    // ... then back behind the snake.
    for (int i = 0; i < 30 * 30; ++i) c.update(in);
    EXPECT_LT(c.position().y, in.head.y - 8.0f);
}

// Going round to a wall: never fast, and slower for a fast snake.
namespace {
float fastestWallTurn(float pace)
{
    Camera c;
    c.setMode(CameraMode::Chase);
    Camera::Input in = board();
    in.pace = pace;
    in.headForward = glm::vec3(0.0f, 1.0f, 0.0f);
    c.update(in);
    in.wallToward = glm::vec3(0.0f, -1.0f, 0.0f);
    in.wallIn = 1.0f;
    float last = std::atan2(c.position().x - in.head.x, in.head.y - c.position().y), fastest = 0.0f;
    for (int i = 0; i < 30 * 15; ++i) {
        c.update(in);
        const float a = std::atan2(c.position().x - in.head.x, in.head.y - c.position().y);
        float d = a - last;
        while (d > 3.14159265f) d -= 6.2831853f;
        while (d < -3.14159265f) d += 6.2831853f;
        fastest = std::max(fastest, std::fabs(d) / kDt);
        last = a;
    }
    return glm::degrees(fastest);
}
}

TEST(CameraChase, TurnsToAWallGentlyAndSlowerWhenFast)
{
    const float slow = fastestWallTurn(1.0f), fast = fastestWallTurn(2.8f);
    EXPECT_GT(slow, 20.0f);   // it does turn
    EXPECT_LE(slow, 52.0f);
    EXPECT_LT(fast, slow * 0.7f);
}

// Climbing a wall straight ahead: facing it is being behind the snake,
// nothing moves.
TEST(CameraChase, StaysBehindASnakeClimbingAWall)
{
    Camera c;
    c.setMode(CameraMode::Chase);
    Camera::Input in = board();
    in.headForward = glm::vec3(0.0f, 1.0f, 0.0f);
    c.update(in);
    const glm::vec3 before = c.position();
    in.wallToward = glm::vec3(0.0f, 1.0f, 0.0f);
    in.wallIn = 1.0f;
    for (int i = 0; i < 60; ++i) c.update(in);
    EXPECT_NEAR(c.position().x, before.x, 1e-3f);
    EXPECT_NEAR(c.position().y, before.y, 1e-3f);
}

// A wall still far ahead does not move the camera yet.
TEST(CameraChase, IgnoresAWallStillFarAhead)
{
    Camera c;
    c.setMode(CameraMode::Chase);
    Camera::Input in = board();
    in.headForward = glm::vec3(0.0f, 1.0f, 0.0f);
    c.update(in);
    const glm::vec3 before = c.position();
    in.wallToward = glm::vec3(1.0f, 0.0f, 0.0f);
    in.wallIn = Camera::wallLead(in.pace) + 1.0f;
    for (int i = 0; i < 60; ++i) c.update(in);
    EXPECT_NEAR(c.position().x, before.x, 1e-3f);
}

TEST(CameraChase, NeverGoesUnderTheGround)
{
    // Rolling hills of rock, up to 6 high, and the snake crawling over them.
    auto ground = [](const glm::vec2& p) {
        return std::max(0.0f, 3.0f + 3.0f * std::sin(p.x * 0.4f) * std::cos(p.y * 0.3f));
    };
    Camera c;
    c.setMode(CameraMode::Chase);
    Camera::Input in = board();
    in.groundAt = ground;
    float a = 0.0f;
    for (int i = 0; i < 30 * 40; ++i) {
        a += 0.25f * kDt;   // a wide circle
        const glm::vec2 h(std::cos(a) * 8.0f, std::sin(a) * 8.0f);
        in.head = glm::vec3(h, ground(h) + 0.22f);
        in.headForward = glm::vec3(-std::sin(a), std::cos(a), 0.0f);
        in.headMotion = in.headForward;
        c.update(in);
        const glm::vec3 p = c.position();
        ASSERT_GE(p.z, ground(glm::vec2(p)) + 0.5f - 1e-3f) << "frame " << i;
    }
}

TEST(CameraChase, RisesToSeeTheHeadOverAHighLevel)
{
    // A high level (5) behind the snake, which is down on the ground.
    auto ground = [](const glm::vec2& p) { return p.y < -3.0f ? 5.0f : 0.0f; };
    Camera c;
    c.setMode(CameraMode::Chase);
    Camera::Input in = board();
    in.groundAt = ground;
    in.head = glm::vec3(0.0f, 0.0f, 0.22f);
    in.headForward = glm::vec3(0.0f, 1.0f, 0.0f);
    for (int i = 0; i < 30 * 10; ++i) c.update(in);
    const glm::vec3 p = c.position();
    EXPECT_GE(p.z, ground(glm::vec2(p)) + 0.5f);
    // The head can be seen: no ground between the camera and the head.
    for (int k = 1; k < 20; ++k) {
        const glm::vec3 q = glm::mix(p, in.head, static_cast<float>(k) / 20.0f);
        EXPECT_GE(q.z, ground(glm::vec2(q)) - 0.05f) << k;
    }
}

TEST(CameraChase, ZoomBringsItCloser)
{
    Camera far, near;
    far.setMode(CameraMode::Chase);
    near.setMode(CameraMode::Chase);
    near.zoom(3.0f);
    const Camera::Input in = board();
    far.update(in);
    near.update(in);
    const float df = glm::length(far.position() - in.head);
    const float dn = glm::length(near.position() - in.head);
    EXPECT_NEAR(dn / df, std::pow(0.9f, 3.0f), 1e-3f);
}

// --- portrait ---------------------------------------------------------------

TEST(CameraPortrait, CloseUpInFrontOfTheHead)
{
    Camera c;
    c.setMode(CameraMode::Portrait);
    Camera::Input in = board();
    in.head = glm::vec3(1.0f, 2.0f, 0.3f);
    in.headForward = glm::vec3(0.0f, 1.0f, 0.0f);
    c.update(in);
    const glm::vec3 d = c.position() - in.head;
    EXPECT_GT(d.y, 1.0f);                 // in front
    EXPECT_LT(glm::length(d), 2.0f);      // close
    EXPECT_GT(d.z, 0.3f);                 // a little above
    EXPECT_LT(glm::length(c.target() - in.head), 0.1f);
    // Twice as far with a portrait scale of 2.
    Camera c2;
    c2.setMode(CameraMode::Portrait);
    in.portraitScale = 2.0f;
    c2.update(in);
    EXPECT_NEAR(glm::length(c2.position() - in.head), 2.0f * glm::length(d), 1e-4f);
}

TEST(CameraPortrait, OnAWallItLooksFromOutsideTheWall)
{
    Camera c;
    c.setMode(CameraMode::Portrait);
    Camera::Input in = board();
    in.head = glm::vec3(1.0f, 2.0f, 1.5f);
    in.headUp = glm::vec3(-1.0f, 0.0f, 0.0f);   // on a wall facing -x
    in.headMotion = glm::vec3(0.0f, 0.0f, 1.0f);
    c.update(in);
    EXPECT_LT(c.position().x, in.head.x - 1.0f);
    EXPECT_LT(glm::length(c.position() - in.head), 2.5f);
}

// --- fly-over, snap, zoom, shake --------------------------------------------

TEST(CameraFlyover, StartsHighAboveAndEndsWhereTheModeLooksFrom)
{
    const Camera::Input in = board();
    Camera ref;
    ref.setMode(CameraMode::Top);
    ref.update(in);

    Camera c;
    c.setMode(CameraMode::Top);
    EXPECT_FALSE(c.flying());
    c.startFlyover(4.0f);
    EXPECT_TRUE(c.flying());
    c.update(in);
    EXPECT_GT(c.position().z, in.boardExtent * 1.6f);
    EXPECT_GT(glm::length(glm::vec2(c.position())), in.boardExtent * 2.0f);
    // Round the board (about 3.6 radians), smoothly.
    glm::vec3 last = c.position();
    float swept = 0.0f;
    int steps = 1;
    while (c.flying() && steps < 1000) {
        c.update(in);
        ++steps;
        EXPECT_LT(glm::length(c.position() - last), 2.0f);
        swept += wrapAngle(horizontalAngle(c.position()) - horizontalAngle(last));
        last = c.position();
    }
    EXPECT_NEAR(std::fabs(swept), 3.6f, 0.4f);
    EXPECT_NEAR(static_cast<float>(steps) * kDt, 4.0f, 2.0f * kDt);
    expectNear(c.position(), ref.position(), 1e-3f);
    expectNear(c.target(), ref.target(), 1e-3f);
}

TEST(CameraFlyover, AnyKeyCutsItShort)
{
    Camera c;
    c.startFlyover(5.0f);
    c.update(board());
    EXPECT_TRUE(c.flying());
    c.endFlyover();
    EXPECT_FALSE(c.flying());
}

TEST(CameraSnap, JumpsStraightToTheView)
{
    const Camera::Input in = board();
    Camera ref;
    ref.setMode(CameraMode::Top);
    ref.update(in);

    Camera c;   // classic, settled
    c.update(in);
    c.setMode(CameraMode::Top);
    c.update(in);
    EXPECT_GT(glm::length(c.position() - ref.position()), 1.0f);   // on its way, smoothly
    c.snap();
    c.update(in);
    expectNear(c.position(), ref.position(), 1e-4f);
    expectNear(c.target(), ref.target(), 1e-4f);
}

TEST(CameraZoom, ScalesTheDistanceAndIsClamped)
{
    const Camera::Input in = board();
    auto distance = [&](float steps) {
        Camera c;
        c.setMode(CameraMode::Top);
        c.zoom(steps);
        c.update(in);
        return glm::length(c.position() - c.target());
    };
    const float d0 = distance(0.0f);
    EXPECT_NEAR(distance(1.0f) / d0, 0.9f, 1e-3f);
    EXPECT_NEAR(distance(-1.0f) / d0, 1.0f / 0.9f, 1e-3f);
    EXPECT_NEAR(distance(100.0f) / d0, 0.45f, 1e-3f);
    EXPECT_NEAR(distance(-100.0f) / d0, 2.0f, 1e-3f);
}

TEST(CameraShake, ShakesThenSettles)
{
    const Camera::Input in = board();
    Camera still, shaken;
    still.setMode(CameraMode::Top);
    shaken.setMode(CameraMode::Top);
    still.update(in);
    shaken.update(in);
    shaken.shake(1.0f);
    float most = 0.0f;
    for (int i = 0; i < 10; ++i) {
        still.update(in);
        shaken.update(in);
        most = std::max(most, glm::length(shaken.position() - still.position()));
    }
    EXPECT_GT(most, 0.05f);
    EXPECT_LT(most, 0.35f * std::sqrt(3.0f));
    for (int i = 0; i < 30; ++i) {
        still.update(in);
        shaken.update(in);
    }
    expectNear(shaken.position(), still.position(), 1e-5f);
}
