// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#include "render/sky_life.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>

namespace render {

namespace {

constexpr float kTwoPi = 6.2831853f;

// The bird: x forward, y to the left, z up; w: 0 body, 1 inner wing, 2 wing tip.
// The wings are flat; they beat in the vertex shader.
std::vector<float> birdMesh()
{
    std::vector<float> v;
    auto tri = [&v](const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, float part) {
        for (const glm::vec3& p : { a, b, c }) v.insert(v.end(), { p.x, p.y, p.z, part });
    };
    // Body: a spindle, seen from any side; a fan of a tail.
    tri({ 0.5f, 0.0f, 0.0f }, { 0.0f, 0.07f, 0.0f }, { -0.45f, 0.0f, 0.0f }, 0.0f);
    tri({ 0.5f, 0.0f, 0.0f }, { -0.45f, 0.0f, 0.0f }, { 0.0f, -0.07f, 0.0f }, 0.0f);
    tri({ 0.5f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.07f }, { -0.45f, 0.0f, 0.0f }, 0.0f);
    tri({ 0.5f, 0.0f, 0.0f }, { -0.45f, 0.0f, 0.0f }, { 0.0f, 0.0f, -0.06f }, 0.0f);
    tri({ -0.32f, 0.0f, 0.0f }, { -0.62f, 0.11f, 0.0f }, { -0.62f, -0.11f, 0.0f }, 0.0f);
    for (float s : { 1.0f, -1.0f }) {
        // Inner wing (broad), then the pointed hand.
        tri({ 0.13f, 0.05f * s, 0.0f }, { -0.13f, 0.05f * s, 0.0f }, { 0.07f, 0.45f * s, 0.0f }, 1.0f);
        tri({ -0.13f, 0.05f * s, 0.0f }, { -0.15f, 0.45f * s, 0.0f }, { 0.07f, 0.45f * s, 0.0f }, 1.0f);
        tri({ 0.07f, 0.45f * s, 0.0f }, { -0.15f, 0.45f * s, 0.0f }, { -0.14f, 1.0f * s, 0.0f }, 2.0f);
    }
    return v;
}

const char* const kVertex = R"GLSL(#version 330 core
layout(location = 0) in vec4 aVert;    // bird mesh: xyz, part
layout(location = 1) in vec4 aBird;    // position, scale
layout(location = 2) in vec4 aHeading; // forward, wing beat phase
layout(location = 3) in vec4 aShape;   // span, neck, beat amplitude, kind
uniform mat4 uViewProj;
out vec3 vWorld;
out float vShade;
flat out int vKind;
out float vNeck;

vec2 rot(vec2 p, float a) { float c = cos(a), s = sin(a); return vec2(c * p.x - s * p.y, s * p.x + c * p.y); }

void main()
{
    vec3 p = aVert.xyz;
    float part = aVert.w;
    float side = p.y >= 0.0 ? 1.0 : -1.0;
    float beat = sin(aHeading.w) * aShape.z;
    vNeck = 0.0;
    if (part < 0.5 && p.x > 0.3) {
        p.x += (p.x - 0.3) * aShape.y * 4.0;   // the long neck of the geese
        vNeck = aShape.y;
    }
    float lift = 0.0;
    if (part > 0.5) {
        p.y *= aShape.x;
        float hinge = 0.45 * aShape.x * side;
        if (part > 1.5) {
            // The hand bends further than the arm (lagging a little).
            vec2 q = rot(vec2(p.y - hinge, p.z), (0.7 * sin(aHeading.w - 0.6) * aShape.z) * side);
            p.y = q.x + hinge;
            p.z = q.y;
        }
        vec2 q = rot(p.yz, beat * side);
        p.y = q.x;
        p.z = q.y;
        lift = beat;
    }
    vec3 f = normalize(aHeading.xyz);
    vec3 r = cross(f, vec3(0.0, 0.0, 1.0));
    r = length(r) < 1e-3 ? vec3(1.0, 0.0, 0.0) : normalize(r);
    vec3 u = cross(r, f);
    vec3 world = aBird.xyz + (f * p.x - r * p.y + u * p.z) * aBird.w;
    vWorld = world;
    // Lit from above, the wings catching the light as they beat.
    vShade = 0.65 + 0.35 * cos(lift);
    vKind = int(aShape.w + 0.5);
    gl_Position = uViewProj * vec4(world, 1.0);
}
)GLSL";

const char* const kFragment = R"GLSL(#version 330 core
in vec3 vWorld;
in float vShade;
flat in int vKind;
in float vNeck;
uniform vec3 uCameraPos;
uniform vec3 uSunColor;
uniform vec3 uAmbient;
uniform vec3 uFogColor;
uniform float uFogDensity;
uniform float uFogStart;
uniform vec3 uLampPos[4];   // the street lamps: the bats catch their light
uniform float uLampOn[4];
uniform vec3 uLampColor;
out vec4 fragColor;

vec3 tonemap(vec3 x)
{
    x *= 0.9;
    vec3 c = clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
    return pow(c, vec3(1.0 / 2.2));
}

void main()
{
    // Starlings: near black, a hint of a sheen; geese: grey-brown with a
    // black neck; bats: dark brown.
    vec3 base = vKind == 0 ? vec3(0.035, 0.035, 0.045) : vKind == 1 ? vec3(0.32, 0.29, 0.24) : vec3(0.14, 0.10, 0.08);
    if (vKind == 1 && vNeck > 0.0) base = vec3(0.03);
    vec3 light = uAmbient + uSunColor * 0.35;
    for (int i = 0; i < 4; ++i) {
        vec3 q = vWorld - uLampPos[i];
        light += uLampColor * uLampOn[i] / (1.0 + dot(q, q) * 1.0);
    }
    vec3 col = base * light * vShade;
    // The haze far away (like the rest of the scene, a little lighter).
    float d = max(length(vWorld.xy) - uFogStart, 0.0) + 0.5 * max(vWorld.z - 6.0, 0.0);
    float k = uFogDensity * 1.2;
    float fog = 1.0 - exp(-(d * k) * (d * k));
    col = mix(col, uFogColor, clamp(fog, 0.0, 0.9));
    fragColor = vec4(tonemap(col), 1.0);
}
)GLSL";

