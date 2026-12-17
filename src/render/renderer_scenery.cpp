// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// The renderer: the scenery around the board. A cottage at the edge of the
// forest (its windows lit at night, smoke from the chimney), a pond in the
// meadow (reeds, lily pads, it freezes in winter), the glow of a town on the
// horizon at night, and a weather vane on one of the street lamps. (The farm
// animals and their paddocks: renderer_farm.cpp.)

#include "render/renderer.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

#include "render/geometry.h"
#include "render/shaders.h"
#include "render/renderer_internal.h"

namespace render {

namespace {

const glm::vec3 kTownColor(1.0f, 0.44f, 0.12f);

} // namespace

void Renderer::buildScenery()
{
    using namespace scenery;
    if (vaneArrow_.empty()) {
        // The shapes never change: built once.
        const CottageMeshes c = buildCottage();
        const MeshData* parts[6] = { &c.walls, &c.timber, &c.roof, &c.stone, &c.wood, &c.glass };
        for (int i = 0; i < 6; ++i) cottage_[i].upload(*parts[i]);
        chimneyTop_ = c.chimneyTop;
        cottageWindows_ = c.windows;
        cottageWindowNormals_ = c.windowNormals;
        vaneFixed_.upload(vaneFixed());
        vaneArrow_.upload(vaneArrow());
    }
    std::vector<Obstacle> trees;
    for (const TreeInstance& t : trees_) trees.push_back(Obstacle{ t.pos, 1.3f * t.scale });
    const glm::vec2 half(0.5f * static_cast<float>(board_.width()) + kWallThickness,
                         0.5f * static_cast<float>(board_.height()) + kWallThickness);
    scenery_ = place(scenerySeed_ * 31u + board_.revision(), half, trees);
    const Layout& l = scenery_;
    cottageModel_ = glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(l.cottage, 0.0f)), l.cottageYaw, glm::vec3(0, 0, 1));

    // Room for them: no tree nor rock in the cottage or in the water.
    trees_.erase(std::remove_if(trees_.begin(), trees_.end(),
                                [&l](const TreeInstance& t) {
                                    return nearCottage(l, t.pos, 0.6f + 0.6f * t.scale) || pondDepth(l, t.pos) > -0.9f - 0.5f * t.scale;
                                }),
                 trees_.end());
    rocks_.erase(std::remove_if(rocks_.begin(), rocks_.end(),
                                [&l](const RockInstance& r) {
                                    const glm::vec2 c(r.model[3]);
                                    const float size = glm::length(glm::vec3(r.model[0]));
                                    return nearCottage(l, c, 0.5f + size) || pondDepth(l, c) > -0.3f - size;
                                }),
                 rocks_.end());

    // The pond: stones on the shore (with the other rocks), the plants.
    PondPlants plants = buildPondPlants(l);
    std::mt19937 g(l.seed + 99u);
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    for (const glm::vec3& st : plants.stones) {
        glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(l.pond + glm::vec2(st), -0.03f));
        m = glm::rotate(m, u(g) * 2.0f * kPi, glm::vec3(0, 0, 1));
        m = glm::scale(m, glm::vec3(st.z * (1.0f + 0.4f * u(g)), st.z, st.z * (0.55f + 0.3f * u(g))));
        const glm::vec3 tint = u(g) < 0.6f ? glm::vec3(0.85f + 0.2f * u(g)) : glm::vec3(1.1f, 0.98f, 0.82f);
        rocks_.push_back({ static_cast<int>(g() % rockMeshes_.size()), m, tint });
    }
    for (int i = 0; i < 4; ++i) {
        reeds_[i].upload(plants.reeds[i]);
        cattails_[i].upload(plants.cattails[i]);
    }
    lilyPads_.upload(plants.pads);
    lilyPetals_.upload(plants.petals);
    lilyHearts_.upload(plants.hearts);

    // The paddocks and their animals, the horses.
    buildFarm();

    // What the animals of the forest go round in the meadow: the trunks
    // (not the crowns), the rocks (the big ones as surely as the trunks, not
    // the pebbles).
    meadowObstacles_ = MeadowObstacles();
    for (const TreeInstance& t : trees_) meadowObstacles_.firm.push_back(Obstacle{ t.pos, 0.14f * t.scale });
    for (const RockInstance& r : rocks_) {
        const float reach = glm::max(glm::length(glm::vec2(r.model[0])), glm::length(glm::vec2(r.model[1])))
                          * (static_cast<size_t>(r.mesh) < rockReach_.size() ? rockReach_[static_cast<size_t>(r.mesh)] : 1.0f);
        if (reach < 0.12f) continue;
        (reach >= 0.45f ? meadowObstacles_.firm : meadowObstacles_.loose).push_back(Obstacle{ glm::vec2(r.model[3]), reach });
    }
    ways_.clear();   // (planned again round all this)
}

