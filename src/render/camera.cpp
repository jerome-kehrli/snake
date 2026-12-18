// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#include "render/camera.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

namespace render {

const char* cameraModeName(CameraMode m)
{
    switch (m) {
    case CameraMode::Classic: return "Classic";
    case CameraMode::Chase:   return "Chase";
    case CameraMode::Portrait: return "Portrait";
    default:                  return "Top";
    }
}

void Camera::cycleMode()
{
    mode_ = mode_ == CameraMode::Classic ? CameraMode::Chase
          : mode_ == CameraMode::Chase   ? CameraMode::Top
                                         : CameraMode::Classic;
}

void Camera::zoom(float steps)
{
    zoom_ = glm::clamp(zoom_ * std::pow(0.9f, steps), 0.45f, 2.0f);
}

namespace {

float smoothstep(float e0, float e1, float x)
{
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

constexpr float kFovY = 42.0f;      // degrees
constexpr float kMarginY = 0.88f;   // part of the viewport height used by the board
constexpr float kMarginX = 0.94f;

// Directions from the board towards the camera, for each board view.
glm::vec3 orbitDirection(float angleDeg)
{
    const float a = glm::radians(angleDeg);
    return glm::normalize(glm::vec3(std::cos(a) * 1.9f, std::sin(a) * 1.9f, 2.0f));
}
const glm::vec3 kOverviewDirection = glm::normalize(glm::vec3(0.0f, -0.95f, 2.4f));
const glm::vec3 kTopDirection = glm::normalize(glm::vec3(0.0f, -0.3f, 3.05f));

glm::vec3 horizontal(const glm::vec3& toEye)
{
    glm::vec2 h(toEye.x, toEye.y);
    const float l = glm::length(h);
    return l > 1e-4f ? glm::vec3(h / l, 0.0f) : glm::vec3(0.0f, -1.0f, 0.0f);
}

// Vertical and horizontal extents, in normalized device coordinates, of the
// board seen from `eye` looking at `target`.
void extents(const glm::vec3& eye, const glm::vec3& target, const glm::vec2& half, float wallH, float aspect,
             float* yMin, float* yMax, float* xMax)
{
    const glm::mat4 vp = glm::perspective(glm::radians(kFovY), aspect, 0.1f, 500.0f)
                       * glm::lookAt(eye, target, glm::vec3(0.0f, 0.0f, 1.0f));
    *yMin = 1e9f;
    *yMax = -1e9f;
    *xMax = 0.0f;
    for (int i = 0; i < 8; ++i) {
        const glm::vec4 p((i & 1) ? half.x : -half.x, (i & 2) ? half.y : -half.y, (i & 4) ? wallH : 0.0f, 1.0f);
        const glm::vec4 c = vp * p;
        const float w = std::max(c.w, 1e-4f);
        *yMin = std::min(*yMin, c.y / w);
        *yMax = std::max(*yMax, c.y / w);
        *xMax = std::max(*xMax, std::fabs(c.x / w));
    }
}

} // namespace

Camera::Framing Camera::frame(const glm::vec3& toEye, const Input& in, float distance) const
{
    // Moving the look-at point towards the camera moves the board up on the
    // screen: find the shift that centres it vertically.
    const glm::vec3 h = horizontal(toEye);
    float lo = -2.0f * in.boardExtent;
    float hi = 2.0f * in.boardExtent;
    for (int i = 0; i < 28; ++i) {
        const float s = 0.5f * (lo + hi);
        const glm::vec3 target = h * s;
        float y0, y1, x;
        extents(target + toEye * distance, target, in.boardHalf, in.wallHeight, in.aspect, &y0, &y1, &x);
        if (y0 + y1 < 0.0f) lo = s;
        else hi = s;
    }
    return Framing{ distance, 0.5f * (lo + hi) };
}

float Camera::fitDistance(const glm::vec3& toEye, const Input& in) const
{
    float lo = 1.0f;
    float hi = 40.0f * in.boardExtent;
    for (int i = 0; i < 26; ++i) {
        const float d = 0.5f * (lo + hi);
        const Framing f = frame(toEye, in, d);
        const glm::vec3 target = horizontal(toEye) * f.shift;
        float y0, y1, x;
        extents(target + toEye * d, target, in.boardHalf, in.wallHeight, in.aspect, &y0, &y1, &x);
        if (std::max(-y0, y1) <= kMarginY && x <= kMarginX) hi = d;
        else lo = d;
    }
    return hi;
}

float Camera::orbitDistance(const Input& in)
{
    // One distance for the whole orbit (the board would otherwise seem to
    // breathe while the camera turns), the largest one needed.
    if (std::fabs(orbitAspect_ - in.aspect) > 1e-3f || orbitHalf_ != in.boardHalf || orbitWall_ != in.wallHeight) {
        orbitAspect_ = in.aspect;
        orbitHalf_ = in.boardHalf;
        orbitWall_ = in.wallHeight;
        orbitDistance_ = 0.0f;
        for (int a = 0; a < 360; a += 5) orbitDistance_ = std::max(orbitDistance_, fitDistance(orbitDirection(static_cast<float>(a)), in));
    }
    return orbitDistance_;
}

float Camera::fovY() const { return glm::radians(kFovY); }

void Camera::update(const Input& in)
{
    time_ += in.dt;

    glm::vec3 wantedEye;
    glm::vec3 wantedTarget;
    float stiffness = 2.5f;

    auto boardView = [&](const glm::vec3& toEye, float distance) {
        const Framing f = frame(toEye, in, distance * zoom_);
        wantedTarget = horizontal(toEye) * f.shift;
        wantedEye = wantedTarget + toEye * f.distance;
    };

    switch (mode_) {
    case CameraMode::Classic:
    {
        // Manual play looks from the south, like the original manual mode;
        // the auto-pilot circles the board. Going from one to the other, the
        // camera glides round the circle over a few seconds, never across.
        if (!in.manual) {
            if (wasManual_) angle_ = classicAngle_;   // circle on from where it is
            if (rotate_ && !in.paused) angle_ += in.dt * 6.0f;  // degrees per second
            if (angle_ >= 360.0f) angle_ -= 360.0f;
            if (angle_ < 0.0f) angle_ += 360.0f;
        }
        wasManual_ = in.manual;
        const float goal = in.manual ? 270.0f : angle_;
        const float wantMix = in.manual ? 1.0f : 0.0f;
        if (snapNext_ || flying()) {
            classicAngle_ = goal;
            manualMix_ = wantMix;
        } else if (in.manual) {
            float d = std::fmod(goal - classicAngle_ + 540.0f, 360.0f) - 180.0f;
            classicAngle_ += d * (1.0f - std::exp(-in.dt * 1.3f));
            manualMix_ += (wantMix - manualMix_) * (1.0f - std::exp(-in.dt * 1.3f));
        } else {
            classicAngle_ = angle_;
            manualMix_ += (wantMix - manualMix_) * (1.0f - std::exp(-in.dt * 1.3f));
        }
        const float a = glm::radians(classicAngle_);
        const float out = glm::mix(1.9f, 0.95f, manualMix_), up = glm::mix(2.0f, 2.4f, manualMix_);
        const glm::vec3 dir = glm::normalize(glm::vec3(std::cos(a) * out, std::sin(a) * out, up));
        boardView(dir, glm::mix(orbitDistance(in), fitDistance(kOverviewDirection, in), manualMix_));
        break;
    }
    case CameraMode::Chase: {
        // The camera turns slowly after the snake: a turn of the snake takes
        // it several seconds. It keeps its distance: the place it looks from
        // is set relative to a point that follows the head smoothly, so the
        // snake never runs into it.
        const float back = 14.0f * zoom_, up = 8.75f * zoom_;
        // A fast snake turns often: the camera then follows its way averaged
        // over the last turns, not every turn, and turns slower still.
        const float pace = glm::clamp(in.pace, 1.0f, 3.0f);
        const glm::vec2 fwd(in.headForward);
        if (!chaseSet_ || snapNext_) heading_ = fwd;
        else if (!in.paused) heading_ += (fwd - heading_) * (1.0f - std::exp(-in.dt / (0.35f * pace)));
        if (glm::length(heading_) > 0.25f || !chaseSet_ || snapNext_)
            headingAngle_ = std::atan2(heading_.y, heading_.x);
        float want = headingAngle_;
        const bool onWall = std::fabs(in.headUp.z) < 0.5f;
        if (!chaseSet_ || snapNext_) follow_ = in.head;
        follow_ += (in.head - follow_) * (1.0f - std::exp(-in.dt * 1.2f));

        // How high the camera must be, behind the head at this angle, to see
        // the head over the levels in between.
        auto needed = [&](float angle, float dist = -1.0f) {
            const glm::vec2 f(std::cos(angle), std::sin(angle));
            const glm::vec2 eye = glm::vec2(follow_) - f * (dist < 0.0f ? back * pull_ : dist);
            float z = in.head.z + up;
            if (!in.groundAt) return z;
            // (over the ground near there too: it gets there late)
            // ... and over the ground where it actually is now, so that it
            // rises before it gets there, not with a jump.
            for (int k = 0; k < 9; ++k) {
                const glm::vec2 o = k == 0 ? glm::vec2(0.0f) : glm::vec2(std::cos(0.785f * k), std::sin(0.785f * k)) * 2.5f;
                z = std::max(z, in.groundAt(eye + o) + 1.5f);
                z = std::max(z, in.groundAt(glm::vec2(eye_) + o) + 1.5f);
            }
            for (int i = 2; i <= 10; ++i) {
                const float t = static_cast<float>(i) / 10.0f;
                const float g = in.groundAt(glm::mix(glm::vec2(in.head), eye, t)) + 0.5f;
                if (g > in.head.z) z = std::max(z, in.head.z + (g - in.head.z) / t);
            }
            return z;
        };
        // Go round to the other side only when it is really needed (going
        // down a ladder, or no height would show the head from behind), and
        // then stay there a while: no swinging back and forth.
        // A wall ahead, or under the head: the camera faces it from the
        // open side, so it watches the snake go up, down or across it. It
        // starts turning a while before the head gets there, and keeps
        // facing it a little after the snake left it.
        const bool wallSoon = glm::length(glm::vec2(in.wallToward)) > 0.5f && in.wallIn < wallLead(in.pace);
        if (wallSoon) {
            wallAngle_ = std::atan2(in.wallToward.y, in.wallToward.x);
            if (in.wallIn <= 0.0f) wallHold_ = 3.5f;
        } else if (!in.paused) {
            wallHold_ = std::max(0.0f, wallHold_ - in.dt);
        }
        const bool facingWall = chaseSet_ && !snapNext_ && (wallSoon || wallHold_ > 0.0f);
        flipHold_ = std::max(0.0f, flipHold_ - in.dt);
        if (facingWall) {
            want = wallAngle_;
            flipping_ = false;
            flipHold_ = 0.0f;
        } else if (in.groundAt && flipHold_ <= 0.0f) {
            // Going round when it would have to be very high to see the head
            // from behind; coming back once behind is comfortable again.
            const float limit = in.head.z + 13.0f * zoom_;
            const float behind = needed(want), front = needed(want + 3.14159265f);
            const bool flip = flipping_ ? !(behind <= in.head.z + up + 3.0f) && front <= limit
                                        : behind > limit && front <= limit && front < behind;
            if (flip != flipping_) {
                flipping_ = flip;
                flipHold_ = 6.0f;
            }
        }
        if (flipping_) want += 3.14159265f;
        // Can it see the head from where it actually is? If not, it hurries.
        bool hiddenNow = false;
        if (in.groundAt) {
            for (int i = 1; i <= 12 && !hiddenNow; ++i) {
                const glm::vec3 p = glm::mix(in.head, eye_, static_cast<float>(i) / 13.0f);
                hiddenNow = in.groundAt(glm::vec2(p)) > p.z + 0.2f;
            }
        }
        if (!chaseSet_ || snapNext_) {
            chaseAngle_ = want;
            chaseSet_ = true;
        } else if (!in.paused) {
            float diff = want - chaseAngle_;
            while (diff > 3.14159265f) diff -= 6.2831853f;
            while (diff < -3.14159265f) diff += 6.2831853f;
            // Slow, and never faster than 35 degrees a second (slower when
            // the snake is fast). Round to a wall quicker, but eased: it has
            // to be there before the snake is.
            float tau = 2.6f * pace, maxRate = hiddenNow ? 70.0f / std::sqrt(pace) : 35.0f / pace;
            if (facingWall) {
                // Gentle, and gentler for a fast snake (it starts earlier).
                tau = 1.0f * std::sqrt(pace);
                maxRate = 50.0f / std::sqrt(pace);
                // Eased in: from still to its full turning rate in 1.5 s.
                wallTurn_ = std::min(1.0f, wallTurn_ + in.dt / 1.5f);
                maxRate *= 0.25f + 0.75f * wallTurn_;
            } else {
                wallTurn_ = 0.0f;
            }
            float step = diff * (1.0f - std::exp(-in.dt / tau));
            const float maxStep = glm::radians(maxRate) * in.dt;
            step = glm::clamp(step, -maxStep, maxStep);
            chaseAngle_ += step;
        }
        const glm::vec3 f(std::cos(chaseAngle_), std::sin(chaseAngle_), 0.0f);
        // Deep between high levels no height shows the head from afar: it
        // comes closer and looks down more steeply, and goes back out
        // slowly when there is room again.
        if (in.groundAt) {
            float wantPull = 0.3f;
            for (float p : { 1.0f, 0.8f, 0.62f, 0.46f }) {
                if (needed(chaseAngle_, back * p) <= in.head.z + 13.0f * zoom_) { wantPull = p; break; }
            }
            const float rate = wantPull < pull_ ? (hiddenNow ? 2.5f : 1.0f) : 0.3f;
            pull_ += (wantPull - pull_) * (1.0f - std::exp(-in.dt * rate));
        }
        // Rises quickly enough to keep the head in sight, comes down slowly.
        const float lift = std::min(needed(chaseAngle_), in.head.z + (hiddenNow ? 16.0f : 13.0f) * zoom_) - (in.head.z + up);
        const float rate = lift > lift_ ? (hiddenNow ? 4.0f : 1.5f) : 0.4f;
        lift_ += (std::max(lift, 0.0f) - lift_) * (1.0f - std::exp(-in.dt * rate));
        wantedEye = glm::vec3(glm::vec2(follow_) - glm::vec2(f) * back * pull_, in.head.z + up + lift_);
        // Ahead of the head on the ground, at the head on a wall: gliding
        // from one to the other.
        wallAim_ += ((onWall || facingWall ? 1.0f : 0.0f) - wallAim_) * (1.0f - std::exp(-in.dt * 2.0f));
        // Aimed well ahead of the head: the view is tilted up enough for a
        // strip of sky over the horizon (the clouds, the town's glow, the
        // birds); on a wall, at the head.
        wantedTarget = in.head + f * (10.5f * zoom_ * (1.0f - wallAim_));
        stiffness = 3.0f;   // the smoothness is in the follow point and the angle
        break;
    }
    case CameraMode::Portrait: {
        if (std::fabs(in.headUp.z) < 0.5f) {
            const glm::vec3 n = glm::normalize(glm::vec3(in.headUp.x, in.headUp.y, 0.0f));
            const glm::vec3 side = glm::normalize(glm::cross(n, glm::vec3(0.0f, 0.0f, 1.0f)));
            wantedEye = in.head + n * 1.5f + side * 0.6f + in.headMotion * 0.5f + glm::vec3(0.0f, 0.0f, 0.2f);
            wantedTarget = in.head + in.headMotion * 0.05f;
        } else {
            const glm::vec3 f = glm::normalize(glm::vec3(in.headForward.x, in.headForward.y, 0.0f));
            const glm::vec3 side(f.y, -f.x, 0.0f);
            wantedEye = in.head + (f * 1.1f + side * 0.9f + glm::vec3(0.0f, 0.0f, 0.55f)) * in.portraitScale;
            wantedTarget = in.head + f * 0.05f;
        }
        stiffness = 30.0f;
        break;
    }
    case CameraMode::Top:
        boardView(kTopDirection, fitDistance(kTopDirection, in));
        break;
    }

    if (flying()) {
        // The fly-over: from high above, round the board, down to where the
        // mode's camera is: the last part blends into it.
        flyT_ += in.dt;
        const float t = std::min(1.0f, flyT_ / std::max(0.1f, flyDuration_));
        const float ease = t * t * (3.0f - 2.0f * t);
        const glm::vec3 centre(0.0f, 0.0f, in.wallHeight * 0.5f);
        const glm::vec2 fromCentre = glm::vec2(wantedEye) - glm::vec2(centre);
        const float endAngle = std::atan2(fromCentre.y, fromCentre.x);
        const float angle = endAngle - (1.0f - ease) * 3.6f;
        const float radius = glm::mix(in.boardExtent * 2.6f + 8.0f, std::max(glm::length(fromCentre), 4.0f), ease);
        const float height = glm::mix(in.boardExtent * 1.6f + in.wallHeight + 8.0f, wantedEye.z, ease);
        const glm::vec3 flyEye = centre + glm::vec3(std::cos(angle) * radius, std::sin(angle) * radius, height - centre.z);
        const float blend = smoothstep(0.7f, 1.0f, t);
        eye_ = glm::mix(flyEye, wantedEye, blend);
        target_ = glm::mix(centre, wantedTarget, smoothstep(0.45f, 1.0f, t));
        snapNext_ = false;
    } else if (snapNext_) {
        eye_ = wantedEye;
        target_ = wantedTarget;
        snapNext_ = false;
    } else {
        const float k = 1.0f - std::exp(-in.dt * stiffness);
        eye_ += (wantedEye - eye_) * k;
        // The chase camera aims a little quicker than it moves, so that the
        // snake stays in the picture.
        const float kt = mode_ == CameraMode::Chase ? 1.0f - std::exp(-in.dt * 2.5f / std::sqrt(std::max(1.0f, in.pace))) : k;
        target_ += (wantedTarget - target_) * kt;
        // Never inside the ground.
        if (mode_ == CameraMode::Chase && in.groundAt) eye_.z = std::max(eye_.z, in.groundAt(glm::vec2(eye_)) + 0.5f);
    }

    // Death shake.
    shake_ = glm::max(0.0f, shake_ - in.dt * 1.4f);
    const float s = shake_ * shake_;
    shakeOffset_ = glm::vec3(std::sin(time_ * 53.0f), std::sin(time_ * 41.0f + 1.3f), std::sin(time_ * 47.0f + 2.1f)) * s * 0.35f;
}

glm::mat4 Camera::view() const
{
    return glm::lookAt(eye_ + shakeOffset_, target_ + shakeOffset_ * 0.5f, glm::vec3(0.0f, 0.0f, 1.0f));
}

glm::mat4 Camera::projection(float aspect) const
{
    return glm::perspective(glm::radians(kFovY), aspect, 0.1f, 200.0f);
}

} // namespace render