static_assert(sizeof(SkyLife::Instance) == 12 * sizeof(float), "instances are uploaded as they are");

} // namespace

SkyLife::~SkyLife()
{
    if (instanceVbo_) glDeleteBuffers(1, &instanceVbo_);
    if (meshVbo_) glDeleteBuffers(1, &meshVbo_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
}

void SkyLife::init()
{
    shader_.build("sky life", kVertex, kFragment);
    const std::vector<float> mesh = birdMesh();
    meshVertices_ = static_cast<int>(mesh.size() / 4);
    if (!vao_) glGenVertexArrays(1, &vao_);
    if (!meshVbo_) glGenBuffers(1, &meshVbo_);
    if (!instanceVbo_) glGenBuffers(1, &instanceVbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, meshVbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.size() * sizeof(float)), mesh.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<const void*>(0));
    glBindBuffer(GL_ARRAY_BUFFER, instanceVbo_);
    const GLsizei stride = sizeof(Instance);
    for (GLuint a = 1; a <= 3; ++a) {
        glEnableVertexAttribArray(a);
        glVertexAttribPointer(a, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(static_cast<size_t>(a - 1) * 4 * sizeof(float)));
        glVertexAttribDivisor(a, 1);
    }
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    ready_ = true;
}

glm::vec3 SkyLife::aheadPoint(const Conditions& c, float distance, float screenY, float minZ) const
{
    const glm::vec3 f = glm::length(c.cameraForward) > 1e-4f ? glm::normalize(c.cameraForward) : glm::vec3(0.0f, 1.0f, 0.0f);
    const glm::vec3 up = glm::length(c.cameraUp) > 1e-4f ? glm::normalize(c.cameraUp) : glm::vec3(0.0f, 0.0f, 1.0f);
    const glm::vec3 dir = f + up * (screenY * c.tanHalfFov);
    glm::vec2 h(dir);
    h = glm::length(h) > 1e-3f ? glm::normalize(h) : glm::vec2(0.0f, 1.0f);
    // Above the horizon (and the trees) when the sky shows at the top of
    // the screen; low over the meadow when the camera looks down steeply.
    const float minElevation = 0.07f;
    float e = std::atan2(dir.z, glm::length(glm::vec2(dir)));
    const glm::vec3 sky = glm::vec3(h * std::cos(minElevation), std::sin(minElevation));
    const float along = glm::dot(sky, f);
    const float skyY = along > 1e-3f ? glm::dot(sky, up) / along / c.tanHalfFov : 9.0f;
    if (skyY < 0.9f) e = std::max(e, minElevation);
    glm::vec3 p = c.cameraPos + glm::vec3(h * distance, distance * std::tan(e));
    p.z = std::clamp(p.z, minZ, 30.0f);
    return p;
}

