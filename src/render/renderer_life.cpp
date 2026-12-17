// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// The renderer: apples, mice, frogs, animals from the forest, the eagle, mushrooms.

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

float Renderer::meadowBody(snake::VisitorKind kind)
{
    // Half its width and some room, from a trunk or a rock.
    switch (kind) {
    case snake::VisitorKind::Rabbit: return 0.3f;
    case snake::VisitorKind::Fox: return 0.4f;
    case snake::VisitorKind::Deer: return 0.5f;
    case snake::VisitorKind::Bear: return 0.65f;
    case snake::VisitorKind::WildSnake: return 0.45f;
    }
    return 0.5f;
}

const scenery::MeadowWay& Renderer::meadowWay(snake::Cell edge, snake::Dir out, float body) const
{
    for (const WayEntry& w : ways_)
        if (w.cell == edge && w.out == out && w.body == body) return w.way;
    if (ways_.size() >= 16) ways_.erase(ways_.begin());
    WayEntry w{ edge, out, body, scenery::MeadowWay() };
    w.way.plan(scenery_, meadowObstacles_, glm::vec2(cellBase(board_, edge)), glm::vec2(dirVec3(out)), 1.0f, body);
    ways_.push_back(std::move(w));
    return ways_.back().way;
}

glm::vec3 Renderer::visitorPoint(const snake::Visitor& v, float p) const
{
    if (v.path.empty()) return glm::vec3(0.0f);
    const float n = static_cast<float>(v.last());
    glm::vec3 at;
    if (p < 0.0f) {
        // Still in the meadow or in the forest: out of the board, round the
        // paddocks, the pond, the cottage, the trees and the rocks.
        at = glm::vec3(meadowWay(v.path.front(), v.enterFrom, meadowBody(v.kind)).at(-p), 0.0f);
    } else if (p > n) {
        at = glm::vec3(meadowWay(v.path.back(), v.leaveTo, meadowBody(v.kind)).at(p - n), 0.0f);
    } else {
        const int i = std::min(static_cast<int>(p), v.last() - 1 < 0 ? 0 : v.last() - 1);
        const float t = p - static_cast<float>(i);
        const glm::vec3 a = cellBase(board_, v.path[static_cast<size_t>(i)]);
        const glm::vec3 b = cellBase(board_, v.path[static_cast<size_t>(std::min(i + 1, v.last()))]);
        at = glm::mix(a, b, t);
    }
    at.z = 0.0f;
    return at;
}

