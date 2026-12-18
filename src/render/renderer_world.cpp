// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// The renderer: the board, the terrain, the ladders, the lamps, the trees.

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

void Renderer::buildBoard()
{
    extent_ = 0.5f * static_cast<float>(std::max(board_.width(), board_.height()));
    // Glow-worms: in the grass at the foot of the walls, inside.
    {
        glowWorms_.clear();
        std::mt19937 g(77u + static_cast<unsigned>(board_.width() * 31 + board_.revision()));
        std::uniform_real_distribution<float> u(0.0f, 1.0f);
        const int W = board_.width(), H = board_.height();
        for (int i = 0; i < 28; ++i) {
            const int side = static_cast<int>(u(g) * 4.0f) % 4;
            const float t = u(g);
            int x = side == 1 ? W - 1 : side == 3 ? 0 : std::min(W - 1, static_cast<int>(t * static_cast<float>(W)));
            int y = side == 2 ? H - 1 : side == 0 ? 0 : std::min(H - 1, static_cast<int>(t * static_cast<float>(H)));
            const glm::vec3 c = voxelCenter(board_, snake::Cell{ x, y, board_.level(x, y) });
            const glm::vec3 out = side == 0 ? glm::vec3(0, -1, 0) : side == 1 ? glm::vec3(1, 0, 0) : side == 2 ? glm::vec3(0, 1, 0) : glm::vec3(-1, 0, 0);
            const glm::vec3 along(out.y, -out.x, 0.0f);
            glowWorms_.push_back(glm::vec3(c.x, c.y, static_cast<float>(board_.level(x, y)) + 0.03f) + out * 0.42f + along * (u(g) - 0.5f) * 0.9f);
        }
    }
    if (board_.terraced()) {
        const TerrainMeshes t = buildTerrain(board_, kWallThickness, kWallHeight);
        walls_.upload(t.rims);
        terrainTops_.upload(t.tops);
        terrainCliffs_.upload(t.cliffs);
        terrainRock_.upload(t.rock);
    } else {
        // With connected edges the walls are only a low border, to show the way through.
        walls_.upload(geometry::walls(board_.width(), board_.height(), kWallThickness, board_.wrap() ? 0.07f : kWallHeight));
        const MeshData none;
        terrainTops_.upload(none);
        terrainCliffs_.upload(none);
        terrainRock_.upload(none);
    }

    // A few rocks scattered around the walls.
    rocks_.clear();
    std::mt19937 rng(2010u);
    auto rnd = [&rng](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); };
    const float hw = 0.5f * static_cast<float>(board_.width());
    const float hh = 0.5f * static_cast<float>(board_.height());
    for (int i = 0; i < 120; ++i) {
        glm::vec2 p;
        do {
            p = glm::vec2(rnd(-hw - 22.0f, hw + 22.0f), rnd(-hh - 22.0f, hh + 22.0f));
        } while (std::fabs(p.x) < hw + 0.9f && std::fabs(p.y) < hh + 0.9f);
        const float dist = std::max(std::fabs(p.x) - hw, std::fabs(p.y) - hh);
        const float size = rnd(0.2f, 0.55f) * (1.0f + 0.12f * dist);
        glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(p, 0.0f));
        m = glm::rotate(m, rnd(0.0f, 2.0f * kPi), glm::vec3(0, 0, 1));
        // A slight lean, as if settled in the ground.
        m = glm::rotate(m, rnd(-0.12f, 0.12f), glm::vec3(1, 0, 0));
        m = glm::scale(m, glm::vec3(size * rnd(0.8f, 1.4f), size, size * rnd(0.7f, 1.2f)));
        // Granite grey, warm sandstone, or dark basalt.
        const float kind = rnd(0.0f, 1.0f);
        const glm::vec3 tint = kind < 0.55f ? glm::vec3(rnd(0.92f, 1.08f)) : kind < 0.8f ? glm::vec3(1.18f, 1.02f, 0.82f) * rnd(0.95f, 1.05f)
                                                                                         : glm::vec3(0.62f, 0.62f, 0.66f) * rnd(0.9f, 1.05f);
        rocks_.push_back({ static_cast<int>(rng() % rockMeshes_.size()), m, tint });
        // Now and then smaller stones around it.
        if (rnd(0.0f, 1.0f) < 0.35f) {
            const int n = 1 + static_cast<int>(rnd(0.0f, 3.0f));
            for (int k = 0; k < n; ++k) {
                const float a = rnd(0.0f, 2.0f * kPi);
                const glm::vec2 q = p + glm::vec2(std::cos(a), std::sin(a)) * size * rnd(1.4f, 2.4f);
                if (std::fabs(q.x) < hw + 0.9f && std::fabs(q.y) < hh + 0.9f) continue;
                const float small = size * rnd(0.2f, 0.4f);
                glm::mat4 ms = glm::translate(glm::mat4(1.0f), glm::vec3(q, 0.0f));
                ms = glm::rotate(ms, rnd(0.0f, 2.0f * kPi), glm::vec3(0, 0, 1));
                ms = glm::scale(ms, glm::vec3(small * rnd(0.8f, 1.3f), small, small * rnd(0.6f, 1.0f)));
                rocks_.push_back({ static_cast<int>(rng() % rockMeshes_.size()), ms, tint * rnd(0.92f, 1.05f) });
            }
        }
    }
    // Trees, about as many as rocks, far enough from the walls not to hide
    // the board from the cameras.
    trees_.clear();
    std::mt19937 trng(1966u);
    auto trnd = [&trng](float a, float b) { return std::uniform_real_distribution<float>(a, b)(trng); };
    for (int attempt = 0; attempt < 8000 && trees_.size() < 110; ++attempt) {
        const glm::vec2 p(trnd(-hw - 27.0f, hw + 27.0f), trnd(-hh - 27.0f, hh + 27.0f));
        const float dist = std::max(std::fabs(p.x) - hw, std::fabs(p.y) - hh);
        if (dist < 4.0f || dist > 26.0f) continue;
        bool clear = true;
        for (const RockInstance& rk : rocks_)
            if (glm::length(p - glm::vec2(rk.model[3])) < glm::length(glm::vec3(rk.model[0])) + 0.9f) clear = false;
        for (const TreeInstance& t : trees_)
            if (glm::length(p - t.pos) < 1.9f) clear = false;
        if (!clear) continue;
        TreeInstance t;
        t.type = trnd(0.0f, 1.0f) < 0.65f ? static_cast<int>(trng() % 4u) : 4 + static_cast<int>(trng() % 2u);
        t.pos = p;
        t.scale = trnd(0.8f, 1.2f) * (1.0f + 0.02f * dist);
        t.phase = trnd(0.0f, 6.2832f);
        t.tint = glm::vec3(trnd(0.9f, 1.1f), trnd(0.92f, 1.08f), trnd(0.85f, 1.05f));
        glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(p, -0.02f));
        m = glm::rotate(m, trnd(0.0f, 6.2832f), glm::vec3(0, 0, 1));
        t.model = glm::scale(m, glm::vec3(t.scale));
        trees_.push_back(t);
    }

    // The sun only has to cover the board and its surroundings.
    const float r = extent_ + 8.0f;
    const glm::mat4 lightView = glm::lookAt(kSunDir * 40.0f, glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 1.0f));
    lightViewProj_ = glm::ortho(-r, r, -r, r, 10.0f, 75.0f) * lightView;

    buildScenery();
    trail_.init(config_);
    weatherFx_.setBoard(board_, kWallThickness, kWallHeight);
    buildLamps();
    buildGrass();
}