void SkyLife::followView(glm::vec3& anchor, const Conditions& c, float dist, float screenY, float minZ, float rate, float dt) const
{
    // It goes round the camera rather than across, keeping its distance:
    // it does not cut through the scene when the camera turns.
    const glm::vec3 ahead = aheadPoint(c, dist, screenY, minZ);
    const glm::vec2 now = glm::vec2(anchor - c.cameraPos);
    const glm::vec2 want = glm::vec2(ahead - c.cameraPos);
    float yaw = std::atan2(now.y, now.x);
    float turn = std::atan2(want.y, want.x) - yaw;
    while (turn > 3.14159265f) turn -= kTwoPi;
    while (turn < -3.14159265f) turn += kTwoPi;
    yaw += turn * std::min(1.0f, dt * rate);
    const float r = glm::length(now) + (dist - glm::length(now)) * std::min(1.0f, dt * 0.5f);
    anchor = glm::vec3(glm::vec2(c.cameraPos) + glm::vec2(std::cos(yaw), std::sin(yaw)) * r,
                       anchor.z + (ahead.z - anchor.z) * std::min(1.0f, dt * 1.0f));
}

bool SkyLife::active(Kind k) const
{
    switch (k) {
    case Kind::Starlings: return starlingsOn_ || pending_[0];
    case Kind::Geese: return geeseOn_ || pending_[1];
    case Kind::Bats: return batsOn_ || pending_[2];
    }
    return false;
}

void SkyLife::force(Kind k)
{
    forced_[static_cast<int>(k)] = true;
    pending_[static_cast<int>(k)] = true;
}

bool SkyLife::takeHonk(glm::vec3* at)
{
    if (!honk_) return false;
    honk_ = false;
    if (at) *at = honkAt_;
    return true;
}

// --- the murmuration ------------------------------------------------------------

void SkyLife::startStarlings(const Conditions& c)
{
    starlingsOn_ = true;
    starlingsLeaving_ = false;
    starlingsToday_ = true;
    starlingTime_ = 0.0f;
    starlingDuration_ = rnd(55.0f, 95.0f);
    flockAnchor_ = aheadPoint(c, c.extent + 23.0f, 0.55f, 4.0f);
    flockCentre_ = flockAnchor_;
    swirl_ = rnd(0.0f, kTwoPi);
    swirlSpeed_ = rnd(0.35f, 0.55f) * (rnd(0.0f, 1.0f) < 0.5f ? -1.0f : 1.0f);
    shapeSeed_ = rnd(0.0f, 100.0f);
    const glm::vec3 side = glm::normalize(glm::cross(flockAnchor_ - c.cameraPos + glm::vec3(0.0f, 0.0f, 1e-3f), glm::vec3(0, 0, 1)) + glm::vec3(1e-4f));
    roost_ = flockAnchor_ - side * 45.0f + glm::vec3(0.0f, 0.0f, -flockAnchor_.z - 4.0f);
    const int count = static_cast<int>(120.0f + 200.0f * glm::clamp(c.detail, 0.0f, 1.0f));
    starlings_.clear();
    // They come in a stream, from one side.
    const glm::vec3 from = flockAnchor_ + side * rnd(25.0f, 35.0f) + glm::vec3(0.0f, 0.0f, rnd(-2.0f, 3.0f));
    for (int i = 0; i < count; ++i) {
        Starling s;
        glm::vec3 h;
        do h = glm::vec3(rnd(-1.0f, 1.0f), rnd(-1.0f, 1.0f), rnd(-1.0f, 1.0f));
        while (glm::dot(h, h) > 1.0f);
        s.home = h;
        s.pos = from + glm::vec3(rnd(-3.0f, 3.0f), rnd(-3.0f, 3.0f), rnd(-1.5f, 1.5f)) - side * (static_cast<float>(i) / static_cast<float>(count)) * 8.0f;
        s.vel = -side * 6.0f;
        s.phase = rnd(0.0f, kTwoPi);
        s.rate = rnd(11.0f, 15.0f);   // quick shallow beats
        s.gone = false;
        starlings_.push_back(s);
    }
}

