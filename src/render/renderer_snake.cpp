// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// The renderer: the snakes (body, head, animations, outline through the rock).

#include "render/renderer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>

#include <glm/gtc/matrix_transform.hpp>

#include "render/geometry.h"
#include "render/shaders.h"
#include "render/renderer_internal.h"

namespace render {

glm::vec3 Renderer::headPosition() const
{
    glm::vec3 up;
    const glm::vec3 p = L().path.point(0.0f, nullptr, &up);
    return p + up * (0.16f - SnakePath::kLift + L().style.headLift);
}

glm::vec3 Renderer::headForward() const
{
    glm::vec3 d;
    L().path.point(0.0f, &d);
    return d;
}

glm::vec3 Renderer::headUp() const
{
    glm::vec3 up;
    L().path.point(0.0f, nullptr, &up);
    return up;
}

glm::mat4 Renderer::headTransform(float extraScale) const
{
    // Local frame: +x forward, +z away from the surface it lies on.
    const glm::vec3 f = headForward();
    glm::vec3 side = glm::cross(headUp(), f);
    side = glm::length(side) > 1e-4f ? glm::normalize(side) : glm::vec3(0, 1, 0);
    const glm::vec3 u = glm::normalize(glm::cross(f, side));
    glm::mat4 m(1.0f);
    m[0] = glm::vec4(f, 0.0f);
    m[1] = glm::vec4(side, 0.0f);
    m[2] = glm::vec4(u, 0.0f);
    m[3] = glm::vec4(headPosition(), 1.0f);
    // On the walls: it reaches up while climbing, looks down while it goes
    // down on its rope, and glances down nervously going along.
    const float ph = L().path.progress();
    m = glm::rotate(m, L().climb * (0.18f - 0.22f * std::sin(ph * 2.0f * kPi)) - L().rappel * 0.25f,
                    glm::vec3(0, 1, 0));
    m = glm::rotate(m, L().traverse * 0.3f * std::sin(time_ * 1.7f), glm::vec3(1, 0, 0));
    // It looks towards the food, jumps back when lightning strikes close,
    // shivers in the cold, and yawns during the pause.
    const float cold = std::min(1.0f, weather_.snowCover() + frost_ * 0.6f);
    const float shiver = cold * 0.05f * std::sin(time_ * 47.0f);
    m = glm::rotate(m, L().headYaw + shiver, glm::vec3(0, 0, 1));
    m = glm::translate(m, glm::vec3(-0.08f * flinch_, 0.0f, 0.03f * flinch_));
    m = glm::rotate(m, -0.45f * yawn_ - 0.25f * flinch_ - 0.32f * L().lookUp + 0.10f * sleepy_, glm::vec3(0, 1, 0));
    // Gentle breathing, and a squash and stretch right after eating.
    const float breathe = 1.0f + 0.015f * std::sin(time_ * 3.0f);
    const float p = L().headPulse;
    // Young snakes have a smaller, rounder head.
    const float size = 0.82f + 0.2f * L().growth;
    m = glm::scale(m, glm::vec3((1.0f - 0.06f * p) * (0.92f + 0.08f * L().growth), 1.0f + 0.16f * p,
                                (1.0f + 0.12f * p) * breathe) * extraScale * size);
    return m;
}

void Renderer::updateLook(float dt, const snake::Game& game)
{
    const int k = cur_;
    const float speed = game.speed(k);
    L().headPulse = std::max(0.0f, L().headPulse - dt * 3.0f);

    // Growing up: thin and small-headed at first, adult at length 60.
    L().growth += (smoothstep(4.0f, 60.0f, static_cast<float>(game.length(k))) - L().growth) * std::min(1.0f, dt * 0.5f);
    L().style.radius = 0.23f + 0.09f * L().growth;

    // Looking towards the nearest food in front.
    {
        const glm::vec3 head = headPosition();
        const glm::vec3 fwd = headForward();
        const glm::vec3 up = headUp();
        float best = 1e9f;
        float want = 0.0f;
        auto consider = [&](snake::Cell c) {
            glm::vec3 to = cellBase(board_, c) - head;
            const float d = glm::length(to);
            to -= up * glm::dot(to, up);   // in the plane the head lies on
            if (d < 0.3f || d > 7.0f || d > best || glm::dot(to, fwd) < 0.0f) return;
            best = d;
            want = std::atan2(glm::dot(glm::cross(fwd, to), up), glm::dot(fwd, to));
        };
        if (game.state() == snake::GameState::Playing) {
            consider(game.apple());
            for (const snake::Bonus* b : { &game.golden(), &game.mouse(), &game.frog() })
                if (b->active) consider(b->cell);
        }
        want = glm::clamp(want, -0.45f, 0.45f) * 0.7f;
        L().headYaw += (want - L().headYaw) * std::min(1.0f, dt * 4.0f);
    }

    // Swallowed food travels down the body.
    if (game.state() == snake::GameState::Playing) {
        for (float& b : L().style.bulges) b += dt * speed * 0.55f;
        const float len = L().path.length();
        BodyStyle& st = L().style;
        st.bulgeSizes.resize(st.bulges.size(), 1.0f);
        for (size_t k = st.bulges.size(); k-- > 0;)
            if (st.bulges[k] > len + 0.2f) {
                st.bulges.erase(st.bulges.begin() + static_cast<std::ptrdiff_t>(k));
                st.bulgeSizes.erase(st.bulgeSizes.begin() + static_cast<std::ptrdiff_t>(k));
            }
    }

    // Tongue flicks every few seconds.
    if (game.state() == snake::GameState::Playing) {
        if (L().tongueT < 0.0f) {
            L().tongueTimer -= dt * (1.0f - 0.6f * sleepy_);   // drowsy: fewer flicks
            if (L().tongueTimer <= 0.0f) {
                L().tongueT = 0.0f;
                // Hungry: it tastes the air more often.
                L().tongueTimer = game.hungry(cur_) ? std::uniform_real_distribution<float>(0.35f, 0.9f)(rng_)
                                                    : std::uniform_real_distribution<float>(1.2f, 3.5f)(rng_);
            }
        } else {
            L().tongueT += dt / 0.55f;
            if (L().tongueT >= 1.0f) L().tongueT = -1.0f;
        }
    } else {
        L().tongueT = -1.0f;
    }

    // Death: flash, then the body crumbles from the tail.
    const bool lost = game.state() == snake::GameState::Dying && (game.players() == 1 || game.loser() == cur_);
    if (lost) {
        const float t = game.stateTime();
        flash_ = 0.6f * std::exp(-t * 2.5f) * (0.5f + 0.5f * std::cos(t * 28.0f));
        L().style.crumble = glm::clamp((t - 0.45f) / 1.3f, 0.0f, 1.0f);
        const float len = L().path.length();
        const float front = len - L().style.crumble * (len + 0.6f);
        if (L().style.crumble > 0.0f && front > -0.3f) {
            crumbleAcc_ += dt * 60.0f;
            while (crumbleAcc_ >= 1.0f) {
                crumbleAcc_ -= 1.0f;
                particles_.crumble(L().path.point(std::max(front, 0.0f)), 0.22f);
            }
        }
        if (L().style.crumble >= 0.97f && !deathPuffDone_) {
            deathPuffDone_ = true;
            particles_.explosion(headPosition(), glm::vec3(0.6f, 0.75f, 0.25f));
        }
    } else {
        if (game.state() != snake::GameState::Dying) flash_ = 0.0f;
        L().style.crumble = 0.0f;
    }

    // A bear close by: the snake jumps back and hisses. And it watches the
    // eagle when one flies over.
    L().hissCooldown = std::max(0.0f, L().hissCooldown - dt);
    {
        const snake::Visitor& v = game.visitor();
        if (v.active && v.kind == snake::VisitorKind::Bear && v.onBoard() && game.state() == snake::GameState::Playing) {
            const glm::vec3 bear = visitorPoint(v, v.pos);
            if (glm::length(glm::vec2(bear - headPosition())) < 3.2f && L().hissCooldown <= 0.0f) {
                L().hissCooldown = 6.0f;
                hissEvent_ = true;
                flinch_ = std::max(flinch_, 0.9f);
            }
        }
        const float wantUp = eagleNear_ ? 1.0f : 0.0f;
        L().lookUp += (wantUp - L().lookUp) * std::min(1.0f, dt * 2.5f);
    }

    // The skin: wet in the rain or in a puddle (it dries), dusty on hot dry
    // days (the rain washes it), snowy when it snows (it melts).
    {
        const snake::Cell hc = game.trail(cur_).front().cell;
        const bool wading = game.inPuddle(hc) && !game.frozen();
        const float wetWant = std::max(weather_.rain() > 0.2f ? 1.0f : 0.0f, wading ? 1.0f : 0.0f);
        L().wet = wetWant > L().wet ? std::min(1.0f, L().wet + dt * 2.0f) : std::max(0.0f, L().wet - dt / 25.0f);
        const bool dry = season_.y > 0.5f && clock_.daylight() > 0.5f && weather_.clouds() < 0.5f && L().wet < 0.2f;
        L().dust = std::clamp(L().dust + (dry ? dt / 90.0f : (L().wet > 0.3f ? -dt / 4.0f : -dt / 400.0f)), 0.0f, 0.8f);
        const float snowing = weather_.snow() > 0.3f ? dt / 25.0f : -dt / 12.0f;
        L().snow = std::clamp(L().snow + snowing - (L().wet > 0.3f ? dt / 3.0f : 0.0f), 0.0f, 0.85f);
        // A puff of breath on cold mornings and frosty nights.
        const bool cold = frost_ > 0.3f || weather_.snowCover() > 0.3f || (season_.w > 0.5f && clock_.hour() < 10.0f);
        if (cold && game.state() == snake::GameState::Playing) {
            L().breathTimer -= dt;
            if (L().breathTimer <= 0.0f) {
                L().breathTimer = 1.4f + std::uniform_real_distribution<float>(0.0f, 0.8f)(rng_);
                particles_.breath(headPosition() + headForward() * 0.38f, headForward() * 0.6f + headUp() * 0.1f);
            }
        }
        // In the snow, the head pushes a little wave of it ahead.
        if (weather_.snowCover() > 0.4f && headUp().z > 0.7f && game.state() == snake::GameState::Playing && !game.paused()) {
            L().bowTimer -= dt;
            if (L().bowTimer <= 0.0f) {
                L().bowTimer = 0.12f;
                const glm::vec3 f = headForward();
                const glm::vec3 side(-f.y, f.x, 0.0f);
                const float sp = game.speed(cur_);
                for (float sd : { -1.0f, 1.0f })
                    particles_.snowClump(headPosition() + f * 0.3f + side * (0.15f * sd), 1, 0.05f,
                                         f * (0.3f * sp) + side * (0.8f * sd) + glm::vec3(0.0f, 0.0f, 0.8f));
            }
        }
    }

    // On the walls: climbing, going down on a rope, or going along.
    {
        const glm::vec3 up = headUp();
        const glm::vec3 f = headForward();
        const bool playing = game.state() == snake::GameState::Playing;
        const float wall = std::fabs(up.z) < 0.5f && playing ? 1.0f : 0.0f;
        const float k = std::min(1.0f, dt * 6.0f);
        // On a ladder (half 3D) the snake climbs down as it climbs up: no rope.
        const bool ladders = board_.hasLadders();
        L().climb += (wall * (f.z > 0.5f || (ladders && f.z < -0.5f) ? 1.0f : 0.0f) - L().climb) * k;
        L().rappel += (wall * (!ladders && f.z < -0.5f ? 1.0f : 0.0f) - L().rappel) * k;
        L().traverse += (wall * (std::fabs(f.z) <= 0.5f ? 1.0f : 0.0f) - L().traverse) * k;
        const float ph = L().path.progress();
        L().style.climbWave = 0.10f * L().climb;
        // Going down: a push off the wall at every cell, like abseiling.
        const float push = std::sin(ph * kPi);
        L().style.headLift = L().rappel * 0.30f * push * push + L().climb * 0.05f * std::fabs(std::sin(ph * 2.0f * kPi));
        // Swimming in the flood: the head held up out of the water.
        const bool swimming = playing && L().path.head() && game.flooded(L().path.head()->cell) && game.flood() > 0.5f;
        L().swim += ((swimming ? 1.0f : 0.0f) - L().swim) * std::min(1.0f, dt * 3.0f);
        L().style.headLift += L().swim * (0.16f + 0.03f * std::sin(time_ * 3.0f));
        // Scared: a big animal, the wild snake or a bird of prey close by.
        {
            const glm::vec3 hp = headPosition();
            float fear = 0.0f;
            auto near = [&](const glm::vec3& p, float r) { return glm::length(glm::vec2(p - hp)) < r && std::fabs(p.z - hp.z) < 2.5f; };
            for (const snake::Visitor* v : { &game.visitor(), &game.fox(), &game.wildSnake() }) {
                if (!v->active || v->kind == snake::VisitorKind::Rabbit || v->frontIndex() < 0) continue;
                for (int i = 0; i < v->length; ++i) {
                    const int idx = v->frontIndex() - i;
                    if (idx >= 0 && near(cellBase(board_, v->path[static_cast<size_t>(idx)]), 2.6f)) fear = 1.0f;
                }
            }
            if (game.eagle().active && game.eagle().state == snake::Eagle::State::Diving) fear = std::max(fear, 0.7f);
            L().scared += (fear - L().scared) * std::min(1.0f, dt * (fear > L().scared ? 4.0f : 0.8f));
        }
        L().style.sag = board_.terraced() ? 0.08f : 0.0f;
        if (L().rappel > 0.01f && L().path.head()) {
            // The rope is tied at the top of the wall the head goes down.
            const snake::Segment& h = *L().path.head();
            const snake::Cell wallCell = snake::step(h.cell, h.down);
            const glm::vec3 c = voxelCenter(board_, h.cell);
            const glm::vec3 d = dirVec3(h.down);
            const float top = board_.insideXY(wallCell) ? static_cast<float>(board_.level(wallCell.x, wallCell.y)) : c.z;
            L().ropeAnchor = glm::vec3(c.x, c.y, top) + d * 0.5f - d * 0.30f + glm::vec3(0.0f, 0.0f, 0.12f);
        }
        // Pebbles fall from under the snake on the walls.
        if (wall > 0.5f) {
            L().pebbleTimer -= dt * (0.6f + 0.4f * speed);
            if (L().pebbleTimer <= 0.0f) {
                L().pebbleTimer = std::uniform_real_distribution<float>(0.4f, 1.4f)(rng_);
                particles_.crumble(headPosition() - headUp() * 0.1f, 0.06f);
            }
        }
    }

    L().style.time = time_;
    L().style.wiggle = 0.035f + 0.01f * speed;
    L().style.shiver = std::min(1.0f, weather_.snowCover() + frost_ * 0.6f);
    L().style.skid = weather_.wet();
    if (game.state() != snake::GameState::Dying || L().style.crumble < 0.99f) trail_.update(cur_ == 0 ? dt : 0.0f, L().path, L().style);
}

void Renderer::drawGhost(const snake::Game& game)
{
    if (!ghostVisible_) return;
    const float alpha = 0.7f * (1.0f - smoothstep(0.4f, 1.0f, ghostT_));
    lit_.set("uMaterial", static_cast<int>(shaders::kMatShedSkin));
    lit_.set("uColor", glm::vec3(1.0f));
    lit_.set("uFlash", 0.0f);
    lit_.set("uAlpha", alpha);
    lit_.set("uShed", 0.0f);
    if (config_.wrap) {
        for (int i = 0; i < 4; ++i) glEnable(static_cast<GLenum>(GL_CLIP_DISTANCE0 + i));
        lit_.set("uClipBox", glm::vec3(0.5f * static_cast<float>(game.config().width), 0.5f * static_cast<float>(game.config().height), 1.0f));
    }
    for (const glm::vec2& o : wrapOffsets()) {
        const glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(o, 0.0f));
        lit_.set("uModel", m);
        lit_.set("uNormalMat", normalMatrix(m));
        ghost_.draw();
    }
    if (config_.wrap) {
        for (int i = 0; i < 4; ++i) glDisable(static_cast<GLenum>(GL_CLIP_DISTANCE0 + i));
        lit_.set("uClipBox", glm::vec3(0.0f));
    }
    lit_.set("uAlpha", 1.0f);
}

