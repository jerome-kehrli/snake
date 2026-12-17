// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// The renderer: the HUD, the floating texts and the plan of the auto-pilot.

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

void Renderer::drawOverlay(const snake::Game& game, const glm::mat4& viewProj)
{
    const std::vector<snake::Cell>& path = game.plannedPath();
    if (path.empty() || !game.autopilot() || game.state() != snake::GameState::Playing) return;

    glm::vec3 color(0.35f, 0.90f, 1.0f);
    if (game.plannedKind() == snake::AutopilotDecision::Kind::FollowTail) color = glm::vec3(1.0f, 0.70f, 0.25f);
    if (game.plannedKind() == snake::AutopilotDecision::Kind::Survive) color = glm::vec3(1.0f, 0.3f, 0.25f);

    overlay_.use();
    overlay_.set("uViewProj", viewProj);
    overlay_.set("uShape", 0);
    for (size_t i = 0; i < path.size(); ++i) {
        // A wave running from the head along the planned path.
        const float wave = 0.5f + 0.5f * std::sin(time_ * 6.0f - static_cast<float>(i) * 0.6f);
        glm::mat4 m = glm::translate(cellFrame(game.board(), path[i]), glm::vec3(0.0f, 0.0f, 0.015f));
        m = glm::scale(m, glm::vec3(0.55f + 0.1f * wave));
        overlay_.set("uModel", m);
        overlay_.set("uColor", glm::vec4(color, 0.35f + 0.25f * wave));
        disc_.draw();
    }
    // Target ring.
    overlay_.set("uShape", 1);
    glm::mat4 m = glm::translate(cellFrame(game.board(), path.back()), glm::vec3(0.0f, 0.0f, 0.02f));
    m = glm::scale(m, glm::vec3(0.95f + 0.1f * std::sin(time_ * 4.0f)));
    overlay_.set("uModel", m);
    overlay_.set("uColor", glm::vec4(color, 0.8f));
    disc_.draw();
}

void Renderer::drawPopups(const glm::mat4& viewProj, float W, float H, float scale)
{
    for (const Popup& p : popups_) {
        const glm::vec4 c = viewProj * glm::vec4(p.pos, 1.0f);
        if (c.w <= 0.01f) continue;
        const float x = (c.x / c.w * 0.5f + 0.5f) * W;
        const float y = (0.5f - c.y / c.w * 0.5f) * H;
        const float s = scale * 2.2f;
        glm::vec4 col = p.color;
        col.a *= 1.0f - smoothstep(0.6f, 1.0f, p.t);
        hud_.text(x - hud_.textWidth(p.text, s) * 0.5f, y, p.text, s, col);
    }
}