void SkyLife::updateStarlings(float dt, const Conditions& c)
{
    starlingTime_ += dt;
    const bool forced = forced_[0];
    if (!starlingsLeaving_ && (starlingTime_ > starlingDuration_ || (!forced && (c.dusk < 0.02f || c.rain > 0.3f || c.snow > 0.3f))))
        starlingsLeaving_ = true;
    // The flock drifts, staying in sight of the camera (slowly: it is not
    // tied to it), and wanders around that point.
    followView(flockAnchor_, c, c.extent + 23.0f, 0.55f, 4.0f, 1.5f, dt);
    const float t = starlingTime_ + shapeSeed_;
    flockCentre_ = flockAnchor_ + glm::vec3(3.0f * std::sin(t * 0.21f), 3.0f * std::sin(t * 0.17f + 1.0f), 1.0f * std::sin(t * 0.29f));
    // It turns round one way, then slows down, and turns the other way.
    swirl_ += swirlSpeed_ * dt * (0.3f + std::cos(t * 0.045f));
    // The shape: the three axes of a cloud that stretches into a ribbon,
    // balls up, flattens into a sheet; a fold travels along it.
    const float A = 5.5f + 3.0f * std::sin(t * 0.11f);
    const float B = 2.4f + 1.6f * std::sin(t * 0.083f + 2.0f);
    const float C = 1.3f + 0.9f * std::sin(t * 0.137f + 4.0f);
    const float tilt = 0.35f * std::sin(t * 0.07f);
    const float cs = std::cos(swirl_), sn = std::sin(swirl_);
    const float ct = std::cos(tilt), st = std::sin(tilt);
    int alive = 0;
    for (Starling& s : starlings_) {
        if (s.gone) continue;
        ++alive;
        glm::vec3 target;
        float maxSpeed = 24.0f;
        if (!starlingsLeaving_) {
            const glm::vec3 h = s.home;
            const float fold = std::sin(h.x * 3.2f + t * 0.9f);
            glm::vec3 q(h.x * A, h.y * B + fold * B * 0.45f, h.z * C + std::sin(h.y * 2.6f + t * 0.7f) * 0.35f * C + fold * 0.6f);
            q = glm::vec3(q.x, ct * q.y - st * q.z, st * q.y + ct * q.z);
            q = glm::vec3(cs * q.x - sn * q.y, sn * q.x + cs * q.y, q.z);
            target = flockCentre_ + q;
        } else {
            // Down to the roost, in a funnel.
            target = roost_ + s.home * 3.0f;
            maxSpeed = 15.0f;
        }
        const glm::vec3 desired = (target - s.pos) * 2.0f;
        glm::vec3 steer = desired - s.vel;
        const float sl = glm::length(steer);
        const float maxAcc = 40.0f;
        if (sl > maxAcc) steer *= maxAcc / sl;
        s.vel += steer * dt;
        float sp = glm::length(s.vel);
        if (sp > maxSpeed) s.vel *= maxSpeed / sp;
        if (sp < 3.5f) s.vel = (sp > 1e-3f ? s.vel / sp : glm::vec3(1.0f, 0.0f, 0.0f)) * 3.5f;
        s.pos += s.vel * dt;
        s.phase += s.rate * dt;
        if (starlingsLeaving_ && (s.pos.z < roost_.z + 3.5f || glm::length(s.pos - roost_) < 4.0f)) s.gone = true;
    }
    if (alive == 0) {
        starlingsOn_ = false;
        forced_[0] = false;
        starlings_.clear();
    }
}