void Renderer::updateScenery(float dt, const snake::Game& game)
{
    if (!scenery_.valid) return;
    const float rain = weather_.rain();
    const float clouds = weather_.clouds();
    vane_.update(dt, wind_.direction(), wind_.strength());
    // The windows: a warm light at dusk, the fire flickering in the hearth.
    const float want = scenery::windowLight(night_, clouds, rain);
    windowLight_ += (want - windowLight_) * std::min(1.0f, dt * 0.8f);
    townGlow_ = scenery::townGlow(night_, clouds, rain);
    const float freeze = std::max(scenery::pondFreeze(season_, weather_.snowCover()), game.frozen() ? 1.0f : 0.0f);
    pondIce_ += (freeze - pondIce_) * std::min(1.0f, dt * 0.2f);
    pondDrop_ += (scenery::pondDrop(season_) - pondDrop_) * std::min(1.0f, dt * 0.1f);
    updateFarm(dt, game);
    // Smoke from the chimney, carried by the wind.
    if (!game.paused()) {
        smokeTimer_ -= dt * scenery::smokeRate(season_, clock_.hour(), rain);
        const glm::vec3 top(cottageModel_ * glm::vec4(chimneyTop_, 1.0f));
        // (a little paler than the haze around it)
        const float shade = std::min(0.85f, 0.05f + 1.1f * glm::dot(fogColor_, glm::vec3(0.3f, 0.5f, 0.2f)));
        while (smokeTimer_ <= 0.0f) {
            smokeTimer_ += 1.0f;
            particles_.smoke(top, shade, 0.55f * (1.0f - 0.3f * rain));
        }
    }
}

void Renderer::watchScenery(Camera::Input& ci) const
{
    if (!scenery_.valid) return;
    const scenery::Layout& l = scenery_;
    auto toward = [](const glm::vec2& from, const glm::vec2& to) {
        const glm::vec2 d = to - from;
        return glm::length(d) > 1e-3f ? glm::vec3(glm::normalize(d), 0.0f) : glm::vec3(0.0f, -1.0f, 0.0f);
    };
    // (the close-up camera stands in front of what it looks at, along "forward")
    if (watchScenery_ >= 5) {
        watchFarm(ci);
    } else if (watchScenery_ == 1) {
        ci.head = glm::vec3(l.cottage, 3.2f);
        const glm::vec2 front = glm::vec2(std::sin(l.cottageYaw), -std::cos(l.cottageYaw));
        ci.headForward = glm::normalize(glm::vec3(front, 0.0f) + toward(l.cottage, glm::vec2(0.0f)) * 0.5f);
        ci.portraitScale = 6.0f;
    } else if (watchScenery_ == 2) {
        ci.head = glm::vec3(l.pond, 0.2f);
        ci.headForward = toward(l.pond, glm::vec2(0.0f));
        ci.portraitScale = 3.6f;
    } else if (watchScenery_ == 3) {
        const Lamp& lamp = lamps_[l.vaneLamp & 3];
        ci.head = lamp.top + glm::vec3(0.0f, 0.0f, 0.75f);
        ci.headForward = toward(glm::vec2(lamp.top), glm::vec2(0.0f));
        ci.portraitScale = 1.4f;
    } else {
        // From the far side of the board, towards the town on the horizon.
        const glm::vec2 dir(std::cos(l.townAzimuth), std::sin(l.townAzimuth));
        ci.head = glm::vec3(dir * (extent_ + 18.0f), 1.0f);
        ci.headForward = glm::vec3(-dir, 0.0f);
        ci.portraitScale = 16.0f;
    }
    ci.headUp = glm::vec3(0.0f, 0.0f, 1.0f);
    ci.headMotion = ci.headForward;
}