void Renderer::drawLife(Shader& s, bool shadowPass, const snake::Game& game, const DrawFn& drawFn)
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

    // The animals.
    wildlife_.draw([&](const Mesh& mesh, const glm::mat4& model, int material, const glm::vec3& color, bool shadow) {
        draw(mesh, model, material, color, 0.0f, shadow);
    });

    // The frog (only in the rain): it hops from cell to cell.
    const snake::Bonus& frog = game.frog();
    if (frog.active) {
        const float t = smoothstep(0.0f, 1.0f, frog.moveT);
        const glm::vec3 a = cellBase(board, frog.from);
        const glm::vec3 b = cellBase(board, frog.cell);
        float open;
        const float hop = 0.25f * std::sin(kPi * std::min(frog.moveT, 1.0f)) * (frog.moveT < 1.0f ? 1.0f : 0.0f)
                        + burrow(frog, &open);
        const float grow = 1.0f;
        const glm::vec2 d(static_cast<float>(snake::dirX(frog.facing)), static_cast<float>(snake::dirY(frog.facing)));
        // Breathing: the throat puffs.
        const float puff = 1.0f + 0.06f * std::sin(time_ * 9.0f) * (frog.moveT >= 1.0f ? 1.0f : 0.0f);
        glm::mat4 m = glm::translate(I, glm::mix(a, b, t) + glm::vec3(0.0f, 0.0f, hop));
        m = glm::rotate(m, std::atan2(d.y, d.x), glm::vec3(0, 0, 1));
        m = glm::scale(m, glm::vec3(1.25f * grow) * glm::vec3(1.0f, puff, 1.0f));
        if (!shadowPass) s.set("uGloss", 0.3f + 0.7f * weather_.rain());   // glistening in the rain
        draw(frogBody_, m, shaders::kMatPlain, glm::vec3(0.28f, 0.62f, 0.16f));
        if (!shadowPass) s.set("uGloss", 0.0f);
        for (float side : { -1.0f, 1.0f }) {
            const glm::mat4 eyeM = glm::translate(m, glm::vec3(0.12f, 0.055f * side, 0.14f));
            draw(bead_, glm::scale(eyeM, glm::vec3(0.035f)), shaders::kMatPlain, glm::vec3(0.85f, 0.75f, 0.2f), 0.0f, false);
            draw(bead_, glm::scale(glm::translate(eyeM, glm::vec3(0.022f, 0.006f * side, 0.008f)), glm::vec3(0.018f)),
                 shaders::kMatPlain, glm::vec3(0.02f), 0.0f, false);
        }
        // It croaks, puffing out its vocal sac (with the chorus at night).
        if (frog.moveT >= 1.0f && frog.age > snake::kBurrowTime) drawVocalSac(m, chorus_.sac(frog.huntAt * 7.0f, time_), drawFn);
    }

    // Rocks on the board.
    for (const snake::Cell& c : game.obstacles()) {
        const unsigned h = static_cast<unsigned>(c.x * 73856093) ^ static_cast<unsigned>(c.y * 19349663);
        glm::mat4 m = glm::translate(I, cellBase(board, c) - glm::vec3(0.0f, 0.0f, 0.02f));
        m = glm::rotate(m, static_cast<float>(h % 628u) * 0.01f, glm::vec3(0, 0, 1));
        m = glm::scale(m, glm::vec3(0.44f, 0.40f, 0.36f + 0.06f * static_cast<float>((h >> 4) % 3u)));
        draw(*rockMeshes_[h % rockMeshes_.size()], m, shaders::kMatRock, glm::vec3(1.0f));
    }

    // Apples.
    // On the walls of the 3D map, apples hang out of the rock.
    auto drawApple = [&](const glm::mat4& frame, float lift, float scale, float spin, int material) {
        glm::mat4 m = glm::translate(frame, glm::vec3(0.0f, 0.0f, lift));
        m = glm::rotate(m, spin, glm::vec3(0, 0, 1));
        m = glm::rotate(m, 0.12f, glm::vec3(1, 0, 0));
        m = glm::scale(m, glm::vec3(scale));
        draw(apple_, m, material, glm::vec3(1.0f));
        glm::mat4 stem = glm::translate(m, glm::vec3(0.0f, 0.0f, 0.55f));
        stem = glm::rotate(stem, 0.3f, glm::vec3(1, 0, 0));
        draw(stem_, stem, shaders::kMatStem, glm::vec3(1.0f));
        glm::mat4 leaf = glm::translate(m, glm::vec3(0.0f, 0.06f, 0.82f));
        leaf = glm::rotate(leaf, 0.9f, glm::vec3(0, 0, 1));
        leaf = glm::rotate(leaf, -0.45f, glm::vec3(0, 1, 0));
        leaf = glm::scale(leaf, glm::vec3(0.95f));
        draw(leaf_, leaf, shaders::kMatLeaf, glm::vec3(1.0f));
    };

    if (game.state() != snake::GameState::Won) {
        const glm::mat4 frame = cellFrame(board, game.apple());
        const float age = game.appleAge();
        const float grow = easeOutBack(glm::clamp(age / 0.45f, 0.0f, 1.0f));
        const float bob = 0.035f * (1.0f + std::sin(time_ * 2.4f));
        const float scale = 0.27f * grow;
        // Summer: it goes bad if left too long. A crow pecks it smaller.
        const float rot = game.appleRot();
        const float bitten = 1.0f - 0.5f * game.appleBitten();
        if (!shadowPass) s.set("uRot", rot);
        if (scale > 0.001f)
            drawApple(frame, (0.245f * grow + bob * (1.0f - rot)) * bitten, scale * bitten, time_ * 0.6f * (1.0f - rot) + static_cast<float>(game.apple().x),
                      shaders::kMatApple);
        if (!shadowPass) s.set("uRot", 0.0f);
    }
    // A windfall: an apple blown off a tree, falling and bouncing.
    {
        const snake::Bonus& wf = game.windfall();
        if (wf.active) {
            const float t = wf.age;
            float z = 0.245f;
            if (t < 0.55f) z += 4.5f * (1.0f - (t / 0.55f) * (t / 0.55f));
            else if (t < 0.85f) z += 0.35f * std::sin(kPi * (t - 0.55f) / 0.3f);
            const float blink = wf.timeLeft() < 2.5f && std::fmod(wf.timeLeft(), 0.32f) < 0.1f ? 0.0f : 1.0f;
            if (blink > 0.0f) drawApple(cellFrame(board, wf.cell), z, 0.25f, 1.3f + static_cast<float>(wf.cell.y), shaders::kMatApple);
        }
    }
    if (eatenVisible_) {
        const float k = 1.0f - eatenT_;
        drawApple(glm::translate(I, eatenPos_), 0.0f, 0.27f * k * k, time_, shaders::kMatApple);
    }

    // Golden apple: spins faster, and blinks before vanishing.
    const snake::Bonus& golden = game.golden();
    if (golden.active) {
        const float left = golden.timeLeft();
        const bool hidden = left < 2.5f && std::fmod(left, 0.32f) < 0.1f;
        if (!hidden) {
            const float grow = easeOutBack(glm::clamp(golden.age / 0.45f, 0.0f, 1.0f));
            const float bob = 0.05f * (1.0f + std::sin(time_ * 3.5f));
            drawApple(cellFrame(board, golden.cell), 0.27f * grow + bob, 0.29f * grow, time_ * 2.2f, shaders::kMatGold);
        }
    }

    // The mouse.
    const snake::Bonus& mouse = game.mouse();
    if (mouse.active) {
        const float t = smoothstep(0.0f, 1.0f, mouse.moveT);
        const glm::vec3 a = cellBase(board, mouse.from);
        const glm::vec3 b = cellBase(board, mouse.cell);
        float open;
        const float hop = 0.05f * std::sin(kPi * mouse.moveT) * (mouse.moveT < 1.0f ? 1.0f : 0.0f) + burrow(mouse, &open);
        const float grow = 1.0f;
        mousePos_ = glm::mix(a, b, t) + glm::vec3(0.0f, 0.0f, hop);
        // Sniffing: the head bobs while it stands still.
        const float sniff = mouse.moveT >= 1.0f ? 0.03f * std::sin(time_ * 22.0f) : 0.0f;
        glm::mat4 m = glm::translate(I, mousePos_);
        m = glm::rotate(m, mouseYaw_, glm::vec3(0, 0, 1));
        m = glm::scale(m, glm::vec3(1.5f * grow));
        const glm::vec3 furColor(0.60f, 0.44f, 0.30f);
        const glm::vec3 pink(0.86f, 0.58f, 0.58f);
        draw(mouseBody_, m, shaders::kMatFur, furColor);
        for (float side : { -1.0f, 1.0f }) {
            glm::mat4 ear = glm::translate(m, glm::vec3(0.14f, 0.065f * side, 0.18f + sniff * 0.3f));
            ear = glm::rotate(ear, 0.35f * side, glm::vec3(0, 0, 1));
            ear = glm::rotate(ear, -0.25f * side, glm::vec3(1, 0, 0));
            draw(mouseEar_, ear, shaders::kMatPlain, pink, 0.0f, false);
            glm::mat4 eyeM = glm::translate(m, glm::vec3(0.215f, 0.045f * side, 0.135f + sniff * 0.2f));
            draw(bead_, glm::scale(eyeM, glm::vec3(0.019f)), shaders::kMatPlain, glm::vec3(0.02f), 0.0f, false);
        }
        glm::mat4 nose = glm::translate(m, glm::vec3(0.30f + sniff, 0.0f, 0.10f));
        draw(bead_, glm::scale(nose, glm::vec3(0.016f)), shaders::kMatPlain, pink, 0.0f, false);
        glm::mat4 tail = glm::translate(m, glm::vec3(-0.17f, 0.0f, 0.06f));
        tail = glm::rotate(tail, 0.35f * std::sin(time_ * 5.0f + 1.0f), glm::vec3(0, 0, 1));
        draw(mouseTail_, tail, shaders::kMatPlain, glm::vec3(0.75f, 0.55f, 0.52f), 0.0f, false);
    }

    // The eagle: it glides over, dives on a mouse or a frog, and flies away
    // with it.
    {
        const snake::Eagle& e = game.eagle();
        if (e.active) {
            const glm::vec3 at(e.x - 0.5f * static_cast<float>(board.width()), e.y - 0.5f * static_cast<float>(board.height()), e.z);
            const float yaw = std::atan2(e.vy, e.vx);
            const float h = std::max(1e-3f, std::hypot(e.vx, e.vy));
            const float pitch = -std::atan2(e.vz, h) * 0.8f;
            const bool diving = e.state == snake::Eagle::State::Diving;
            const bool leaving = e.state == snake::Eagle::State::Leaving;
            // Gliding with a few slow beats; folded while diving; hard work
            // when it carries its prey away.
            const float t = time_ + e.time;
            const float glide = std::fmod(t, 4.0f) < 1.2f ? std::sin(t * 7.0f) : 0.12f * std::sin(t * 1.5f);
            const float flap = diving ? 0.0f : (leaving ? 0.55f * std::sin(t * 9.0f) : 0.45f * glide);
            const float fold = diving ? 0.55f : 0.0f;
            glm::mat4 m = glm::translate(I, at);
            m = glm::rotate(m, yaw, glm::vec3(0, 0, 1));
            m = glm::rotate(m, pitch, glm::vec3(0, 1, 0));
            m = glm::rotate(m, eagleBank_, glm::vec3(1, 0, 0));   // it banks into its turns
            m = glm::scale(m, glm::vec3(1.5f));   // big enough to see it from afar
            // At night it is an owl: tawny, a round head with a pale face.
            const bool owl = e.owl;
            const glm::vec3 brown = owl ? glm::vec3(0.46f, 0.34f, 0.22f) : glm::vec3(0.24f, 0.15f, 0.08f);
            const glm::vec3 dark = owl ? glm::vec3(0.30f, 0.22f, 0.14f) : glm::vec3(0.13f, 0.08f, 0.05f);
            const glm::vec3 white = owl ? glm::vec3(0.52f, 0.40f, 0.27f) : glm::vec3(0.95f, 0.94f, 0.90f);
            const glm::vec3 yellow(0.95f, 0.72f, 0.12f);
            auto part = [&](const glm::mat4& base, const glm::vec3& c, const glm::vec3& size, int material, const glm::vec3& color) {
                draw(bead_, glm::scale(glm::translate(base, c), size), material, color);
            };
            part(m, { 0.0f, 0.0f, 0.0f }, { 0.27f, 0.10f, 0.095f }, shaders::kMatFur, brown);
            if (owl) {
                part(m, { 0.22f, 0.0f, 0.06f }, glm::vec3(0.12f), shaders::kMatFur, brown);
                part(m, { 0.30f, 0.0f, 0.06f }, { 0.04f, 0.10f, 0.09f }, shaders::kMatFur, glm::vec3(0.86f, 0.80f, 0.68f));
                for (float s : { -1.0f, 1.0f }) {
                    part(m, { 0.335f, 0.045f * s, 0.075f }, glm::vec3(0.028f), shaders::kMatPlain, glm::vec3(0.98f, 0.62f, 0.10f));
                    part(m, { 0.355f, 0.045f * s, 0.075f }, glm::vec3(0.014f), shaders::kMatPlain, glm::vec3(0.02f));
                }
                part(m, { 0.345f, 0.0f, 0.04f }, { 0.02f, 0.012f, 0.025f }, shaders::kMatPlain, glm::vec3(0.35f, 0.30f, 0.25f));
                part(m, { -0.27f, 0.0f, 0.0f }, { 0.08f, 0.075f, 0.018f }, shaders::kMatFur, dark);
            } else {
                part(m, { 0.27f, 0.0f, 0.05f }, glm::vec3(0.078f), shaders::kMatFur, white);
                part(m, { 0.35f, 0.0f, 0.035f }, { 0.055f, 0.025f, 0.03f }, shaders::kMatPlain, yellow);
                for (float s : { -1.0f, 1.0f })
                    part(m, { 0.31f, 0.045f * s, 0.075f }, glm::vec3(0.014f), shaders::kMatPlain, glm::vec3(0.02f));
                part(m, { -0.33f, 0.0f, 0.0f }, { 0.13f, 0.09f, 0.018f }, shaders::kMatFur, white);
            }
            for (float s : { -1.0f, 1.0f }) {
                // The wing: an inner and an outer part, with dark tips.
                glm::mat4 w = glm::translate(m, glm::vec3(0.02f, 0.07f * s, 0.03f));
                w = glm::rotate(w, -flap * s, glm::vec3(1, 0, 0));
                w = glm::rotate(w, fold * s, glm::vec3(0, 0, 1));
                part(w, { -0.02f, 0.22f * s, 0.0f }, { 0.13f, 0.23f, 0.022f }, shaders::kMatFur, brown);
                glm::mat4 o = glm::translate(w, glm::vec3(-0.03f, 0.44f * s, 0.0f));
                o = glm::rotate(o, -flap * 0.6f * s, glm::vec3(1, 0, 0));
                o = glm::rotate(o, (0.25f + fold) * s, glm::vec3(0, 0, 1));
                part(o, { -0.03f, 0.19f * s, 0.0f }, { 0.10f, 0.21f, 0.018f }, shaders::kMatFur, dark);
                // The primaries: long feathers spread like fingers at the tip
                // (more open while gliding), bending up in the air flow.
                const float spread = diving ? 0.05f : (std::fabs(flap) < 0.2f ? 0.22f : 0.12f);
                for (int f = 0; f < 5; ++f) {
                    glm::mat4 q = glm::translate(o, glm::vec3(-0.02f - 0.02f * static_cast<float>(f), 0.36f * s, 0.0f));
                    q = glm::rotate(q, (static_cast<float>(f) - 1.5f) * spread * -s, glm::vec3(0, 0, 1));
                    q = glm::rotate(q, -0.15f * s * (1.0f + 0.3f * static_cast<float>(f)), glm::vec3(1, 0, 0));
                    part(q, { 0.0f, 0.07f * s, 0.0f }, { 0.018f, 0.085f, 0.006f }, shaders::kMatPlain, dark * 0.7f);
                }
            }
            // Talons, and what they hold.
            const float reach = diving ? 0.10f : 0.0f;
            for (float s : { -1.0f, 1.0f })
                part(m, { 0.05f + reach, 0.04f * s, -0.10f - reach }, glm::vec3(0.025f), shaders::kMatPlain, yellow);
            if (e.carrying) {
                glm::mat4 p = glm::translate(m, glm::vec3(0.05f, 0.0f, -0.16f));
                p = glm::rotate(p, 0.4f * std::sin(t * 6.0f), glm::vec3(1, 0, 0));   // wriggling
                if (e.prey == snake::FoodKind::Frog) {
                    draw(frogBody_, glm::scale(p, glm::vec3(1.1f)), shaders::kMatPlain, glm::vec3(0.28f, 0.62f, 0.16f));
                } else {
                    draw(mouseBody_, glm::scale(p, glm::vec3(1.3f)), shaders::kMatFur, glm::vec3(0.60f, 0.44f, 0.30f));
                    glm::mat4 tail = glm::translate(glm::scale(p, glm::vec3(1.3f)), glm::vec3(-0.17f, 0.0f, 0.06f));
                    tail = glm::rotate(tail, 0.8f * std::sin(t * 7.0f), glm::vec3(0, 0, 1));
                    draw(mouseTail_, tail, shaders::kMatPlain, glm::vec3(0.75f, 0.55f, 0.52f));
                }
            }
        }
    }

    drawWildSnake(s, shadowPass, game, drawFn);

    // Birds fleeing the lightning: small and dark, beating their wings fast.
    for (const FleeBird& b : fleeBirds_) {
        const float yaw = std::atan2(b.vel.y, b.vel.x);
        glm::mat4 m = glm::rotate(glm::translate(I, b.pos), yaw, glm::vec3(0, 0, 1));
        draw(bead_, glm::scale(m, glm::vec3(0.07f, 0.03f, 0.03f)), shaders::kMatPlain, glm::vec3(0.06f), 0.0f, false);
        for (float sd : { -1.0f, 1.0f }) {
            glm::mat4 w = glm::rotate(m, 0.8f * std::sin(time_ * 22.0f + b.phase) * sd, glm::vec3(1, 0, 0));
            draw(bead_, glm::scale(glm::translate(w, glm::vec3(0.0f, 0.06f * sd, 0.0f)), glm::vec3(0.035f, 0.06f, 0.006f)),
                 shaders::kMatPlain, glm::vec3(0.08f), 0.0f, false);
        }
    }

    // Small life.
    if (!shadowPass) {
        for (const Insect& b : insects_) {
            const glm::vec3 d = glm::length(b.vel) > 1e-3f ? b.vel : glm::vec3(1.0f, 0.0f, 0.0f);
            glm::mat4 m = glm::translate(I, b.pos);
            m = glm::rotate(m, std::atan2(d.y, d.x) + (b.kind == 3 ? time_ * 3.0f : 0.0f), glm::vec3(0, 0, 1));
            const float flap = std::sin(time_ * (b.kind == 3 ? 30.0f : 60.0f) + b.phase);
            if (b.kind == 0) {
                // Grasshopper: green, long, with big back legs.
                draw(bead_, glm::scale(m, glm::vec3(0.05f, 0.014f, 0.016f)), shaders::kMatPlain, glm::vec3(0.35f, 0.55f, 0.12f), 0.0f, false);
                for (float sd : { -1.0f, 1.0f })
                    draw(bead_, glm::scale(glm::translate(m, glm::vec3(-0.015f, 0.014f * sd, 0.012f)), glm::vec3(0.03f, 0.005f, 0.012f)),
                         shaders::kMatPlain, glm::vec3(0.30f, 0.48f, 0.10f), 0.0f, false);
            } else if (b.kind == 1) {
                // Bee: yellow and black, wings a blur.
                draw(bead_, glm::scale(m, glm::vec3(0.025f, 0.017f, 0.017f)), shaders::kMatPlain, glm::vec3(0.95f, 0.75f, 0.10f), 0.0f, false);
                draw(bead_, glm::scale(glm::translate(m, glm::vec3(-0.012f, 0.0f, 0.0f)), glm::vec3(0.01f, 0.018f, 0.018f)), shaders::kMatPlain,
                     glm::vec3(0.05f), 0.0f, false);
                for (float sd : { -1.0f, 1.0f })
                    draw(bead_, glm::scale(glm::translate(m, glm::vec3(0.0f, 0.015f * sd, 0.014f + 0.004f * flap)), glm::vec3(0.012f, 0.02f, 0.002f)),
                         shaders::kMatPlain, glm::vec3(0.9f, 0.92f, 0.95f), 0.0f, false);
            } else if (b.kind == 2) {
                // Dragonfly: a long blue body, four glassy wings.
                draw(bead_, glm::scale(m, glm::vec3(0.10f, 0.011f, 0.011f)), shaders::kMatPlain, glm::vec3(0.10f, 0.45f, 0.75f), 0.0f, false);
                draw(bead_, glm::scale(glm::translate(m, glm::vec3(0.07f, 0.0f, 0.0f)), glm::vec3(0.018f)), shaders::kMatPlain, glm::vec3(0.1f, 0.3f, 0.4f),
                     0.0f, false);
                for (float sd : { -1.0f, 1.0f })
                    for (float fx : { 0.03f, -0.0f }) {
                        glm::mat4 w = glm::translate(m, glm::vec3(fx, 0.0f, 0.008f));
                        w = glm::rotate(w, 0.35f * flap * sd, glm::vec3(1, 0, 0));
                        draw(bead_, glm::scale(glm::translate(w, glm::vec3(0.0f, 0.06f * sd, 0.0f)), glm::vec3(0.016f, 0.06f, 0.002f)),
                             shaders::kMatPlain, glm::vec3(0.85f, 0.92f, 0.95f), 0.0f, false);
                    }
            } else {
                // Moth: pale, fluttering.
                for (float sd : { -1.0f, 1.0f }) {
                    glm::mat4 w = glm::rotate(m, 0.9f * flap * sd, glm::vec3(1, 0, 0));
                    draw(bead_, glm::scale(glm::translate(w, glm::vec3(0.0f, 0.025f * sd, 0.0f)), glm::vec3(0.02f, 0.028f, 0.003f)),
                         shaders::kMatPlain, glm::vec3(0.85f, 0.80f, 0.68f), 0.0f, false);
                }
            }
        }
    }

    // The crow: it lands on the apple and pecks at it.
    {
        const snake::Crow& c = game.crow();
        if (c.active) {
            const glm::vec3 at(c.x - 0.5f * static_cast<float>(board.width()), c.y - 0.5f * static_cast<float>(board.height()), c.z);
            const float yaw = std::atan2(c.vy, c.vx + 1e-4f);
            const bool pecking = c.state == snake::Crow::State::Pecking;
            const float t = time_ + c.time;
            glm::mat4 m = glm::translate(I, at + (pecking ? glm::vec3(-std::cos(yaw) * 0.18f, -std::sin(yaw) * 0.18f, -0.1f) : glm::vec3(0.0f)));
            m = glm::rotate(m, yaw, glm::vec3(0, 0, 1));
            const glm::vec3 black(0.04f, 0.04f, 0.06f);
            auto part = [&](const glm::mat4& base, const glm::vec3& p, const glm::vec3& size, const glm::vec3& color) {
                draw(bead_, glm::scale(glm::translate(base, p), size), shaders::kMatPlain, color);
            };
            part(m, { 0.0f, 0.0f, 0.10f }, { 0.13f, 0.065f, 0.065f }, black);
            // Pecking: the head goes down, again and again.
            const float peck = pecking ? std::max(0.0f, std::sin(t * 9.0f)) : 0.0f;
            glm::mat4 head = glm::translate(m, glm::vec3(0.12f, 0.0f, 0.15f - 0.09f * peck));
            head = glm::rotate(head, 0.6f * peck, glm::vec3(0, 1, 0));
            part(head, { 0.0f, 0.0f, 0.0f }, glm::vec3(0.05f), black);
            part(head, { 0.06f, 0.0f, -0.005f }, { 0.04f, 0.012f, 0.012f }, glm::vec3(0.12f, 0.12f, 0.13f));
            part(m, { -0.15f, 0.0f, 0.11f }, { 0.08f, 0.04f, 0.012f }, black);
            for (float sd : { -1.0f, 1.0f }) {
                glm::mat4 w = glm::translate(m, glm::vec3(0.0f, 0.05f * sd, 0.13f));
                const float flap = pecking ? 0.0f : 0.7f * std::sin(t * 14.0f);
                w = glm::rotate(w, (pecking ? -0.15f : -flap) * sd, glm::vec3(1, 0, 0));
                part(w, { -0.02f, pecking ? 0.02f * sd : 0.14f * sd, 0.0f }, pecking ? glm::vec3(0.11f, 0.03f, 0.03f) : glm::vec3(0.09f, 0.15f, 0.012f), black);
                if (!pecking) {
                    // Fingered wing tips, bending with each beat.
                    glm::mat4 tipM = glm::translate(w, glm::vec3(-0.03f, 0.27f * sd, 0.0f));
                    tipM = glm::rotate(tipM, -0.5f * flap * sd, glm::vec3(1, 0, 0));
                    for (int f = 0; f < 4; ++f) {
                        glm::mat4 q = glm::rotate(tipM, (static_cast<float>(f) - 1.5f) * 0.18f * -sd, glm::vec3(0, 0, 1));
                        part(q, { 0.0f, 0.04f * sd, 0.0f }, { 0.012f, 0.05f, 0.004f }, black * 1.5f);
                    }
                }
                if (pecking) part(m, { 0.02f, 0.03f * sd, 0.02f }, { 0.01f, 0.01f, 0.05f }, glm::vec3(0.15f));   // legs
            }
        }
    }

    // The hedgehog: brown spines, a pointed face; a ball of spines when
    // a snake comes close.
    {
        const snake::Bonus& h = game.hedgehog();
        if (h.active) {
            float open;
            const float sink = burrow(h, &open);
            const float t = smoothstep(0.0f, 1.0f, h.moveT);
            const glm::vec3 at = glm::mix(cellBase(board, h.from), cellBase(board, h.cell), t) + glm::vec3(0.0f, 0.0f, sink);
            const glm::vec2 d(static_cast<float>(snake::dirX(h.facing)), static_cast<float>(snake::dirY(h.facing)));
            const float curl = hedgehogCurl_;
            glm::mat4 m = glm::translate(I, at);
            m = glm::rotate(m, std::atan2(d.y, d.x), glm::vec3(0, 0, 1));
            m = glm::scale(m, glm::vec3(1.25f));
            const glm::vec3 spines(0.30f, 0.22f, 0.15f);
            const glm::vec3 tips(0.85f, 0.80f, 0.70f);
            const glm::vec3 face(0.62f, 0.48f, 0.34f);
            // The body: a dome, rounder when curled.
            draw(bead_, glm::scale(glm::translate(m, glm::vec3(0.0f, 0.0f, 0.08f + 0.04f * curl)),
                                   glm::vec3(0.17f - 0.04f * curl, 0.13f, 0.10f + 0.03f * curl)), shaders::kMatFur, spines);
            // Spines all over the back.
            for (int i = 0; i < 46; ++i) {
                const float a = static_cast<float>(i) * 2.39996f;
                const float r = std::sqrt((static_cast<float>(i) + 0.5f) / 46.0f);
                const glm::vec3 dir = glm::normalize(glm::vec3(std::cos(a) * r * 1.2f, std::sin(a) * r, 0.55f + 0.5f * (1.0f - r) + 0.4f * curl));
                const glm::vec3 base = glm::vec3(0.0f, 0.0f, 0.08f + 0.04f * curl) + dir * glm::vec3(0.13f, 0.10f, 0.08f);
                const glm::vec3 tip = base + dir * (0.07f + 0.02f * curl);
                const glm::vec3 wa = glm::vec3(m * glm::vec4(base, 1.0f));
                const glm::vec3 wb = glm::vec3(m * glm::vec4(tip, 1.0f));
                const glm::vec3 dd = wb - wa;
                const float len = glm::length(dd);
                const glm::vec3 z = dd / len;
                const glm::vec3 x = glm::normalize(glm::cross(std::fabs(z.z) < 0.9f ? glm::vec3(0, 0, 1) : glm::vec3(1, 0, 0), z));
                glm::mat4 sp(1.0f);
                sp[0] = glm::vec4(x * 0.009f, 0.0f);
                sp[1] = glm::vec4(glm::cross(z, x) * 0.009f, 0.0f);
                sp[2] = glm::vec4(dd, 0.0f);
                sp[3] = glm::vec4(wa, 1.0f);
                draw(rope_, sp, shaders::kMatPlain, i % 3 == 0 ? tips : spines * 0.8f, 0.0f, false);
            }
            if (curl < 0.9f) {
                // The face, tucked in when it curls up.
                const float out = 1.0f - curl;
                glm::mat4 f = glm::translate(m, glm::vec3(0.15f * out + 0.05f, 0.0f, 0.06f));
                draw(bead_, glm::scale(f, glm::vec3(0.07f, 0.05f, 0.045f) * out), shaders::kMatFur, face);
                draw(bead_, glm::scale(glm::translate(f, glm::vec3(0.07f * out, 0.0f, 0.0f)), glm::vec3(0.014f * out)), shaders::kMatPlain, glm::vec3(0.02f));
                for (float sd : { -1.0f, 1.0f })
                    draw(bead_, glm::scale(glm::translate(f, glm::vec3(0.02f * out, 0.03f * sd, 0.025f)), glm::vec3(0.009f * out)), shaders::kMatPlain,
                         glm::vec3(0.02f), 0.0f, false);
            }
        }
    }

    // Mushrooms: fly agarics, swaying a little in strong wind.
    for (const snake::Cell& c : game.mushrooms()) {
        const unsigned h = static_cast<unsigned>(c.x * 48271) ^ static_cast<unsigned>(c.y * 16807);
        const glm::vec3 base = cellBase(board, c);
        const glm::vec2 wd = wind_.direction();
        const float w = wind_.strength();
        const float sway = w * w * 0.18f * (0.6f + 0.4f * std::sin(time_ * 3.1f + static_cast<float>(h % 100u)));
        const int count = 1 + static_cast<int>(h % 3u);
        for (int k = 0; k < count; ++k) {
            const float a = static_cast<float>((h >> (4 + k * 3)) % 628u) * 0.01f;
            const glm::vec2 off = k == 0 ? glm::vec2(0.0f) : glm::vec2(std::cos(a), std::sin(a)) * 0.24f;
            const float size = (k == 0 ? 1.0f : 0.55f + 0.1f * static_cast<float>(k)) * 1.7f;
            glm::mat4 m = glm::translate(I, base + glm::vec3(off, 0.0f));
            m = glm::rotate(m, sway * (k == 0 ? 1.0f : 1.4f), glm::vec3(-wd.y, wd.x, 0.0f));
            m = glm::scale(m, glm::vec3(size));
            const float stemH = 0.22f;
            glm::mat4 stem = glm::scale(m, glm::vec3(0.065f, 0.065f, stemH));
            draw(rope_, stem, shaders::kMatPlain, glm::vec3(0.92f, 0.90f, 0.84f));
            draw(bead_, glm::scale(glm::translate(m, glm::vec3(0, 0, 0.03f)), glm::vec3(0.075f, 0.075f, 0.05f)), shaders::kMatPlain,
                 glm::vec3(0.90f, 0.88f, 0.80f));   // the bulb at the foot
            draw(bead_, glm::scale(glm::translate(m, glm::vec3(0, 0, stemH * 0.7f)), glm::vec3(0.075f, 0.075f, 0.015f)),
                 shaders::kMatPlain, glm::vec3(0.95f, 0.93f, 0.88f));   // the ring
            glm::mat4 cap = glm::translate(m, glm::vec3(0.0f, 0.0f, stemH));
            cap = glm::rotate(cap, static_cast<float>(h % 7u) * 0.04f, glm::vec3(1, 0, 0));
            draw(bead_, glm::scale(cap, glm::vec3(0.18f, 0.18f, 0.11f)), shaders::kMatMushroom, glm::vec3(1.0f));
        }
    }

    // The animals from the forest (and the fox at night).
    for (int vi = 0; vi < 2; ++vi) {
        const snake::Visitor& v = vi == 0 ? game.visitor() : game.fox();
        const VisitorAnim& A = anims_[vi];
        if (v.active && !v.path.empty()) {
            const bool rabbit = v.kind == snake::VisitorKind::Rabbit;
            const bool bear = v.kind == snake::VisitorKind::Bear;
            const bool fox = v.kind == snake::VisitorKind::Fox;
            const float back = rabbit || fox ? 0.0f : 0.5f;
            const float p = v.pos - back;
            glm::vec3 at = visitorPoint(v, p);
            const float n = static_cast<float>(v.last());
            // Over the wall of the board: a jump (the bear climbs over).
            float jump = 0.0f;
            for (const float edge : { -0.7f, n + 0.7f }) {
                const float t = 1.0f - std::fabs(p - edge) / 0.55f;
                if (t > 0.0f) jump = std::max(jump, std::sin(t * 0.5f * kPi));
            }
            at.z += jump * (rabbit ? 0.5f : (bear ? 0.4f : 0.65f));
            const float ph = A.phase;
            const bool still = v.pause > 0.0f;
            glm::mat4 m = glm::translate(I, at);
            m = glm::rotate(m, A.yaw, glm::vec3(0, 0, 1));
            // Shaking off the rain or the snow.
            if (A.shake > 0.0f) m = glm::rotate(m, std::sin(time_ * 34.0f) * 0.2f * A.shake, glm::vec3(1, 0, 0));
            // The fox fluffs up its fur in the cold.
            if (fox) {
                const float cold = std::min(1.0f, frost_ + weather_.snowCover() + std::max(0.0f, season_.w - 0.4f));
                m = glm::scale(m, glm::vec3(1.0f, 1.0f + 0.14f * cold, 1.0f + 0.1f * cold));
            }
            auto part = [&](const glm::vec3& c, const glm::vec3& size, int material, const glm::vec3& color, float pitch = 0.0f,
                            float roll = 0.0f, bool shadow = true) {
                glm::mat4 t = glm::translate(m, c);
                if (pitch != 0.0f) t = glm::rotate(t, pitch, glm::vec3(0, 1, 0));
                if (roll != 0.0f) t = glm::rotate(t, roll, glm::vec3(1, 0, 0));
                draw(bead_, glm::scale(t, size), material, color, 0.0f, shadow);
            };
            // A leg in two parts: it swings, and the knee bends while the leg
            // comes forward (the foot lifts off the ground).
            auto limb = [&](const glm::vec3& hip, float len, float r, float phase, float gait, const glm::vec3& color, bool front) {
                const float swing = gait * std::sin(phase);
                const float lift = gait > 0.0f ? std::max(0.0f, std::cos(phase)) : 0.0f;
                const float upper = len * 0.52f;
                const float lower = len * 0.50f;
                glm::mat4 t = glm::translate(m, hip);
                t = glm::rotate(t, kPi + swing, glm::vec3(0, 1, 0));
                draw(rope_, glm::scale(t, glm::vec3(r, r, upper)), shaders::kMatFur, color);
                glm::mat4 k = glm::translate(t, glm::vec3(0.0f, 0.0f, upper));
                draw(bead_, glm::scale(k, glm::vec3(r * 1.1f)), shaders::kMatFur, color);
                k = glm::rotate(k, (front ? 1.0f : 0.8f) * (0.12f + 1.1f * lift * std::min(1.0f, gait * 2.0f)), glm::vec3(0, 1, 0));
                draw(rope_, glm::scale(k, glm::vec3(r * 0.85f, r * 0.85f, lower)), shaders::kMatFur, color);
                const glm::vec3 foot = glm::vec3(k * glm::vec4(0.0f, 0.0f, lower, 1.0f));
                glm::mat4 f = glm::translate(I, foot);
                f = glm::rotate(f, A.yaw, glm::vec3(0, 0, 1));
                draw(bead_, glm::scale(f, glm::vec3(r * 1.5f, r * 1.2f, r * 0.9f)), shaders::kMatFur, color * 0.6f);
            };
            // Ears twitch now and then; the deer flicks its tail.
            const float tw = std::fmod(time_ * 0.37f + static_cast<float>(vi) * 0.5f, 1.0f);
            const float twitch = tw < 0.06f ? std::sin(tw / 0.06f * kPi * 2.0f) * 0.5f : 0.0f;
            const float tf = std::fmod(time_ * 0.23f + 0.3f, 1.0f);
            const float flick = tf < 0.08f ? std::sin(tf / 0.08f * kPi) : 0.0f;
            const glm::vec3 black(0.02f);
            if (rabbit) {
                // Hops: up and down, ears back while it runs.
                const float hop = still ? 0.0f : std::fabs(std::sin(ph));
                m = glm::translate(m, glm::vec3(0.0f, 0.0f, hop * 0.14f));
                m = glm::rotate(m, still ? 0.0f : -0.25f * std::cos(ph), glm::vec3(0, 1, 0));
                m = glm::scale(m, glm::vec3(1.35f));
                const glm::vec3 fur(0.56f, 0.46f, 0.36f);
                part({ 0.0f, 0.0f, 0.12f }, { 0.15f, 0.10f, 0.10f }, shaders::kMatFur, fur, -0.2f);
                part({ -0.07f, 0.0f, 0.11f }, { 0.11f, 0.11f, 0.10f }, shaders::kMatFur, fur);
                part({ 0.03f, 0.0f, 0.06f }, { 0.10f, 0.07f, 0.05f }, shaders::kMatFur, glm::vec3(0.85f, 0.80f, 0.72f));
                const float sniff = still ? 0.015f * std::sin(time_ * 20.0f) : 0.0f;
                part({ 0.14f + sniff, 0.0f, 0.20f }, { 0.075f, 0.062f, 0.062f }, shaders::kMatFur, fur);
                for (float s : { -1.0f, 1.0f }) {
                    const float earTilt = still ? -0.15f : -0.75f;
                    part({ 0.10f, 0.028f * s, 0.30f }, { 0.024f, 0.017f, 0.09f }, shaders::kMatFur, fur, earTilt, 0.18f * s);
                    part({ 0.188f + sniff, 0.037f * s, 0.225f }, glm::vec3(0.012f), shaders::kMatPlain, black, 0.0f, 0.0f, false);
                    // Big hind feet and small front ones.
                    part({ -0.05f, 0.06f * s, 0.02f }, { 0.08f, 0.025f, 0.02f }, shaders::kMatFur, fur * 0.9f);
                    part({ 0.10f, 0.04f * s, 0.03f }, { 0.03f, 0.018f, 0.03f }, shaders::kMatFur, fur * 0.9f);
                }
                part({ 0.212f + sniff, 0.0f, 0.205f }, glm::vec3(0.012f), shaders::kMatPlain, glm::vec3(0.85f, 0.5f, 0.55f), 0.0f, 0.0f, false);
                part({ -0.17f, 0.0f, 0.15f }, glm::vec3(0.04f), shaders::kMatFur, glm::vec3(0.95f, 0.94f, 0.92f));
            } else if (fox) {
                // The fox: slim, low, a pointed face, big ears, a bushy tail.
                const glm::vec3 orange(0.85f, 0.40f, 0.10f);
                const glm::vec3 white(0.95f, 0.92f, 0.86f);
                const glm::vec3 dark(0.12f, 0.08f, 0.06f);
                const float gait = still ? 0.0f : 0.55f;
                const float bob = still ? 0.0f : 0.015f * std::sin(ph * 2.0f);
                m = glm::translate(m, glm::vec3(0.0f, 0.0f, bob));
                // Stalking: low, the head forward.
                part({ 0.0f, 0.0f, 0.34f }, { 0.30f, 0.10f, 0.11f }, shaders::kMatFur, orange);
                part({ 0.12f, 0.0f, 0.30f }, { 0.12f, 0.08f, 0.08f }, shaders::kMatFur, white);
                part({ 0.36f, 0.0f, 0.42f }, { 0.10f, 0.085f, 0.08f }, shaders::kMatFur, orange);
                part({ 0.49f, 0.0f, 0.40f }, { 0.08f, 0.035f, 0.035f }, shaders::kMatFur, white, 0.15f);
                part({ 0.565f, 0.0f, 0.405f }, glm::vec3(0.018f), shaders::kMatPlain, dark, 0.0f, 0.0f, false);
                for (float s : { -1.0f, 1.0f }) {
                    part({ 0.33f, 0.055f * s, 0.53f }, { 0.03f, 0.035f, 0.07f }, shaders::kMatFur, orange, -0.1f, (0.25f + twitch * (s > 0 ? 1.0f : 0.0f)) * s);
                    part({ 0.43f, 0.045f * s, 0.45f }, glm::vec3(0.014f), shaders::kMatPlain, glm::vec3(0.9f, 0.7f, 0.1f), 0.0f, 0.0f, false);
                }
                // The tail: thick, white at the tip, swaying.
                const float sway = 0.25f * std::sin(time_ * 2.0f + ph);
                glm::mat4 tail = glm::translate(m, glm::vec3(-0.30f, 0.0f, 0.36f));
                tail = glm::rotate(tail, sway, glm::vec3(0, 0, 1));
                tail = glm::rotate(tail, 0.35f, glm::vec3(0, 1, 0));
                draw(bead_, glm::scale(glm::translate(tail, glm::vec3(-0.16f, 0.0f, 0.0f)), glm::vec3(0.17f, 0.07f, 0.07f)), shaders::kMatFur, orange);
                draw(bead_, glm::scale(glm::translate(tail, glm::vec3(-0.32f, 0.0f, 0.0f)), glm::vec3(0.06f, 0.05f, 0.05f)), shaders::kMatFur, white);
                for (float s : { -1.0f, 1.0f }) {
                    limb({ 0.20f, 0.06f * s, 0.30f }, 0.30f, 0.025f, ph + (s > 0 ? 0.0f : kPi), gait, dark, true);
                    limb({ -0.20f, 0.06f * s, 0.30f }, 0.30f, 0.028f, ph + (s > 0 ? kPi : 0.0f), gait, dark, false);
                }
            } else if (!bear) {
                // The deer: slender, long legs, a white tail; the bucks have antlers.
                const glm::vec3 fur(0.60f, 0.39f, 0.20f);
                const glm::vec3 cream(0.88f, 0.80f, 0.66f);
                const float gait = still ? 0.0f : 0.45f;
                const float bob = still ? 0.0f : 0.025f * std::fabs(std::sin(ph));
                m = glm::translate(m, glm::vec3(0.0f, 0.0f, bob));
                // Shoulders and hips roll a little with the steps.
                m = glm::rotate(m, still ? 0.0f : 0.04f * std::sin(ph), glm::vec3(1, 0, 0));
                part({ 0.0f, 0.0f, 0.74f }, { 0.40f, 0.15f, 0.17f }, shaders::kMatFur, fur);
                part({ 0.02f, 0.0f, 0.66f }, { 0.32f, 0.12f, 0.10f }, shaders::kMatFur, cream);
                part({ 0.26f, 0.0f, 0.78f }, { 0.13f, 0.14f, 0.15f }, shaders::kMatFur, fur);
                // Neck and head; it looks around when it stops.
                const float look = still ? 0.6f * std::sin(time_ * 1.3f) : 0.0f;
                glm::mat4 neck = glm::translate(m, glm::vec3(0.30f, 0.0f, 0.82f));
                neck = glm::rotate(neck, look, glm::vec3(0, 0, 1));
                neck = glm::rotate(neck, 0.45f, glm::vec3(0, 1, 0));
                draw(rope_, glm::scale(neck, glm::vec3(0.07f, 0.065f, 0.36f)), shaders::kMatFur, fur);
                glm::mat4 head = glm::translate(neck, glm::vec3(0.0f, 0.0f, 0.38f));
                head = glm::rotate(head, -0.15f, glm::vec3(0, 1, 0));
                const glm::mat4 keep = m;
                m = head;
                part({ 0.06f, 0.0f, 0.0f }, { 0.14f, 0.065f, 0.07f }, shaders::kMatFur, fur);
                part({ 0.19f, 0.0f, -0.01f }, glm::vec3(0.03f), shaders::kMatPlain, black, 0.0f, 0.0f, false);
                for (float s : { -1.0f, 1.0f }) {
                    part({ 0.04f, 0.05f * s, 0.04f }, glm::vec3(0.016f), shaders::kMatPlain, black, 0.0f, 0.0f, false);
                    part({ -0.03f, 0.08f * s, 0.07f }, { 0.03f, 0.07f, 0.018f }, shaders::kMatFur, fur, 0.0f, (0.4f + twitch * (s > 0 ? 1.0f : 0.3f)) * s);
                    if (A.antlers) {
                        const glm::vec3 a0(-0.02f, 0.03f * s, 0.06f);
                        const glm::vec3 a1(-0.06f, 0.11f * s, 0.30f);
                        const glm::vec3 a2(-0.02f, 0.16f * s, 0.44f);
                        const glm::vec3 b1(0.08f, 0.10f * s, 0.36f);
                        const glm::vec3 b2(-0.14f, 0.15f * s, 0.40f);
                        auto antler = [&](const glm::vec3& p0, const glm::vec3& p1, float r) {
                            const glm::vec3 w0 = glm::vec3(head * glm::vec4(p0, 1.0f));
                            const glm::vec3 w1 = glm::vec3(head * glm::vec4(p1, 1.0f));
                            const glm::vec3 d = w1 - w0;
                            const float len = glm::length(d);
                            const glm::vec3 z = d / len;
                            const glm::vec3 x = glm::normalize(glm::cross(std::fabs(z.z) < 0.9f ? glm::vec3(0, 0, 1) : glm::vec3(1, 0, 0), z));
                            glm::mat4 t(1.0f);
                            t[0] = glm::vec4(x * r, 0.0f);
                            t[1] = glm::vec4(glm::cross(z, x) * r, 0.0f);
                            t[2] = glm::vec4(d, 0.0f);
                            t[3] = glm::vec4(w0, 1.0f);
                            draw(rope_, t, shaders::kMatBark, glm::vec3(0.78f, 0.68f, 0.52f));
                        };
                        antler(a0, a1, 0.016f);
                        antler(a1, a2, 0.012f);
                        antler(a1 + (a2 - a1) * 0.2f, b1, 0.010f);
                        antler(a1 + (a2 - a1) * 0.4f, b2, 0.010f);
                    }
                }
                m = keep;
                part({ -0.40f, 0.0f, 0.82f + 0.04f * flick }, { 0.05f, 0.045f, 0.07f }, shaders::kMatFur, glm::vec3(0.96f), 0.5f - 1.1f * flick);
                for (float s : { -1.0f, 1.0f }) {
                    limb({ 0.28f, 0.08f * s, 0.66f }, 0.66f, 0.032f, ph + (s > 0 ? 0.0f : kPi), gait, fur, true);
                    limb({ -0.28f, 0.08f * s, 0.66f }, 0.66f, 0.036f, ph + (s > 0 ? kPi : 0.0f), gait, fur, false);
                }
            } else {
                // The bear: heavy, a hump on the shoulders, a rolling walk.
                const glm::vec3 fur(0.27f, 0.17f, 0.10f);
                const glm::vec3 muzzle(0.55f, 0.42f, 0.30f);
                const float gait = still ? 0.0f : 0.35f;
                const float roll = still ? 0.0f : 0.06f * std::sin(ph);
                m = glm::rotate(m, roll, glm::vec3(1, 0, 0));
                part({ -0.05f, 0.0f, 0.58f }, { 0.55f, 0.30f, 0.30f }, shaders::kMatFur, fur);
                part({ 0.22f, 0.0f, 0.74f }, { 0.26f, 0.24f, 0.20f }, shaders::kMatFur, fur * 1.08f);
                const float nod = still ? 0.12f * std::sin(time_ * 0.9f) : 0.04f * std::sin(ph * 2.0f);
                const glm::mat4 keep = m;
                m = glm::rotate(glm::translate(m, glm::vec3(0.52f, 0.0f, 0.68f)), nod, glm::vec3(0, 1, 0));
                part({ 0.04f, 0.0f, 0.04f }, { 0.20f, 0.18f, 0.17f }, shaders::kMatFur, fur);
                part({ 0.22f, 0.0f, -0.01f }, { 0.10f, 0.08f, 0.07f }, shaders::kMatFur, muzzle);
                part({ 0.315f, 0.0f, 0.01f }, glm::vec3(0.03f), shaders::kMatPlain, black, 0.0f, 0.0f, false);
                for (float s : { -1.0f, 1.0f }) {
                    part({ -0.02f, 0.13f * s, 0.17f }, { 0.05f, 0.06f, 0.06f }, shaders::kMatFur, fur, 0.0f, twitch * 0.6f * s);
                    part({ 0.15f, 0.08f * s, 0.08f }, glm::vec3(0.018f), shaders::kMatPlain, black, 0.0f, 0.0f, false);
                }
                m = keep;
                part({ -0.56f, 0.0f, 0.64f }, glm::vec3(0.06f), shaders::kMatFur, fur);
                for (float s : { -1.0f, 1.0f }) {
                    limb({ 0.30f, 0.16f * s, 0.42f }, 0.42f, 0.10f, ph + (s > 0 ? 0.0f : kPi), gait, fur, true);
                    limb({ -0.35f, 0.16f * s, 0.42f }, 0.42f, 0.11f, ph + (s > 0 ? kPi : 0.0f), gait, fur, false);
                }
            }
        }
    }
}