void Renderer::buildLamps()
{
    lampStillDirty_ = true;
    // One lamp outside each corner, its arm reaching over the corner.
    const float hw = 0.5f * static_cast<float>(board_.width());
    const float hh = 0.5f * static_cast<float>(board_.height());
    const float thresholds[4] = { 0.055f, 0.035f, 0.075f, 0.045f };
    for (int i = 0; i < 4; ++i) {
        const glm::vec2 c((i & 1) ? 1.0f : -1.0f, (i & 2) ? 1.0f : -1.0f);
        const glm::vec2 corner(c.x * hw, c.y * hh);
        const glm::vec2 out = glm::normalize(c);
        const int cx = (i & 1) ? board_.width() - 1 : 0;
        const int cy = (i & 2) ? board_.height() - 1 : 0;
        const float level = board_.terraced() ? static_cast<float>(rimBase(board_, cx, cy)) : 0.0f;
        Lamp& l = lamps_[i];
        const bool on = l.on > 0.5f;
        l = Lamp();
        l.on = on ? 1.0f : 0.0f;
        l.wanted = on;
        l.inward = glm::vec3(-out, 0.0f);
        l.foot = glm::vec3(corner + c * 1.3f, 0.0f);
        l.top = glm::vec3(glm::vec2(l.foot), level + 3.1f);
        l.head = l.top + l.inward * 2.15f + glm::vec3(0.0f, 0.0f, 0.42f);
        l.threshold = thresholds[i];
    }
}

void Renderer::updateLamps(float dt)
{
    const float elev = clock_.sunElevation();
    // Dark storms bring them on early.
    const float gloom = weather_.clouds() > 0.85f && weather_.rain() > 0.4f ? 0.12f : 0.0f;
    for (Lamp& l : lamps_) {
        if (!l.wanted && elev < l.threshold + gloom) l.wanted = true;
        if (l.wanted && elev > l.threshold + gloom + 0.03f) l.wanted = false;
        if (l.wanted) {
            l.on = std::min(1.0f, l.on + dt / 1.6f);
            // They stutter a little while they warm up.
            const float stutter = std::sin(time_ * 37.0f + l.threshold * 900.0f) + std::sin(time_ * 23.0f);
            l.level = l.on < 1.0f ? l.on * (l.on < 0.5f ? (stutter > 0.3f ? 1.0f : 0.15f) : 0.85f + 0.15f * l.on) : 1.0f;
        } else {
            l.on = std::max(0.0f, l.on - dt / 0.6f);
            l.level = l.on;
        }
    }
}

