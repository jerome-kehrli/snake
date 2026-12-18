// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#include "render/renderer.h"
#include "render/gpu_profile.h"
#include "render/snow.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>

#include <glm/gtc/matrix_transform.hpp>

#include "render/geometry.h"
#include "render/shaders.h"
#include "render/renderer_internal.h"

namespace render {

Renderer::~Renderer()
{
    if (shadowTex_) glDeleteTextures(1, &shadowTex_);
    if (shadowFbo_) glDeleteFramebuffers(1, &shadowFbo_);
    if (puddleTex_) glDeleteTextures(1, &puddleTex_);
    if (memoryTex_) glDeleteTextures(1, &memoryTex_);
    if (reflTex_) glDeleteTextures(1, &reflTex_);
    if (shadowNearTex_) glDeleteTextures(1, &shadowNearTex_);
    if (shadowNearFbo_) glDeleteFramebuffers(1, &shadowNearFbo_);
    if (lampTex_) glDeleteTextures(1, &lampTex_);
    if (lampFbo_) glDeleteFramebuffers(1, &lampFbo_);
    if (lampStillTex_) glDeleteTextures(1, &lampStillTex_);
    if (lampStillFbo_) glDeleteFramebuffers(1, &lampStillFbo_);
    if (reflDepth_) glDeleteTextures(1, &reflDepth_);
    if (reflFbo_) glDeleteFramebuffers(1, &reflFbo_);
    if (cloudTex_) glDeleteTextures(1, &cloudTex_);
    if (cloudFbo_) glDeleteFramebuffers(1, &cloudFbo_);
    if (emptyVao_) glDeleteVertexArrays(1, &emptyVao_);
    if (fogBankTex_) glDeleteTextures(1, &fogBankTex_);
    if (frostTex_) glDeleteTextures(1, &frostTex_);
}

void Renderer::init(const snake::GameConfig& config, Quality quality)
{
    config_ = config;
    quality_ = quality;

    lit_.build("lit", shaders::kLitVertex, shaders::kLitFragment());
    grassShader_.build("grass", shaders::kGrassVertex(), shaders::kGrassFragment());
    precipShader_.build("precipitation", shaders::kParticleVertex, shaders::kPrecipFragment);
    shadow_.build("shadow", shaders::kShadowVertex, shaders::kShadowFragment);
    sky_.build("sky", shaders::kSkyVertex, shaders::kSkyFragment());
    clouds_.build("clouds", shaders::kSkyVertex, shaders::kCloudFragment());
    overlay_.build("overlay", shaders::kOverlayVertex, shaders::kOverlayFragment);
    particleShader_.build("particles", shaders::kParticleVertex, shaders::kParticleFragment);
    hudShader_.build("hud", shaders::kHudVertex, shaders::kHudFragment);
    waterFxShader_.build("water", shaders::kWaterFxVertex, shaders::kWaterFxFragment);
    buildShaderVariants();

    ground_.upload(geometry::plane(110.0f));
    apple_.upload(geometry::apple());
    leaf_.upload(geometry::leaf());
    stem_.upload(geometry::cylinder(0.06f, 0.45f, 10));
    rope_.upload(geometry::cylinder(1.0f, 1.0f, 8));
    {
        // A cone opening downwards, apex at the origin, 1 deep and 1 wide.
        MeshData cone;
        const int around = 32;
        const int rows = 8;
        for (int i = 0; i <= rows; ++i)
            for (int j = 0; j <= around; ++j) {
                const float v = static_cast<float>(i) / static_cast<float>(rows);
                const float a = 2.0f * kPi * static_cast<float>(j) / static_cast<float>(around);
                Vertex vx;
                vx.position = glm::vec3(std::cos(a) * v, std::sin(a) * v, -v);
                vx.uv = glm::vec2(static_cast<float>(j) / static_cast<float>(around), v);
                cone.vertices.push_back(vx);
            }
        const uint32_t row = static_cast<uint32_t>(around + 1);
        for (uint32_t i = 0; i < static_cast<uint32_t>(rows); ++i)
            for (uint32_t j = 0; j < static_cast<uint32_t>(around); ++j) {
                const uint32_t a = i * row + j;
                cone.indices.insert(cone.indices.end(), { a, a + row, a + 1, a + 1, a + row, a + row + 1 });
            }
        beam_.upload(cone);
    }
    ring_.upload(geometry::torus(1.0f, 0.1f, 24, 8));
    head_.upload(geometry::snakeHead());
    eye_.upload(geometry::sphere(kEyeRadius, 24, 16));
    tongue_.upload(geometry::tongue());
    disc_.upload(geometry::plane(0.5f));
    mouseBody_.upload(geometry::mouseBody());
    mouseEar_.upload(geometry::mouseEar());
    mouseTail_.upload(geometry::mouseTail());
    bead_.upload(geometry::sphere(1.0f, 12, 8));

    // Ten stones: two of each family (boulder, slab, standing stone,
    // cracked block, crag).
    for (unsigned i = 0; i < 10; ++i) {
        auto m = std::make_unique<Mesh>();
        const MeshData data = geometry::rock(i + 1);
        m->upload(data);
        rockMeshes_.push_back(std::move(m));
        float reach = 0.0f;
        for (const Vertex& v : data.vertices) reach = std::max(reach, glm::length(glm::vec2(v.position)));
        rockReach_.push_back(reach);
    }
    // A few kinds of trees: round ones and conifers.
    for (unsigned i = 0; i < 6; ++i) {
        const bool round = i < 4;
        const geometry::TreeMeshes t = geometry::tree(round ? geometry::TreeKind::Round : geometry::TreeKind::Conifer, i + 1);
        TreeType type;
        type.trunk = std::make_unique<Mesh>();
        type.trunk->upload(t.trunk);
        type.foliage = std::make_unique<Mesh>();
        type.foliage->upload(t.foliage);
        type.height = t.height;
        type.round = round;
        treeTypes_.push_back(std::move(type));
    }

    glGenVertexArrays(1, &emptyVao_);

    // Shadow map.
    glGenTextures(1, &shadowTex_);
    glBindTexture(GL_TEXTURE_2D, shadowTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, shadowSize_, shadowSize_, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    const float border[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glGenFramebuffers(1, &shadowFbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowTex_, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        throw std::runtime_error("The shadow map framebuffer is not supported by this GPU.");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    particles_.init();
    precip_.init();
    weatherFx_.init();
    wildlife_.init();
    skyLife_.init();
    frogBody_.upload(geometry::frogBody());
    hud_.init();
    post_.init();
    board_.makeFlat(config_.width, config_.height, config_.wrap);
    boardRevision_ = board_.revision();
    buildBoard();
}

void Renderer::setConfig(const snake::GameConfig& config)
{
    // The board itself comes with the game (see update).
    config_ = config;
}

float Renderer::groundZ(const glm::vec2& p) const
{
    const int x = static_cast<int>(std::floor(p.x + 0.5f * static_cast<float>(board_.width())));
    const int y = static_cast<int>(std::floor(p.y + 0.5f * static_cast<float>(board_.height())));
    if (x < 0 || y < 0 || x >= board_.width() || y >= board_.height()) return 0.0f;
    return static_cast<float>(board_.level(x, y));
}

void Renderer::setSpecies(int species)
{
    species_ = species;
    const glm::vec3 irises[6] = { { 0.98f, 0.86f, 0.30f }, { 0.98f, 0.62f, 0.12f }, { 0.25f, 0.18f, 0.12f },
                                  { 0.95f, 0.30f, 0.38f }, { 0.85f, 0.38f, 0.10f }, { 0.55f, 0.30f, 0.05f } };
    iris_ = irises[std::clamp(species, 0, 5)];
}

void Renderer::setSpecies2(int species)
{
    species2_ = species;
    const glm::vec3 irises[6] = { { 0.98f, 0.86f, 0.30f }, { 0.98f, 0.62f, 0.12f }, { 0.25f, 0.18f, 0.12f },
                                  { 0.95f, 0.30f, 0.38f }, { 0.85f, 0.38f, 0.10f }, { 0.55f, 0.30f, 0.05f } };
    iris2_ = irises[std::clamp(species, 0, 5)];
}

void Renderer::setQuality(Quality q)
{
    if (q == quality_) return;
    quality_ = q;
    buildGrass();
}

void Renderer::setViewportSize(int width, int height)
{
    viewWidth_ = std::max(1, width);
    viewHeight_ = std::max(1, height);
}

float Renderer::screenPan(const glm::vec3& world) const
{
    const glm::vec4 c = lastViewProj_ * glm::vec4(world, 1.0f);
    if (c.w <= 1e-4f) return 0.0f;
    return glm::clamp(c.x / c.w, -1.0f, 1.0f);
}


// ---------------------------------------------------------------------------
// Animation
// ---------------------------------------------------------------------------

void Renderer::onEvents(const snake::GameEvents& e, const snake::Game& game)
{
    const snake::GameConfig& cfg = game.config();
    (void)cfg;
    const snake::Board& board = game.board();
    auto above = [&board](snake::Cell c, float h) { return cellBase(board, c) + cellUp(board, c) * h; };
    cur_ = std::clamp(e.snake, 0, lookCount_ - 1);
    if (e.ate) {
        eatenBy_ = cur_;
        const glm::vec3 at = above(e.ateAt, 0.245f);
        eatenVisible_ = e.ateKind != snake::FoodKind::Mouse;
        eatenPos_ = at;
        eatenT_ = 0.0f;
        L().headPulse = 1.0f;
        L().style.bulges.push_back(0.25f);
        // A big meal makes a big lump going down.
        L().style.bulgeSizes.resize(L().style.bulges.size() - 1, 1.0f);
        L().style.bulgeSizes.push_back(e.ateKind == snake::FoodKind::Golden ? 1.6f
                                       : e.ateKind == snake::FoodKind::Mouse || e.ateKind == snake::FoodKind::Rabbit ? 1.9f
                                       : e.ateKind == snake::FoodKind::Frog ? 1.4f : 1.0f);
        char text[16];
        std::snprintf(text, sizeof(text), "+%d", snake::foodValue(e.ateKind));
        switch (e.ateKind) {
        case snake::FoodKind::Apple:
            particles_.burstApple(at);
            break;
        case snake::FoodKind::Golden:
            particles_.burstApple(at);
            particles_.sparkle(at, glm::vec3(1.0f, 0.8f, 0.3f), 40, 0.4f);
            popups_.push_back({ at + glm::vec3(0, 0, 0.4f), text, glm::vec4(1.0f, 0.85f, 0.35f, 1.0f), 0.0f });
            break;
        case snake::FoodKind::Frog:
            particles_.dust(at, 10, 0.2f);
            L().style.bulges.back() = 0.1f;
            popups_.push_back({ at + glm::vec3(0, 0, 0.4f), text, glm::vec4(0.6f, 1.0f, 0.5f, 1.0f), 0.0f });
            break;
        case snake::FoodKind::Rabbit:
            particles_.dust(at, 22, 0.25f);
            L().style.bulges.back() = 0.1f;
            popups_.push_back({ at + glm::vec3(0, 0, 0.4f), text, glm::vec4(0.95f, 0.85f, 0.7f, 1.0f), 0.0f });
            break;
        case snake::FoodKind::Windfall:
            particles_.burstApple(at);
            break;
        case snake::FoodKind::Hedgehog:
            break;
        case snake::FoodKind::Fish:
            particles_.sparkle(at, glm::vec3(0.75f, 0.85f, 1.0f), 24, 0.35f);   // a splash
            popups_.push_back({ at + glm::vec3(0, 0, 0.4f), text, glm::vec4(0.6f, 0.85f, 1.0f, 1.0f), 0.0f });
            break;
        case snake::FoodKind::Mouse:
            particles_.dust(at, 18, 0.2f);
            L().style.bulges.back() = 0.1f;
            popups_.push_back({ at + glm::vec3(0, 0, 0.4f), text, glm::vec4(0.9f, 0.9f, 1.0f, 1.0f), 0.0f });
            break;
        }
        // Shedding: the skin ages with the apples, and is left behind.
        ++applesSinceShed_;
        if (applesSinceShed_ >= 30 && game.state() == snake::GameState::Playing) {
            applesSinceShed_ = 0;
            MeshData ghost;
            buildBody(L().path, L().style, ghost);
            for (Vertex& v : ghost.vertices) v.position += v.normal * 0.012f;
            ghost_.upload(ghost);
            ghostVisible_ = true;
            ghostT_ = 0.0f;
            shedEvent_ = true;
            const float len = L().path.length();
            for (float s = 0.0f; s < len; s += 1.5f) particles_.dust(L().path.point(s), 2, 0.2f);
        }
    }
    if (e.bonusSpawned) {
        const glm::vec3 at = above(e.bonusAt, 0.25f);
        if (e.bonusKind == snake::FoodKind::Golden) particles_.sparkle(at, glm::vec3(1.0f, 0.85f, 0.4f), 30, 0.35f);
        else particles_.dust(at, 14, 0.25f);
    }
    if (e.splash) {
        const glm::vec3 at = above(e.splashAt, 0.05f);
        particles_.sparkle(at, glm::vec3(0.75f, 0.85f, 1.0f), 22, 0.35f);
    }
    auto saying = [&](snake::Cell c, const char* text, const glm::vec4& color) {
        popups_.push_back({ above(c, 0.6f), text, color, 0.0f });
    };
    if (e.ateRotten) saying(e.ateAt, "yuck!", glm::vec4(0.75f, 0.6f, 0.3f, 1.0f));
    if (e.bearAteApple) {
        saying(e.bearAteAt, "the bear ate it!", glm::vec4(1.0f, 0.7f, 0.45f, 1.0f));
        particles_.burstApple(above(e.bearAteAt, 0.25f));
    }
    if (e.crowAte) saying(e.crowAteAt, "the crow got it!", glm::vec4(0.8f, 0.8f, 0.85f, 1.0f));
    if (e.wildSnakeAte) {
        saying(e.wildSnakeAteAt, "the wild snake took it!", glm::vec4(0.95f, 0.85f, 0.3f, 1.0f));
        particles_.burstApple(above(e.wildSnakeAteAt, 0.2f));
    }
    if (e.wildSnakeComing) popups_.push_back({ glm::vec3(0.0f, 0.0f, 1.5f), "a wild snake!", glm::vec4(0.95f, 0.85f, 0.3f, 1.0f), 0.0f });
    if (e.floodRising) popups_.push_back({ glm::vec3(0.0f, 0.0f, 1.5f), "the low ground floods!", glm::vec4(0.6f, 0.8f, 1.0f, 1.0f), 0.0f });
    if (e.foxCaught) {
        saying(e.foxCaughtAt, "the fox got it!", glm::vec4(1.0f, 0.6f, 0.3f, 1.0f));
        particles_.dust(above(e.foxCaughtAt, 0.1f), 20, 0.3f);
    }
    if (e.slide) particles_.sparkle(headPosition(), glm::vec3(0.85f, 0.92f, 1.0f), 16, 0.3f);
    if (e.eagleCaught) {
        const glm::vec3 at = above(e.eagleCaughtAt, 0.15f);
        particles_.dust(at, 16, 0.3f);
        popups_.push_back({ at + glm::vec3(0, 0, 0.5f), "too late!", glm::vec4(1.0f, 0.75f, 0.45f, 1.0f), 0.0f });
    }
    if (e.bonusGone) {
        const glm::vec3 at = above(e.bonusGoneAt, 0.2f);
        if (e.bonusGoneKind == snake::FoodKind::Golden) particles_.sparkle(at, glm::vec3(1.0f, 0.85f, 0.4f), 25, 0.3f);
        else particles_.dust(at, 22, 0.3f);
    }
    if (e.scorchGone) particles_.dust(above(e.scorchGoneAt, 0.1f), 18, 0.3f);
    if (e.newBest) newBestTimer_ = 2.5f;
    if (e.died) {
        dying_ = true;
        deathPuffDone_ = false;
        flash_ = 1.0f;
        camera_.shake(1.0f);
        particles_.explosion(headPosition(), glm::vec3(1.0f, 0.55f, 0.2f));
    }
    if (e.won) {
        for (int i = 0; i < 5; ++i)
            particles_.explosion(glm::vec3((i - 2) * 3.0f, (i % 2) * 3.0f - 1.5f, 0.2f), glm::vec3(1.0f, 0.85f, 0.3f));
    }
    if (e.reset) {
        resetTime_ = time_;
        dying_ = false;
        for (Look& l : looks_) {
            l.style.bulges.clear();
            l.style.bulgeSizes.clear();
            l.style.crumble = 0.0f;
        }
        eatenVisible_ = false;
        flash_ = 0.0f;
        applesSinceShed_ = 0;
        ghostVisible_ = false;
        popups_.clear();
        trail_.clear();
        particles_.clear();
        clearRopes();
    }
}

void Renderer::updateEnvironment(float dt)
{
    const glm::vec3 sun = clock_.sunDirection();
    const glm::vec3 moon = clock_.moonDirection();
    const float elev = sun.z;
    const float day = clock_.daylight();
    night_ = 1.0f - day;
    season_ = clock_.seasonWeights();

    // The light of the moment: the sun by day, the moon by night (the switch
    // happens when both are dim, at dusk and dawn).
    const float sunUp = smoothstep(-0.02f, 0.14f, elev);
    const float moonUp = smoothstep(0.0f, -0.12f, elev);
    const glm::vec3 warm(1.0f, 0.48f, 0.20f);
    const glm::vec3 white(1.0f, 0.92f, 0.80f);
    const glm::vec3 sunTint = glm::mix(warm, white, smoothstep(0.02f, 0.40f, elev));
    if (elev > -0.03f) {
        lightDir_ = glm::normalize(glm::vec3(sun.x, sun.y, std::max(sun.z, 0.05f)));
        // Golden hour: the low sun is warmer, and a little stronger.
        const float golden = smoothstep(0.02f, 0.10f, elev) * (1.0f - smoothstep(0.12f, 0.32f, elev));
        lightColor_ = sunTint * 2.35f * sunUp * (1.0f + 0.22f * golden);
    } else {
        lightDir_ = moon;
        lightColor_ = glm::vec3(0.35f, 0.45f, 0.75f) * 0.55f * moonUp;
    }
    sunVisualDir_ = sun;

    // Sky and ambient colours: day, sunset, night.
    const float sunset = (1.0f - smoothstep(0.05f, 0.38f, elev)) * smoothstep(-0.25f, 0.0f, elev);
    const float dark = 1.0f - smoothstep(-0.22f, 0.04f, elev);
    auto blend = [&](const glm::vec3& d, const glm::vec3& set, const glm::vec3& n) {
        return glm::mix(glm::mix(d, set, sunset), n, dark);
    };
    fogColor_ = blend(kFogColor, glm::vec3(0.95f, 0.60f, 0.42f), glm::vec3(0.035f, 0.045f, 0.09f));
    zenithColor_ = blend(kZenithColor, glm::vec3(0.22f, 0.25f, 0.50f), glm::vec3(0.008f, 0.012f, 0.035f));
    skyColor_ = blend(kSkyColor, glm::vec3(0.55f, 0.40f, 0.42f) * 0.7f, glm::vec3(0.05f, 0.07f, 0.15f) * 0.9f);
    groundColor_ = blend(kGroundColor, kGroundColor * 0.8f, glm::vec3(0.02f, 0.03f, 0.03f));
    fillColor_ = kFillColor * (0.25f + 0.75f * day);

    // Weather on top: grey skies, rain, snow.
    const float overcast = smoothstep(0.25f, 1.0f, weather_.clouds());
    const float rain = weather_.rain();
    const float snow = weather_.snow();
    const float cover = weather_.snowCover();
    const float bright = 0.06f + 0.94f * day;
    lightColor_ *= 1.0f - 0.72f * overcast;
    // ... and cooler under a grey sky.
    lightColor_ *= glm::mix(glm::vec3(1.0f), glm::vec3(0.88f, 0.95f, 1.10f), overcast);
    fillColor_ *= 1.0f - 0.3f * overcast;
    skyColor_ = glm::mix(skyColor_, glm::vec3(0.50f, 0.53f, 0.58f) * 0.8f * bright, overcast);
    groundColor_ = glm::mix(groundColor_, glm::vec3(0.30f, 0.31f, 0.30f) * 0.5f * bright, overcast * 0.6f);
    groundColor_ = glm::mix(groundColor_, glm::vec3(0.60f, 0.62f, 0.66f) * 0.6f * bright, cover * 0.7f);
    fogColor_ = glm::mix(fogColor_, glm::vec3(0.60f, 0.63f, 0.67f) * bright, overcast);
    fogColor_ = glm::mix(fogColor_, glm::vec3(0.50f, 0.53f, 0.57f) * bright, rain * 0.6f);
    fogColor_ = glm::mix(fogColor_, glm::vec3(0.82f, 0.84f, 0.88f) * bright, snow * 0.5f);
    zenithColor_ = glm::mix(zenithColor_, glm::vec3(0.42f, 0.45f, 0.50f) * bright, overcast);

    // Morning mist, around sunrise.
    const float h = clock_.hour() - clock_.sunrise();
    const float mist = smoothstep(-1.5f, -0.5f, h) * (1.0f - smoothstep(1.0f, 2.5f, h)) * (1.0f - rain);
    fogDensity_ = 0.05f + 0.05f * rain + 0.07f * snow + 0.08f * mist;
    groundMist_ = mist * 0.45;
    if (mist > 0.0f) fogColor_ = glm::mix(fogColor_, glm::vec3(0.75f, 0.76f, 0.80f) * (0.3f + 0.7f * day), mist * 0.5f);

    // Frost on clear, cold nights (not in summer).
    const float cold = 0.6f * season_.x + 0.8f * season_.z + 1.0f * season_.w;
    const float frostTarget = night_ * (1.0f - weather_.clouds()) * cold * (1.0f - rain);
    frost_ += (frostTarget - frost_) * std::min(1.0f, dt / 20.0f);

    // Lightning lights everything up.
    const float f = weather_.flash();
    if (f > 0.0f) {
        const glm::vec3 flash(0.80f, 0.85f, 1.0f);
        skyColor_ += flash * f * 2.5f;
        groundColor_ += flash * f * 1.2f;
        fillColor_ += flash * f * 1.5f;
        fogColor_ = glm::mix(fogColor_, flash, f * 0.5f);
        zenithColor_ = glm::mix(zenithColor_, flash * 0.9f, f * 0.6f);
    }

    // The sun's shadows follow the light.
    const float r = extent_ + 24.0f;   // the whole meadow, trees included
    const glm::vec3 up = std::fabs(lightDir_.z) > 0.97f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);
    lightViewProj_ = glm::ortho(-r, r, -r, r, 5.0f, 110.0f) * glm::lookAt(lightDir_ * 55.0f, glm::vec3(0.0f), up);

    particles_.setAmbientDensity(1.0f - std::max(rain, snow));
    particles_.setFireflies(night_ * (0.5f * season_.x + 1.0f * season_.y + 0.4f * season_.z) * (1.0f - rain));
    // Rain slants with the wind, more in a storm.
    precip_.update(dt, rain, snow, wind_.direction() * wind_.strength() * (2.0f + 2.5f * rain), extent_ + 12.0f);
}

void Renderer::lightning(const glm::vec3* boardHit)
{
    auto rnd = [this](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(rng_); };
    glm::vec3 ground;
    if (boardHit) {
        ground = *boardHit;
    } else {
        // Ahead of the camera, in the open meadow between the walls and
        // the trees: in view from every camera.
        glm::vec2 fwd(camera_.target() - camera_.position());
        fwd = glm::length(fwd) > 1e-3f ? glm::normalize(fwd) : glm::vec2(0.0f, 1.0f);
        const glm::vec2 side(-fwd.y, fwd.x);
        const glm::vec2 from(camera_.target());
        const float hw = 0.5f * static_cast<float>(config_.width) + kWallThickness;
        const float hh = 0.5f * static_cast<float>(config_.height) + kWallThickness;
        float exit = 1e9f;
        if (std::fabs(fwd.x) > 1e-4f) exit = std::min(exit, ((fwd.x > 0.0f ? hw : -hw) - from.x) / fwd.x);
        if (std::fabs(fwd.y) > 1e-4f) exit = std::min(exit, ((fwd.y > 0.0f ? hh : -hh) - from.y) / fwd.y);
        exit = std::max(exit, 0.0f);
        glm::vec2 at = from + fwd * (exit + rnd(1.5f, 3.2f)) + side * rnd(-4.0f, 4.0f);
        if (std::fabs(at.x) < hw + 1.0f && std::fabs(at.y) < hh + 1.0f) at += fwd * 2.5f;
        ground = glm::vec3(at, 0.0f);
    }
    precip_.strike(ground);
    strikeAt_ = ground;
    // Birds fly out of the trees close by.
    for (const TreeInstance& t : trees_) {
        if (glm::length(t.pos - glm::vec2(ground)) > 7.0f || fleeBirds_.size() > 24) continue;
        const float h = treeTypes_[static_cast<size_t>(t.type)].height * t.scale;
        const int n = 2 + static_cast<int>(rng_() % 3u);
        for (int i = 0; i < n; ++i) {
            const glm::vec2 away = glm::normalize(t.pos - glm::vec2(ground) + rnd(-0.5f, 0.5f));
            fleeBirds_.push_back(FleeBird{ glm::vec3(t.pos + glm::vec2(rnd(-0.5f, 0.5f), rnd(-0.5f, 0.5f)), h * rnd(0.6f, 0.9f)),
                                           glm::vec3(away * rnd(3.0f, 5.0f), rnd(1.0f, 2.5f)), rnd(4.0f, 6.0f), rnd(0.0f, 6.28f) });
        }
    }
    const float dist = glm::length(ground - camera_.position());
    thunderEvent_ = true;
    // The light comes first, the sound follows: the further the strike, the
    // longer the wait (about a second for every 11 cells).
    thunderDelay_ = boardHit ? 0.25f : glm::clamp(0.3f + dist * 0.09f, 0.6f, 3.5f);
    thunderVolume_ = boardHit ? 1.0f : glm::clamp(1.2f - dist / 40.0f, 0.45f, 1.0f);
    thunderPan_ = screenPan(ground) * 0.8f;
    // The snake jumps when it strikes close by.
    const float near = glm::length(glm::vec2(ground) - glm::vec2(headPosition()));
    flinch_ = std::max(flinch_, glm::clamp(1.3f - near / 12.0f, 0.3f, 1.0f));
    if (boardHit) {
        particles_.explosion(ground + glm::vec3(0, 0, 0.1f), glm::vec3(1.0f, 0.8f, 0.4f));
        camera_.shake(0.5f);
    }
}


void Renderer::wallAhead(const snake::Game& game, int k, Camera::Input& ci) const
{
    ci.wallToward = glm::vec3(0.0f);
    ci.wallIn = 0.0f;
    if (k >= game.players()) return;
    const snake::SnakeState& s = game.snake(k);
    if (s.trail.empty() || s.dead) return;
    const snake::Board& b = game.board();
    auto wallOf = [](snake::Dir down) {
        return snake::isVertical(down) ? glm::vec3(0.0f) : dirVec3(down);
    };
    const snake::Segment& h = s.trail.front();
    if (!snake::isVertical(h.down)) {
        ci.wallToward = wallOf(h.down);
        return;
    }
    // The cells ahead: the auto-pilot's plan, or else straight on.
    const float speed = std::max(0.5f, game.speed(k));
    const int ahead = std::max(1, static_cast<int>(std::ceil(Camera::wallLead(ci.pace) * speed)) + 1);
    const float first = 1.0f - std::clamp(s.progress, 0.0f, 1.0f);   // to the next cell
    if (s.autopilot && !s.plannedPath.empty()) {
        for (int i = 0; i < ahead && i < static_cast<int>(s.plannedPath.size()); ++i) {
            const snake::Cell c = s.plannedPath[static_cast<size_t>(i)];
            const snake::Dir d = b.primaryDown(c);
            if (!snake::isVertical(d)) {
                ci.wallToward = wallOf(d);
                ci.wallIn = (first + static_cast<float>(i)) / speed;
                return;
            }
        }
        return;
    }
    snake::Pose p{ h.cell, h.down, h.out };
    for (int i = 0; i < ahead; ++i) {
        const snake::StepResult r = b.step(p, p.heading);
        if (r.kind == snake::StepKind::Out) return;
        p = r.to;
        if (!snake::isVertical(p.down)) {
            ci.wallToward = wallOf(p.down);
            ci.wallIn = (first + static_cast<float>(i)) / speed;
            return;
        }
    }
}

void Renderer::update(float dt, const snake::Game& game)
{
    config_ = game.config();
    if (game.board().revision() != boardRevision_) {
        // A new board (the 3D map changes every game).
        const bool sameSize = game.board().width() == board_.width() && game.board().height() == board_.height();
        board_ = game.board();
        boardRevision_ = board_.revision();
        // (the scenery goes somewhere else every game)
        scenerySeed_ = static_cast<uint32_t>(game.apple().x * 7919 + game.apple().y * 104729) ^ (boardRevision_ * 2246822519u);
        buildBoard();
        onNewBoard(sameSize);
        if (!sameSize) camera_.snap();
    }
    // The puddles of the board, from the game.
    {
        const int W = board_.width();
        const int H = board_.height();
        puddleBytes_.assign(static_cast<size_t>(W * H), 0);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
            {
                // The flood covers the whole ground level.
                float p = game.puddle(x, y);
                if (board_.level(x, y) == 0) p = std::max(p, std::clamp((game.flood() - 0.15f) / 0.3f, 0.0f, 1.0f));
                puddleBytes_[static_cast<size_t>(y * W + x)] = static_cast<unsigned char>(p * 255.0f + 0.5f);
            }
        // (sent to the GPU only when it changed: most frames it does not)
        if (!puddleTex_ || puddleBytes_ != puddleSent_) {
            if (!puddleTex_) glGenTextures(1, &puddleTex_);
            glBindTexture(GL_TEXTURE_2D, puddleTex_);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, W, H, 0, GL_RED, GL_UNSIGNED_BYTE, puddleBytes_.data());
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            puddleSent_ = puddleBytes_;
        }
    }
    updateMemory(game);
    // The snow on the walls grows (and melts) with the cover. It is built on
    // a helper thread; the finished mesh is uploaded here.
    {
        if (snowJob_.valid() && snowJob_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            MeshData built = snowJob_.get();
            if (snowJobBoard_ == board_.revision()) snowMesh_.upload(built);   // (not for an old board)
        }
        const float cover = weather_.snowCover();
        if (snowBoard_ != board_.revision()) {
            // A new board: the old snow goes at once.
            snowMesh_.upload(MeshData());
            snowBuilt_ = -1.0f;
            snowBoard_ = board_.revision();
        }
        const bool busy = snowJob_.valid();
        if (!busy && (std::fabs(cover - snowBuilt_) > 0.03f || (cover <= 0.02f && snowBuilt_ > 0.02f))) {
            snowBuilt_ = cover;
            snowJobBoard_ = board_.revision();
            snowJob_ = std::async(std::launch::async, [board = board_, cover]() {
                return buildSnow(board, kWallThickness, kWallHeight, cover);
            });
        }
    }

    // The wild snake: its body along its way, from the forest and back.
    {
        const snake::Visitor& v = game.wildSnake();
        if (v.active && !v.path.empty()) {
            const int f = static_cast<int>(std::floor(v.pos + 0.5f));
            auto cellAt = [&](int i) {
                if (i < 0) {
                    const snake::Cell c = v.path.front();
                    return snake::Cell{ c.x - snake::dirX(v.enterFrom) * i, c.y - snake::dirY(v.enterFrom) * i, 0 };
                }
                if (i > v.last()) {
                    const snake::Cell c = v.path.back();
                    const int k = i - v.last();
                    return snake::Cell{ c.x + snake::dirX(v.leaveTo) * k, c.y + snake::dirY(v.leaveTo) * k, 0 };
                }
                return v.path[static_cast<size_t>(i)];
            };
            std::vector<snake::Cell> cells;
            for (int i = f; i > f - v.length - 3; --i) cells.push_back(cellAt(i));
            // In the meadow, its way round the paddocks, the pond, the
            // cottage, the trees and the rocks (cell i spans i - 0.5 to i + 0.5).
            std::vector<std::vector<glm::vec2>> ground(cells.size());
            for (int i = f, k = 0; i > f - v.length - 3; --i, ++k) {
                if (i >= 0 && i <= v.last()) continue;
                std::vector<glm::vec2>& pts = ground[static_cast<size_t>(k)];
                for (int j = 0; j <= 8; ++j) pts.push_back(visitorAt(v, static_cast<float>(i) - 0.5f + 0.125f * static_cast<float>(j)));
            }
            const float progress = v.pos + 0.5f - static_cast<float>(f);
            wildLook_.path.setCells(board_, cells, progress, static_cast<float>(v.length - 1), static_cast<double>(v.pos), 0.42f,
                                    &ground);
            wildLook_.style.radius = 0.16f;
            wildLook_.style.wiggle = 0.10f;
            wildLook_.style.time = time_;
            // Stopped: it raises its head and looks around.
            wildRaise_ += ((v.pause > 0.0f ? 1.0f : 0.0f) - wildRaise_) * std::min(1.0f, dt * 3.0f);
            wildLook_.style.headLift = 0.22f * wildRaise_;
        }
    }
    // The eagle: where it is (the snakes watch it), and its wing beats.
    {
        const snake::Eagle& e = game.eagle();
        // Lying still at night (paused, or the game over): the fireflies
        // come and circle round the snake.
        {
            const bool still = game.paused() || game.state() != snake::GameState::Playing;
            particles_.setFireflyLure(headPosition(), still ? std::clamp(night_ * 1.4f - 0.2f, 0.0f, 1.0f) : 0.0f);
        }
        eagleNear_ = false;
        if (e.active) {
            eaglePos_ = glm::vec3(e.x - 0.5f * static_cast<float>(board_.width()), e.y - 0.5f * static_cast<float>(board_.height()), e.z);
            eagleNear_ = glm::length(glm::vec2(eaglePos_)) < extent_ + 4.0f;
            const float t = time_ + e.time;
            const bool leaving = e.state == snake::Eagle::State::Leaving;
            const float cycle = e.state == snake::Eagle::State::Diving ? lastFlapCycle_ : std::floor(t / (leaving ? 0.85f : 4.0f));
            if (cycle != lastFlapCycle_) {
                lastFlapCycle_ = cycle;
                flapEvent_ = true;
                const float dist = glm::length(eaglePos_ - camera_.position());
                flapVolume_ = glm::clamp(1.1f - dist / 28.0f, 0.12f, 0.8f);
                flapPan_ = screenPan(eaglePos_) * 0.8f;
            }
        } else {
            lastFlapCycle_ = -1.0f;
        }
        // Drowsy on quiet nights: no animal about, nothing happening.
        const bool quiet = !game.visitor().active && !e.active && game.state() == snake::GameState::Playing;
        const float want = quiet ? smoothstep(0.55f, 0.9f, night_) : 0.0f;
        sleepy_ += (want - sleepy_) * std::min(1.0f, dt * (want > sleepy_ ? 0.3f : 2.0f));
    }
    // Water: is there any, are the snakes wading in it, is it frozen?
    {
        float any = 0.0f;
        for (unsigned char b : puddleBytes_) any = std::max(any, static_cast<float>(b) / 255.0f);
        waterAbout_ = any > 0.05f || weather_.puddles() > 0.01f;
        ice_ += ((game.frozen() ? 1.0f : 0.0f) - ice_) * std::min(1.0f, dt * 0.5f);
        for (int k = 0; k < 2; ++k) {
            float want = 0.0f;
            glm::vec2 at(0.0f);
            if (k < game.players()) {
                const snake::Cell c = game.trail(k).front().cell;
                want = game.inPuddle(c) && !game.frozen() && game.state() == snake::GameState::Playing ? 1.0f : 0.0f;
                at = cellCenter(game.config(), c);
            }
            wade_[k].z += (want - wade_[k].z) * std::min(1.0f, dt * 3.0f);
            if (want > 0.0f) wade_[k] = glm::vec3(at, wade_[k].z);
        }
    }
    lookCount_ = std::min(2, game.players());
    for (int k = 0; k < lookCount_; ++k) looks_[k].path.update(game, k);
    cur_ = 0;
    const bool frozen = game.paused();
    if (!frozen) time_ += dt;

    // Time of day, seasons, weather and wind go on, even during a pause.
    clock_.update(dt);
    weather_.setSeason(static_cast<int>(clock_.season()));
    weather_.update(dt);
    wind_.setBias(weather_.windBias());
    wind_.update(dt);
    updateEnvironment(dt);
    updateLamps(dt);
    cloudOffset_ += (glm::vec2(0.010f, 0.004f) + wind_.direction() * wind_.strength() * 0.05f) * dt;

    // Camera.
    Camera::Input ci;
    ci.dt = dt;
    ci.manual = !game.autopilot();
    ci.paused = frozen;
    {
        const glm::vec3 f = headForward();
        if (glm::length(glm::vec2(f)) > 0.5f) L().planarForward = glm::normalize(glm::vec3(f.x, f.y, 0.0f));
    }
    ci.head = headPosition();
    ci.headForward = L().planarForward;
    ci.headUp = headUp();
    ci.headMotion = headForward();
    ci.groundAt = [this](const glm::vec2& p) {
        // The levels inside, the low wall (and the cliffs under it) around.
        const float hw = 0.5f * static_cast<float>(board_.width());
        const float hh = 0.5f * static_cast<float>(board_.height());
        const float out = std::max(std::fabs(p.x) - hw, std::fabs(p.y) - hh);
        if (out <= 0.0f) return groundZ(p);
        if (out > 0.45f) return 0.0f;
        const int x = std::clamp(static_cast<int>(std::floor(p.x + hw)), 0, board_.width() - 1);
        const int y = std::clamp(static_cast<int>(std::floor(p.y + hh)), 0, board_.height() - 1);
        return (board_.terraced() ? static_cast<float>(rimBase(board_, x, y)) : 0.0f) + 0.34f;
    };
    // Only what is in sight: the animals and the birds come from far away in
    // the forest (and go back there), deep in the haze.
    const float bw = static_cast<float>(board_.width()), bh = static_cast<float>(board_.height());
    auto seen = [](const snake::Visitor& v) {
        return v.active && v.pos > -20.0f && v.pos - static_cast<float>(v.length - 1) < static_cast<float>(v.last()) + 20.0f;
    };
    auto seenBird = [&](float x, float y) { return std::hypot(x - 0.5f * bw, y - 0.5f * bh) < extent_ + 20.0f; };
    const bool visitorSeen = seen(game.visitor()) || seen(game.fox());
    if (watchAnimal_ && !visitorSeen && game.eagle().active && seenBird(game.eagle().x, game.eagle().y)) {
        const snake::Eagle& e = game.eagle();
        ci.head = glm::vec3(e.x - 0.5f * static_cast<float>(board_.width()), e.y - 0.5f * static_cast<float>(board_.height()), e.z);
        const float h = std::max(1e-3f, std::hypot(e.vx, e.vy));
        ci.headForward = glm::vec3(e.vx / h, e.vy / h, 0.0f);
        ci.portraitScale = 2.4f;
        ci.headUp = glm::vec3(0, 0, 1);
        ci.headMotion = ci.headForward;
    } else if (watchAnimal_ && !visitorSeen && game.crow().active && seenBird(game.crow().x, game.crow().y)) {
        const snake::Crow& c = game.crow();
        ci.head = glm::vec3(c.x - 0.5f * static_cast<float>(board_.width()), c.y - 0.5f * static_cast<float>(board_.height()), c.z);
        ci.headForward = glm::vec3(0.0f, -1.0f, 0.0f);
        ci.portraitScale = 1.2f;
        ci.headUp = glm::vec3(0, 0, 1);
        ci.headMotion = ci.headForward;
    } else if (watchAnimal_ && !visitorSeen
               && (game.mouse().active || game.frog().active || game.hedgehog().active || game.windfall().active)) {
        const snake::Bonus& b = game.mouse().active ? game.mouse() : game.frog().active ? game.frog()
                              : game.hedgehog().active ? game.hedgehog() : game.windfall();
        ci.head = cellBase(board_, b.cell) + glm::vec3(0.0f, 0.0f, 0.1f);
        ci.headForward = glm::vec3(0.0f, -1.0f, 0.0f);
        ci.portraitScale = 1.0f;
        ci.headUp = glm::vec3(0, 0, 1);
        ci.headMotion = ci.headForward;
    } else if (watchAnimal_ && visitorSeen) {
        const bool fox = seen(game.fox());
        const snake::Visitor& v = fox ? game.fox() : game.visitor();
        const float size = v.kind == snake::VisitorKind::Rabbit ? 1.1f : 2.2f;
        ci.head = visitorPoint(v, v.pos - 0.3f) + glm::vec3(0.0f, 0.0f, size * 0.25f);
        ci.headForward = glm::vec3(std::cos(anims_[fox ? 1 : 0].yaw), std::sin(anims_[fox ? 1 : 0].yaw), 0.0f);
        ci.portraitScale = size;
        ci.headUp = glm::vec3(0, 0, 1);
        ci.headMotion = ci.headForward;
    } else if (watchAnimal_) {
        watchNightLife(game, ci);   // a fish, a frog of the chorus, the owl on its branch
    }
    if (watchScenery_ > 0) watchScenery(ci);
    ci.boardExtent = extent_;
    ci.boardHalf = glm::vec2(0.5f * static_cast<float>(board_.width()), 0.5f * static_cast<float>(board_.height())) + kWallThickness;
    ci.wallHeight = static_cast<float>(board_.maxLevel()) + (board_.wrap() ? 0.07f : 0.34f);
    ci.aspect = static_cast<float>(viewWidth_) / static_cast<float>(viewHeight_) * (split_ ? 0.5f : 1.0f);
    ci.pace = game.speed(0) / std::max(0.1f, game.config().baseSpeed);
    wallAhead(game, 0, ci);
    camera_.update(ci);
    // Split screen: the second player's camera follows the second snake.
    if (split_ && lookCount_ > 1) {
        Camera::Input c2 = ci;
        cur_ = 1;
        const glm::vec3 f = headForward();
        if (glm::length(glm::vec2(f)) > 0.5f) L().planarForward = glm::normalize(glm::vec3(f.x, f.y, 0.0f));
        c2.head = headPosition();
        c2.headForward = L().planarForward;
        c2.headUp = headUp();
        c2.headMotion = headForward();
        c2.manual = !game.autopilot(1);
        c2.pace = game.speed(1) / std::max(0.1f, game.config().baseSpeed);
        wallAhead(game, 1, c2);
        cur_ = 0;
        camera2_.setMode(CameraMode::Chase);
        camera2_.update(c2);
    }

    // Wildlife.
    {
        Wildlife::Conditions wc;
        wc.daylight = clock_.daylight();
        wc.clouds = weather_.clouds();
        wc.rain = weather_.rain();
        wc.snow = weather_.snow();
        wc.season = season_;
        wc.sunDir = sunVisualDir_;
        wc.boardHalf = glm::vec2(0.5f * static_cast<float>(config_.width), 0.5f * static_cast<float>(config_.height));
        wc.wallHeight = board_.wrap() ? 0.07f : 0.34f;
        if (board_.terraced()) {
            wc.wallTopAt = [this](const glm::vec2& p) {
                const int x = std::clamp(static_cast<int>(std::floor(p.x + 0.5f * static_cast<float>(board_.width()))), 0, board_.width() - 1);
                const int y = std::clamp(static_cast<int>(std::floor(p.y + 0.5f * static_cast<float>(board_.height()))), 0, board_.height() - 1);
                return static_cast<float>(rimBase(board_, x, y)) + 0.34f;
            };
        }
        wc.snakeHead = headPosition();
        wc.wind = wind_.strength();
        wildlife_.update(dt, wc);
    }

    // During a pause the snake gets bored and yawns now and then.
    if (frozen) {
        pauseTime_ += dt;
        const float t = std::fmod(std::max(0.0f, pauseTime_ - 1.5f), 7.0f);
        yawn_ = pauseTime_ > 1.5f && t < 2.6f ? std::sin(kPi * t / 2.6f) : 0.0f;
        return;
    }
    pauseTime_ = 0.0f;
    yawn_ = std::max(0.0f, yawn_ - dt * 2.0f);
    flinch_ = std::max(0.0f, flinch_ - dt * 1.6f);

    // The golden apple glows, mostly at night.
    if (game.golden().active) {
        glowPos_ = cellBase(board_, game.golden().cell) + cellUp(board_, game.golden().cell) * 0.35f;
        glowColor_ = glm::vec3(1.0f, 0.70f, 0.28f) * (0.2f + 1.6f * night_);
    } else {
        glowColor_ = glm::vec3(0.0f);
    }

    // Autumn: leaves keep falling from the round trees.
    if (season_.z > 0.2f && !trees_.empty()) {
        autumnTimer_ -= dt * season_.z * 3.0f;
        while (autumnTimer_ <= 0.0f) {
            autumnTimer_ += 1.0f;
            const TreeInstance& t = trees_[rng_() % trees_.size()];
            if (!treeTypes_[static_cast<size_t>(t.type)].round) continue;
            const float h = treeTypes_[static_cast<size_t>(t.type)].height * t.scale;
            const glm::vec3 at(t.pos + glm::vec2(std::uniform_real_distribution<float>(-0.7f, 0.7f)(rng_),
                                                  std::uniform_real_distribution<float>(-0.7f, 0.7f)(rng_)) * t.scale,
                               h * 0.7f);
            particles_.leaf(at, glm::vec3(wind_.direction() * wind_.strength() * 1.5f, 0.0f), 1.0f);
        }
    }

    newBestTimer_ = std::max(0.0f, newBestTimer_ - dt);

    if (eatenVisible_) {
        eatenT_ += dt / 0.2f;
        cur_ = eatenBy_;
        const glm::vec3 mouth = headPosition() + headForward() * 0.4f;
        cur_ = 0;
        eatenPos_ += (mouth - eatenPos_) * std::min(1.0f, dt * 14.0f);
        if (eatenT_ >= 1.0f) eatenVisible_ = false;
    }

    // Shedding.
    const float target = smoothstep(18.0f, 30.0f, static_cast<float>(applesSinceShed_));
    shed_ += (target - shed_) * std::min(1.0f, dt * 2.0f);
    if (ghostVisible_) {
        ghostT_ += dt / 9.0f;
        if (ghostT_ >= 1.0f) ghostVisible_ = false;
    }

    // The golden apple twinkles.
    const snake::Bonus& golden = game.golden();
    if (golden.active) {
        sparkleTimer_ -= dt;
        if (sparkleTimer_ <= 0.0f) {
            sparkleTimer_ = 0.12f;
            particles_.sparkle(cellBase(board_, golden.cell) + cellUp(board_, golden.cell) * 0.3f, glm::vec3(1.0f, 0.85f, 0.4f), 1, 0.25f);
        }
    }
    // The animals from the forest: their walk, and where they look.
    for (int vi = 0; vi < 2; ++vi) {
        const snake::Visitor& v = vi == 0 ? game.visitor() : game.fox();
        VisitorAnim& A = anims_[vi];
        if (v.active) {
            if (!A.seen) {
                A.seen = true;
                A.lastPos = v.pos;
                A.antlers = (rng_() % 3u) != 0u;
            }
            const float moved = std::fabs(v.pos - A.lastPos);
            A.lastPos = v.pos;
            A.phase += moved * (v.kind == snake::VisitorKind::Rabbit ? 2.2f : (v.kind == snake::VisitorKind::Fox ? 2.0f : 1.6f)) * kPi;
            A.printStep += moved;
            // When it stops in the rain (the deer) or in the snow (the bear),
            // it shakes itself.
            const bool paused = v.pause > 0.0f;
            if (paused && !A.wasPaused) {
                const bool wet = weather_.rain() > 0.3f && (v.kind == snake::VisitorKind::Deer || v.kind == snake::VisitorKind::Bear);
                const bool snowy = weather_.snowCover() > 0.4f && v.kind != snake::VisitorKind::Rabbit;
                if (wet || snowy) {
                    A.shake = 1.0f;
                    const glm::vec3 at = visitorPoint(v, v.pos - 0.5f) + glm::vec3(0.0f, 0.0f, v.kind == snake::VisitorKind::Fox ? 0.35f : 0.7f);
                    if (snowy) particles_.snowClump(at, 14, 0.3f);
                    else for (int i = 0; i < 6; ++i) particles_.splash(at + glm::vec3(0.0f, 0.0f, 0.05f * static_cast<float>(i)));
                }
            }
            A.wasPaused = paused;
            A.shake = std::max(0.0f, A.shake - dt * 1.3f);
            const float back = v.kind == snake::VisitorKind::Rabbit || v.kind == snake::VisitorKind::Fox ? 0.0f : 0.5f;
            const glm::vec3 d = visitorPoint(v, v.pos - back + 0.15f) - visitorPoint(v, v.pos - back - 0.15f);
            if (glm::length(glm::vec2(d)) > 1e-3f) {
                const float want = std::atan2(d.y, d.x);
                float diff = want - A.yaw;
                while (diff > kPi) diff -= 2.0f * kPi;
                while (diff < -kPi) diff += 2.0f * kPi;
                A.yaw += diff * std::min(1.0f, dt * 8.0f);
            }
        } else {
            A.seen = false;
        }
    }

    // Shooting stars on clear nights; the northern lights on some winter nights.
    {
        const float clear = night_ * (1.0f - weather_.clouds());
        if (meteorT_ >= 0.0f) {
            meteorT_ += dt / 0.9f;
            if (meteorT_ > 1.0f) meteorT_ = -1.0f;
        } else if (clear > 0.6f) {
            meteorTimer_ -= dt;
            if (meteorTimer_ <= 0.0f) {
                std::uniform_real_distribution<float> u(-1.0f, 1.0f);
                meteorTimer_ = 8.0f + 18.0f * (0.5f + 0.5f * u(rng_));
                meteorStart_ = glm::normalize(glm::vec3(u(rng_), u(rng_), 0.6f + 0.3f * u(rng_)));
                const glm::vec3 side = glm::normalize(glm::cross(meteorStart_, glm::vec3(u(rng_), u(rng_), 0.2f)));
                meteorVel_ = (side * 0.35f - glm::vec3(0.0f, 0.0f, 0.12f));
                meteorT_ = 0.0f;
            }
        }
        const float day = clock_.days();
        const float nightHash = std::fmod(std::sin(std::floor(day + 0.5f) * 12.9898f) * 43758.547f, 1.0f);
        const float want = season_.w * clear * (std::fabs(nightHash) > 0.45f ? 1.0f : 0.0f);
        aurora_ += (want - aurora_) * std::min(1.0f, dt * 0.2f);
    }
    // Footprints fade; the animals leave new ones.
    // (the oldest are at the front; the paddocks stay trampled longer)
    for (Print& p : prints_) p.age += dt;
    while (!prints_.empty() && prints_.front().age > kPrintLife) prints_.pop_front();
    for (Print& p : farmPrints_) p.age += dt;
    while (!farmPrints_.empty() && farmPrints_.front().age > kFarmPrintLife) farmPrints_.pop_front();
    for (int vi = 0; vi < 2; ++vi) {
        const snake::Visitor& v = vi == 0 ? game.visitor() : game.fox();
        if (v.active) addPrints(v, anims_[vi]);
    }
    updateLeafPile(dt, game);

    // Trees shake when a big animal brushes past; snow slides off them in
    // the wind; dandelion seeds fly in summer.
    {
        std::uniform_real_distribution<float> u(0.0f, 1.0f);
        for (TreeInstance& t : trees_) {
            t.shake = std::max(0.0f, t.shake - dt * 1.5f);
            for (int vi = 0; vi < 2; ++vi) {
                const snake::Visitor& v = vi == 0 ? game.visitor() : game.fox();
                if (!v.active || v.kind == snake::VisitorKind::Rabbit) continue;
                const glm::vec2 at(visitorPoint(v, v.pos));
                if (glm::length(at - t.pos) < 0.9f * t.scale + 0.7f) t.shake = 1.0f;
            }
        }
        if (weather_.snowCover() > 0.5f && wind_.strength() > 0.45f && !trees_.empty()) {
            treeSnowTimer_ -= dt * wind_.strength() * 3.0f;
            while (treeSnowTimer_ <= 0.0f) {
                treeSnowTimer_ += 1.0f;
                const TreeInstance& t = trees_[rng_() % trees_.size()];
                const float h = treeTypes_[static_cast<size_t>(t.type)].height * t.scale;
                particles_.snowClump(glm::vec3(t.pos, h * 0.75f), 10, 0.5f * t.scale, glm::vec3(wind_.direction() * 0.8f, 0.0f));
            }
        }
        if (season_.y > 0.4f && wind_.strength() > 0.3f && clock_.daylight() > 0.5f && weather_.rain() < 0.1f) {
            seedTimer_ -= dt * wind_.strength() * 6.0f * season_.y;
            while (seedTimer_ <= 0.0f) {
                seedTimer_ += 1.0f;
                const float a = u(rng_) * 6.2832f;
                const float r = extent_ + 1.0f + u(rng_) * 10.0f;
                particles_.seed(glm::vec3(std::cos(a) * r, std::sin(a) * r, 0.3f));
            }
        }
        for (FleeBird& b : fleeBirds_) {
            b.life -= dt;
            b.vel.z += 0.6f * dt;
            b.pos += b.vel * dt;
        }
        fleeBirds_.erase(std::remove_if(fleeBirds_.begin(), fleeBirds_.end(), [](const FleeBird& b) { return b.life <= 0.0f; }),
                         fleeBirds_.end());
    }

    // The eagle banks into its turns.
    {
        const snake::Eagle& e = game.eagle();
        float want = 0.0f;
        if (e.active && dt > 0.0f) {
            const float yaw = std::atan2(e.vy, e.vx);
            float rate = yaw - eagleYaw_;
            while (rate > kPi) rate -= 2.0f * kPi;
            while (rate < -kPi) rate += 2.0f * kPi;
            want = glm::clamp(-rate / dt * 0.35f, -0.7f, 0.7f);
            eagleYaw_ = yaw;
        }
        eagleBank_ += (want - eagleBank_) * std::min(1.0f, dt * 3.0f);
    }

    updateLife(dt, game);
    updateNightLife(dt, game);

    // The hedgehog rolls up (fast) and unrolls (slowly).
    {
        const float want = game.hedgehogCurled() ? 1.0f : 0.0f;
        hedgehogCurl_ += (want - hedgehogCurl_) * std::min(1.0f, dt * (want > hedgehogCurl_ ? 8.0f : 1.2f));
    }

    // The mouse turns smoothly towards where it goes.
    const snake::Bonus& mouse = game.mouse();
    if (mouse.active) {
        const glm::vec2 d(static_cast<float>(snake::dirX(mouse.facing)), static_cast<float>(snake::dirY(mouse.facing)));
        const float want = std::atan2(d.y, d.x);
        float diff = want - mouseYaw_;
        while (diff > kPi) diff -= 2.0f * kPi;
        while (diff < -kPi) diff += 2.0f * kPi;
        mouseYaw_ += diff * std::min(1.0f, dt * 14.0f);
    }

    for (Popup& p : popups_) {
        p.t += dt / 1.2f;
        p.pos.z += dt * 0.8f;
    }
    popups_.erase(std::remove_if(popups_.begin(), popups_.end(), [](const Popup& p) { return p.t >= 1.0f; }), popups_.end());

    // Leaves torn away by the strong gusts.
    if (wind_.strength() > 0.35f && !trees_.empty() && weather_.snowCover() < 0.2f) {
        leafTimer_ -= dt * wind_.strength() * 8.0f;
        while (leafTimer_ <= 0.0f) {
            leafTimer_ += 1.0f;
            const TreeInstance& t = trees_[rng_() % trees_.size()];
            if (!treeTypes_[static_cast<size_t>(t.type)].round) continue;
            const float h = treeTypes_[static_cast<size_t>(t.type)].height * t.scale;
            const glm::vec3 at(t.pos + glm::vec2(std::uniform_real_distribution<float>(-0.6f, 0.6f)(rng_),
                                                  std::uniform_real_distribution<float>(-0.6f, 0.6f)(rng_)) * t.scale,
                               h * std::uniform_real_distribution<float>(0.55f, 0.9f)(rng_));
            particles_.leaf(at, glm::vec3(wind_.direction() * (0.8f + 2.2f * wind_.strength()), 0.3f), season_.z);
        }
    }

    for (cur_ = 0; cur_ < lookCount_; ++cur_) updateLook(dt, game);
    cur_ = 0;
    updateScenery(dt, game);
    particles_.update(dt, extent_, wind_.direction() * wind_.strength() * 2.5f);
    updateWeatherFx(dt);
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------

std::vector<glm::vec2> Renderer::wrapOffsets() const
{
    if (!config_.wrap) return { glm::vec2(0.0f) };
    std::vector<glm::vec2> v;
    const float w = static_cast<float>(config_.width);
    const float h = static_cast<float>(config_.height);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) v.push_back(glm::vec2(static_cast<float>(x) * w, static_cast<float>(y) * h));
    return v;
}

void Renderer::drawObjects(Shader& s, bool shadowPass, const snake::Game& game)
{
    // Frustum culling: what lies outside the volume seen (the camera's, or
    // the light's for the shadow maps) is not drawn; it would not show.
    const bool cull = shadowPass || cullView_;
    glm::vec4 planes[6];
    if (cull) {
        const glm::mat4& m = shadowPass ? lightViewProj_ : cullViewProj_;
        const glm::vec4 r0(m[0][0], m[1][0], m[2][0], m[3][0]), r1(m[0][1], m[1][1], m[2][1], m[3][1]),
            r2(m[0][2], m[1][2], m[2][2], m[3][2]), r3(m[0][3], m[1][3], m[2][3], m[3][3]);
        planes[0] = r3 + r0;
        planes[1] = r3 - r0;
        planes[2] = r3 + r1;
        planes[3] = r3 - r1;
        planes[4] = r3 + r2;
        planes[5] = r3 - r2;
    }
    const DrawFn draw = [&](const Mesh& mesh, const glm::mat4& model, int material, const glm::vec3& color,
                    float flash, bool castsShadow) {
        if (shadowPass && !castsShadow) return;
        // (a margin for what the vertex shader moves: trees bending in the wind)
        if (cull && !mesh.inside(model, planes, 6, 1.5f)) return;
        if (shadowPass) {
            s.set("uModel", model);
            mesh.draw();
            return;
        }
        s.set("uModel", model);
        s.set("uNormalMat", normalMatrix(model));
        s.set("uMaterial", material);
        s.set("uColor", color);
        s.set("uFlash", flash);
        mesh.draw();
    };

    s.set("uClipBox", glm::vec3(0.0f));
    s.set("uSway", glm::vec4(0.0f));
    if (!shadowPass) {
        s.set("uShed", 0.0f);
        s.set("uAlpha", 1.0f);
    }

    const bool prof = !shadowPass && !reflectionPass_;
    if (prof) GpuProfile::get().begin("  world (terrain, trees...)");
    drawWorld(s, shadowPass, game, draw);
    // (a lamp's map: what stands still was all in drawWorld; the moths
    // fluttering round the lanterns would throw giant shadows)
    if (lampPass_ == 1) return;
    if (prof) GpuProfile::get().begin("  animals, food");
    drawLife(s, shadowPass, game, draw);
    if (lampPass_ == 0) drawNightLife(s, shadowPass, game, draw);
    if (prof) GpuProfile::get().begin("  snakes");
    drawSnakes(s, shadowPass, game, draw);
    if (prof) GpuProfile::get().begin("  ground");
    // The ground last: its shading is the most costly, and drawn after
    // everything standing on it, the hidden parts of it are not shaded at
    // all. (It is not in the reflection: it is the mirror.)
    if (!shadowPass && !reflectionPass_) draw(ground_, glm::mat4(1.0f), shaders::kMatGround, glm::vec3(1.0f), 0.0f, false);
}

void Renderer::renderShadowMap(const snake::Game& game)
{
    glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
    glViewport(0, 0, shadowSize_, shadowSize_);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(2.0f, 4.0f);
    shadow_.use();
    shadow_.set("uLightViewProj", lightViewProj_);
    shadow_.set("uTime", time_);
    drawObjects(shadow_, true, game);

    // The sharper map: a small square around what the camera looks at
    // (snapped to its texels, so that the shadows do not shimmer).
    shadowNearOn_ = quality_ == Quality::High;
    if (shadowNearOn_) {
        if (!shadowNearTex_) {
            glGenTextures(1, &shadowNearTex_);
            glBindTexture(GL_TEXTURE_2D, shadowNearTex_);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, shadowSize_, shadowSize_, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
            const float border[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
            glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
            glGenFramebuffers(1, &shadowNearFbo_);
            glBindFramebuffer(GL_FRAMEBUFFER, shadowNearFbo_);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowNearTex_, 0);
            glDrawBuffer(GL_NONE);
            glReadBuffer(GL_NONE);
        }
        const float r = 7.0f;
        const glm::vec3 up = std::fabs(lightDir_.z) > 0.97f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);
        const glm::vec3 focus = camera_.mode() == CameraMode::Chase || camera_.mode() == CameraMode::Portrait ? headPosition() : camera_.target();
        glm::mat4 view = glm::lookAt(focus + lightDir_ * 40.0f, focus, up);
        // Snap the centre to whole texels.
        const float texel = 2.0f * r / static_cast<float>(shadowSize_);
        glm::vec4 c = view * glm::vec4(focus, 1.0f);
        const glm::vec2 snapped = glm::floor(glm::vec2(c) / texel) * texel;
        view = glm::translate(glm::mat4(1.0f), glm::vec3(snapped - glm::vec2(c), 0.0f)) * view;
        lightViewProjNear_ = glm::ortho(-r, r, -r, r, 10.0f, 75.0f) * view;
        glBindFramebuffer(GL_FRAMEBUFFER, shadowNearFbo_);
        glClear(GL_DEPTH_BUFFER_BIT);
        const glm::mat4 keep = lightViewProj_;
        lightViewProj_ = lightViewProjNear_;
        shadow_.set("uLightViewProj", lightViewProj_);
        drawObjects(shadow_, true, game);
        lightViewProj_ = keep;
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
}

namespace {

// A depth texture to compare against (a shadow map), and its framebuffer.
void makeShadowTarget(GLuint& tex, GLuint& fbo, int size)
{
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, size, size, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, tex, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
}

}  // namespace

void Renderer::renderLampShadows(const snake::Game& game)
{
    bool lit = false;
    for (const Lamp& l : lamps_) lit = lit || l.level > 0.0f;
    const bool was = lampShadowOn_;
    lampShadowOn_ = lit && quality_ != Quality::Low && lampShadowsAllowed_;
    if (!lampShadowOn_) return;
    if (!lampTex_) {
        makeShadowTarget(lampTex_, lampFbo_, kLampShadowSize);
        makeShadowTarget(lampStillTex_, lampStillFbo_, kLampShadowSize);
        lampStillDirty_ = true;
    }
    if (!was) lampStillDirty_ = true;   // (stale: the lamps were off)

    // Each lamp looks straight down from its lantern, as wide as its light
    // goes (75 degrees all round; beyond, the light is faint and the shadows
    // fade out).
    for (int i = 0; i < 4; ++i) {
        const Lamp& l = lamps_[i];
        const glm::vec3 eye = l.head - glm::vec3(0.0f, 0.0f, 0.1f);
        lampViewProj_[i] = glm::perspective(glm::radians(150.0f), 1.0f, 0.15f, 40.0f) *
                           glm::lookAt(eye, eye - glm::vec3(0.0f, 0.0f, 1.0f), l.inward);
    }

    const int q = kLampShadowSize / 2;
    const glm::mat4 keep = lightViewProj_;
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(2.0f, 4.0f);
    shadow_.use();
    shadow_.set("uTime", time_);
    auto pass = [&](int i, int part) {
        glViewport((i & 1) * q, (i >> 1) * q, q, q);
        lightViewProj_ = lampViewProj_[i];
        shadow_.set("uLightViewProj", lightViewProj_);
        lampPass_ = part;
        drawObjects(shadow_, true, game);
    };

    // What stands still: all of it after a new board, then one lamp now and
    // then (the snow settles, the lightning leaves a rock).
    glBindFramebuffer(GL_FRAMEBUFFER, lampStillFbo_);
    glEnable(GL_SCISSOR_TEST);
    for (int i = 0; i < 4; ++i) {
        const bool now = lampStillDirty_ || (i == lampStillNext_ && std::fabs(time_ - lampStillTime_) > 0.5f);
        if (!now) continue;
        glScissor((i & 1) * q, (i >> 1) * q, q, q);
        glClear(GL_DEPTH_BUFFER_BIT);
        pass(i, 1);
        if (!lampStillDirty_) {
            lampStillNext_ = (lampStillNext_ + 1) & 3;
            lampStillTime_ = time_;
        }
    }
    glDisable(GL_SCISSOR_TEST);
    lampStillDirty_ = false;

    // Then what moves, in its own map (the shader looks in both).
    glBindFramebuffer(GL_FRAMEBUFFER, lampFbo_);
    glClear(GL_DEPTH_BUFFER_BIT);
    for (int i = 0; i < 4; ++i)
        if (lamps_[i].level > 0.0f) pass(i, 2);

    lampPass_ = 0;
    lightViewProj_ = keep;
    glDisable(GL_POLYGON_OFFSET_FILL);
}

void Renderer::setLitCommon(Shader& s, const glm::mat4& viewProj)
{
    s.use();
    s.set("uViewProj", viewProj);
    s.set("uLightViewProj", lightViewProj_);
    s.set("uCameraPos", view_->position());
    s.set("uSunDir", lightDir_);
    s.set("uSunColor", lightColor_);
    s.set("uFillDir", kFillDir);
    s.set("uFillColor", fillColor_);
    s.set("uSkyColor", skyColor_);
    s.set("uGroundColor", groundColor_);
    s.set("uFogColor", fogColor_);
    s.set("uFogDensity", fogDensity_);
    s.set("uClouds", weather_.clouds());
    s.set("uWet", weather_.wet());
    s.set("uSnowCover", weather_.snowCover());
    s.set("uCloudOffset", cloudOffset_);
    s.set("uRain", weather_.rain());
    s.set("uNight", night_);
    s.set("uSeason", season_);
    s.set("uPuddles", weather_.puddles());
    s.set("uFrost", frost_);
    s.set("uFrostGrow", weatherFx_.frost());
    {
        // The pools the waterfalls come from.
        int n = 0;
        for (const WeatherFx::Fall& f : weatherFx_.falls()) {
            if (n == 8) break;
            const std::string k = std::to_string(n);
            s.set(("uFallLip[" + k + "]").c_str(), glm::vec4(f.top, f.flow));
            s.set(("uFallOut[" + k + "]").c_str(), glm::vec4(f.out, f.width, f.drop));
            ++n;
        }
        s.set("uFallCount", n);
    }
    s.set("uRainHeavy", weather_.heavyRain());
    s.set("uFogBank", weatherFx_.fogDensity());
    s.set("uFogBankDrift", weatherFx_.fogDrift());
    s.set("uFogBankFront", glm::vec3(weatherFx_.fogDir(), weatherFx_.fogFront()));
    s.set("uFogBankLayer", weatherFx_.fogLayer());
    s.set("uFogBankSteps", quality_ == Quality::Low ? 1 : 2);
    s.set("uFogBankMap", 9);
    s.set("uFrostMap", 10);
    s.set("uZenithColor", zenithColor_);
    s.set("uGlowPos", glowPos_);
    s.set("uGlowColor", glowColor_);
    s.set("uSpecies", species_);
    s.set("uIris", iris_);
    s.set("uFoliageKind", 0);
    s.set("uRainbow", weather_.rainbow() * clock_.daylight());
    // Far from the board in fair weather, closer in the rain, the snow, the mist.
    s.set("uFogStart", extent_ + std::max(6.0f, 26.0f - 70.0f * std::max(0.0f, fogDensity_ - 0.05f)));
    s.set("uTerrainTop", static_cast<float>(board_.maxLevel()));
    s.set("uGroundMist", groundMist_);
    {
        // Winter mornings: the frost stays in the shade for a while.
        const float rise = clock_.sunrise();
        const float h = clock_.hour();
        const float morning = smoothstep(rise - 1.0f, rise, h) * (1.0f - smoothstep(rise + 1.5f, rise + 3.5f, h));
        s.set("uShadeFrost", season_.w * morning * (1.0f - weather_.rain()));
    }
    s.set("uEmissive", glm::vec3(0.0f));
    s.set("uRot", 0.0f);
    s.set("uGloss", 0.0f);
    for (int i = 0; i < 4; ++i) {
        const std::string n = std::to_string(i);
        s.set(("uLampPos[" + n + "]").c_str(), lamps_[i].head - glm::vec3(0.0f, 0.0f, 0.1f));
        s.set(("uLampOn[" + n + "]").c_str(), lamps_[i].level);
        s.set(("uLampViewProj[" + n + "]").c_str(), lampViewProj_[i]);
    }
    s.set("uLampShadow", 7);
    s.set("uLampShadowMoving", 8);
    s.set("uLampShadowOn", lampShadowOn_ ? 1.0f : 0.0f);
    s.set("uLampColor", glm::vec3(1.0f, 0.74f, 0.45f) * 4.2f);
    s.set("uLampRange", 0.95f * extent_ + 1.0f);
    s.set("uWindDir", wind_.direction());
    s.set("uWindStrength", wind_.strength());
    s.set("uWindScroll", wind_.scroll());
    s.set("uTime", time_);
    s.set("uShadowMap", 0);
    s.set("uShadowTexel", 1.0f / static_cast<float>(shadowSize_));
    s.set("uLightViewProjNear", lightViewProjNear_);
    s.set("uShadowMapNear", 4);
    s.set("uShadowNearOn", shadowNearOn_ ? 1.0f : 0.0f);
    // Contact hardening shadows: full on High, simpler below.
    s.set("uSoftShadows", quality_ == Quality::High ? 2 : 1);
    // Relief on the walls and the rock: off on Low.
    s.set("uRelief", quality_ == Quality::High ? 8 : (quality_ == Quality::Medium ? 5 : 0));
    s.set("uShadowFarWorld", glm::vec2(2.0f * (extent_ + 24.0f) / static_cast<float>(shadowSize_), 105.0f));
    s.set("uShadowNearWorld", glm::vec2(14.0f / static_cast<float>(shadowSize_), 65.0f));
    s.set("uBoardHalf", glm::vec2(0.5f * static_cast<float>(config_.width), 0.5f * static_cast<float>(config_.height)));
    s.set("uTrail", 1);
    s.set("uPuddleMap", 2);
    s.set("uMemory", 5);
    s.set("uMemoryOn", memoryTex_ != 0 ? 1.0f : 0.0f);
    s.set("uReflection", 3);
    s.set("uReflectionOn", 0.0f);
    s.set("uIce", ice_);
    s.set("uWade[0]", wade_[0]);
    s.set("uWade[1]", wade_[1]);
    s.set("uReceiveShadow", 1);
    s.set("uAlpha", 1.0f);
    s.set("uShed", 0.0f);
    s.set("uClipBox", glm::vec3(0.0f));
    setSceneryUniforms(s);
    s.set("uCloudTex", 6);
    s.set("uCloudTexOn", cloudTexOn_ ? 1.0f : 0.0f);
    s.set("uCloudViewProj", cloudViewProj_);
}

void Renderer::renderClouds(const glm::mat4& viewProj, const glm::vec3& eye, int width, int height)
{
    // A quarter of the size each way: they are soft.
    const int w = std::max(1, width / 4), h = std::max(1, height / 4);
    if (!cloudFbo_ || w != cloudW_ || h != cloudH_) {
        if (!cloudFbo_) {
            glGenFramebuffers(1, &cloudFbo_);
            glGenTextures(1, &cloudTex_);
        }
        cloudW_ = w;
        cloudH_ = h;
        glBindTexture(GL_TEXTURE_2D, cloudTex_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER, cloudFbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, cloudTex_, 0);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, cloudFbo_);
    glViewport(0, 0, w, h);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    clouds_.use();
    clouds_.set("uInvViewProj", glm::inverse(viewProj));
    clouds_.set("uCameraPos", eye);
    clouds_.set("uFogColor", fogColor_);
    clouds_.set("uZenithColor", zenithColor_);
    clouds_.set("uClouds", weather_.clouds());
    clouds_.set("uRain", weather_.rain());
    clouds_.set("uCloudOffset", cloudOffset_);
    setCloudUniforms(clouds_, eye);
    glBindVertexArray(emptyVao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE0 + 6);
    glBindTexture(GL_TEXTURE_2D, cloudTex_);
    glActiveTexture(GL_TEXTURE0);
    cloudTexOn_ = true;
    cloudViewProj_ = viewProj;
}

void Renderer::setCloudUniforms(Shader& s, const glm::vec3& eye)
{
    // The low clouds over the horizon, marched: fewer steps on lower quality.
    s.set("uCloudSteps", quality_ == Quality::High ? 10 : (quality_ == Quality::Medium ? 7 : 5));
    glm::vec2 toStrike = glm::vec2(strikeAt_ - eye);
    if (glm::length(toStrike) < 1e-3f) toStrike = glm::vec2(0.0f, 1.0f);
    s.set("uSkyFlash", glm::vec4(glm::normalize(toStrike), 0.0f, weather_.flash()));
    // Lit by the sun (orange and pink when low), by the moon at night; grey
    // and dim in bad weather.
    const glm::vec3 sun = glm::normalize(sunVisualDir_);
    const glm::vec3 moon = glm::normalize(clock_.moonDirection());
    const float day = smoothstep(-0.08f, 0.04f, sun.z);
    const float gloom = std::min(1.0f, weather_.clouds() * 0.6f + weather_.rain() * 0.5f);
    const float low = 1.0f - smoothstep(0.0f, 0.35f, sun.z);
    const glm::vec3 sunCol = glm::mix(glm::vec3(1.25f, 1.2f, 1.12f), glm::vec3(1.5f, 0.62f, 0.42f), low) * (1.0f - 0.8f * gloom);
    const float moonUp = smoothstep(-0.05f, 0.1f, moon.z);
    const glm::vec3 moonCol = glm::vec3(0.07f, 0.085f, 0.13f) * moonUp * (1.0f - 0.6f * gloom);
    glm::vec3 L = day > 0.0f ? sun : moon;
    L.z = std::max(L.z, 0.06f);
    s.set("uCloudLightDir", glm::normalize(L));
    s.set("uCloudLightCol", sunCol * day + moonCol * (1.0f - day) * night_);
    // Where the haze over the meadow gets thick (about half), seen from the
    // eye: the horizon the clouds stand on.
    const float fogStart = extent_ + std::max(6.0f, 26.0f - 70.0f * std::max(0.0f, fogDensity_ - 0.05f));
    const float hazeAt = fogStart + 0.85f / std::max(0.02f, fogDensity_ * 2.1f) + glm::length(glm::vec2(eye)) * 0.5f;
    s.set("uCloudDrop", glm::clamp(std::fabs(eye.z) / hazeAt, 0.03f, 0.45f));
}

void Renderer::drawSky(const glm::mat4& viewProj, const glm::vec3& cameraPos)
{
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    sky_.use();
    sky_.set("uInvViewProj", glm::inverse(viewProj));
    sky_.set("uCameraPos", cameraPos);
    sky_.set("uSunDir", sunVisualDir_);
    sky_.set("uSunColor", kSunColor * smoothstep(-0.05f, 0.05f, sunVisualDir_.z) * glm::mix(glm::vec3(1.0f), glm::vec3(1.0f, 0.6f, 0.35f), 1.0f - smoothstep(0.0f, 0.3f, sunVisualDir_.z)));
    sky_.set("uMoonDir", clock_.moonDirection());
    sky_.set("uNight", night_);
    sky_.set("uRainbow", weather_.rainbow() * clock_.daylight());
    sky_.set("uFogColor", fogColor_);
    sky_.set("uZenithColor", zenithColor_);
    sky_.set("uClouds", weather_.clouds());
    sky_.set("uTime", time_);
    sky_.set("uCloudOffset", cloudOffset_);
    sky_.set("uMoonPhase", clock_.moonPhase());
    sky_.set("uAurora", aurora_);
    sky_.set("uMeteor", meteorT_ >= 0.0f ? std::sin(3.14159f * std::min(meteorT_, 1.0f)) : 0.0f);
    {
        const float t = std::max(meteorT_, 0.0f);
        sky_.set("uMeteorA", glm::normalize(meteorStart_ + meteorVel_ * std::max(0.0f, t - 0.25f) + glm::vec3(0, 0, 1e-4f)));
        sky_.set("uMeteorB", glm::normalize(meteorStart_ + meteorVel_ * t + glm::vec3(0, 0, 1e-4f)));
    }
    setSceneryUniforms(sky_);
    sky_.set("uRain", weather_.rain());
    sky_.set("uCloudTex", 6);
    sky_.set("uCloudTexOn", cloudTexOn_ ? 1.0f : 0.0f);
    glBindVertexArray(emptyVao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);

}

void Renderer::renderReflection(const snake::Game& game, const glm::mat4& proj, const glm::mat4& view, int width, int height)
{
    // The world seen in a mirror at z = 0 (the ground, where the puddles are),
    // at half size: the sky, the trees, the snakes, the animals.
    const int w = std::max(1, width / 2);
    const int h = std::max(1, height / 2);
    if (!reflFbo_ || w != reflW_ || h != reflH_) {
        reflW_ = w;
        reflH_ = h;
        if (!reflFbo_) {
            glGenFramebuffers(1, &reflFbo_);
            glGenTextures(1, &reflTex_);
            glGenTextures(1, &reflDepth_);
        }
        glBindTexture(GL_TEXTURE_2D, reflTex_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, reflDepth_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, w, h, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, reflFbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, reflTex_, 0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, reflDepth_, 0);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, reflFbo_);
    glViewport(0, 0, w, h);
    glClearColor(fogColor_.r, fogColor_.g, fogColor_.b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    const glm::mat4 mirror = glm::scale(glm::mat4(1.0f), glm::vec3(1.0f, 1.0f, -1.0f));
    const glm::mat4 viewProj = proj * view * mirror;
    glm::vec3 eye = view_->position();
    eye.z = -eye.z;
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
    cullViewProj_ = viewProj;
    cullView_ = true;
    drawObjects(lit_, false, game);
    cullView_ = false;
    reflectionPass_ = false;
    lastViewProj_ = keep;
}

void Renderer::renderView(const snake::Game& game, int x, int width, int height, GLuint targetFbo, const UiState& ui)
{
    GpuProfile::get().begin("reflection");
    cloudTexOn_ = false;   // (not in the reflection)
    {
        // (the pond alone needs only its part of the reflection, and what stands near it)
        const float aspectR = static_cast<float>(width) / static_cast<float>(height);
        int rect[4];
        pondReflect_ = quality_ == Quality::High && pondIce_ < 0.9f
                    && pondOnScreen(view_->projection(aspectR) * view_->view(), std::max(1, width / 4), std::max(1, height / 4), rect);
        pondReflScale_ = glm::vec2(1.0f);
        if (waterAbout_ && quality_ != Quality::Low) renderReflection(game, view_->projection(aspectR), view_->view(), width, height);
        else if (pondReflect_) renderPondReflection(game, view_->projection(aspectR), view_->view(), width, height, rect);
    }
    const GLuint sceneFbo = post_.begin(width, height);
    (void)x;
    glBindFramebuffer(GL_FRAMEBUFFER, sceneFbo);
    glViewport(0, 0, width, height);
    glClearColor(fogColor_.r, fogColor_.g, fogColor_.b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    glm::mat4 proj = view_->projection(aspect);
    const glm::mat4 view = view_->view();
    // Temporal anti-aliasing: a different sub-pixel shift every frame.
    const bool taa = taa_ && !(split_ && game.players() > 1);
    const glm::mat4 plainViewProj = proj * view;
    if (taa) {
        const glm::vec2 j = taaJitter(taaFrame_++) * 0.5f;   // (MSAA already smooths the edges: a half pixel keeps it sharp)
        proj[2][0] += j.x * 2.0f / static_cast<float>(width);
        proj[2][1] += j.y * 2.0f / static_cast<float>(height);
    }
    const glm::mat4 viewProj = proj * view;
    lastViewProj_ = viewProj;

    // The low clouds over the horizon, then the sky.
    GpuProfile::get().begin("clouds");
    renderClouds(viewProj, view_->position(), width, height);
    glBindFramebuffer(GL_FRAMEBUFFER, sceneFbo);
    glViewport(0, 0, width, height);
    GpuProfile::get().begin("sky");
    drawSky(viewProj, view_->position());

    GpuProfile::get().begin("terrain, objects");
    // Scene.
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, shadowTex_);
    trail_.bind(1);
    glActiveTexture(GL_TEXTURE0 + 2);
    glBindTexture(GL_TEXTURE_2D, puddleTex_);
    glActiveTexture(GL_TEXTURE0 + 3);
    glBindTexture(GL_TEXTURE_2D, reflTex_);
    glActiveTexture(GL_TEXTURE0 + 4);
    glBindTexture(GL_TEXTURE_2D, shadowNearTex_);
    glActiveTexture(GL_TEXTURE0 + 5);
    glBindTexture(GL_TEXTURE_2D, memoryTex_);
    glActiveTexture(GL_TEXTURE0 + 9);
    glBindTexture(GL_TEXTURE_2D, fogBankTex_);
    glActiveTexture(GL_TEXTURE0 + 10);
    glBindTexture(GL_TEXTURE_2D, frostTex_);
    glActiveTexture(GL_TEXTURE0);
    setLitCommon(lit_, viewProj);
    lit_.set("uReflectionOn", (waterAbout_ || pondReflect_) && reflTex_ && quality_ != Quality::Low ? 1.0f : 0.0f);
    lit_.set("uViewSize", glm::vec2(static_cast<float>(width), static_cast<float>(height)));
    if (board_.terraced()) {
        // The snake shows through the rock when the levels hide it: the
        // terrain first (depth only), then the hidden parts of the snake.
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        lit_.set("uModel", glm::mat4(1.0f));
        lit_.set("uNormalMat", glm::mat3(1.0f));
        for (const Mesh* m : { &terrainTops_, &terrainCliffs_, &terrainRock_, &walls_ })
            if (!m->empty()) m->draw();
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        drawSilhouette(viewProj);
        lit_.use();
        glDepthFunc(GL_LEQUAL);
    }
    cullViewProj_ = viewProj;
    cullView_ = true;
    drawObjects(lit_, false, game);
    cullView_ = false;
    glDepthFunc(GL_LESS);

    GpuProfile::get().begin("grass");
    // Grass.
    setLitCommon(grassShader_, viewProj);
    grass_.draw(viewProj);
    GpuProfile::get().begin("sky life");
    drawSkyLife(viewProj);

    GpuProfile::get().begin("transparent, decals");
    // Transparent things.
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    lit_.use();
    drawGhost(game);
    drawFish(game);
    {
        overlay_.use();
        overlay_.set("uViewProj", viewProj);
        overlay_.set("uShape", 0);
        auto decal = [&](const glm::vec2& at, const glm::vec2& size, float angle, float darkness) {
            glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(at, groundZ(at) + 0.02f));
            m = glm::rotate(m, angle, glm::vec3(0, 0, 1));
            m = glm::scale(m, glm::vec3(size, 1.0f));
            overlay_.set("uModel", m);
            overlay_.set("uColor", glm::vec4(0.0f, 0.0f, 0.0f, darkness));
            disc_.draw();
        };
        wildlife_.drawShadows(decal);
        drawContactShadows(game, decal);
        drawFarmShadows(decal);
        // The holes mice and frogs come out of: dark, with a ring of earth.
        for (const snake::Bonus* b : { &game.mouse(), &game.frog() }) {
            if (!b->active) continue;
            float open;
            burrow(*b, &open);
            if (open <= 0.01f) continue;
            const glm::vec3 at = cellBase(game.board(), b->cell) + glm::vec3(0.0f, 0.0f, 0.025f);
            overlay_.set("uShape", 1);
            glm::mat4 ring = glm::scale(glm::translate(glm::mat4(1.0f), at), glm::vec3(0.9f * open));
            overlay_.set("uModel", ring);
            overlay_.set("uColor", glm::vec4(0.30f, 0.20f, 0.10f, 0.9f));
            disc_.draw();
            overlay_.set("uShape", 0);
            decal(glm::vec2(at), glm::vec2(0.66f * open), 0.0f, 0.95f);
        }
        for (const snake::Game::Scorch& sc : game.scorched())
            decal(glm::vec2(cellBase(game.board(), sc.cell)), glm::vec2(1.25f), 0.0f, 0.55f * std::min(1.0f, sc.timeLeft / 2.0f));
    }
    // The beams of the street lamps, in the night air.
    {
        overlay_.use();
        overlay_.set("uViewProj", viewProj);
        overlay_.set("uShape", 3);
        glBlendFunc(GL_ONE, GL_ONE);
        for (const Lamp& l : lamps_) {
            if (l.level <= 0.01f) continue;
            const glm::vec3 from = l.head - glm::vec3(0.0f, 0.0f, 0.08f);
            const float h = from.z - groundZ(glm::vec2(from));
            glm::mat4 m = glm::translate(glm::mat4(1.0f), from);
            m = glm::scale(m, glm::vec3(h * 0.62f, h * 0.62f, h));
            overlay_.set("uModel", m);
            const float foggy = smoothstep(0.05f, 0.13f, fogDensity_) + groundMist_;
            const float a = 0.05f * l.level * (0.35f + 0.65f * night_) * (1.0f + 0.8f * weather_.rain() + 0.6f * weather_.snow() + 2.0f * foggy);
            overlay_.set("uColor", glm::vec4(1.0f, 0.80f, 0.55f, a));
            beam_.draw();
        }
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    }
    drawSceneryOverlay(viewProj);
    // Footprints in the snow and the mud.
    if (!prints_.empty() || !farmPrints_.empty()) {
        overlay_.use();
        overlay_.set("uViewProj", viewProj);
        int shape = 0;
        overlay_.set("uShape", shape);
        for (const std::deque<Print>* d : { &prints_, &farmPrints_ }) {
            const float life = d == &prints_ ? kPrintLife : kFarmPrintLife;
            for (const Print& p : *d) {
                if (p.shape != shape) {
                    shape = p.shape;
                    overlay_.set("uShape", shape == 1 ? 4 : 0);
                }
                const float fade = 1.0f - smoothstep(0.6f * life, life, p.age);
                glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(p.pos, groundZ(p.pos) + 0.021f));
                m = glm::rotate(m, p.angle, glm::vec3(0, 0, 1));
                m = glm::scale(m, glm::vec3(p.size, 1.0f));
                overlay_.set("uModel", m);
                overlay_.set("uColor", p.snow ? glm::vec4(0.18f, 0.24f, 0.38f, 0.75f * fade) : glm::vec4(0.09f, 0.06f, 0.03f, 0.75f * fade));
                disc_.draw();
            }
        }
    }
    // After a storm: beams of sunlight through the breaking clouds.
    {
        const float afterStorm = (weather_.kind() == Weather::Kind::Clearing ? 1.0f : 0.0f) * clock_.daylight()
                               * smoothstep(0.02f, 0.3f, weather_.clouds()) * smoothstep(0.08f, 0.3f, lightDir_.z);
        // ... and at dawn, the low sun through the mist.
        const float dawn = groundMist_ * 2.0f * smoothstep(0.02f, 0.12f, lightDir_.z) * (1.0f - smoothstep(0.3f, 0.5f, lightDir_.z));
        const float rays = std::min(1.0f, std::max(afterStorm, dawn));
        if (rays > 0.01f) {
            overlay_.use();
            overlay_.set("uViewProj", viewProj);
            overlay_.set("uShape", 3);
            glBlendFunc(GL_ONE, GL_ONE);
            const glm::vec3 L = glm::normalize(lightDir_);
            const glm::vec3 x = glm::normalize(glm::cross(std::fabs(L.z) < 0.99f ? glm::vec3(0, 0, 1) : glm::vec3(1, 0, 0), L));
            const glm::vec3 y = glm::cross(L, x);
            for (int i = 0; i < 6; ++i) {
                const float a = static_cast<float>(i) * 2.4f + time_ * 0.01f;
                const glm::vec2 spot = glm::vec2(std::cos(a), std::sin(a)) * (4.0f + 3.0f * static_cast<float>(i % 3))
                                     + cloudOffset_ * 20.0f * (i % 2 == 0 ? 1.0f : -1.0f);
                const float len = 30.0f;
                const glm::vec3 top = glm::vec3(spot, 0.0f) + L * len;
                const float flicker = 0.5f + 0.5f * std::sin(time_ * 0.3f + static_cast<float>(i) * 1.7f);
                // The cone of light: from the clouds down to the ground.
                glm::mat4 m(1.0f);
                const float r = 2.2f + 0.8f * static_cast<float>(i % 2);
                m[0] = glm::vec4(x * r, 0.0f);
                m[1] = glm::vec4(y * r, 0.0f);
                m[2] = glm::vec4(L * len, 0.0f);
                m[3] = glm::vec4(top, 1.0f);
                overlay_.set("uModel", m);
                overlay_.set("uColor", glm::vec4(1.0f, 0.92f, 0.75f, 0.07f * rays * (0.4f + 0.6f * flicker)));
                beam_.draw();
            }
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        }
    }
    if (ui.showPath) drawOverlay(game, viewProj);
    // The particles, the rain and the snow mark where they are in the alpha
    // channel (cleared first), for the depth of field to keep them sharp: they
    // write no depth, it would take them for what is behind them and blur
    // them away.
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glEnable(GL_PROGRAM_POINT_SIZE);
    GpuProfile::get().begin("particles, weather");
    particles_.draw(particleShader_, viewProj, 0.5f * static_cast<float>(height) * proj[1][1]);
    weatherFx_.draw(waterFxShader_, particleShader_, viewProj, 0.5f * static_cast<float>(height) * proj[1][1], view_->position(),
                    displayedWhite(), time_);
    precip_.draw(precipShader_, viewProj, 0.5f * static_cast<float>(height) * proj[1][1], view_->position(), weather_.flash());
    glDisable(GL_PROGRAM_POINT_SIZE);
    glDisable(GL_BLEND);

    GpuProfile::get().begin("post-processing");
    // Post-processing, into the target.
    PostSettings post;
    const bool closeUp = view_->mode() == CameraMode::Chase || view_->mode() == CameraMode::Portrait;
    if (quality_ != Quality::Low) {
        post.bloom = view_->mode() == CameraMode::Portrait ? 0.18f : (closeUp ? 0.26f : 0.16f);
        post.vignette = 0.35f;
        post.dof = closeUp;
        cur_ = viewSnake_;
        post.focus = glm::length(view_->position() - (watchAnimal_ || watchScenery_ ? view_->target() : headPosition()));
        cur_ = 0;
        // In the chase view the snake's surroundings stay sharp (the board,
        // the nearest trees and rocks); only the far meadow blurs, slowly.
        post.dofRange = view_->mode() == CameraMode::Portrait ? 2.5f : 22.0f;
        post.dofSharp = view_->mode() == CameraMode::Portrait ? 0.0f : 12.0f;
        post.maxBlur = (view_->mode() == CameraMode::Portrait ? 7.0f : 4.5f) * static_cast<float>(height) / 720.0f;
        post.nearPlane = 0.1f;
        post.farPlane = 200.0f;
        post.ao = quality_ == Quality::High ? 0.55f : 0.35f;
        post.projScale = 0.5f * static_cast<float>(height) * view_->projection(static_cast<float>(width) / static_cast<float>(height))[1][1];
        // Heat haze on hot summer afternoons.
        const float hour = clock_.hour();
        post.heat = season_.y * clock_.daylight() * (1.0f - weather_.clouds()) * (1.0f - weather_.wet())
                  * glm::clamp(1.0f - std::fabs(hour - 15.0f) / 3.5f, 0.0f, 1.0f);
        post.time = time_;
    }
    // The colour mood of the season, the hour and the weather (always on).
    {
        const glm::vec4 w = season_;
        glm::vec3 tint = w.x * glm::vec3(0.98f, 1.03f, 0.97f) + w.y * glm::vec3(1.03f, 1.01f, 0.95f)
                       + w.z * glm::vec3(1.07f, 0.99f, 0.88f) + w.w * glm::vec3(0.95f, 0.98f, 1.05f);
        const float rise = clock_.sunrise();
        const float morning = 1.0f - smoothstep(rise + 0.5f, rise + 3.0f, clock_.hour());
        tint = glm::mix(tint, glm::vec3(0.94f, 0.98f, 1.06f), w.w * morning * 0.6f);
        const float overcast = smoothstep(0.3f, 1.0f, weather_.clouds());
        tint = glm::mix(tint, glm::vec3(0.88f, 0.93f, 1.08f), night_ * 0.5f);
        tint = glm::mix(tint, glm::vec3(0.97f, 0.99f, 1.02f), overcast * 0.6f);
        post.gradeTint = tint;
        post.gradeSat = 1.0f + 0.10f * w.z + 0.04f * w.x - 0.10f * w.w - 0.22f * overcast - 0.15f * night_;
        post.gradeContrast = 1.0f + 0.05f * w.y - 0.07f * overcast - 0.05f * groundMist_;
        // Lens: drops in the rain, flakes close by, a flare from the sun.
        const bool closeView = view_->mode() == CameraMode::Chase || view_->mode() == CameraMode::Portrait;
        post.lensRain = closeView ? weather_.rain() * 0.9f : 0.0f;
        post.lensSnow = weather_.snow() * 0.8f;
        const glm::mat4 vp = view_->projection(static_cast<float>(width) / static_cast<float>(height)) * view_->view();
        const glm::vec4 sc = vp * glm::vec4(view_->position() + glm::normalize(sunVisualDir_) * 150.0f, 1.0f);
        if (sc.w > 0.0f && sunVisualDir_.z > 0.0f) {
            const glm::vec2 uv = glm::vec2(sc) / sc.w * 0.5f + 0.5f;
            const float inside = smoothstep(0.0f, 0.1f, std::min(std::min(uv.x, 1.0f - uv.x), std::min(uv.y, 1.0f - uv.y)));
            post.sunScreen = glm::vec3(uv, inside * (1.0f - weather_.clouds()) * smoothstep(0.0f, 0.1f, sunVisualDir_.z));
        }
    }
    if (taa) {
        // Where each pixel was in the previous frame (the camera moved); start
        // again when the view jumps (a cut, another camera).
        const glm::vec3 eye = view_->position();
        const int mode = static_cast<int>(view_->mode());
        post.taa = true;
        post.resetTaa = !taaPrevValid_ || mode != taaPrevMode_ || glm::length(eye - taaPrevEye_) > 4.0f;
        post.reproject = taaPrevViewProj_ * glm::inverse(plainViewProj);
        post.sharpen = 0.9f;
        taaPrevViewProj_ = plainViewProj;
        taaPrevEye_ = eye;
        taaPrevMode_ = mode;
        taaPrevValid_ = true;
    } else {
        taaPrevValid_ = false;
    }
    post_.finish(targetFbo, post, x);
    GpuProfile::get().end();
}

void Renderer::render(const snake::Game& game, int width, int height, GLuint targetFbo, const UiState& ui)
{
    if (width <= 0 || height <= 0) return;
    setViewportSize(width, height);

    // Rebuild the body tube for this frame.
    for (Look& l : looks_) l.bodyData.clear();
    for (int k = 0; k < lookCount_; ++k) {
        buildBody(looks_[k].path, looks_[k].style, looks_[k].bodyData);
        looks_[k].body.upload(looks_[k].bodyData, true);
    }
    if (game.wildSnake().active) {
        wildLook_.bodyData.clear();
        buildBody(wildLook_.path, wildLook_.style, wildLook_.bodyData);
        wildLook_.body.upload(wildLook_.bodyData, true);
    }

    selectShaderVariants();
    GpuProfile::get().begin("shadow maps");
    renderShadowMap(game);
    GpuProfile::get().begin("lamp shadow maps");
    renderLampShadows(game);
    GpuProfile::get().end();
    glActiveTexture(GL_TEXTURE0 + 7);
    glBindTexture(GL_TEXTURE_2D, lampShadowOn_ ? lampStillTex_ : 0);
    glActiveTexture(GL_TEXTURE0 + 8);
    glBindTexture(GL_TEXTURE_2D, lampShadowOn_ ? lampTex_ : 0);
    glActiveTexture(GL_TEXTURE0);

    if (split_ && game.players() > 1) {
        // Split screen: player 1 on the left, player 2 on the right.
        const int half = width / 2;
        view_ = &camera_;
        viewSnake_ = 0;
        renderView(game, 0, half, height, targetFbo, ui);
        view_ = &camera2_;
        viewSnake_ = 1;
        renderView(game, half, width - half, height, targetFbo, ui);
        view_ = &camera_;
        viewSnake_ = 0;
    } else {
        view_ = &camera_;
        viewSnake_ = 0;
        renderView(game, 0, width, height, targetFbo, ui);
    }
    lastViewProj_ = camera_.projection(static_cast<float>(width) / static_cast<float>(height)) * camera_.view();

    // 2D overlay.
    glBindFramebuffer(GL_FRAMEBUFFER, targetFbo);
    glViewport(0, 0, width, height);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    drawHud(game, width, height, ui);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
}

} // namespace render