void Renderer::setSceneryUniforms(Shader& s) const
{
    const scenery::Layout& l = scenery_;
    s.set("uPond", l.valid ? glm::vec4(l.pond, l.pondRadius, pondDrop_) : glm::vec4(0.0f));
    s.set("uPondShape", l.pondShape);
    s.set("uPondIce", pondIce_);
    s.set("uPondReflScale", pondReflScale_);
    s.set("uTownDir", glm::vec2(std::cos(l.townAzimuth), std::sin(l.townAzimuth)));
    s.set("uTownGlow", kTownColor * townGlow_);
}

bool Renderer::pondOnScreen(const glm::mat4& viewProj, int w, int h, int rect[4]) const
{
    if (!scenery_.valid) return false;
    const float r = scenery_.pondRadius * 1.3f;
    const glm::vec3 lo(scenery_.pond - glm::vec2(r), 0.0f);
    const glm::vec3 hi(scenery_.pond + glm::vec2(r), 0.05f);
    if (!boxVisible(viewProj, lo, hi)) return false;
    glm::vec2 a(1e9f), b(-1e9f);
    for (int i = 0; i < 4; ++i) {
        const glm::vec4 c = viewProj * glm::vec4((i & 1) ? hi.x : lo.x, (i & 2) ? hi.y : lo.y, 0.0f, 1.0f);
        if (c.w < 0.05f) {
            // Behind the eye: all of the screen.
            a = glm::vec2(-1.0f);
            b = glm::vec2(1.0f);
            break;
        }
        const glm::vec2 n = glm::vec2(c) / c.w;
        a = glm::min(a, n);
        b = glm::max(b, n);
    }
    // (with a margin: the ripples bend the reflection a little)
    a = glm::clamp(a - 0.08f, glm::vec2(-1.0f), glm::vec2(1.0f));
    b = glm::clamp(b + 0.08f, glm::vec2(-1.0f), glm::vec2(1.0f));
    if (b.x <= a.x || b.y <= a.y) return false;
    rect[0] = static_cast<int>(std::floor((a.x * 0.5f + 0.5f) * static_cast<float>(w)));
    rect[1] = static_cast<int>(std::floor((a.y * 0.5f + 0.5f) * static_cast<float>(h)));
    rect[2] = static_cast<int>(std::ceil((b.x * 0.5f + 0.5f) * static_cast<float>(w))) - rect[0];
    rect[3] = static_cast<int>(std::ceil((b.y * 0.5f + 0.5f) * static_cast<float>(h))) - rect[1];
    // (small and far, the ripples hide the reflection: not worth a pass)
    return rect[2] * rect[3] > 3000;
}