void Renderer::buildGrass()
{
    std::vector<glm::vec3> rocks;
    for (const TreeInstance& t : trees_) rocks.push_back(glm::vec3(t.pos, 0.25f * t.scale));
    for (const RockInstance& rk : rocks_) {
        const glm::vec3 c(rk.model[3]);
        const float radius = std::max(glm::length(glm::vec3(rk.model[0])), glm::length(glm::vec3(rk.model[1])));
        rocks.push_back(glm::vec3(c.x, c.y, radius));
    }
    if (scenery_.valid) rocks.push_back(glm::vec3(scenery_.cottage, 2.3f));   // (none in the cottage)
    const float density = quality_ == Quality::High ? 1.0f : (quality_ == Quality::Medium ? 0.6f : 0.3f);
    grass_.build(board_, density, rocks);
}

glm::vec4 Renderer::treeSway(const TreeInstance& t) const
{
    // Gusts reach the trees one after the other, along the wind.
    const glm::vec2 d = wind_.direction();
    const float s = wind_.strength();
    const float g = s * (0.6f + 0.4f * std::sin(time_ * 1.4f + t.phase + glm::dot(t.pos, d) * 0.35f));
    const float h = treeTypes_[static_cast<size_t>(t.type)].height * t.scale;
    const glm::vec2 across(-d.y, d.x);
    // (and it shakes when a big animal brushes past)
    const glm::vec2 bend = d * h * (0.015f + 0.10f * g) + across * h * 0.012f * std::sin(time_ * 0.9f + t.phase)
                         + across * h * 0.035f * t.shake * std::sin(time_ * 19.0f);
    return glm::vec4(bend, 0.012f + 0.04f * s, treeTypes_[static_cast<size_t>(t.type)].height);
}

