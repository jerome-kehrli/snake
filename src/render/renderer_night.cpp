// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// The renderer: life in the sky (starlings, geese, bats), the frogs' chorus
// on rainy nights, the owl on its branch, and the fish in the flood.

#include "render/renderer.h"

#include <algorithm>
#include <cmath>
#include <string>

#include <glm/gtc/matrix_transform.hpp>

#include "render/geometry.h"
#include "render/renderer_internal.h"
#include "render/shaders.h"

namespace render {

namespace {
// The owl sitting: scale of the model, and its height (feet to the top of the head).
constexpr float kOwlScale = 1.15f;
constexpr float kOwlHeight = 0.39f * kOwlScale;
} // namespace

bool Renderer::startLife(const std::string& name)
{
    if (name == "starlings") skyLife_.force(SkyLife::Kind::Starlings);
    else if (name == "geese") skyLife_.force(SkyLife::Kind::Geese);
    else if (name == "bats") skyLife_.force(SkyLife::Kind::Bats);
    else if (name == "chorus") chorus_.force();
    else return false;
    return true;
}

bool Renderer::takeHonk(float* pan)
{
    glm::vec3 at;
    if (!skyLife_.takeHonk(&at)) return false;
    if (pan) *pan = screenPan(at);
    return true;
}

bool Renderer::takeChorus(float* pan)
{
    glm::vec3 at;
    if (!chorus_.takeChorus(&at)) return false;
    if (pan) *pan = screenPan(at);
    return true;
}

bool Renderer::owlPerch(float* x, float* y, float* z) const
{
    if (!owl_.hasPerch()) return false;
    // The game counts in cells from a corner of the board.
    *x = owl_.perch().x + 0.5f * static_cast<float>(board_.width());
    *y = owl_.perch().y + 0.5f * static_cast<float>(board_.height());
    *z = owl_.perch().z + 0.12f;
    return true;
}

void Renderer::updateNightLife(float dt, const snake::Game& game)
{
    // The owl's tree: a round one, the closest to the board (chosen again
    // when the board changes).
    if (owlBoard_ != boardRevision_ && !trees_.empty()) {
        owlBoard_ = boardRevision_;
        const float hw = 0.5f * static_cast<float>(board_.width());
        const float hh = 0.5f * static_cast<float>(board_.height());
        const TreeInstance* best = nullptr;
        float bestDist = 1e9f;
        for (const TreeInstance& t : trees_) {
            if (!treeTypes_[static_cast<size_t>(t.type)].round) continue;
            const float d = std::max(std::fabs(t.pos.x) - hw, std::fabs(t.pos.y) - hh);
            if (d < bestDist) {
                bestDist = d;
                best = &t;
            }
        }
        if (best) {
            // Under the crown (where its leaves start: the same tree is
            // built again to know), at the end of a branch towards the board.
            const geometry::TreeMeshes shape = geometry::tree(geometry::TreeKind::Round, static_cast<unsigned>(best->type) + 1u);
            float crown = shape.height;
            for (const Vertex& v : shape.foliage.vertices) crown = std::min(crown, v.position.z);
            const glm::vec2 in = glm::length(best->pos) > 1e-3f ? -glm::normalize(best->pos) : glm::vec2(1.0f, 0.0f);
            const float z = std::max(0.35f, crown * best->scale - kOwlHeight - 0.05f);
            owl_.setPerch(glm::vec3(best->pos + in * 0.6f * best->scale, z), std::atan2(in.y, in.x));
            owlTrunk_ = glm::vec3(best->pos, z - 0.1f * best->scale);
        }
    }
    const snake::Eagle& e = game.eagle();
    owl_.update(dt, night_, e.active && e.owl, headPosition());

    NightChorus::Conditions nc;
    nc.night = night_;
    nc.rain = weather_.rain();
    nc.boardHalf = glm::vec2(0.5f * static_cast<float>(board_.width()), 0.5f * static_cast<float>(board_.height()));
    nc.wall = board_.wrap() ? 0.07f : kWallThickness;
    nc.groundZ = [this](const glm::vec2& p) { return groundZ(p); };
    nc.snakeHead = headPosition();
    chorus_.update(dt, nc);

    SkyLife::Conditions sc;
    sc.night = night_;
    sc.daylight = clock_.daylight();
    {
        // The evening: from an hour before sunset to half an hour after.
        const float h = clock_.hour();
        const float set = clock_.sunset();
        sc.dusk = smoothstep(set - 1.3f, set - 0.5f, h) * (1.0f - smoothstep(set + 0.2f, set + 0.7f, h));
    }
    sc.season = season_;
    sc.rain = weather_.rain();
    sc.snow = weather_.snow();
    sc.cameraPos = view_->position();
    sc.cameraForward = view_->target() - view_->position();
    {
        const glm::mat4 v = view_->view();
        sc.cameraUp = glm::vec3(v[0][1], v[1][1], v[2][1]);
        sc.tanHalfFov = std::tan(0.5f * view_->fovY());
    }
    sc.extent = 0.5f * static_cast<float>(std::max(board_.width(), board_.height()));
    for (int i = 0; i < 4; ++i) {
        sc.lamps[i] = lamps_[i].head;
        sc.lampOn[i] = lamps_[i].level;
    }
    sc.detail = quality_ == Quality::High ? 1.0f : quality_ == Quality::Medium ? 0.5f : 0.0f;
    skyLife_.update(dt, sc);

    // A fish leaping out of the flood: drops where it breaks the surface,
    // and where it falls back (see drawFish for the leaps).
    const std::vector<snake::Bonus>& fish = game.fish();
    for (size_t i = 0; i < fish.size(); ++i) {
        const snake::Bonus& f = fish[i];
        if (!f.active || game.flood() <= 0.35f) continue;
        const float cycle = std::fmod(f.age + static_cast<float>(i * 3), 7.0f);
        if ((cycle < dt && cycle >= 0.0f) || (cycle >= 0.6f && cycle < 0.6f + dt)) {
            const glm::vec3 p = glm::mix(cellBase(game.board(), f.from), cellBase(game.board(), f.cell), std::min(1.0f, f.moveT));
            for (int k = 0; k < 3; ++k) particles_.splash(p + glm::vec3(0.0f, 0.0f, 0.03f));
        }
    }
}

void Renderer::watchNightLife(const snake::Game& game, Camera::Input& ci) const
{
    const auto look = [&ci](const glm::vec3& at, float yaw, float scale) {
        ci.head = at;
        ci.headForward = glm::vec3(std::cos(yaw), std::sin(yaw), 0.0f);
        ci.portraitScale = scale;
        ci.headUp = glm::vec3(0, 0, 1);
        ci.headMotion = ci.headForward;
    };
    if (!game.fish().empty() && game.fish().front().active) {
        const snake::Bonus& f = game.fish().front();
        look(cellBase(board_, f.cell) + glm::vec3(0.0f, 0.0f, 0.05f), std::atan2(static_cast<float>(snake::dirY(f.facing)), static_cast<float>(snake::dirX(f.facing))),
             1.3f);
    } else if (chorus_.active() && !chorus_.frogs().empty()) {
        const NightChorus::Frog& f = chorus_.frogs().front();
        look(f.pos + glm::vec3(0.0f, 0.0f, 0.1f), f.yaw, 0.8f);
    } else if (owl_.visible()) {
        look(owl_.position() + glm::vec3(0.0f, 0.0f, 0.4f), owl_.yaw(), 1.6f);
    }
}

void Renderer::drawSkyLife(const glm::mat4& viewProj)
{
    if (!skyLife_.anyActive()) return;
    SkyLife::Light l;
    l.cameraPos = view_->position();
    l.sunDir = lightDir_;
    l.sunColor = lightColor_;
    l.ambient = skyColor_;
    l.fogColor = fogColor_;
    l.fogDensity = fogDensity_;
    l.fogStart = extent_ + std::max(6.0f, 26.0f - 70.0f * std::max(0.0f, fogDensity_ - 0.05f));
    for (int i = 0; i < 4; ++i) {
        l.lamps[i] = lamps_[i].head - glm::vec3(0.0f, 0.0f, 0.1f);
        l.lampOn[i] = lamps_[i].level;
    }
    l.lampColor = glm::vec3(1.0f, 0.74f, 0.45f) * 4.2f;
    skyLife_.draw(viewProj, l);
}

void Renderer::drawVocalSac(const glm::mat4& frog, float sac, const DrawFn& draw)
{
    // Under the chin, a pale bubble of skin blown up as it croaks.
    if (sac <= 0.02f) return;
    const glm::vec3 size = glm::mix(glm::vec3(0.03f, 0.04f, 0.022f), glm::vec3(0.075f, 0.09f, 0.062f), sac);
    const glm::mat4 m = glm::scale(glm::translate(frog, glm::vec3(0.135f + 0.02f * sac, 0.0f, 0.045f + 0.012f * sac)), size);
    draw(bead_, m, shaders::kMatPlain, glm::vec3(0.86f, 0.82f, 0.58f), 0.0f, false);
}

void Renderer::drawNightLife(Shader& s, bool shadowPass, const snake::Game& game, const DrawFn& draw)
{
    (void)game;
    const glm::mat4 I(1.0f);
    // The frogs' chorus, in the grass along the walls.
    if (chorus_.active() && !shadowPass && !reflectionPass_) {
        s.set("uGloss", 0.3f + 0.7f * weather_.rain());
        for (const NightChorus::Frog& f : chorus_.frogs()) {
            if (f.present <= 0.01f) continue;
            if (!boxVisible(lastViewProj_, f.pos - glm::vec3(0.3f), f.pos + glm::vec3(0.3f))) continue;
            const float rise = -0.2f * (1.0f - f.present);
            glm::mat4 m = glm::translate(I, f.pos + glm::vec3(0.0f, 0.0f, rise));
            m = glm::rotate(m, f.yaw, glm::vec3(0, 0, 1));
            // The body heaves as the sac fills.
            m = glm::scale(m, glm::vec3(1.1f) * glm::vec3(1.0f, 1.0f + 0.05f * f.sac, 1.0f - 0.04f * f.sac));
            draw(frogBody_, m, shaders::kMatPlain, glm::vec3(0.26f, 0.50f, 0.17f), 0.0f, false);
            for (float side : { -1.0f, 1.0f }) {
                const glm::mat4 eyeM = glm::translate(m, glm::vec3(0.12f, 0.055f * side, 0.14f));
                draw(bead_, glm::scale(eyeM, glm::vec3(0.035f)), shaders::kMatPlain, glm::vec3(0.85f, 0.75f, 0.2f), 0.0f, false);
                draw(bead_, glm::scale(glm::translate(eyeM, glm::vec3(0.022f, 0.006f * side, 0.008f)), glm::vec3(0.018f)), shaders::kMatPlain,
                     glm::vec3(0.02f), 0.0f, false);
            }
            drawVocalSac(m, f.sac, draw);
        }
        s.set("uGloss", 0.0f);
    }

    // The owl's branch, from the trunk out under the crown (there by day
    // too), and the owl on it (or flying back to it).
    if (!owl_.hasPerch() || reflectionPass_) return;
    const bool branchSeen = boxVisible(lastViewProj_, owl_.perch() - glm::vec3(1.0f), owl_.perch() + glm::vec3(1.0f));
    if (branchSeen) {
        const glm::vec3 a = owlTrunk_;
        const glm::vec3 b = owl_.perch() + (owl_.perch() - owlTrunk_) * 0.2f;
        const glm::vec3 d = b - a;
        const glm::vec3 z = glm::normalize(d);
        const glm::vec3 x = glm::normalize(glm::cross(std::fabs(z.z) < 0.9f ? glm::vec3(0, 0, 1) : glm::vec3(1, 0, 0), z));
        glm::mat4 m(1.0f);
        m[0] = glm::vec4(x * 0.035f, 0.0f);
        m[1] = glm::vec4(glm::cross(z, x) * 0.035f, 0.0f);
        m[2] = glm::vec4(d, 0.0f);
        m[3] = glm::vec4(a, 1.0f);
        draw(rope_, m, shaders::kMatBark, glm::vec3(1.0f), 0.0f, true);
    }
    if (owl_.visible()) {
        const glm::vec3 at = owl_.position();
        if (!branchSeen && !owl_.returning()) return;
        const glm::vec3 brown(0.46f, 0.34f, 0.22f);
        const glm::vec3 dark(0.30f, 0.22f, 0.14f);
        const glm::vec3 face(0.86f, 0.80f, 0.68f);
        auto part = [&](const glm::mat4& base, const glm::vec3& c, const glm::vec3& size, int material, const glm::vec3& color) {
            draw(bead_, glm::scale(glm::translate(base, c), size), material, color, 0.0f, false);
        };
        if (owl_.returning()) {
            // Gliding in, a few beats as it comes.
            const float t = owl_.time();
            glm::mat4 m = glm::translate(I, at);
            m = glm::rotate(m, owl_.flightYaw(), glm::vec3(0, 0, 1));
            m = glm::scale(m, glm::vec3(1.5f));
            part(m, { 0.0f, 0.0f, 0.0f }, { 0.25f, 0.10f, 0.095f }, shaders::kMatFur, brown);
            part(m, { 0.22f, 0.0f, 0.06f }, glm::vec3(0.12f), shaders::kMatFur, brown);
            part(m, { 0.30f, 0.0f, 0.06f }, { 0.04f, 0.10f, 0.09f }, shaders::kMatFur, face);
            const float flap = 0.5f * std::sin(t * 7.0f);
            for (float sd : { -1.0f, 1.0f }) {
                glm::mat4 w = glm::rotate(glm::translate(m, glm::vec3(0.02f, 0.07f * sd, 0.03f)), -flap * sd, glm::vec3(1, 0, 0));
                part(w, { -0.02f, 0.24f * sd, 0.0f }, { 0.13f, 0.25f, 0.022f }, shaders::kMatFur, brown);
                part(w, { -0.05f, 0.58f * sd, 0.0f }, { 0.10f, 0.18f, 0.018f }, shaders::kMatFur, dark);
            }
            return;
        }
        // Sitting: upright, round, the wings folded; the head turns (far:
        // owls look right behind them) and the eyes blink slowly.
        glm::mat4 m = glm::translate(I, at);
        m = glm::rotate(m, owl_.yaw(), glm::vec3(0, 0, 1));
        m = glm::scale(m, glm::vec3(kOwlScale));
        const float breathe = 1.0f + 0.02f * std::sin(owl_.time() * 1.7f);
        part(m, { 0.0f, 0.0f, 0.12f }, glm::vec3(0.10f, 0.095f, 0.15f) * breathe, shaders::kMatFur, brown);
        part(m, { 0.035f, 0.0f, 0.11f }, { 0.07f, 0.075f, 0.11f }, shaders::kMatFur, glm::vec3(0.62f, 0.50f, 0.36f));   // pale breast
        for (float sd : { -1.0f, 1.0f })
            part(glm::rotate(glm::translate(m, glm::vec3(-0.015f, 0.085f * sd, 0.11f)), 0.12f * sd, glm::vec3(1, 0, 0)), { 0.0f, 0.0f, 0.0f },
                 { 0.09f, 0.03f, 0.13f }, shaders::kMatFur, dark);   // folded wings
        part(m, { -0.07f, 0.0f, 0.0f }, { 0.05f, 0.05f, 0.08f }, shaders::kMatFur, dark);   // tail, hanging
        for (float sd : { -1.0f, 1.0f })
            part(m, { 0.03f, 0.035f * sd, -0.005f }, { 0.03f, 0.018f, 0.014f }, shaders::kMatPlain, glm::vec3(0.35f, 0.30f, 0.22f));   // talons
        glm::mat4 h = glm::translate(m, glm::vec3(0.0f, 0.0f, 0.29f));
        h = glm::rotate(h, owl_.headYaw(), glm::vec3(0, 0, 1));
        part(h, { 0.0f, 0.0f, 0.0f }, glm::vec3(0.095f, 0.10f, 0.085f), shaders::kMatFur, brown);
        part(h, { 0.06f, 0.0f, -0.005f }, { 0.04f, 0.085f, 0.07f }, shaders::kMatFur, face);   // the facial disc
        const float open = 1.0f - owl_.blink();
        for (float sd : { -1.0f, 1.0f }) {
            part(h, { 0.09f, 0.032f * sd, 0.012f }, glm::vec3(0.022f, 0.022f, 0.022f * std::max(0.08f, open)), shaders::kMatPlain,
                 glm::vec3(0.98f, 0.62f, 0.10f) * (0.3f + 0.7f * open));
            if (open > 0.3f)
                part(h, { 0.105f, 0.032f * sd, 0.012f }, glm::vec3(0.011f, 0.011f, 0.011f * open), shaders::kMatPlain, glm::vec3(0.02f));
        }
        part(h, { 0.10f, 0.0f, -0.015f }, { 0.016f, 0.01f, 0.02f }, shaders::kMatPlain, glm::vec3(0.35f, 0.30f, 0.25f));   // beak
    }
}

void Renderer::drawFish(const snake::Game& game)
{
    // Small fish darting about in the flood, just under the surface (seen
    // through it: a little transparent), now and then one leaps out.
    const std::vector<snake::Bonus>& fish = game.fish();
    if (fish.empty() || game.flood() <= 0.35f) return;
    const snake::Board& board = game.board();
    auto draw = [&](const Mesh& mesh, const glm::mat4& model, const glm::vec3& color, float alpha) {
        lit_.set("uModel", model);
        lit_.set("uNormalMat", normalMatrix(model));
        lit_.set("uMaterial", static_cast<int>(shaders::kMatPlain));
        lit_.set("uColor", color);
        lit_.set("uFlash", 0.0f);
        lit_.set("uAlpha", alpha);
        mesh.draw();
    };
    lit_.set("uGloss", 0.8f);
    const glm::mat4 I(1.0f);
    for (const snake::Bonus& f : fish) {
        if (!f.active) continue;
        const float t = smoothstep(0.0f, 1.0f, f.moveT);
        const glm::vec3 a = cellBase(board, f.from);
        const glm::vec3 b = cellBase(board, f.cell);
        const glm::vec3 dir = glm::length(b - a) > 1e-3f ? glm::normalize(b - a)
                                                         : glm::vec3(static_cast<float>(snake::dirX(f.facing)), static_cast<float>(snake::dirY(f.facing)), 0.0f);
        // A leap now and then (from its age: every fish its own moment).
        const float cycle = std::fmod(f.age + static_cast<float>((&f - fish.data()) * 3), 7.0f);   // (same as updateNightLife)
        const float leap = cycle < 0.6f ? std::sin(kPi * cycle / 0.6f) : 0.0f;
        // Hovering, the body sways; it wriggles hard when it darts.
        const float darting = 1.0f - t * t;
        const float wiggle = std::sin(time_ * (darting > 0.1f ? 30.0f : 7.0f) + static_cast<float>(f.cell.x)) * (0.15f + 0.35f * darting);
        glm::vec3 at = glm::mix(a, b, t) + glm::vec3(0.12f * std::sin(time_ * 0.7f + f.age), 0.12f * std::cos(time_ * 0.6f + f.age), 0.0f) * (1.0f - darting);
        at.z += 0.035f + 0.45f * leap;
        if (!boxVisible(lastViewProj_, at - glm::vec3(0.3f), at + glm::vec3(0.3f))) continue;
        glm::mat4 m = glm::translate(I, at);
        m = glm::rotate(m, std::atan2(dir.y, dir.x) + 0.25f * wiggle, glm::vec3(0, 0, 1));
        m = glm::rotate(m, leap > 0.0f ? -1.2f * std::cos(kPi * cycle / 0.6f) : 0.0f, glm::vec3(0, 1, 0));
        m = glm::scale(m, glm::vec3(1.6f));
        const float alpha = leap > 0.05f ? 1.0f : 0.78f;
        // A silvery body, olive on the back; a forked tail; a fin on top.
        draw(bead_, glm::scale(m, glm::vec3(0.15f, 0.04f, 0.05f)), glm::vec3(0.55f, 0.60f, 0.58f), alpha);
        draw(bead_, glm::scale(glm::translate(m, glm::vec3(0.0f, 0.0f, 0.02f)), glm::vec3(0.12f, 0.03f, 0.03f)), glm::vec3(0.22f, 0.27f, 0.16f), alpha);
        glm::mat4 tail = glm::translate(m, glm::vec3(-0.15f, 0.0f, 0.0f));
        tail = glm::rotate(tail, wiggle * 1.6f, glm::vec3(0, 0, 1));
        draw(bead_, glm::scale(glm::translate(tail, glm::vec3(-0.035f, 0.0f, 0.0f)), glm::vec3(0.04f, 0.008f, 0.045f)), glm::vec3(0.42f, 0.46f, 0.40f),
             alpha);
        draw(bead_, glm::scale(glm::translate(m, glm::vec3(0.0f, 0.0f, 0.05f)), glm::vec3(0.04f, 0.006f, 0.022f)), glm::vec3(0.25f, 0.28f, 0.2f), alpha);
        for (float sd : { -1.0f, 1.0f })
            draw(bead_, glm::scale(glm::translate(m, glm::vec3(0.11f, 0.022f * sd, 0.012f)), glm::vec3(0.01f)), glm::vec3(0.02f), alpha);
    }
    lit_.set("uGloss", 0.0f);
    lit_.set("uAlpha", 1.0f);
}

} // namespace render