void Renderer::renderPondReflection(const snake::Game& game, const glm::mat4& proj, const glm::mat4& view, int width, int height,
                                    const int rect[4])
{
    const int w = std::max(1, width / 2);
    const int h = std::max(1, height / 2);
    if (!reflFbo_ || w != reflW_ || h != reflH_) {
        // (the first time: the whole of it, which makes the target)
        renderReflection(game, proj, view, width, height);
        return;
    }
    // A quarter size copy, in the corner of the target (the ripples blur it
    // anyway), of the mirrored view cropped to the pond's rectangle (exactly
    // its pixels): drawn there only, and what is out of it is not drawn at all.
    const int qw = std::max(1, width / 4), qh = std::max(1, height / 4);
    pondReflScale_ = glm::vec2(static_cast<float>(qw) / static_cast<float>(w), static_cast<float>(qh) / static_cast<float>(h));
    const float x0 = 2.0f * static_cast<float>(rect[0]) / static_cast<float>(qw) - 1.0f;
    const float x1 = 2.0f * static_cast<float>(rect[0] + rect[2]) / static_cast<float>(qw) - 1.0f;
    const float y0 = 2.0f * static_cast<float>(rect[1]) / static_cast<float>(qh) - 1.0f;
    const float y1 = 2.0f * static_cast<float>(rect[1] + rect[3]) / static_cast<float>(qh) - 1.0f;
    glm::mat4 crop(1.0f);
    crop[0][0] = 2.0f / (x1 - x0);
    crop[1][1] = 2.0f / (y1 - y0);
    crop[3][0] = -(x0 + x1) / (x1 - x0);
    crop[3][1] = -(y0 + y1) / (y1 - y0);
    const glm::mat4 mirror = glm::scale(glm::mat4(1.0f), glm::vec3(1.0f, 1.0f, -1.0f));
    const glm::mat4 viewProj = crop * proj * view * mirror;
    glm::vec3 eye = view_->position();
    eye.z = -eye.z;

    glBindFramebuffer(GL_FRAMEBUFFER, reflFbo_);
    glViewport(rect[0], rect[1], rect[2], rect[3]);
    glClearColor(fogColor_.r, fogColor_.g, fogColor_.b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    drawSky(viewProj, eye);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, shadowTex_);
    const glm::mat4 keep = lastViewProj_;
    lastViewProj_ = viewProj;
    reflectionPass_ = true;
    setLitCommon(lit_, viewProj);
    lit_.set("uCameraPos", eye);
    lit_.set("uReflectionOn", 0.0f);
    lit_.set("uClipBox", glm::vec3(0.0f));
    lit_.set("uSway", glm::vec4(0.0f));
    lit_.set("uShed", 0.0f);
    lit_.set("uAlpha", 1.0f);
    const DrawFn draw = [this](const Mesh& mesh, const glm::mat4& model, int material, const glm::vec3& color, float flash, bool) {
        lit_.set("uModel", model);
        lit_.set("uNormalMat", normalMatrix(model));
        lit_.set("uMaterial", material);
        lit_.set("uColor", color);
        lit_.set("uFlash", flash);
        mesh.draw();
    };
    // The trees and the rocks around (those mirrored in the pond), the scenery.
    for (const TreeInstance& t : trees_) {
        const TreeType& type = treeTypes_[static_cast<size_t>(t.type)];
        const float th = type.height * t.scale;
        if (!boxVisible(viewProj, glm::vec3(t.pos - glm::vec2(0.6f * th + 1.0f), -0.2f), glm::vec3(t.pos + glm::vec2(0.6f * th + 1.0f), 1.3f * th + 0.5f)))
            continue;
        lit_.set("uSway", treeSway(t));
        draw(*type.trunk, t.model, shaders::kMatBark, glm::vec3(1.0f), 0.0f, true);
        lit_.set("uFoliageKind", type.round ? 0 : 1);
        draw(*type.foliage, t.model, shaders::kMatFoliage, type.round ? t.tint : t.tint * glm::vec3(0.75f, 0.85f, 0.9f), 0.0f, true);
    }
    lit_.set("uSway", glm::vec4(0.0f));
    for (const RockInstance& r : rocks_) {
        const glm::vec3 c(r.model[3]);
        const float radius = 1.3f * std::max({ glm::length(glm::vec3(r.model[0])), glm::length(glm::vec3(r.model[1])), glm::length(glm::vec3(r.model[2])) });
        if (!boxVisible(viewProj, c - glm::vec3(radius), c + glm::vec3(radius))) continue;
        draw(*rockMeshes_[static_cast<size_t>(r.mesh)], r.model, shaders::kMatRock, r.tint, 0.0f, true);
    }
    drawScenery(lit_, false, draw);
    reflectionPass_ = false;
    lastViewProj_ = keep;
}