void Renderer::drawSilhouette(const glm::mat4& viewProj)
{
    overlay_.use();
    overlay_.set("uViewProj", viewProj);
    overlay_.set("uShape", 2);
    glDepthFunc(GL_GREATER);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    for (cur_ = 0; cur_ < lookCount_; ++cur_) {
        if (L().body.empty()) continue;
        overlay_.set("uColor", cur_ == 0 ? glm::vec4(0.55f, 0.90f, 1.0f, 0.42f) : glm::vec4(1.0f, 0.62f, 0.45f, 0.42f));
        overlay_.set("uModel", glm::mat4(1.0f));
        L().body.draw();
        const float headScale = 1.0f - smoothstep(0.85f, 1.0f, L().style.crumble);
        if (headScale > 0.01f) {
            overlay_.set("uModel", headTransform(headScale));
            head_.draw();
        }
    }
    cur_ = 0;
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
}

void Renderer::drawSnakes(Shader& s, bool shadowPass, const snake::Game& game, const DrawFn& drawFn)
{
    auto draw = [&](const Mesh& mesh, const glm::mat4& model, int material, const glm::vec3& color, float flash = 0.0f,
                    bool castsShadow = true) { drawFn(mesh, model, material, color, flash, castsShadow); };
    const glm::mat4 I(1.0f);
    const snake::GameConfig& cfg = game.config();
    const snake::Board& board = game.board();
    (void)I;
    (void)cfg;
    (void)board;
    (void)shadowPass;

    // The snake. With connected edges it is drawn once per neighbouring copy
    // of the board, clipped to the board: it leaves on one side and comes
    // back on the other.
    const std::vector<glm::vec2> offsets = wrapOffsets();
    if (config_.wrap) {
        for (int i = 0; i < 4; ++i) glEnable(static_cast<GLenum>(GL_CLIP_DISTANCE0 + i));
        s.set("uClipBox", glm::vec3(0.5f * static_cast<float>(cfg.width), 0.5f * static_cast<float>(cfg.height), 1.0f));
    }
    // The snakes (two in a two players game), each with its own skin.
    for (cur_ = 0; cur_ < lookCount_; ++cur_) {
        if (!shadowPass) {
            s.set("uSpecies", cur_ == 0 ? species_ : species2_);
            s.set("uIris", cur_ == 0 ? iris_ : iris2_);
        }
        const float flash = game.players() == 1 || game.loser() == cur_ ? flash_ : 0.0f;
        if (!shadowPass) {
            s.set("uSkinWet", L().wet);
            s.set("uSkinDust", L().dust);
            s.set("uSkinSnow", L().snow);
            s.set("uScare", L().scared);
        }
        if (!shadowPass) s.set("uShed", shed_);
        const float headScale = 1.0f - smoothstep(0.85f, 1.0f, L().style.crumble);
        for (const glm::vec2& o : offsets) {
            const glm::mat4 T = glm::translate(I, glm::vec3(o, 0.0f));
            if (!L().body.empty()) draw(L().body, T, shaders::kMatSkin, glm::vec3(1.0f), flash);
            if (headScale <= 0.01f) continue;

            const glm::mat4 head = T * headTransform(headScale);
            draw(head_, head, shaders::kMatHead, glm::vec3(1.0f), flash);

            for (float side : { -1.0f, 1.0f }) {
                const glm::vec3 local(kEyeLocal.x, kEyeLocal.y * side, kEyeLocal.z);
                // Eyelids: a yawn, or drowsiness on a quiet night.
                const float lid = std::max(0.7f * yawn_, 0.5f * sleepy_);
                const glm::mat4 eyeModel = glm::scale(glm::translate(head, local), glm::vec3(1.0f, 1.0f, 1.0f - lid));
                if (!shadowPass) {
                    glm::vec3 look = glm::normalize(glm::mat3(head) * glm::vec3(0.55f, side, 0.25f));
                    if (L().lookUp > 0.01f) {
                        // The pupils follow the eagle.
                        const glm::vec3 eye(eyeModel[3]);
                        look = glm::normalize(glm::mix(look, glm::normalize(eaglePos_ - eye), 0.75f * L().lookUp));
                    }
                    s.set("uEyeForward", look);
                    s.set("uEyeUp", glm::normalize(glm::mat3(head) * glm::vec3(0.0f, 0.0f, 1.0f)));
                }
                draw(eye_, eyeModel, shaders::kMatEye, glm::vec3(1.0f), 0.0f, false);
            }

            if (L().tongueT >= 0.0f) {
                // Slides out of the mouth, flickers, and goes back in.
                const float ext = std::sin(kPi * L().tongueT);
                glm::mat4 t = glm::translate(head, kSnoutLocal + glm::vec3((ext - 1.0f) * 0.22f, 0.0f, 0.0f));
                t = glm::rotate(t, 0.18f * std::sin(L().tongueT * 40.0f) * ext, glm::vec3(0, 0, 1));
                t = glm::rotate(t, 0.10f + 0.15f * std::sin(L().tongueT * 33.0f) * ext, glm::vec3(0, 1, 0));
                draw(tongue_, t, shaders::kMatPlain, kTongueColor, 0.0f, false);
            }
        }
        if (!shadowPass) s.set("uShed", 0.0f);

        // Going down a wall, the snake abseils: a rope tied at the top.
        if (L().rappel > 0.02f && !board.hasLadders() && headScale > 0.01f) {
            // A loop around the neck, and the rope from its outer side.
            glm::vec3 T, up;
            const glm::vec3 neckLine = L().path.point(0.32f, &T, &up);
            const float R = L().style.radius * 0.95f + 0.03f;
            const glm::vec3 neck = neckLine + up * (R * 0.85f - SnakePath::kLift + L().style.headLift * 0.7f);
            const glm::vec3 end = neck + up * R;
            const glm::vec3 d = L().ropeAnchor - end;
            const float len = glm::length(d);
            if (len > 0.25f) {
                const glm::vec3 z = d / len;
                const glm::vec3 x = glm::normalize(glm::cross(std::fabs(z.z) < 0.9f ? glm::vec3(0, 0, 1) : glm::vec3(1, 0, 0), z));
                const glm::vec3 y = glm::cross(z, x);
                const float r = 0.024f * std::min(1.0f, L().rappel * 1.5f);
                glm::mat4 m(1.0f);
                m[0] = glm::vec4(x * r, 0.0f);
                m[1] = glm::vec4(y * r, 0.0f);
                m[2] = glm::vec4(z * len, 0.0f);
                m[3] = glm::vec4(end, 1.0f);
                const glm::vec3 hemp(0.62f, 0.45f, 0.24f);
                draw(rope_, m, shaders::kMatPlain, hemp);
                // The piton.
                draw(bead_, glm::scale(glm::translate(I, L().ropeAnchor), glm::vec3(0.06f)), shaders::kMatPlain, glm::vec3(0.55f, 0.56f, 0.6f));
                // The loop around the neck: a ring across the body.
                glm::vec3 a = glm::normalize(glm::cross(T, up));
                glm::mat4 loop(1.0f);
                loop[0] = glm::vec4(a * R, 0.0f);
                loop[1] = glm::vec4(up * R * 0.88f, 0.0f);
                loop[2] = glm::vec4(T * R, 0.0f);
                loop[3] = glm::vec4(neck, 1.0f);
                draw(ring_, loop, shaders::kMatPlain, hemp);
            }
        }
    }
    cur_ = 0;
    if (!shadowPass) {
        s.set("uSpecies", species_);
        s.set("uIris", iris_);
        s.set("uSkinWet", 0.0f);
        s.set("uSkinDust", 0.0f);
        s.set("uSkinSnow", 0.0f);
        s.set("uScare", 0.0f);
    }

    if (config_.wrap) {
        for (int i = 0; i < 4; ++i) glDisable(static_cast<GLenum>(GL_CLIP_DISTANCE0 + i));
        s.set("uClipBox", glm::vec3(0.0f));
    }
}

} // namespace render
