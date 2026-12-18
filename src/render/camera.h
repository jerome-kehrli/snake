// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#pragma once

#include <algorithm>
#include <cmath>
#include <functional>

#include <glm/glm.hpp>

namespace render {

enum class CameraMode
{
    Classic,   // the original behaviour: orbits in auto-pilot, overview in manual
    Chase,     // follows the snake from behind
    Top,       // fixed, looking down on the board
    Portrait,  // close-up on the head (screenshots only, not in the cycle)
};

const char* cameraModeName(CameraMode m);

// Smoothly moving camera. Every mode only defines a target; the actual eye and
// look-at point follow it with critically damped motion.
class Camera
{
public:
    struct Input
    {
        float dt = 0.0f;
        bool manual = false;          // manual driving (Classic mode switches to overview)
        bool paused = false;
        glm::vec3 head{ 0.0f };       // snake head position
        glm::vec3 headForward{ 0.0f, 1.0f, 0.0f };   // on the ground
        glm::vec3 headUp{ 0.0f, 0.0f, 1.0f };        // out of the surface the head lies on
        glm::vec3 headMotion{ 0.0f, 1.0f, 0.0f };    // where the head goes (up or down on a wall)
        float portraitScale = 1.0f;                  // distance of the close-up
        // Height of the ground (levels, walls, rims) at a point: the chase
        // camera never goes into it.
        std::function<float(const glm::vec2&)> groundAt;
        float boardExtent = 9.0f;     // half size of the board
        glm::vec2 boardHalf{ 9.0f };  // half size of the board, walls included
        float wallHeight = 0.34f;
        float aspect = 16.0f / 9.0f;  // of the viewport
        float pace = 1.0f;            // snake speed relative to its starting speed
        // The wall the snake is on, or is about to go onto (up, down or
        // across): the way towards it (horizontal; zero if none), and in
        // how many seconds the head gets there (0: on it).
        glm::vec3 wallToward{ 0.0f };
        float wallIn = 0.0f;
    };

    void update(const Input& in);
    void snap() { snapNext_ = true; }
    // At the start of a game: a sweeping flight round the board, ending
    // where the camera of the mode would be. Any key cuts it short.
    void startFlyover(float seconds) { flyT_ = 0.0f; flyDuration_ = seconds; }
    void endFlyover() { flyT_ = flyDuration_; }
    bool flying() const { return flyT_ < flyDuration_; }

    void cycleMode();
    CameraMode mode() const { return mode_; }
    void setMode(CameraMode m) { mode_ = m; }

    void toggleRotation() { rotate_ = !rotate_; }
    bool rotating() const { return rotate_; }

    void zoom(float steps);
    void shake(float amount) { shake_ = glm::max(shake_, amount); }

    glm::mat4 view() const;
    glm::mat4 projection(float aspect) const;
    glm::vec3 position() const { return eye_ + shakeOffset_; }
    glm::vec3 target() const { return target_; }
    float fovY() const;   // radians

private:
    CameraMode mode_ = CameraMode::Classic;
    bool rotate_ = true;
    float angle_ = 270.0f;    // degrees, the original started the orbit facing +y
    // Where the classic camera actually is on its circle, and how far it has
    // moved to the manual overview (0 circling, 1 overview from the south).
    float classicAngle_ = 270.0f;
    float manualMix_ = 0.0f;
    bool wasManual_ = false;
    float zoom_ = 1.0f;
    float shake_ = 0.0f;
    float time_ = 0.0f;
    bool snapNext_ = true;

    // The board views are not hand tuned: the distance to the board, and the
    // point the camera looks at, are computed so that the whole board fits in
    // the viewport with the same margin at the top and at the bottom.
    struct Framing { float distance; float shift; };
    Framing frame(const glm::vec3& toEye, const Input& in, float distance) const;
    float fitDistance(const glm::vec3& toEye, const Input& in) const;
    float orbitDistance(const Input& in);

    float orbitAspect_ = -1.0f;
    glm::vec2 orbitHalf_{ 0.0f };
    float orbitWall_ = 0.0f;
    // Chase: the direction the camera looks along, turning slowly behind
    // the snake (radians), and whether it has been set yet.
    float flyT_ = 1.0f;
    float flyDuration_ = 0.0f;
    float chaseAngle_ = 0.0f;
    bool chaseSet_ = false;
    bool flipping_ = false;
    float flipHold_ = 0.0f;           // seconds before it may change sides again
    float wallAngle_ = 0.0f;          // facing the wall the snake is on (or was on)
    float wallHold_ = 0.0f;           // seconds it keeps facing it after the snake left it
    float wallTurn_ = 0.0f;           // eases the turn towards a wall in
public:
    // Starts turning to a wall this many seconds before the head gets
    // there: earlier for a faster snake, so that it can turn slower still.
    static float wallLead(float pace) { return 4.0f * std::sqrt(std::clamp(pace, 1.0f, 3.0f)); }
private:
    glm::vec2 heading_{ 0.0f };       // the snake's way, averaged over its last turns
    float headingAngle_ = 0.0f;
    glm::vec3 follow_{ 0.0f };        // the point it follows, lagging the head
    float lift_ = 0.0f;               // extra height to see over the levels
    float wallAim_ = 0.0f;            // 0 aims ahead of the head .. 1 at the head (on a wall)
    float pull_ = 1.0f;               // 1 full distance .. less: closer, looking down into a pit
    float orbitDistance_ = 30.0f;

    glm::vec3 eye_{ 0.0f, -14.0f, 16.0f };
    glm::vec3 target_{ 0.0f };
    glm::vec3 shakeOffset_{ 0.0f };
};

} // namespace render