void Renderer::drawWorld(Shader& s, bool shadowPass, const snake::Game& game, const DrawFn& drawFn)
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

    // A street lamp's shadow map, what moves (redrawn each frame): the trees
    // bending in the wind, the farm animals with the cottage and the pond.
    if (lampPass_ == 2) {
        drawTrees(s, shadowPass, drawFn);
        drawScenery(s, shadowPass, drawFn);
        return;
    }

    // Walls, rocks (the ground is drawn last, see drawObjects).
    draw(walls_, I, shaders::kMatStone, glm::vec3(1.0f));
    if (!terrainTops_.empty()) draw(terrainTops_, I, shaders::kMatGround, glm::vec3(1.0f));
    // In half 3D the walls are not crawled on: plain rock, and ladders.
    if (!terrainCliffs_.empty())
        draw(terrainCliffs_, I, board.hasLadders() ? shaders::kMatRawRock : shaders::kMatCliff, glm::vec3(1.0f));
    {
        auto rod = [&](const glm::vec3& a, const glm::vec3& b, float r, int material, const glm::vec3& color) {
            const glm::vec3 d = b - a;
            const float len = glm::length(d);
            if (len < 1e-4f) return;
            const glm::vec3 z = d / len;
            const glm::vec3 x = glm::normalize(glm::cross(std::fabs(z.z) < 0.9f ? glm::vec3(0, 0, 1) : glm::vec3(1, 0, 0), z));
            glm::mat4 m(1.0f);
            m[0] = glm::vec4(x * r, 0.0f);
            m[1] = glm::vec4(glm::cross(z, x) * r, 0.0f);
            m[2] = glm::vec4(d, 0.0f);
            m[3] = glm::vec4(a, 1.0f);
            draw(rope_, m, material, color);
        };
        // Galvanised steel ladders, with darker iron hoops and brackets.
        const glm::vec3 steel(0.60f, 0.62f, 0.64f);
        const glm::vec3 iron(0.30f, 0.31f, 0.33f);
        if (!shadowPass && !board.ladders().empty()) s.set("uGloss", 0.55f);
        for (const snake::Board::Ladder& l : board.ladders()) {
            const glm::vec3 in = dirVec3(l.toward);                  // towards the wall
            const glm::vec3 across(-in.y, in.x, 0.0f);
            const glm::vec3 c = voxelCenter(board, snake::Cell{ l.x, l.y, l.bottom });
            const glm::vec3 foot(c.x + in.x * 0.5f, c.y + in.y * 0.5f, static_cast<float>(l.bottom));
            const float top = static_cast<float>(l.top);
            auto at = [&](float side, float off, float z) { return foot + across * side + in * off + glm::vec3(0, 0, z - foot.z); };
            for (float side : { -0.33f, 0.33f }) {
                // The rail, and a hoop over the edge to hold on to.
                const glm::vec3 p0 = at(side, -0.11f, foot.z);
                const glm::vec3 p1 = at(side, -0.09f, top + 0.22f);
                rod(p0, p1, 0.036f, shaders::kMatPlain, steel);
                glm::vec3 prev = p1;
                for (int k = 1; k <= 6; ++k) {
                    const float a = static_cast<float>(k) / 6.0f * kPi;
                    const glm::vec3 p = at(side, -0.09f + 0.24f * (1.0f - std::cos(a)), top + 0.22f + 0.2f * std::sin(a));
                    rod(prev, p, 0.026f, shaders::kMatPlain, iron);
                    prev = p;
                }
                // Feet, and brackets into the rock.
                draw(bead_, glm::scale(glm::translate(I, p0), glm::vec3(0.06f, 0.06f, 0.03f)), shaders::kMatPlain, iron);
                for (float z = foot.z + 0.6f; z < top - 0.2f; z += 1.3f) rod(at(side, -0.11f, z), at(side, 0.0f, z), 0.018f, shaders::kMatPlain, iron);
                rod(at(side, -0.10f, top - 0.12f), at(side, 0.0f, top - 0.12f), 0.018f, shaders::kMatPlain, iron);
            }
            // The rungs.
            for (float z = foot.z + 0.22f; z < top + 0.15f; z += 0.27f) {
                rod(at(-0.36f, -0.10f, z), at(0.36f, -0.10f, z), 0.024f, shaders::kMatPlain, steel * 1.08f);
            }
        }
        if (!shadowPass && !board.ladders().empty()) s.set("uGloss", 0.0f);
    }
    if (!terrainRock_.empty()) draw(terrainRock_, I, shaders::kMatRawRock, glm::vec3(1.0f));
    if (!snowMesh_.empty() && !reflectionPass_) draw(snowMesh_, I, shaders::kMatSnow, glm::vec3(1.0f));
    // What is out of view (the sun's, or the camera's) is not drawn at all.
    const glm::mat4& viewProj = shadowPass ? lightViewProj_ : lastViewProj_;
    for (const RockInstance& r : rocks_) {
        const glm::vec3 c(r.model[3]);
        const float radius = 1.3f * std::max({ glm::length(glm::vec3(r.model[0])), glm::length(glm::vec3(r.model[1])), glm::length(glm::vec3(r.model[2])) });
        if (!boxVisible(viewProj, c - glm::vec3(radius), c + glm::vec3(radius))) continue;
        draw(*rockMeshes_[static_cast<size_t>(r.mesh)], r.model, shaders::kMatRock, r.tint);
    }

    // Clouds: puffy shapes high above, drifting with the wind (seen in the
    // puddles), as many as the weather has.
    if (!shadowPass) {
        const float amount = weather_.clouds();
        const int count = static_cast<int>(4.0f + 14.0f * amount);
        const float bright = (0.25f + 0.75f * clock_.daylight()) * (1.0f - 0.55f * amount);
        const glm::vec3 col = glm::mix(glm::vec3(1.0f, 0.99f, 0.97f), glm::vec3(0.62f, 0.64f, 0.68f), amount) * bright;
        for (int c = 0; c < count; ++c) {
            const float h1 = std::fmod(std::sin(static_cast<float>(c) * 12.9898f) * 43758.547f, 1.0f);
            const float h2 = std::fmod(std::sin(static_cast<float>(c) * 78.233f) * 12345.678f, 1.0f);
            glm::vec2 centre = glm::vec2(h1, h2) * 140.0f + cloudOffset_ * 60.0f;
            centre = glm::mod(centre + 70.0f, glm::vec2(140.0f)) - 70.0f;
            const glm::vec3 base(centre, 45.0f + 6.0f * std::fabs(h1));
            for (int b = 0; b < 7; ++b) {
                const float a = static_cast<float>(b) * 0.9f + h2 * 6.0f;
                const glm::vec3 p = base + glm::vec3(std::cos(a) * (2.0f + static_cast<float>(b % 3)), std::sin(a) * 1.6f,
                                                     b == 0 ? 1.2f : 0.3f * static_cast<float>(b % 2));
                const float r = (b == 0 ? 4.0f : 2.6f) * (0.8f + 0.4f * std::fabs(h1));
                draw(bead_, glm::scale(glm::translate(I, p), glm::vec3(r, r, r * 0.6f)), shaders::kMatPlain, col, 0.0f, false);
            }
        }
    }

    // Autumn leaves along the walls.
    if (!shadowPass) {
        const glm::vec3 colors[3] = { { 0.85f, 0.40f, 0.08f }, { 0.72f, 0.16f, 0.05f }, { 0.90f, 0.68f, 0.16f } };
        for (int c = 0; c < 3; ++c)
            if (!leafPileMesh_[c].empty()) draw(leafPileMesh_[c], I, shaders::kMatPlain, colors[c], 0.0f, false);
    }

    drawMemory(s, shadowPass, game, drawFn);

    if (lampPass_ == 0) drawTrees(s, shadowPass, drawFn);

    // The street lamps: cast iron, a swan neck arm, a flat lantern. (Not in
    // their own shadow maps: the light is inside the lantern.)
    if (lampPass_ == 0) {
        const glm::vec3 iron(0.07f, 0.10f, 0.09f);
        auto rod = [&](const glm::vec3& a, const glm::vec3& b, float r) {
            const glm::vec3 d = b - a;
            const float len = glm::length(d);
            if (len < 1e-4f) return;
            const glm::vec3 z = d / len;
            const glm::vec3 x = glm::normalize(glm::cross(std::fabs(z.z) < 0.9f ? glm::vec3(0, 0, 1) : glm::vec3(1, 0, 0), z));
            const glm::vec3 y = glm::cross(z, x);
            glm::mat4 m(1.0f);
            m[0] = glm::vec4(x * r, 0.0f);
            m[1] = glm::vec4(y * r, 0.0f);
            m[2] = glm::vec4(z * len, 0.0f);
            m[3] = glm::vec4(a, 1.0f);
            draw(rope_, m, shaders::kMatPlain, iron);
        };
        auto blob = [&](const glm::vec3& at, const glm::vec3& size, const glm::vec3& along, const glm::vec3& color) {
            const glm::vec3 x = glm::normalize(along);
            const glm::vec3 y = glm::cross(glm::vec3(0, 0, 1), x);
            glm::mat4 m(1.0f);
            m[0] = glm::vec4(x * size.x, 0.0f);
            m[1] = glm::vec4(y * size.y, 0.0f);
            m[2] = glm::vec4(0.0f, 0.0f, size.z, 0.0f);
            m[3] = glm::vec4(at, 1.0f);
            draw(bead_, m, shaders::kMatPlain, color);
        };
        for (const Lamp& l : lamps_) {
            // Base and pole.
            rod(l.foot, l.foot + glm::vec3(0, 0, 0.45f), 0.10f);
            blob(l.foot + glm::vec3(0, 0, 0.45f), glm::vec3(0.12f, 0.12f, 0.05f), l.inward, iron);
            rod(l.foot, l.top, 0.045f);
            blob(l.top, glm::vec3(0.06f), l.inward, iron);
            // Swan neck: up, then over towards the board.
            const float R = 0.42f;
            const glm::vec3 centre = l.top + l.inward * R;
            glm::vec3 prev = l.top;
            for (int k = 1; k <= 6; ++k) {
                const float a = static_cast<float>(k) / 6.0f * 0.5f * kPi;
                const glm::vec3 p = centre - l.inward * (R * std::cos(a)) + glm::vec3(0, 0, R * std::sin(a));
                rod(prev, p, 0.032f);
                prev = p;
            }
            rod(prev, l.head - l.inward * 0.2f, 0.032f);
            // The lantern, and its glass underneath.
            blob(l.head, glm::vec3(0.36f, 0.20f, 0.10f), l.inward, iron);
            if (!shadowPass) s.set("uEmissive", glm::vec3(1.0f, 0.78f, 0.48f) * (0.05f + 3.5f * l.level));
            blob(l.head - glm::vec3(0, 0, 0.07f), glm::vec3(0.28f, 0.15f, 0.04f), l.inward, glm::vec3(0.9f, 0.85f, 0.7f));
            if (!shadowPass) s.set("uEmissive", glm::vec3(0.0f));
        }
    }

    // Rocks left by lightning, glowing at first, then cooling down.
    for (const snake::Game::Scorch& sc : game.scorched()) {
        const unsigned h = static_cast<unsigned>(sc.cell.x * 92821) ^ static_cast<unsigned>(sc.cell.y * 68917);
        const float age = game.config().scorchTime - sc.timeLeft;
        const float rise = std::min(1.0f, age / 0.25f);
        const float sink = std::min(1.0f, sc.timeLeft / 0.6f);
        glm::mat4 m = glm::translate(I, cellBase(board, sc.cell) - glm::vec3(0.0f, 0.0f, 0.02f));
        m = glm::rotate(m, static_cast<float>(h % 628u) * 0.01f, glm::vec3(0, 0, 1));
        m = glm::scale(m, glm::vec3(0.42f, 0.40f, 0.34f) * glm::vec3(1.0f, 1.0f, rise * sink));
        const float glow = std::exp(-age * 0.25f);
        draw(*rockMeshes_[h % rockMeshes_.size()], m, shaders::kMatScorched, glm::vec3(glow, 0.0f, 0.0f));
    }

    // The cottage, the pond, the weather vane.
    if (lampPass_ == 0) drawScenery(s, shadowPass, drawFn);
}