void Renderer::drawContactShadows(const snake::Game& game, const std::function<void(const glm::vec2&, const glm::vec2&, float, float)>& decal)
{
    const snake::Board& board = game.board();
    // Under the snakes: a soft dark band where the body touches the ground.
    for (cur_ = 0; cur_ < lookCount_; ++cur_) {
        const float len = L().path.length();
        const float fade = 1.0f - L().style.crumble;
        if (fade <= 0.01f) continue;
        for (float sd = 0.0f; sd <= len; sd += 0.2f) {
            glm::vec3 T, up;
            const glm::vec3 p = L().path.point(sd, &T, &up);
            if (up.z < 0.7f) continue;   // on a wall
            const float r = bodyRadius(L().path, L().style, sd);
            decal(glm::vec2(p), glm::vec2(r * 2.6f, r * 2.0f), std::atan2(T.y, T.x), 0.30f * fade);
        }
    }
    cur_ = 0;
    // Under the small things.
    auto under = [&](snake::Cell c, float size, float dark) {
        if (board.primaryDown(c) != snake::Dir::Sink) return;
        decal(glm::vec2(cellBase(board, c)), glm::vec2(size), 0.0f, dark);
    };
    if (game.state() != snake::GameState::Won) under(game.apple(), 0.5f * (1.0f - 0.5f * game.appleBitten()), 0.35f);
    if (game.golden().active) under(game.golden().cell, 0.5f, 0.35f);
    if (game.windfall().active && game.windfall().age > 0.55f) under(game.windfall().cell, 0.45f, 0.35f);
    for (const snake::Cell& c : game.mushrooms()) under(c, 0.55f, 0.35f);
    for (const snake::Bonus* b : { &game.mouse(), &game.frog(), &game.hedgehog() })
        if (b->active && b->age > snake::kBurrowTime) under(b->cell, 0.45f, 0.3f);
    for (int vi = 0; vi < 2; ++vi) {
        const snake::Visitor& v = vi == 0 ? game.visitor() : game.fox();
        if (!v.active || v.path.empty()) continue;
        const bool rabbit = v.kind == snake::VisitorKind::Rabbit;
        const bool big = v.kind == snake::VisitorKind::Bear || v.kind == snake::VisitorKind::Deer;
        const glm::vec3 at = visitorPoint(v, v.pos - (big ? 0.5f : 0.0f));
        const float yaw = anims_[vi].yaw;
        decal(glm::vec2(at), rabbit ? glm::vec2(0.5f, 0.35f) : big ? glm::vec2(1.4f, 0.7f) : glm::vec2(0.8f, 0.4f), yaw, 0.3f);
    }
}