void Renderer::drawHud(const snake::Game& game, int width, int height, const UiState& ui)
{
    const float W = static_cast<float>(width);
    const float H = static_cast<float>(height);
    const float s = std::max(1.5f, std::round(H / 360.0f));   // text scale
    const float pad = 6.0f * s;
    const glm::vec4 white(1.0f, 1.0f, 1.0f, 1.0f);
    const glm::vec4 gold(1.0f, 0.86f, 0.40f, 1.0f);
    const glm::vec4 soft(0.85f, 0.90f, 0.85f, 0.85f);
    char buf[128];

    hud_.begin(W, H);
    drawPopups(lastViewProj_, W, H, s);

    // Score panel (one per player).
    if (ui.showGameHud) {
        const float big = s * 2.0f;
        const float x = pad;
        const float y = pad;
        const float w = 150.0f * s;
        const float h = 52.0f * s;
        const bool duel = game.players() > 1;
        for (int k = 0; k < game.players(); ++k) {
            const float px = x + static_cast<float>(k) * (w + 6.0f * s);
            hud_.panel(px, y, w, h);
            const glm::vec4 title = !duel ? gold : (k == 0 ? glm::vec4(0.55f, 0.90f, 1.0f, 1.0f) : glm::vec4(1.0f, 0.62f, 0.45f, 1.0f));
            if (duel) std::snprintf(buf, sizeof(buf), "P%d  %d", k + 1, game.score(k));
            else std::snprintf(buf, sizeof(buf), "SCORE %d", game.score());
            hud_.text(px + 5.0f * s, y + 5.0f * s, buf, big, title);
            if (duel) std::snprintf(buf, sizeof(buf), "LENGTH %d", game.length(k));
            else std::snprintf(buf, sizeof(buf), "BEST %d    LENGTH %d", game.best(), game.length());
            hud_.text(px + 5.0f * s, y + 27.0f * s, buf, s, soft);
            const bool autoOn = game.autopilot(k);
            const char* who = autoOn ? (duel ? "COMPUTER" : "AUTO-PILOT") : (duel ? (k == 0 ? "ARROWS" : "W A S D") : "MANUAL");
            hud_.text(px + 5.0f * s, y + 39.0f * s, who, s,
                      autoOn ? glm::vec4(0.45f, 1.0f, 0.55f, 1.0f) : glm::vec4(1.0f, 0.65f, 0.3f, 1.0f));
            std::snprintf(buf, sizeof(buf), "speed x%.1f", game.speed(k) / game.config().baseSpeed);
            hud_.text(px + w - hud_.textWidth(buf, s) - 5.0f * s, y + 39.0f * s, buf, s, soft);
        }

        // Bonus items still on the board, with the time they have left.
        float by = y + h + 4.0f * s;
        for (const snake::Bonus* b : { &game.golden(), &game.mouse(), &game.frog() }) {
            if (!b->active) continue;
            const bool golden = b->kind == snake::FoodKind::Golden;
            const char* name = golden ? "GOLDEN APPLE" : (b->kind == snake::FoodKind::Frog ? "FROG" : "MOUSE");
            // (mice and frogs: no countdown, a bird comes for them)
            if (golden)
                std::snprintf(buf, sizeof(buf), "%s +%d  %.0fs", name, snake::foodValue(b->kind), std::ceil(std::max(0.0f, b->timeLeft())));
            else
                std::snprintf(buf, sizeof(buf), "%s +%d", name, snake::foodValue(b->kind));
            const float tw = hud_.textWidth(buf, s) + 10.0f * s;
            hud_.panel(x, by, tw, 14.0f * s, 0.45f);
            const bool blink = b->timeLeft() < 3.0f && std::fmod(b->timeLeft(), 0.5f) < 0.2f;
            hud_.text(x + 5.0f * s, by + 2.5f * s, buf, s,
                      golden ? glm::vec4(1.0f, 0.85f, 0.35f, blink ? 0.4f : 1.0f) : glm::vec4(0.9f, 0.9f, 1.0f, blink ? 0.4f : 1.0f));
            by += 17.0f * s;
        }
        // An animal from the forest on the board.
        const snake::Visitor& v = game.visitor();
        if (v.active && v.pos > -3.0f && v.pos < static_cast<float>(v.last()) + 3.0f) {
            const bool rabbit = v.kind == snake::VisitorKind::Rabbit;
            std::snprintf(buf, sizeof(buf), "%s", rabbit ? (game.fox().active ? "RABBIT +4  (a fox follows it!)" : "RABBIT +4")
                                                  : (v.kind == snake::VisitorKind::Deer ? "DEER - keep away!" : "BEAR - keep away!"));
            const float tw = hud_.textWidth(buf, s) + 10.0f * s;
            hud_.panel(x, by, tw, 14.0f * s, 0.45f);
            const float pulse = rabbit ? 1.0f : 0.7f + 0.3f * std::sin(time_ * 8.0f);
            hud_.text(x + 5.0f * s, by + 2.5f * s, buf, s,
                      rabbit ? glm::vec4(0.95f, 0.88f, 0.75f, 1.0f) : glm::vec4(1.0f, 0.45f, 0.3f, pulse));
        }
    }

    // Top right: camera and stats.
    if (ui.showGameHud) {
        std::snprintf(buf, sizeof(buf), "Camera: %s%s", cameraModeName(camera_.mode()),
                      camera_.mode() == CameraMode::Classic && game.autopilot() && !camera_.rotating() ? " (fixed)" : "");
        hud_.text(W - hud_.textWidth(buf, s) - pad, pad, buf, s, soft);
        const int hh = static_cast<int>(clock_.hour());
        const int mm = static_cast<int>((clock_.hour() - static_cast<float>(hh)) * 60.0f) / 15 * 15;
        std::snprintf(buf, sizeof(buf), "%s %02d:%02d - %s", clock_.seasonName(), hh, mm, weather_.name());
        hud_.text(W - hud_.textWidth(buf, s) - pad, pad + 12.0f * s, buf, s, soft);
        float line = pad + 24.0f * s;
        // The forecast: what comes next, shortly before it does.
        const float left = weather_.timeToChange();
        if (left >= 0.0f && left < 45.0f) {
            std::snprintf(buf, sizeof(buf), "%s in %d s", Weather::kindName(weather_.nextKind(), weather_.nextStorm()),
                          std::max(1, static_cast<int>(left)));
            const float tw = hud_.textWidth(buf, s);
            const float x = W - tw - pad;
            const float u = 1.6f * s;
            hud_.panel(x - 15.0f * u, line - 3.0f * s, tw + 15.0f * u + 4.0f * s, 14.0f * s, 0.45f);
            hud_.text(x, line, buf, s, soft);
            // A little icon.
            const float ix = x - 12.0f * u, iy = line - 1.0f * u;
            const glm::vec4 sun(1.0f, 0.85f, 0.25f, 0.95f), cloud(0.85f, 0.88f, 0.92f, 0.95f), dark(0.55f, 0.58f, 0.64f, 0.95f);
            const Weather::Kind k = weather_.nextKind();
            if (k == Weather::Kind::Sunny || k == Weather::Kind::Clearing) {
                hud_.rect(ix + 2.0f * u, iy + 1.0f * u, 4.0f * u, 4.0f * u, sun);
                hud_.rect(ix + 3.5f * u, iy - 0.5f * u, 1.0f * u, 7.0f * u, sun);
                hud_.rect(ix + 0.5f * u, iy + 2.5f * u, 7.0f * u, 1.0f * u, sun);
                if (k == Weather::Kind::Clearing) hud_.rect(ix + 3.5f * u, iy + 3.0f * u, 5.0f * u, 2.5f * u, cloud);
            } else if (k == Weather::Kind::Windy) {
                for (int i = 0; i < 3; ++i) hud_.rect(ix + static_cast<float>(i) * u, iy + static_cast<float>(i) * 2.0f * u, 7.0f * u, 0.9f * u, cloud);
            } else {
                const bool storm = k == Weather::Kind::Rain && weather_.nextStorm();
                hud_.rect(ix + 1.0f * u, iy + 1.0f * u, 6.0f * u, 2.5f * u, k == Weather::Kind::Cloudy ? cloud : dark);
                hud_.rect(ix + 2.5f * u, iy, 3.0f * u, 1.5f * u, k == Weather::Kind::Cloudy ? cloud : dark);
                if (k == Weather::Kind::Rain)
                    for (int i = 0; i < 3; ++i) hud_.rect(ix + (1.5f + 2.0f * static_cast<float>(i)) * u, iy + 4.3f * u, 0.7f * u, 2.0f * u, glm::vec4(0.45f, 0.7f, 1.0f, 0.95f));
                if (k == Weather::Kind::Snow)
                    for (int i = 0; i < 3; ++i) hud_.rect(ix + (1.5f + 2.0f * static_cast<float>(i)) * u, iy + (4.5f + static_cast<float>(i % 2)) * u, 1.0f * u, 1.0f * u, glm::vec4(1.0f));
                if (storm) {
                    hud_.rect(ix + 4.0f * u, iy + 3.8f * u, 1.0f * u, 1.6f * u, sun);
                    hud_.rect(ix + 3.2f * u, iy + 5.2f * u, 1.0f * u, 1.6f * u, sun);
                }
            }
            line += 12.0f * s;
        }
        if (ui.showStats) {
            std::snprintf(buf, sizeof(buf), "%.0f fps", ui.fps);
            hud_.text(W - hud_.textWidth(buf, s) - pad, line, buf, s, soft);
        }
    }

    // Two players: the match, and the line between the two halves.
    if (ui.showGameHud && !ui.matchLine.empty()) {
        const float tw = hud_.textWidth(ui.matchLine, s * 1.3f);
        hud_.panel((W - tw) * 0.5f - 6.0f * s, H - pad - 20.0f * s, tw + 12.0f * s, 16.0f * s, 0.5f);
        hud_.text((W - tw) * 0.5f, H - pad - 17.0f * s, ui.matchLine, s * 1.3f, gold);
    }
    if (split_ && game.players() > 1) hud_.rect(W * 0.5f - 1.5f, 0.0f, 3.0f, H, glm::vec4(0.0f, 0.0f, 0.0f, 0.8f));

    // Bottom hint.
    if (!ui.showHelp && ui.showGameHud && ui.showKeysHint) hud_.text(pad, H - pad - hud_.lineHeight(s), "F1: help", s, glm::vec4(1.0f, 1.0f, 1.0f, 0.6f));

    // Centre banners.
    auto banner = [&](const std::string& text, const glm::vec4& color, float scale, float yOffset) {
        const float tw = hud_.textWidth(text, scale);
        hud_.text((W - tw) * 0.5f, H * 0.36f + yOffset, text, scale, color);
    };
    if (!ui.showGameHud) {
        // Menus are shown: no banner.
    } else if (game.state() == snake::GameState::Dying && game.players() > 1) {
        const float a = std::min(1.0f, game.stateTime() * 4.0f);
        const std::string title = !ui.roundTitle.empty() ? ui.roundTitle : (game.loser() == 0 ? "PLAYER 2 WINS!" : "PLAYER 1 WINS!");
        banner(title, glm::vec4(gold.r, gold.g, gold.b, a), s * (title.size() > 16 ? 3.0f : 4.0f), 0.0f);
        std::snprintf(buf, sizeof(buf), "%d - %d", game.score(0), game.score(1));
        banner(buf, glm::vec4(1.0f, 1.0f, 1.0f, a * 0.9f), s * 1.6f, 45.0f * s);
    } else if (game.state() == snake::GameState::Dying) {
        const float a = std::min(1.0f, game.stateTime() * 4.0f);
        banner("OUCH!", glm::vec4(1.0f, 0.45f, 0.3f, a), s * 4.0f, 0.0f);
        std::snprintf(buf, sizeof(buf), "%d points", game.score());
        banner(buf, glm::vec4(1.0f, 1.0f, 1.0f, a * 0.9f), s * 1.6f, 45.0f * s);
    } else if (game.state() == snake::GameState::Won) {
        banner("BOARD COMPLETE!", gold, s * 4.0f, 0.0f);
    } else if (game.paused() && !ui.overlay) {
        banner("PAUSED", white, s * 4.0f, 0.0f);
    } else if (newBestTimer_ > 0.0f) {
        banner("NEW BEST!", glm::vec4(gold.r, gold.g, gold.b, std::min(1.0f, newBestTimer_)), s * 2.5f, -60.0f * s);
    }

    // Help: two columns (the font is proportional).
    if (ui.showHelp) {
        const char* const keys[][2] = {
            { "Arrows / U H J K", "steer (takes the controls)" },
            { "W A S D", "player 2 (2 players game)" },
            { "Chase camera", "left / right turn the snake its own way" },
            { "O", "auto-pilot on / off" },
            { "Esc, P or Space", "pause menu" },
            { "S", "camera rotation on / off" },
            { "C", "camera: classic / chase / top" },
            { "Mouse wheel, + -", "zoom" },
            { "V", "show the auto-pilot plan" },
            { "R", "restart" },
            { "M", "sound on / off" },
            { "F3", "frame rate" },
            { "F5 / F6 / F7", "next weather / +2 hours / next season" },
            { "F11 or Alt+Enter", "full screen" },
            { "Gamepad", "stick / d-pad steer, Start pause," },
            { "", "A select, B back, Y auto-pilot, Back camera" },
        };
        const int n = static_cast<int>(sizeof(keys) / sizeof(keys[0]));
        const float lh = 12.0f * s;
        float wKey = 0.0f;
        float wDesc = 0.0f;
        for (const auto& k : keys) {
            wKey = std::max(wKey, hud_.textWidth(k[0], s));
            wDesc = std::max(wDesc, hud_.textWidth(k[1], s));
        }
        const float gap = 14.0f * s;
        const float w = wKey + gap + wDesc + 24.0f * s;
        const float h = lh * static_cast<float>(n) + 36.0f * s;
        const float x = (W - w) * 0.5f;
        const float y = (H - h) * 0.5f;
        hud_.panel(x, y, w, h, 0.82f);
        hud_.text(x + 12.0f * s, y + 8.0f * s, "SNAKE  -  keys", s * 1.4f, gold);
        for (int i = 0; i < n; ++i) {
            const float ly = y + 28.0f * s + lh * static_cast<float>(i);
            hud_.text(x + 12.0f * s, ly, keys[i][0], s, gold);
            hud_.text(x + 12.0f * s + wKey + gap, ly, keys[i][1], s, white);
        }
    }

    // Fade to black before a restart, and back after it.
    float fade = 0.0f;
    if (game.state() == snake::GameState::Dying)
        fade = smoothstep(game.config().deathDuration - 0.45f, game.config().deathDuration, game.stateTime());
    else if (game.state() == snake::GameState::Won)
        fade = smoothstep(game.config().winDuration - 0.45f, game.config().winDuration, game.stateTime());
    if (!ui.fadeOnRestart) fade = 0.0f;
    // (on the renderer's clock: the game itself waits during the fly-over)
    fade = std::max(fade, 1.0f - smoothstep(0.0f, 0.5f, std::min(game.timeSinceReset() + 1.0f, time_ - resetTime_)));
    if (fade > 0.001f) hud_.rect(0.0f, 0.0f, W, H, glm::vec4(0.0f, 0.0f, 0.0f, fade));

    if (replayLabel_) {
        // Slow motion: black bands and a label.
        hud_.rect(0.0f, 0.0f, W, H * 0.08f, glm::vec4(0.0f, 0.0f, 0.0f, 0.85f));
        hud_.rect(0.0f, H * 0.92f, W, H * 0.08f, glm::vec4(0.0f, 0.0f, 0.0f, 0.85f));
        const float blink = 0.6f + 0.4f * std::sin(time_ * 6.0f);
        hud_.text(pad * 2.0f, H * 0.04f - hud_.lineHeight(s * 1.6f) * 0.5f, "REPLAY", s * 1.6f, glm::vec4(1.0f, 0.3f, 0.25f, blink));
        const char* hint = "any key: skip";
        hud_.text(W - hud_.textWidth(hint, s) - pad * 2.0f, H * 0.96f - hud_.lineHeight(s) * 0.5f, hint, s, soft);
    }

    if (ui.overlay) ui.overlay(hud_, W, H, s);

    hud_.end(hudShader_);
}

} // namespace render