void Renderer::drawTrees(Shader& s, bool shadowPass, const DrawFn& drawFn)
{
    const glm::mat4& viewProj = shadowPass ? lightViewProj_ : lastViewProj_;
    auto draw = [&](const Mesh& mesh, const glm::mat4& model, int material, const glm::vec3& color) {
        drawFn(mesh, model, material, color, 0.0f, true);
    };
    // Trees, bending in the wind.
    for (const TreeInstance& t : trees_) {
        const TreeType& type = treeTypes_[static_cast<size_t>(t.type)];
        {
            const float h = type.height * t.scale;
            const glm::vec3 lo(t.pos - glm::vec2(0.6f * h + 1.0f), -0.2f);
            const glm::vec3 hi(t.pos + glm::vec2(0.6f * h + 1.0f), 1.3f * h + 0.5f);
            if (!boxVisible(viewProj, lo, hi)) continue;
        }
        s.set("uSway", treeSway(t));
        draw(*type.trunk, t.model, shaders::kMatBark, glm::vec3(1.0f));
        if (!shadowPass) s.set("uFoliageKind", type.round ? 0 : 1);
        draw(*type.foliage, t.model, shaders::kMatFoliage, type.round ? t.tint : t.tint * glm::vec3(0.75f, 0.85f, 0.9f));
    }
    s.set("uSway", glm::vec4(0.0f));
}