void Renderer::updateLife(float dt, const snake::Game& game)
{
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    const bool warm = season_.x + season_.y > 0.6f;
    const bool fair = weather_.rain() < 0.1f && weather_.snow() < 0.1f;
    const float day = clock_.daylight();
    for (Insect& b : insects_) b.life -= dt;
    insects_.erase(std::remove_if(insects_.begin(), insects_.end(), [](const Insect& b) { return b.life <= 0.0f; }), insects_.end());
    auto count = [&](int kind) { return static_cast<int>(std::count_if(insects_.begin(), insects_.end(), [kind](const Insect& b) { return b.kind == kind; })); };

    // Grasshoppers jump away from the snake's head (warm days, on the grass).
    if (warm && fair && day > 0.5f && game.state() == snake::GameState::Playing && !game.paused()) {
        hopperTimer_ -= dt;
        if (hopperTimer_ <= 0.0f && headUp().z > 0.7f) {
            hopperTimer_ = 0.6f + u(rng_) * 1.4f;
            const glm::vec3 head = headPosition();
            const float a = u(rng_) * 6.2832f;
            const glm::vec3 at = head + glm::vec3(std::cos(a), std::sin(a), 0.0f) * (0.6f + u(rng_) * 0.6f);
            const glm::vec3 away = glm::normalize(at - head);
            Insect h{ 0, glm::vec3(at.x, at.y, groundZ(glm::vec2(at)) + 0.02f), away * 1.6f + glm::vec3(0.0f, 0.0f, 2.4f), glm::vec3(0.0f), 0.65f,
                      u(rng_) * 6.0f, 0.0f, 0 };
            insects_.push_back(h);
        }
    }
    // Bees by the flowers of the meadow.
    if (warm && fair && day > 0.6f && count(1) < 5) {
        const float a = u(rng_) * 6.2832f;
        const float r = extent_ + 1.5f + u(rng_) * 6.0f;
        insects_.push_back(Insect{ 1, glm::vec3(std::cos(a) * r, std::sin(a) * r, 0.5f), glm::vec3(0.0f), glm::vec3(0.0f), 30.0f + u(rng_) * 20.0f,
                                   u(rng_) * 6.0f, 0.0f, 0 });
    }
    // A dragonfly over the puddles.
    if (warm && day > 0.5f && weather_.rain() < 0.2f && count(2) < 1) {
        for (int y = 0; y < board_.height() && count(2) < 1; ++y)
            for (int x = 0; x < board_.width(); ++x)
                if (game.puddle(x, y) > 0.6f && !game.frozen()) {
                    const glm::vec3 c = cellBase(board_, snake::Cell{ x, y, 0 });
                    insects_.push_back(Insect{ 2, c + glm::vec3(0.0f, 0.0f, 0.8f), glm::vec3(0.0f), c, 25.0f, u(rng_) * 6.0f, 0.0f, 0 });
                    break;
                }
    }
    // Moths around the lamps, on warm nights.
    if (season_.w < 0.5f && count(3) < 8) {
        for (int i = 0; i < 4; ++i)
            if (lamps_[i].level > 0.5f && u(rng_) < dt * 2.0f)
                insects_.push_back(Insect{ 3, lamps_[i].head + glm::vec3(0.0f, 0.0f, -0.3f), glm::vec3(0.0f), lamps_[i].head, 12.0f + u(rng_) * 10.0f,
                                           u(rng_) * 6.0f, 0.0f, i });
    }

    for (Insect& b : insects_) {
        b.retarget -= dt;
        if (b.kind == 0) {
            // A jump: up and down again.
            b.vel.z -= 9.0f * dt;
            b.pos += b.vel * dt;
            const float g = groundZ(glm::vec2(b.pos)) + 0.02f;
            if (b.pos.z < g) {
                b.pos.z = g;
                b.vel = glm::vec3(0.0f);
            }
        } else {
            if (b.retarget <= 0.0f) {
                b.retarget = b.kind == 2 ? 0.6f + u(rng_) * 1.2f : 0.5f + u(rng_) * 1.5f;
                glm::vec3 centre = b.kind == 1 ? glm::vec3(glm::vec2(b.pos), 0.4f) : b.kind == 2 ? b.target : lamps_[b.home].head;
                const float spread = b.kind == 1 ? 1.2f : b.kind == 2 ? 1.4f : 0.5f;
                const glm::vec3 to = centre + glm::vec3((u(rng_) - 0.5f) * 2.0f * spread, (u(rng_) - 0.5f) * 2.0f * spread,
                                                        b.kind == 3 ? (u(rng_) - 0.6f) * 0.8f : 0.3f + u(rng_) * 0.6f);
                if (b.kind == 1) b.target = to;
                else b.vel = (to - b.pos) * (b.kind == 2 ? 3.0f : 2.0f);
                if (b.kind == 1) b.vel = (to - b.pos) * 1.5f;
            }
            // Dragonflies dart and stop; bees and moths wander.
            const float damp = b.kind == 2 ? 4.0f : 1.0f;
            b.vel *= std::exp(-damp * dt);
            b.pos += b.vel * dt + glm::vec3(std::sin(time_ * 13.0f + b.phase), std::cos(time_ * 11.0f + b.phase), std::sin(time_ * 7.0f + b.phase))
                                      * (b.kind == 3 ? 0.6f : 0.15f) * dt;
            b.pos.z = std::max(b.pos.z, groundZ(glm::vec2(b.pos)) + 0.15f);
            if (b.kind == 3 && lamps_[b.home].level < 0.3f) b.life = std::min(b.life, 0.5f);
            if (b.kind == 2 && (!fair || game.frozen())) b.life = std::min(b.life, 0.5f);
        }
    }

    // Rain splashing on the walls, the rocks and the snake; drops falling
    // from the trees and the ladders after it.
    if (weather_.rain() > 0.3f) {
        splashTimer_ -= dt * weather_.rain() * 40.0f;
        while (splashTimer_ <= 0.0f) {
            splashTimer_ += 1.0f;
            const float pick = u(rng_);
            if (pick < 0.4f && looks_[0].path.length() > 0.5f) {
                const float sd = u(rng_) * looks_[0].path.length();
                glm::vec3 up;
                const glm::vec3 p = looks_[0].path.point(sd, nullptr, &up);
                particles_.splash(p + up * 0.22f);
            } else if (pick < 0.7f && !rocks_.empty()) {
                const RockInstance& r = rocks_[rng_() % rocks_.size()];
                particles_.splash(glm::vec3(r.model[3]) + glm::vec3(0.0f, 0.0f, glm::length(glm::vec3(r.model[2])) * 0.8f));
            } else {
                const float hw = 0.5f * static_cast<float>(board_.width()) + 0.5f * kWallThickness;
                const float t = (u(rng_) - 0.5f) * 2.0f;
                const glm::vec2 p = u(rng_) < 0.5f ? glm::vec2(t * hw, u(rng_) < 0.5f ? hw : -hw) : glm::vec2(u(rng_) < 0.5f ? hw : -hw, t * hw);
                particles_.splash(glm::vec3(p, groundZ(glm::clamp(p, glm::vec2(-hw + 0.3f), glm::vec2(hw - 0.3f))) + 0.36f));
            }
        }
    } else if (weather_.wet() > 0.3f) {
        dripTimer_ -= dt * weather_.wet() * 6.0f;
        while (dripTimer_ <= 0.0f) {
            dripTimer_ += 1.0f;
            if (u(rng_) < 0.6f && !trees_.empty()) {
                const TreeInstance& t = trees_[rng_() % trees_.size()];
                const float h = treeTypes_[static_cast<size_t>(t.type)].height * t.scale;
                particles_.drip(glm::vec3(t.pos + glm::vec2(u(rng_) - 0.5f, u(rng_) - 0.5f) * t.scale, h * 0.45f));
            } else if (!board_.ladders().empty()) {
                const snake::Board::Ladder& l = board_.ladders()[rng_() % board_.ladders().size()];
                const glm::vec3 c = voxelCenter(board_, snake::Cell{ l.x, l.y, l.bottom });
                const glm::vec3 in = dirVec3(l.toward);
                particles_.drip(glm::vec3(c.x + in.x * 0.4f, c.y + in.y * 0.4f, static_cast<float>(l.bottom) + u(rng_) * static_cast<float>(l.top - l.bottom)));
            }
        }
    }
}

} // namespace render