// --- the geese ---------------------------------------------------------------------

void SkyLife::startGeese(const Conditions& c)
{
    geeseOn_ = true;
    geeseT_ = 0.0f;
    geeseCount_ = 7 + static_cast<int>(rng_() % 7u);
    // Across the view, high up, from one side to the other.
    geeseDist_ = c.extent + rnd(18.0f, 26.0f);
    geeseY_ = rnd(0.55f, 0.7f);
    geeseMid_ = aheadPoint(c, geeseDist_, geeseY_, 3.2f);
    glm::vec2 f(c.cameraForward.x, c.cameraForward.y);
    f = glm::length(f) > 1e-3f ? glm::normalize(f) : glm::vec2(0.0f, 1.0f);
    const float a = (rnd(0.0f, 1.0f) < 0.5f ? 1.0f : -1.0f) * rnd(1.2f, 1.9f);
    const glm::vec2 h(f.x * std::cos(a) - f.y * std::sin(a), f.x * std::sin(a) + f.y * std::cos(a));
    geeseHeading_ = glm::vec3(h, 0.0f);
    geeseLength_ = 80.0f;
    geeseStart_ = geeseMid_ - geeseHeading_ * (geeseLength_ * 0.5f);
    for (float& p : geesePhase_) p = rnd(0.0f, kTwoPi);
    honks_ = 0;
}

void SkyLife::updateGeese(float dt, const Conditions& c)
{
    const float speed = 6.0f;
    geeseT_ += speed * dt;
    // Their way stays in view (slowly: they do not follow the camera).
    followView(geeseMid_, c, geeseDist_, geeseY_, 3.2f, 1.5f, dt);
    geeseStart_ = geeseMid_ - geeseHeading_ * (geeseLength_ * 0.5f);
    for (int i = 0; i < geeseCount_; ++i) geesePhase_[i] += dt * (4.2f + 0.3f * static_cast<float>(i % 3));
    // They call out now and then as they pass.
    const float u = geeseT_ / geeseLength_;
    if ((honks_ == 0 && u > 0.18f) || (honks_ == 1 && u > 0.45f) || (honks_ == 2 && u > 0.72f)) {
        ++honks_;
        honk_ = true;
        honkAt_ = geeseStart_ + geeseHeading_ * geeseT_;
    }
    if (geeseT_ > geeseLength_) {
        geeseOn_ = false;
        forced_[1] = false;
    }
}

// --- the bats -------------------------------------------------------------------

void SkyLife::startBats(const Conditions& c)
{
    batsOn_ = true;
    batsLeaving_ = false;
    batTime_ = 0.0f;
    batDuration_ = rnd(45.0f, 100.0f);
    bats_.clear();
    const int count = 6 + static_cast<int>(rng_() % 4u);
    for (int i = 0; i < count; ++i) {
        Bat b;
        // Out of the trees around the board.
        const float a = rnd(0.0f, kTwoPi);
        b.pos = glm::vec3(std::cos(a), std::sin(a), 0.0f) * (c.extent + rnd(5.0f, 9.0f)) + glm::vec3(0.0f, 0.0f, rnd(2.0f, 3.5f));
        b.vel = glm::vec3(0.0f);
        b.target = b.pos;
        b.retarget = 0.0f;
        b.phase = rnd(0.0f, kTwoPi);
        b.lamp = i % 2 == 0 ? static_cast<int>(rng_() % 4u) : -1;
        bats_.push_back(b);
    }
}