void Renderer::addPrints(const snake::Visitor& v, VisitorAnim& a)
{
    // Soft ground only: snow, or mud after the rain.
    if (!softGround()) return;
    const bool snow = weather_.snowCover() > 0.15f;
    const bool rabbit = v.kind == snake::VisitorKind::Rabbit;
    const bool bear = v.kind == snake::VisitorKind::Bear;
    const bool deer = v.kind == snake::VisitorKind::Deer;
    const float stride = rabbit ? 0.55f : bear ? 0.6f : 0.45f;
    if (a.printStep < stride) return;
    a.printStep = 0.0f;
    const float back = rabbit || v.kind == snake::VisitorKind::Fox ? 0.0f : 0.5f;
    const glm::vec3 at = visitorPoint(v, v.pos - back);
    const glm::vec2 fwd(std::cos(a.yaw), std::sin(a.yaw));
    const glm::vec2 side(-fwd.y, fwd.x);
    auto add = [&](const glm::vec2& p, const glm::vec2& size) {
        if (prints_.size() >= kMaxPrints) prints_.pop_front();
        prints_.push_back(Print{ p, a.yaw, size * 2.0f, 0.0f, snow });   // (a little larger than life: seen from afar)
    };
    if (rabbit) {
        // Two long hind feet side by side, two small front ones ahead.
        for (float s : { -1.0f, 1.0f }) {
            add(glm::vec2(at) + side * (0.06f * s), glm::vec2(0.11f, 0.045f));
            add(glm::vec2(at) + fwd * 0.2f + side * (0.025f * s), glm::vec2(0.04f, 0.035f));
        }
    } else {
        const float s = a.printSide++ % 2 == 0 ? 1.0f : -1.0f;
        const float spread = bear ? 0.16f : deer ? 0.08f : 0.05f;
        const glm::vec2 p = glm::vec2(at) + side * (spread * s);
        if (deer) {
            // A cloven hoof.
            add(p + side * 0.018f, glm::vec2(0.06f, 0.022f));
            add(p - side * 0.018f, glm::vec2(0.06f, 0.022f));
        } else if (bear) {
            add(p, glm::vec2(0.17f, 0.11f));
            for (int t = 0; t < 4; ++t)
                add(p + fwd * 0.13f + side * (-0.075f + 0.05f * static_cast<float>(t)), glm::vec2(0.03f));
        } else {
            add(p, glm::vec2(0.06f, 0.05f));
        }
    }
}

void Renderer::addFarmPrints()
{
    // The hooves of the farm animals walking, on soft ground: where each one
    // is set down (the two claws of the cows and the sheep, the horseshoes).
    if (herd_.steps().empty() || !softGround()) return;
    const bool snow = weather_.snowCover() > 0.15f;
    for (const farm::Step& st : herd_.steps()) {
        farm::Hoofprint h[2];
        const int n = farm::hoofprints(st, h);
        for (int i = 0; i < n; ++i) {
            if (farmPrints_.size() >= kMaxFarmPrints) farmPrints_.pop_front();
            farmPrints_.push_back(Print{ h[i].pos, h[i].angle, h[i].size, 0.0f, snow, h[i].shape });
        }
    }
}

void Renderer::onNewBoard(bool sameSize)
{
    // The autumn leaves along the walls: on the ground of the new board (the
    // levels of the 3D map change with every board); blown away when the
    // board is another size (they gathered along the old walls).
    if (sameSize) {
        for (LeafBit& b : leafPile_) b.pos.z = groundZ(glm::vec2(b.pos)) + 0.01f;
    } else {
        leafPile_.clear();
    }
    leafPileDirty_ = true;
    // The animals' footprints on the board belonged to the old one (those in
    // the meadow stay: the meadow is the same).
    const float hw = 0.5f * static_cast<float>(board_.width()) + kWallThickness;
    const float hh = 0.5f * static_cast<float>(board_.height()) + kWallThickness;
    prints_.erase(std::remove_if(prints_.begin(), prints_.end(),
                                 [&](const Print& p) { return std::fabs(p.pos.x) < hw && std::fabs(p.pos.y) < hh; }),
                  prints_.end());
    // The paddocks and the horses are somewhere else now: their prints go.
    farmPrints_.clear();
    // Frogs sitting along the old walls, a robin perched on them: they go.
    if (!sameSize) chorus_.boardChanged();
    wildlife_.boardChanged();
}