void Renderer::drawScenery(Shader& s, bool shadowPass, const DrawFn& drawFn)
{
    if (!scenery_.valid) return;
    auto draw = [&](const Mesh& mesh, const glm::mat4& model, int material, const glm::vec3& color, float flash = 0.0f,
                    bool castsShadow = true) { drawFn(mesh, model, material, color, flash, castsShadow); };
    const scenery::Layout& l = scenery_;
    const glm::mat4& viewProj = shadowPass ? lightViewProj_ : lastViewProj_;
    const float snow = weather_.snowCover();

    // The paddocks, the cows, the sheep, the horses.
    drawFarm(s, shadowPass, drawFn);

    // The cottage.
    if (boxVisible(viewProj, glm::vec3(l.cottage - glm::vec2(3.0f), 0.0f), glm::vec3(l.cottage + glm::vec2(3.0f), 4.0f))) {
        const glm::vec3 roofs[3] = { { 0.50f, 0.20f, 0.13f }, { 0.25f, 0.27f, 0.31f }, { 0.60f, 0.48f, 0.26f } };
        const glm::vec3 paints[4] = { { 0.20f, 0.36f, 0.24f }, { 0.22f, 0.33f, 0.52f }, { 0.55f, 0.18f, 0.14f }, { 0.42f, 0.28f, 0.16f } };
        const glm::vec3 roof = glm::mix(roofs[l.roofKind % 3], glm::vec3(0.92f, 0.94f, 0.98f), smoothstep(0.1f, 0.6f, snow) * 0.9f);
        draw(cottage_[0], cottageModel_, shaders::kMatPlain, glm::vec3(0.86f, 0.80f, 0.68f));
        draw(cottage_[1], cottageModel_, shaders::kMatPlain, glm::vec3(0.26f, 0.17f, 0.10f));
        draw(cottage_[2], cottageModel_, shaders::kMatPlain, roof);
        draw(cottage_[3], cottageModel_, shaders::kMatRock, glm::vec3(0.9f, 0.88f, 0.84f));
        draw(cottage_[4], cottageModel_, shaders::kMatPlain, paints[l.paintKind % 4]);
        if (!shadowPass) {
            // The panes: dark glass by day, a warm firelit glow at night.
            const float flicker = 0.88f + 0.08f * std::sin(time_ * 7.3f) * std::sin(time_ * 3.1f + 1.0f) + 0.04f * std::sin(time_ * 17.0f);
            s.set("uEmissive", glm::vec3(1.0f, 0.50f, 0.16f) * (1.25f * windowLight_ * flicker));
            s.set("uGloss", 0.7f);
        }
        draw(cottage_[5], cottageModel_, shaders::kMatPlain, glm::vec3(0.10f, 0.12f, 0.14f), 0.0f, false);
        if (!shadowPass) {
            s.set("uEmissive", glm::vec3(0.0f));
            s.set("uGloss", 0.0f);
        }
    }

    // The weather vane on its lamp.
    {
        const Lamp& lamp = lamps_[l.vaneLamp & 3];
        const glm::vec3 iron(0.07f, 0.10f, 0.09f);
        const glm::mat4 base = glm::translate(glm::mat4(1.0f), lamp.top);
        if (boxVisible(viewProj, lamp.top - glm::vec3(0.8f, 0.8f, 0.1f), lamp.top + glm::vec3(0.8f, 0.8f, 1.4f))) {
            draw(vaneFixed_, base, shaders::kMatPlain, iron);
            const glm::mat4 arrow = glm::rotate(glm::translate(base, glm::vec3(0.0f, 0.0f, scenery::kVaneArrowHeight)), vane_.angle, glm::vec3(0, 0, 1));
            draw(vaneArrow_, arrow, shaders::kMatPlain, iron * 1.4f);
        }
    }

    // The pond's plants.
    const float r = l.pondRadius * 1.3f;
    if (!boxVisible(viewProj, glm::vec3(l.pond - glm::vec2(r), -0.1f), glm::vec3(l.pond + glm::vec2(r), scenery::kReedHeight + 0.3f))) return;
    const glm::mat4 at = glm::translate(glm::mat4(1.0f), glm::vec3(l.pond, 0.0f));
    {
        // Green in spring and summer, straw in autumn and winter.
        const glm::vec4& w = season_;
        const glm::vec3 reed = w.x * glm::vec3(0.30f, 0.50f, 0.14f) + w.y * glm::vec3(0.34f, 0.48f, 0.13f)
                             + w.z * glm::vec3(0.62f, 0.50f, 0.22f) + w.w * glm::vec3(0.58f, 0.50f, 0.34f);
        const glm::vec3 head = glm::vec3(0.30f, 0.17f, 0.08f) * (1.0f + 0.4f * w.w);
        const glm::vec2 d = wind_.direction();
        const glm::vec2 across(-d.y, d.x);
        const float st = wind_.strength();
        for (int g = 0; g < 4; ++g) {
            // Each side of the pond: the gusts reach it in turn.
            const float a = (static_cast<float>(g) + 0.5f) * 0.5f * kPi;
            const glm::vec2 side = l.pond + glm::vec2(std::cos(a), std::sin(a)) * l.pondRadius;
            const float phase = static_cast<float>(g) * 1.7f;
            const float gust = st * (0.6f + 0.4f * std::sin(time_ * 1.6f + phase + glm::dot(side, d) * 0.35f));
            const float h = scenery::kReedHeight;
            const glm::vec2 bend = d * h * (0.03f + 0.17f * gust) + across * h * 0.025f * std::sin(time_ * 1.1f + phase);
            s.set("uSway", glm::vec4(bend, 0.006f + 0.02f * st, h));
            draw(reeds_[g], at, shaders::kMatPlain, reed);
            draw(cattails_[g], at, shaders::kMatPlain, head);
        }
        s.set("uSway", glm::vec4(0.0f));
    }
    if (shadowPass || pondIce_ > 0.5f || season_.w > 0.6f) return;
    {
        // Lily pads (yellowing in autumn), the flowers in summer.
        const glm::vec3 pad = glm::mix(glm::vec3(0.16f, 0.36f, 0.10f), glm::vec3(0.45f, 0.40f, 0.12f), season_.z);
        const glm::mat4 bob = glm::translate(at, glm::vec3(0.0f, 0.0f, 0.004f * std::sin(time_ * 1.3f)));
        draw(lilyPads_, bob, shaders::kMatPlain, pad, 0.0f, false);
        if (season_.y + 0.5f * season_.x > 0.45f) {
            draw(lilyPetals_, bob, shaders::kMatPlain, glm::vec3(0.98f, 0.80f, 0.88f), 0.0f, false);
            draw(lilyHearts_, bob, shaders::kMatPlain, glm::vec3(0.98f, 0.80f, 0.15f), 0.0f, false);
        }
    }
}

void Renderer::drawSceneryOverlay(const glm::mat4& viewProj)
{
    // The light of the windows on the ground in front of them.
    if (!scenery_.valid || windowLight_ < 0.02f) return;
    if (!boxVisible(viewProj, glm::vec3(scenery_.cottage - glm::vec2(4.0f), 0.0f), glm::vec3(scenery_.cottage + glm::vec2(4.0f), 1.0f))) return;
    overlay_.use();
    overlay_.set("uViewProj", viewProj);
    overlay_.set("uShape", 0);
    glBlendFunc(GL_ONE, GL_ONE);
    for (size_t i = 0; i < cottageWindows_.size(); ++i) {
        const glm::vec3 w(cottageModel_ * glm::vec4(cottageWindows_[i] + cottageWindowNormals_[i] * 0.9f, 1.0f));
        glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(glm::vec2(w), 0.03f));
        m = glm::scale(m, glm::vec3(2.6f, 2.6f, 1.0f));
        overlay_.set("uModel", m);
        overlay_.set("uColor", glm::vec4(1.0f, 0.55f, 0.22f, 0.2f * windowLight_ * night_));
        disc_.draw();
    }
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}

} // namespace render