namespace render {

void Renderer::updateMemory(const snake::Game& game)
{
    const int W = board_.width(), H = board_.height();
    const uint32_t version = memory_ ? memory_->version() : 0u;
    if (version == memoryVersion_ && W == memoryW_ && H == memoryH_ && memoryBoard_ == board_.revision() && memoryTex_) return;
    memoryVersion_ = version;
    memoryBoard_ = board_.revision();
    memoryW_ = W;
    memoryH_ = H;
    (void)game;
    // The board and the ring of walls around it: worn grass (red), moss
    // (blue), and the height of the levels (alpha, 16 per level: where the
    // snow hangs from the top of a wall, and piles at its foot).
    const int TW = W + 2, TH = H + 2;
    memoryBytes_.assign(static_cast<size_t>(TW * TH * 4), 0);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            memoryBytes_[static_cast<size_t>(((y + 1) * TW + (x + 1)) * 4 + 3)] = static_cast<unsigned char>(std::min(15, board_.level(x, y)) * 16);
    if (const snake::WorldMemory::Marks* m = memory_ ? memory_->marks(W, H) : nullptr) {
        for (int y = 0; y < TH; ++y)
            for (int x = 0; x < TW; ++x) {
                unsigned char* px = &memoryBytes_[static_cast<size_t>((y * TW + x) * 4)];
                const bool inner = x > 0 && y > 0 && x <= W && y <= H;
                if (inner) {
                    const size_t i = static_cast<size_t>((y - 1) * W + (x - 1));
                    px[0] = static_cast<unsigned char>(snake::WorldMemory::wearShown(m->wear[i]) * 255.0f);
                    px[1] = static_cast<unsigned char>(std::min(1.0f, m->flowers[i] / 4.0f) * 255.0f);
                }
                px[2] = static_cast<unsigned char>(m->moss[static_cast<size_t>(y * TW + x)] * 255.0f);
            }
    }
    if (!memoryTex_) glGenTextures(1, &memoryTex_);
    glBindTexture(GL_TEXTURE_2D, memoryTex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, TW, TH, 0, GL_RGBA, GL_UNSIGNED_BYTE, memoryBytes_.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

Renderer::Ambience Renderer::ambience(const snake::Game& game) const
{
    Ambience a;
    const glm::vec3 eye = camera_.position();
    const glm::vec3 focus = camera_.target();
    glm::vec3 right = glm::cross(glm::normalize(focus - eye), glm::vec3(0.0f, 0.0f, 1.0f));
    if (glm::length(right) < 1e-3f) right = glm::vec3(1.0f, 0.0f, 0.0f);
    right = glm::normalize(right);
    // Water close to where the camera looks: puddles, the flood.
    float brook = 0.0f, pan = 0.0f;
    const int W = board_.width(), H = board_.height();
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            float p = game.puddle(x, y);
            if (board_.level(x, y) == 0) p = std::max(p, game.flood());
            if (p < 0.3f) continue;
            const glm::vec3 c = voxelCenter(board_, snake::Cell{ x, y, 0 });
            const float d = glm::length(glm::vec2(c - focus));
            const float w = p / (1.0f + d * d * 0.05f);
            brook += w;
            pan += w * glm::dot(glm::normalize(c - eye), right);
        }
    if (game.frozen()) brook *= 0.1f;
    a.brook = std::min(1.0f, brook * 0.08f);
    a.brookPan = brook > 0.0f ? std::clamp(pan / brook, -1.0f, 1.0f) : 0.0f;
    // High up: the camera above the meadow.
    a.altitude = std::clamp((eye.z - 6.0f) / 14.0f, 0.0f, 1.0f) * 0.6f
               + std::clamp((focus.z - 1.0f) / static_cast<float>(std::max(1, board_.maxLevel())), 0.0f, 1.0f) * 0.4f;
    // The trees the camera sees most of, on which side.
    float side = 0.0f, total = 0.0f;
    for (const TreeInstance& t : trees_) {
        const glm::vec3 p(t.pos, 1.0f);
        const glm::vec3 d = p - eye;
        const float w = 1.0f / (1.0f + glm::dot(d, d) * 0.01f);
        side += w * glm::dot(glm::normalize(d), right);
        total += w;
    }
    a.birdPan = total > 0.0f ? std::clamp(side / total * 1.5f, -0.9f, 0.9f) : 0.0f;
    // The rain on rock: the 3D maps, from close by.
    a.rock = board_.terraced() ? std::clamp(0.35f + 0.4f * a.altitude, 0.0f, 0.8f) : 0.1f;
    return a;
}

} // namespace render