void Renderer::updateLeafPile(float dt, const snake::Game& game)
{
    if (leafShape_.vertices.empty()) leafShape_ = geometry::leaf();
    const float W = static_cast<float>(board_.width());
    const float H = static_cast<float>(board_.height());
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    // Autumn: leaves blow in and gather along the walls, most in the corners.
    if (season_.z > 0.3f && weather_.snowCover() < 0.3f && leafPile_.size() < 420) {
        leafPileTimer_ -= dt * season_.z * (2.0f + 6.0f * wind_.strength());
        while (leafPileTimer_ <= 0.0f) {
            leafPileTimer_ += 1.0f;
            const int corner = static_cast<int>(u(rng_) * 4.0f) & 3;
            const bool inCorner = u(rng_) < 0.6f;
            glm::vec2 p;
            if (inCorner) {
                const float r = 2.2f * std::sqrt(u(rng_));
                const float ang = u(rng_) * 1.5708f;
                p = glm::vec2((corner & 1) ? W - r * std::cos(ang) : r * std::cos(ang), (corner & 2) ? H - r * std::sin(ang) : r * std::sin(ang));
            } else {
                const float along = u(rng_);
                const float in = 0.6f * u(rng_) * u(rng_);
                if (corner == 0) p = glm::vec2(along * W, in);
                else if (corner == 1) p = glm::vec2(along * W, H - in);
                else if (corner == 2) p = glm::vec2(in, along * H);
                else p = glm::vec2(W - in, along * H);
            }
            p = glm::clamp(p, glm::vec2(0.08f), glm::vec2(W, H) - 0.08f);
            const glm::vec2 world = p - glm::vec2(W, H) * 0.5f;
            leafPile_.push_back(LeafBit{ glm::vec3(world, groundZ(world) + 0.01f), u(rng_) * 6.2832f, (u(rng_) - 0.5f) * 0.6f,
                                         static_cast<int>(u(rng_) * 3.0f) % 3 });
            leafPileDirty_ = true;
        }
    } else if (!leafPile_.empty() && (season_.z < 0.2f || weather_.snowCover() > 0.4f)) {
        // Gone with the season (or under the snow).
        leafPileTimer_ -= dt * 6.0f;
        while (leafPileTimer_ <= 0.0f && !leafPile_.empty()) {
            leafPileTimer_ += 1.0f;
            leafPile_.pop_back();
            leafPileDirty_ = true;
        }
    }
    // The snakes go through them: they fly up.
    if (game.state() == snake::GameState::Playing && !leafPile_.empty()) {
        for (int k = 0; k < lookCount_; ++k) {
            cur_ = k;
            const glm::vec3 head = headPosition();
            const glm::vec3 fwd = headForward();
            for (size_t i = 0; i < leafPile_.size();) {
                const LeafBit& l = leafPile_[i];
                if (glm::length(glm::vec2(l.pos - head)) < 0.42f && std::fabs(l.pos.z - head.z) < 0.6f) {
                    const glm::vec3 kick = fwd * 1.2f + glm::vec3((u(rng_) - 0.5f) * 1.5f, (u(rng_) - 0.5f) * 1.5f, 1.2f + u(rng_));
                    particles_.leaf(l.pos + glm::vec3(0, 0, 0.05f), kick, 1.0f);
                    leafPile_[i] = leafPile_.back();
                    leafPile_.pop_back();
                    leafPileDirty_ = true;
                } else {
                    ++i;
                }
            }
        }
        cur_ = 0;
    }
    if (leafPileDirty_) {
        leafPileDirty_ = false;
        MeshData groups[3];
        for (const LeafBit& l : leafPile_) {
            glm::mat4 m = glm::translate(glm::mat4(1.0f), l.pos);
            m = glm::rotate(m, l.yaw, glm::vec3(0, 0, 1));
            m = glm::rotate(m, l.tilt, glm::vec3(1, 0, 0));
            m = glm::scale(m, glm::vec3(0.32f, 0.32f, 0.12f));
            groups[l.color].append(leafShape_, m);
        }
        for (int c = 0; c < 3; ++c) leafPileMesh_[c].upload(groups[c]);
    }
}

} // namespace render