namespace render {

void Renderer::drawWildSnake(Shader& s, bool shadowPass, const snake::Game& game, const DrawFn& drawFn)
{
    const snake::Visitor& v = game.wildSnake();
    if (!v.active || wildLook_.body.empty()) return;
    auto draw = [&](const Mesh& mesh, const glm::mat4& model, int material, const glm::vec3& color, float flash = 0.0f,
                    bool castsShadow = true) { drawFn(mesh, model, material, color, flash, castsShadow); };
    // A black racer: glossy blue-black, a yellow collar, dark eyes.
    if (!shadowPass) {
        s.set("uSpecies", 6);
        s.set("uIris", glm::vec3(0.16f, 0.12f, 0.08f));
        s.set("uSkinWet", weather_.wet() * 0.6f);
        s.set("uShed", 0.0f);
        s.set("uScare", 0.0f);
    }
    draw(wildLook_.body, glm::mat4(1.0f), shaders::kMatSkin, glm::vec3(1.0f));
    // The head: smaller than the player's, raised when it stops to look round.
    glm::vec3 T, up;
    const glm::vec3 p = wildLook_.path.point(0.0f, &T, &up);
    glm::vec3 f = glm::normalize(glm::vec3(T.x, T.y, 0.0f) + glm::vec3(0.0f, 0.0f, 0.35f * wildRaise_));
    // Looking around while it stops.
    const float look = wildRaise_ * 0.6f * std::sin(time_ * 1.3f);
    f = glm::normalize(glm::vec3(f.x * std::cos(look) - f.y * std::sin(look), f.x * std::sin(look) + f.y * std::cos(look), f.z));
    glm::vec3 side = glm::cross(glm::vec3(0, 0, 1), f);
    side = glm::length(side) > 1e-4f ? glm::normalize(side) : glm::vec3(0, 1, 0);
    const glm::vec3 u = glm::normalize(glm::cross(f, side));
    glm::mat4 m(1.0f);
    m[0] = glm::vec4(f, 0.0f);
    m[1] = glm::vec4(side, 0.0f);
    m[2] = glm::vec4(u, 0.0f);
    m[3] = glm::vec4(p + up * (0.16f * 0.55f - SnakePath::kLift + wildLook_.style.headLift), 1.0f);
    m = glm::scale(m, glm::vec3(0.62f, 0.55f, 0.55f));
    draw(head_, m, shaders::kMatHead, glm::vec3(1.0f));
    for (float sd : { -1.0f, 1.0f }) {
        const glm::mat4 eyeModel = glm::translate(m, glm::vec3(kEyeLocal.x, kEyeLocal.y * sd, kEyeLocal.z));
        if (!shadowPass) {
            s.set("uEyeForward", glm::normalize(glm::mat3(m) * glm::vec3(0.55f, sd, 0.25f)));
            s.set("uEyeUp", glm::normalize(glm::mat3(m) * glm::vec3(0.0f, 0.0f, 1.0f)));
        }
        draw(eye_, eyeModel, shaders::kMatEye, glm::vec3(1.0f), 0.0f, false);
    }
    // It tastes the air often.
    const float tt = std::fmod(time_ * 0.8f, 1.0f);
    if (tt < 0.45f) {
        const float ext = std::sin(kPi * tt / 0.45f);
        glm::mat4 t = glm::translate(m, kSnoutLocal + glm::vec3((ext - 1.0f) * 0.22f, 0.0f, 0.0f));
        t = glm::rotate(t, 0.18f * std::sin(tt * 60.0f) * ext, glm::vec3(0, 0, 1));
        draw(tongue_, t, shaders::kMatPlain, kTongueColor, 0.0f, false);
    }
    if (!shadowPass) {
        s.set("uSpecies", species_);
        s.set("uIris", iris_);
        s.set("uSkinWet", 0.0f);
    }
}

} // namespace render
