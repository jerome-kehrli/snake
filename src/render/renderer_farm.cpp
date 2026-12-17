// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// The renderer: the farm around the board. Cows in a fenced paddock, sheep in
// another, two horses wandering in the meadow. A handful of draws for each
// animal (body, neck, head, tail, the legs), none for those out of sight.

#include "render/renderer.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

#include "render/shaders.h"
#include "render/renderer_internal.h"

namespace render {

namespace {

// The coats: cows black and white, brown and white, or plain brown; white or
// black sheep; a chestnut and a bay horse. (patches: colour, or none)
struct Coat { glm::vec3 coat; glm::vec3 patch; bool patches; glm::vec3 legs; };
Coat coatOf(const farm::Animal& a)
{
    switch (a.species) {
    case farm::Species::Cow:
        if (a.coat == 0) return { { 0.93f, 0.91f, 0.87f }, { 0.06f, 0.055f, 0.05f }, true, { 0.93f, 0.91f, 0.87f } };
        if (a.coat == 1) return { { 0.50f, 0.29f, 0.15f }, { 0.93f, 0.91f, 0.86f }, true, { 0.50f, 0.29f, 0.15f } };
        return { { 0.62f, 0.44f, 0.27f }, glm::vec3(0.0f), false, { 0.55f, 0.39f, 0.24f } };
    case farm::Species::Sheep: {
        const glm::vec3 wool = a.coat == 1 ? glm::vec3(0.16f, 0.14f, 0.13f) : glm::vec3(0.84f, 0.82f, 0.75f) * (0.96f + 0.06f * a.seed);
        return { wool, glm::vec3(0.0f), false, { 0.08f, 0.07f, 0.06f } };
    }
    default:
        if (a.coat == 0) return { { 0.50f, 0.27f, 0.13f }, glm::vec3(0.0f), false, { 0.50f, 0.27f, 0.13f } };
        return { { 0.40f, 0.22f, 0.12f }, glm::vec3(0.0f), false, { 0.30f, 0.17f, 0.09f } };
    }
}

} // namespace

void Renderer::buildFarm()
{
    using namespace scenery;
    if (farmMeshes_[0].body.empty()) {
        // The shapes never change: built once.
        for (int s = 0; s < farm::kSpeciesCount; ++s) {
            const farm::AnimalMeshes m = farm::buildAnimal(static_cast<farm::Species>(s));
            FarmMeshes& f = farmMeshes_[s];
            f.body.upload(m.body);
            f.neck.upload(m.neck);
            f.head.upload(m.head);
            f.tail.upload(m.tail);
            f.upper.upload(m.upper);
            f.lower.upload(m.lower);
        }
    }
    const Layout& l = scenery_;
    if (!l.farm) {
        herd_.clear();
        return;
    }
    // Room for the paddocks: no tree nor rock inside the fences.
    trees_.erase(std::remove_if(trees_.begin(), trees_.end(),
                                [&l](const TreeInstance& t) {
                                    const float m = 0.7f + 0.6f * t.scale;
                                    return paddockInside(l.cows, t.pos) > -m || paddockInside(l.sheep, t.pos) > -m;
                                }),
                 trees_.end());
    rocks_.erase(std::remove_if(rocks_.begin(), rocks_.end(),
                                [&l](const RockInstance& r) {
                                    const glm::vec2 c(r.model[3]);
                                    const float m = 0.3f + glm::length(glm::vec3(r.model[0]));
                                    return paddockInside(l.cows, c) > -m || paddockInside(l.sheep, c) > -m;
                                }),
                 rocks_.end());
    fences_[0].upload(farm::buildFence(l.cows, 2, l.seed));
    fences_[1].upload(farm::buildFence(l.sheep, 3, l.seed + 7u));
    // The horses go round the trees and the rocks that are left.
    std::vector<Obstacle> obstacles;
    for (const TreeInstance& t : trees_) obstacles.push_back(Obstacle{ t.pos, 0.45f * t.scale });
    for (const RockInstance& r : rocks_) obstacles.push_back(Obstacle{ glm::vec2(r.model[3]), 0.2f + glm::length(glm::vec3(r.model[0])) });
    const glm::vec2 half(0.5f * static_cast<float>(board_.width()) + kWallThickness,
                         0.5f * static_cast<float>(board_.height()) + kWallThickness);
    herd_.init(l, half, obstacles);
}

void Renderer::updateFarm(float dt, const snake::Game& game)
{
    if (game.paused()) return;
    farm::Herd::Conditions c;
    c.night = night_;
    c.rain = weather_.rain();
    c.snow = weather_.snow();
    c.windDir = wind_.direction();
    c.wind = wind_.strength();
    herd_.update(dt, c);
    addFarmPrints();
}

bool Renderer::takeFarmCall(int* kind, float* volume, float* pan)
{
    farm::Species s;
    glm::vec2 at;
    if (!herd_.takeCall(&s, &at)) return false;
    const glm::vec3 p(at, 1.0f);
    *kind = static_cast<int>(s);
    *pan = screenPan(p);
    // Fainter far from the camera.
    const float d = view_ ? glm::length(view_->position() - p) : 20.0f;
    *volume = glm::clamp(6.0f / (6.0f + d), 0.1f, 1.0f);
    return true;
}

void Renderer::watchFarm(Camera::Input& ci) const
{
    const scenery::Layout& l = scenery_;
    auto toward = [](const glm::vec2& from, const glm::vec2& to) {
        const glm::vec2 d = to - from;
        return glm::length(d) > 1e-3f ? glm::vec3(glm::normalize(d), 0.0f) : glm::vec3(0.0f, -1.0f, 0.0f);
    };
    if (watchScenery_ == 5 || watchScenery_ == 6) {
        const scenery::Paddock& p = watchScenery_ == 5 ? l.cows : l.sheep;
        ci.head = glm::vec3(p.centre, 0.5f);
        ci.headForward = toward(p.centre, glm::vec2(0.0f));
        ci.portraitScale = watchScenery_ == 5 ? 4.6f : 3.6f;
        return;
    }
    for (const farm::Animal& a : herd_.animals())
        if (a.species == farm::Species::Horse) {
            ci.head = glm::vec3(a.pos, 0.9f);
            ci.headForward = toward(a.pos, glm::vec2(0.0f));
            ci.portraitScale = 2.6f;
            return;
        }
}

void Renderer::drawFarm(Shader& s, bool shadowPass, const DrawFn& drawFn)
{
    const scenery::Layout& l = scenery_;
    if (!l.farm) return;
    const glm::mat4& viewProj = shadowPass ? lightViewProj_ : lastViewProj_;
    const glm::mat4 I(1.0f);
    // The fences: weathered wood.
    const scenery::Paddock* pens[2] = { &l.cows, &l.sheep };
    const glm::vec3 wood[2] = { { 0.50f, 0.40f, 0.29f }, { 0.56f, 0.53f, 0.48f } };
    for (int k = 0; k < 2; ++k) {
        const float r = glm::length(pens[k]->half) + 0.2f;
        if (boxVisible(viewProj, glm::vec3(pens[k]->centre - glm::vec2(r), 0.0f), glm::vec3(pens[k]->centre + glm::vec2(r), farm::kFenceHeight + 0.1f)))
            drawFn(fences_[k], I, shaders::kMatFarm, wood[k], 0.0f, true);
    }
    // The animals.
    for (const farm::Animal& a : herd_.animals()) {
        const farm::Skeleton& k = farm::skeleton(a.species);
        const float r = k.reach * a.size;
        if (!boxVisible(viewProj, glm::vec3(a.pos - glm::vec2(r), 0.0f), glm::vec3(a.pos + glm::vec2(r), 1.7f * a.size))) continue;
        const FarmMeshes& m = farmMeshes_[static_cast<int>(a.species)];
        const farm::Pose p = farm::pose(a, time_);
        const Coat c = coatOf(a);
        if (!shadowPass) s.set("uHide", glm::vec4(c.patch, c.patches ? 1.0f + 5.0f * a.seed : 0.0f));
        drawFn(m.body, p.body, shaders::kMatFarm, c.coat, 0.0f, true);
        drawFn(m.neck, p.neck, shaders::kMatFarm, c.coat, 0.0f, true);
        drawFn(m.head, p.head, shaders::kMatFarm, c.coat, 0.0f, true);
        if (!shadowPass) s.set("uHide", glm::vec4(0.0f));
        drawFn(m.tail, p.tail, shaders::kMatFarm, c.coat, 0.0f, true);
        for (int i = 0; i < 4; ++i) {
            drawFn(m.upper, p.upper[i], shaders::kMatFarm, c.legs, 0.0f, true);
            drawFn(m.lower, p.lower[i], shaders::kMatFarm, c.legs, 0.0f, true);
        }
    }
}

void Renderer::drawFarmShadows(const std::function<void(const glm::vec2&, const glm::vec2&, float, float)>& decal) const
{
    // A soft shade on the grass under each animal (beyond the reach of the
    // shadow map, it is what sets them on the ground).
    for (const farm::Animal& a : herd_.animals()) {
        const farm::Skeleton& k = farm::skeleton(a.species);
        const float r = k.reach * a.size;
        if (!boxVisible(lastViewProj_, glm::vec3(a.pos - glm::vec2(r), 0.0f), glm::vec3(a.pos + glm::vec2(r), 0.2f))) continue;
        const glm::vec2 size = glm::vec2(2.6f, 1.2f) * k.radius * a.size * (1.0f + 0.15f * a.lie);
        decal(a.pos, size, a.yaw, 0.22f + 0.1f * a.lie);
    }
}

} // namespace render