namespace render {

void Renderer::drawMemory(Shader& s, bool shadowPass, const snake::Game& game, const DrawFn& drawFn)
{
    auto draw = [&](const Mesh& mesh, const glm::mat4& model, int material, const glm::vec3& color, float flash = 0.0f,
                    bool castsShadow = true) { drawFn(mesh, model, material, color, flash, castsShadow); };
    const glm::mat4 I(1.0f);
    const float hw = 0.5f * static_cast<float>(board_.width()), hh = 0.5f * static_cast<float>(board_.height());
    const bool snowy = weather_.snowCover() > 0.5f;

    // Flowers where many apples were eaten (not under the snow).
    if (memory_ && !shadowPass && !snowy && season_.w < 0.6f) {
        if (const snake::WorldMemory::Marks* m = memory_->marks(board_.width(), board_.height())) {
            const glm::vec3 colors[4] = { { 0.95f, 0.92f, 0.95f }, { 0.98f, 0.82f, 0.15f }, { 0.70f, 0.42f, 0.90f }, { 0.95f, 0.45f, 0.55f } };
            for (int y = 0; y < m->h; ++y)
                for (int x = 0; x < m->w; ++x) {
                    const float f = m->flowers[static_cast<size_t>(y * m->w + x)];
                    if (f < 0.8f) continue;
                    const snake::Cell c{ x, y, board_.level(x, y) };
                    const glm::vec3 base = voxelCenter(board_, c) - glm::vec3(0.0f, 0.0f, 0.5f);
                    const int n = std::min(3, static_cast<int>(f));
                    for (int k = 0; k < n; ++k) {
                        const uint32_t h = static_cast<uint32_t>(x * 73856093) ^ static_cast<uint32_t>(y * 19349663) ^ static_cast<uint32_t>(k * 83492791);
                        const float ox = static_cast<float>(h % 1000u) / 1000.0f - 0.5f;
                        const float oy = static_cast<float>((h / 1000u) % 1000u) / 1000.0f - 0.5f;
                        const glm::vec3 p = base + glm::vec3(ox * 0.7f, oy * 0.7f, 0.0f);
                        const float sway = 0.04f * std::sin(time_ * 2.0f + ox * 9.0f) * (0.4f + wind_.strength());
                        draw(rope_, glm::scale(glm::translate(I, p), glm::vec3(0.01f, 0.01f, 0.17f)), shaders::kMatPlain, glm::vec3(0.2f, 0.45f, 0.12f), 0.0f, false);
                        const glm::vec3 top = p + glm::vec3(sway, 0.0f, 0.17f);
                        draw(bead_, glm::scale(glm::translate(I, top), glm::vec3(0.07f, 0.07f, 0.016f)), shaders::kMatPlain, colors[(h >> 20) % 4u], 0.0f, false);
                        draw(bead_, glm::scale(glm::translate(I, top + glm::vec3(0, 0, 0.012f)), glm::vec3(0.02f)), shaders::kMatPlain, glm::vec3(0.95f, 0.75f, 0.1f), 0.0f, false);
                    }
                }
        }
    }

    // The orchard: apple trees grown from apples nobody ate.
    if (memory_) {
        const TreeType& type = treeTypes_[0];
        for (const snake::WorldMemory::Tree& t : memory_->orchard()) {
            const float along = t.along * (t.side % 2 == 0 ? hw : hh);
            const glm::vec2 pos = t.side == 0 ? glm::vec2(along, -hh - t.out) : t.side == 1 ? glm::vec2(hw + t.out, along)
                                : t.side == 2 ? glm::vec2(along, hh + t.out) : glm::vec2(-hw - t.out, along);
            TreeInstance ti;
            ti.type = 0;
            ti.pos = pos;
            ti.scale = 0.22f + 0.5f * t.growth;
            ti.phase = static_cast<float>(t.seed % 628u) / 100.0f;
            ti.tint = glm::vec3(0.82f, 1.0f, 0.78f);
            ti.model = glm::scale(glm::rotate(glm::translate(I, glm::vec3(pos, 0.0f)), ti.phase, glm::vec3(0, 0, 1)), glm::vec3(ti.scale));
            s.set("uSway", treeSway(ti));
            draw(*type.trunk, ti.model, shaders::kMatBark, glm::vec3(1.0f));
            if (!shadowPass) s.set("uFoliageKind", 0);
            draw(*type.foliage, ti.model, shaders::kMatFoliage, ti.tint);
            s.set("uSway", glm::vec4(0.0f));
            // Grown, it bears apples in summer and autumn.
            if (t.growth >= 0.8f && !shadowPass && season_.y + season_.z > 0.5f && !snowy) {
                const float h = type.height * ti.scale;
                for (int k = 0; k < 9; ++k) {
                    const float a = static_cast<float>(k) * 2.39996f + ti.phase;
                    const float r = h * (0.22f + 0.06f * static_cast<float>(k % 3));
                    const glm::vec3 p(pos + glm::vec2(std::cos(a), std::sin(a)) * r, h * (0.55f + 0.05f * static_cast<float>(k % 4)));
                    draw(bead_, glm::scale(glm::translate(I, p), glm::vec3(0.07f * ti.scale + 0.03f)), shaders::kMatPlain,
                         glm::vec3(0.78f, 0.10f, 0.06f), 0.0f, false);
                }
            }
        }
    }

    // Glow-worms: tiny green lights at the foot of the walls on warm nights.
    if (!shadowPass && night_ > 0.4f && season_.w < 0.5f && !snowy && weather_.rain() < 0.3f) {
        for (size_t i = 0; i < glowWorms_.size(); ++i) {
            const float pulse = 0.55f + 0.45f * std::sin(time_ * (0.7f + 0.13f * static_cast<float>(i % 5)) + static_cast<float>(i) * 1.7f);
            s.set("uEmissive", glm::vec3(0.55f, 1.0f, 0.35f) * (5.0f * pulse * night_));
            draw(bead_, glm::scale(glm::translate(I, glowWorms_[i]), glm::vec3(0.04f, 0.04f, 0.025f)), shaders::kMatPlain,
                 glm::vec3(0.4f, 0.8f, 0.3f), 0.0f, false);
        }
        s.set("uEmissive", glm::vec3(0.0f));
    }
    (void)game;
}

} // namespace render