void SkyLife::updateBats(float dt, const Conditions& c)
{
    batTime_ += dt;
    const bool forced = forced_[2];
    if (!batsLeaving_ && (batTime_ > batDuration_ || (!forced && (c.night < 0.4f || c.rain > 0.3f))))
        batsLeaving_ = true;
    int alive = 0;
    for (Bat& b : bats_) {
        b.retarget -= dt;
        b.phase += dt * 17.0f;
        if (b.retarget <= 0.0f) {
            // Erratic: a new aim every fraction of a second, with sharp turns.
            b.retarget = rnd(0.25f, 0.7f);
            if (batsLeaving_) {
                const glm::vec2 out = glm::length(glm::vec2(b.pos)) > 1e-3f ? glm::normalize(glm::vec2(b.pos)) : glm::vec2(1.0f, 0.0f);
                b.target = glm::vec3(out * (c.extent + 40.0f), 6.0f);
            } else if (b.lamp >= 0 && c.lampOn[b.lamp] > 0.3f) {
                // Hunting the moths round a lamp.
                b.target = c.lamps[b.lamp] + glm::vec3(rnd(-1.6f, 1.6f), rnd(-1.6f, 1.6f), rnd(-0.6f, 1.6f));
            } else {
                // Over the board and its edges, low; often in front of the camera.
                b.target = glm::vec3(rnd(-1.0f, 1.0f) * (c.extent + 4.0f), rnd(-1.0f, 1.0f) * (c.extent + 4.0f), rnd(1.2f, 6.0f));
                if (rnd(0.0f, 1.0f) < 0.5f) {
                    glm::vec2 f(c.cameraForward);
                    f = glm::length(f) > 1e-3f ? glm::normalize(f) : glm::vec2(0.0f, 1.0f);
                    const glm::vec2 p = glm::vec2(c.cameraPos) + f * rnd(7.0f, 18.0f) + glm::vec2(rnd(-5.0f, 5.0f), rnd(-5.0f, 5.0f));
                    b.target = glm::vec3(p, rnd(1.5f, 5.0f));
                }
                if (b.lamp < 0 && rnd(0.0f, 1.0f) < 0.1f) b.lamp = static_cast<int>(rng_() % 4u);
                else if (b.lamp >= 0 && rnd(0.0f, 1.0f) < 0.15f) b.lamp = -1;
            }
            const glm::vec3 to = b.target - b.pos;
            const float l = glm::length(to);
            if (l > 1e-3f) b.vel = b.vel * 0.3f + to / l * rnd(3.5f, 6.0f) + glm::vec3(rnd(-1.5f, 1.5f), rnd(-1.5f, 1.5f), rnd(-1.0f, 1.0f));
        }
        const glm::vec3 to = b.target - b.pos;
        b.vel += (to * 3.0f - b.vel) * std::min(1.0f, dt * 2.5f);
        // A flutter on top of it (the jerky flight of the bats).
        b.vel += glm::vec3(std::sin(b.phase * 0.37f), std::cos(b.phase * 0.29f), std::sin(b.phase * 0.23f)) * 6.0f * dt;
        const float sp = glm::length(b.vel);
        if (sp > 7.0f) b.vel *= 7.0f / sp;
        b.pos += b.vel * dt;
        b.pos.z = std::max(b.pos.z, 0.8f);
        if (batsLeaving_ && glm::length(glm::vec2(b.pos)) > c.extent + 35.0f) continue;
        ++alive;
    }
    if (batsLeaving_) {
        bats_.erase(std::remove_if(bats_.begin(), bats_.end(), [&](const Bat& b) { return glm::length(glm::vec2(b.pos)) > c.extent + 35.0f; }),
                    bats_.end());
        if (alive == 0 || bats_.empty()) {
            batsOn_ = false;
            forced_[2] = false;
            bats_.clear();
        }
    }
}

// --- all of them ---------------------------------------------------------------------

void SkyLife::update(float dt, const Conditions& c)
{
    last_ = c;
    time_ += dt;
    if (pending_[0]) startStarlings(c);
    if (pending_[1]) startGeese(c);
    if (pending_[2]) startBats(c);
    pending_[0] = pending_[1] = pending_[2] = false;
    const float fair = (c.rain < 0.15f && c.snow < 0.15f) ? 1.0f : 0.0f;

    // Starlings: autumn evenings, once per evening, at a random moment.
    if (c.dusk < 0.01f) starlingsToday_ = false;
    if (!starlingsOn_ && !starlingsToday_ && c.season.z > 0.5f && c.dusk > 0.3f && fair > 0.0f) {
        starlingTimer_ -= dt;
        if (starlingTimer_ <= 0.0f) {
            starlingTimer_ = rnd(4.0f, 30.0f);
            startStarlings(c);
        }
    }
    // Geese: by day, in spring (going north) and autumn (going south).
    if (!geeseOn_ && (c.season.x > 0.5f || c.season.z > 0.5f) && c.daylight > 0.3f && c.rain < 0.4f && c.snow < 0.3f) {
        geeseTimer_ -= dt;
        if (geeseTimer_ <= 0.0f) {
            geeseTimer_ = rnd(50.0f, 150.0f);
            startGeese(c);
        }
    }
    // Bats: warm nights, dry.
    const float warm = c.season.x + c.season.y + 0.6f * c.season.z;
    if (!batsOn_ && warm > 0.5f && c.night > 0.6f && c.rain < 0.2f && c.snow < 0.1f) {
        batTimer_ -= dt;
        if (batTimer_ <= 0.0f) {
            batTimer_ = rnd(15.0f, 60.0f);
            startBats(c);
        }
    }

    if (starlingsOn_) updateStarlings(dt, c);
    if (geeseOn_) updateGeese(dt, c);
    if (batsOn_) updateBats(dt, c);
    buildInstances();
}

void SkyLife::buildInstances()
{
    instances_.clear();
    if (starlingsOn_) {
        for (const Starling& s : starlings_) {
            if (s.gone) continue;
            const float sp = glm::length(s.vel);
            // Bursts of beats and short glides.
            const float glide = std::sin(s.phase * 0.11f) > 0.6f ? 0.15f : 1.0f;
            instances_.push_back({ s.pos, 0.45f, sp > 1e-3f ? s.vel / sp : glm::vec3(1, 0, 0), s.phase, 0.9f, 0.0f, 0.55f * glide, 0.0f });
        }
    }
    if (geeseOn_) {
        // The V: the leader in front, the others behind on either side.
        const glm::vec3 lead = geeseStart_ + geeseHeading_ * geeseT_;
        const glm::vec3 side(-geeseHeading_.y, geeseHeading_.x, 0.0f);
        for (int i = 0; i < geeseCount_; ++i) {
            const float rank = static_cast<float>((i + 1) / 2);
            const float s = i % 2 == 0 ? 1.0f : -1.0f;
            const float drift = 0.25f * std::sin(time_ * 0.6f + static_cast<float>(i) * 1.3f);
            const glm::vec3 p = lead - geeseHeading_ * (rank * 1.5f + drift) + side * (s * rank * 1.25f)
                              + glm::vec3(0.0f, 0.0f, 0.15f * std::sin(time_ * 0.8f + static_cast<float>(i)));
            instances_.push_back({ p, 1.15f, geeseHeading_, geesePhase_[i], 1.05f, 0.12f, 0.42f, 1.0f });
        }
    }
    if (batsOn_) {
        for (const Bat& b : bats_) {
            const float sp = glm::length(b.vel);
            instances_.push_back({ b.pos, 0.5f, sp > 1e-3f ? b.vel / sp : glm::vec3(1, 0, 0), b.phase, 1.1f, 0.0f, 0.8f, 2.0f });
        }
    }
}

void SkyLife::draw(const glm::mat4& viewProj, const Light& light)
{
    if (instances_.empty() || !ready_) return;
    shader_.use();
    shader_.set("uViewProj", viewProj);
    shader_.set("uCameraPos", light.cameraPos);
    shader_.set("uSunColor", light.sunColor);
    shader_.set("uAmbient", light.ambient);
    shader_.set("uFogColor", light.fogColor);
    shader_.set("uFogDensity", light.fogDensity);
    shader_.set("uFogStart", light.fogStart);
    for (int i = 0; i < 4; ++i) {
        const std::string n = std::to_string(i);
        shader_.set(("uLampPos[" + n + "]").c_str(), light.lamps[i]);
        shader_.set(("uLampOn[" + n + "]").c_str(), light.lampOn[i]);
    }
    shader_.set("uLampColor", light.lampColor);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, instanceVbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(instances_.size() * sizeof(Instance)), instances_.data(), GL_STREAM_DRAW);
    glDrawArraysInstanced(GL_TRIANGLES, 0, meshVertices_, static_cast<GLsizei>(instances_.size()));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

} // namespace render
