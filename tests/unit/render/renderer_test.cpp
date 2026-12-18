// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/render/renderer*.cpp (the whole renderer driven by a game, against the fake OpenGL).

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "fake_gl.h"
#include "game/game.h"
#include "render/renderer.h"

using render::Quality;
using render::Renderer;
using render::UiState;
using render::Weather;

namespace {

constexpr float kDt = 1.0f / 30.0f;
constexpr int kW = 1280;
constexpr int kH = 720;

snake::GameConfig flatConfig()
{
    snake::GameConfig c;
    c.width = 12;
    c.height = 10;
    return c;
}

snake::GameConfig terrainConfig(bool ladders)
{
    snake::GameConfig c;
    c.width = 12;
    c.height = 12;
    c.terrain = true;
    c.ladders = ladders;
    return c;
}

snake::GameConfig twoPlayers()
{
    snake::GameConfig c = flatConfig();
    c.players = 2;
    return c;
}

// One frame of the game loop, as the application runs it.
void frame(Renderer& r, snake::Game& game, const UiState& ui = UiState(), int w = kW, int h = kH)
{
    game.update(kDt);
    r.onEvents(game.takeEvents(), game);
    r.update(kDt, game);
    r.render(game, w, h, 0, ui);
}

bool hasTexture(const FakeGl& gl, int w, int h, unsigned format)
{
    for (const FakeGl::Texture& t : gl.textures)
        if (t.w == w && t.h == h && t.internalFormat == format) return true;
    return false;
}

// Plays a few frames with a config and quality, and checks what a frame does.
void playAndCheck(const snake::GameConfig& cfg, Quality q, bool split = false)
{
    FakeGl gl;
    {
        snake::Game game(cfg, 7);
        Renderer r;
        r.init(cfg, q);
        r.setSplitScreen(split);
        r.setViewportSize(kW, kH);
        for (int i = 0; i < 4; ++i) {
            const int before = gl.drawCalls;
            frame(r, game);
            EXPECT_GT(gl.drawCalls - before, 20) << "frame " << i;
        }
        // The last viewport is the whole window (the HUD).
        EXPECT_EQ(gl.viewport[0], 0);
        EXPECT_EQ(gl.viewport[1], 0);
        EXPECT_EQ(gl.viewport[2], kW);
        EXPECT_EQ(gl.viewport[3], kH);
        // The scene buffers are the size of a view.
        const int viewW = split && cfg.players > 1 ? kW / 2 : kW;
        EXPECT_TRUE(hasTexture(gl, viewW, kH, GL_RGBA8));
        EXPECT_EQ(gl.live("shaders"), 0);
    }
    EXPECT_EQ(gl.liveTotal(), 0) << "GL objects leaked";
}

snake::GameEvents ate(const snake::Game& game, snake::FoodKind kind = snake::FoodKind::Apple)
{
    snake::GameEvents e;
    e.ate = true;
    e.ateKind = kind;
    e.ateAt = game.trail().front().cell;
    return e;
}

class RendererTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        renderer.init(config, Quality::Medium);
        renderer.setViewportSize(kW, kH);
    }

    FakeGl gl;
    snake::GameConfig config = flatConfig();
    snake::Game game{ config, 3 };
    Renderer renderer;
};

} // namespace

TEST(Renderer, InitBuildsEveryProgram)
{
    FakeGl gl;
    Renderer r;
    EXPECT_NO_THROW(r.init(flatConfig(), Quality::High));
    // Ten programs of its own (the birds in the sky and the low clouds
    // included), four of the post-processing (with the temporal one).
    // (and four variants of the lit and grass programs with the weather
    // effects: water, fog)
    EXPECT_EQ(gl.live("programs"), 19);
    EXPECT_EQ(gl.live("shaders"), 0);
    EXPECT_EQ(gl.count("glLinkProgram"), 19);
}

TEST(Renderer, InitCreatesTheShadowMap)
{
    FakeGl gl;
    Renderer r;
    r.init(flatConfig(), Quality::High);
    EXPECT_TRUE(hasTexture(gl, 3072, 3072, GL_DEPTH_COMPONENT24));
    EXPECT_GE(gl.live("framebuffers"), 1);
    EXPECT_GT(gl.live("buffers"), 40);   // the meshes
}

TEST(Renderer, InitThrowsWhenAShaderDoesNotCompile)
{
    FakeGl gl;
    gl.failCompile = true;
    {
        Renderer r;
        EXPECT_THROW(r.init(flatConfig()), std::runtime_error);
    }
    EXPECT_EQ(gl.liveTotal(), 0);
}

TEST(Renderer, InitThrowsWhenAProgramDoesNotLink)
{
    FakeGl gl;
    gl.failLink = true;
    {
        Renderer r;
        EXPECT_THROW(r.init(flatConfig()), std::runtime_error);
    }
    EXPECT_EQ(gl.liveTotal(), 0);
}

TEST(Renderer, InitThrowsWhenTheShadowFramebufferIsIncomplete)
{
    FakeGl gl;
    gl.framebufferStatus = 0;
    {
        Renderer r;
        try {
            r.init(flatConfig());
            FAIL() << "init should throw";
        } catch (const std::runtime_error& e) {
            EXPECT_NE(std::string(e.what()).find("shadow"), std::string::npos) << e.what();
        }
    }
    EXPECT_EQ(gl.liveTotal(), 0);
}

TEST(Renderer, DestroyingAnInitialisedRendererFreesEverything)
{
    FakeGl gl;
    {
        Renderer r;
        r.init(flatConfig(), Quality::High);
        EXPECT_GT(gl.liveTotal(), 100);
    }
    EXPECT_EQ(gl.liveTotal(), 0);
}

TEST(Renderer, UninitialisedRendererMakesNoCall)
{
    FakeGl gl;
    { Renderer r; }
    EXPECT_TRUE(gl.calls.empty());
}

TEST(Renderer, RendersAFlatBoardAtEveryQuality)
{
    for (Quality q : { Quality::Low, Quality::Medium, Quality::High }) {
        SCOPED_TRACE(static_cast<int>(q));
        playAndCheck(flatConfig(), q);
    }
}

TEST(Renderer, RendersTheThreeDimensionalMap)
{
    playAndCheck(terrainConfig(false), Quality::High);
}

TEST(Renderer, RendersTheHalfThreeDimensionalMapWithLadders)
{
    playAndCheck(terrainConfig(true), Quality::Medium);
}

TEST(Renderer, RendersConnectedEdges)
{
    snake::GameConfig c = flatConfig();
    c.wrap = true;
    playAndCheck(c, Quality::Low);
}

TEST(Renderer, RendersTwoPlayersOnOneView)
{
    playAndCheck(twoPlayers(), Quality::Medium, false);
}

TEST(Renderer, RendersTwoPlayersOnASplitScreen)
{
    playAndCheck(twoPlayers(), Quality::High, true);
}

TEST(Renderer, SplitScreenDrawsTwoViews)
{
    FakeGl gl;
    snake::GameConfig cfg = twoPlayers();
    snake::Game game(cfg, 5);
    Renderer r;
    r.init(cfg, Quality::Low);
    frame(r, game);   // first frame: buffers made, camera placed
    gl.clear();
    frame(r, game);
    const int single = gl.count("glBlitFramebuffer");
    r.setSplitScreen(true);
    EXPECT_TRUE(r.splitScreen());
    frame(r, game);   // the buffers are remade at half width
    gl.clear();
    frame(r, game);
    EXPECT_EQ(gl.count("glBlitFramebuffer"), 2 * single);
    EXPECT_TRUE(hasTexture(gl, kW / 2, kH, GL_RGBA8));
}

TEST(Renderer, SplitScreenNeedsTwoPlayers)
{
    FakeGl gl;
    snake::GameConfig cfg = flatConfig();
    snake::Game game(cfg, 5);
    Renderer r;
    r.init(cfg, Quality::Low);
    r.setSplitScreen(true);
    frame(r, game);
    EXPECT_FALSE(hasTexture(gl, kW / 2, kH, GL_RGBA8));
    EXPECT_TRUE(hasTexture(gl, kW, kH, GL_RGBA8));
}

TEST_F(RendererTest, RenderingWithoutASizeDoesNothing)
{
    renderer.update(kDt, game);
    gl.clear();
    renderer.render(game, 0, kH, 0, UiState());
    renderer.render(game, kW, -1, 0, UiState());
    EXPECT_TRUE(gl.calls.empty());
}

TEST_F(RendererTest, RendersIntoTheTargetFramebuffer)
{
    renderer.update(kDt, game);
    gl.clear();
    renderer.render(game, 640, 360, 0, UiState());
    EXPECT_GT(gl.drawCalls, 0);
    EXPECT_GT(gl.count("glBindFramebuffer"), 0);
    EXPECT_EQ(gl.viewport[2], 640);
    EXPECT_EQ(gl.viewport[3], 360);
    EXPECT_TRUE(hasTexture(gl, 640, 360, GL_RGBA8));
}

TEST_F(RendererTest, ResizingTheWindowDoesNotLeak)
{
    frame(renderer, game);
    const int live = gl.liveTotal();
    for (int i = 0; i < 4; ++i) {
        frame(renderer, game, UiState(), 800 + 100 * i, 600);
        frame(renderer, game);
    }
    // (only the snow on the walls may come, from its helper thread)
    EXPECT_LE(std::abs(gl.liveTotal() - live), 3);
    EXPECT_EQ(gl.live("framebuffers"), gl.created("framebuffers") - gl.deleted("framebuffers"));
}

TEST_F(RendererTest, WeatherEffectsUseThePrebuiltProgramsAndDraw)
{
    for (int i = 0; i < 3; ++i) frame(renderer, game);
    gl.clear();
    frame(renderer, game);
    const int plain = gl.drawCalls;
    const int programs = gl.live("programs");
    // Hail, frost and fog banks all at once: the variants are swapped in,
    // nothing is compiled, and the pellets are drawn.
    renderer.weather().forceHail(true);
    renderer.weatherFx().forceFrost();
    renderer.weatherFx().forceFog();
    for (int i = 0; i < 30; ++i) frame(renderer, game);
    gl.clear();
    frame(renderer, game);
    EXPECT_GT(gl.drawCalls, plain);
    EXPECT_EQ(gl.live("programs"), programs);
    EXPECT_EQ(gl.count("glLinkProgram"), 0);
    EXPECT_FALSE(renderer.weatherFx().pellets().empty());
    // And back to the plain programs.
    renderer.weather().force(Weather::Kind::Sunny, true);
    for (int i = 0; i < 5; ++i) frame(renderer, game);
    EXPECT_EQ(gl.live("programs"), programs);
}

TEST_F(RendererTest, TheFrostAndFogPatternsAreUploaded)
{
    EXPECT_TRUE(hasTexture(gl, 512, 512, GL_RGBA8));
    EXPECT_TRUE(hasTexture(gl, 1, 1, GL_RGBA8));   // (down to the smallest copy)
    EXPECT_TRUE(hasTexture(gl, 128, 128, GL_R8));
}

TEST_F(RendererTest, ManyFramesDoNotGrowTheGlObjects)
{
    for (int i = 0; i < 5; ++i) frame(renderer, game);
    const int live = gl.liveTotal();
    for (int i = 0; i < 40; ++i) frame(renderer, game);
    EXPECT_LE(gl.liveTotal(), live + 3);
}

TEST_F(RendererTest, EveryUniformSetIsDeclaredInTheSources)
{
    UiState ui;
    ui.showStats = true;
    ui.showHelp = true;
    renderer.setTaa(true);   // (its pass too)
    for (int i = 0; i < 3; ++i) frame(renderer, game, ui);
    ASSERT_FALSE(gl.uniformNamesAsked.empty());
    // The uniforms the sources declare: "uniform <type> <name>[...];".
    std::set<std::string> declared;
    for (const FakeGl::ShaderSource& s : gl.sources) {
        std::istringstream in(s.source);
        std::string word, type, name;
        while (in >> word) {
            if (word != "uniform" || !(in >> type >> name)) continue;
            declared.insert(name.substr(0, name.find_first_of("[;")));
        }
    }
    ASSERT_FALSE(declared.empty());
    for (std::string name : gl.uniformNamesAsked) {
        name = name.substr(0, name.find('['));   // "uLampPos[2]"
        EXPECT_TRUE(declared.count(name)) << name << " is set but declared in no shader";
    }
}

TEST_F(RendererTest, SetQualityRebuildsTheGrassWithoutNewObjects)
{
    frame(renderer, game);
    const int live = gl.liveTotal();
    const int buffers = gl.created("buffers");
    gl.bufferSizes.clear();
    renderer.setQuality(Quality::High);
    ASSERT_EQ(gl.bufferSizes.size(), 1u);
    const long long high = gl.bufferSizes.back();
    renderer.setQuality(Quality::Low);
    ASSERT_EQ(gl.bufferSizes.size(), 2u);
    const long long low = gl.bufferSizes.back();
    EXPECT_LT(low, high);
    EXPECT_EQ(gl.created("buffers"), buffers);
    EXPECT_EQ(gl.liveTotal(), live);
    frame(renderer, game);
}

TEST_F(RendererTest, SetQualityToTheSameQualityDoesNothing)
{
    gl.clear();
    renderer.setQuality(Quality::Medium);
    EXPECT_TRUE(gl.calls.empty());
}

TEST_F(RendererTest, SetConfigMakesNoGlCallAndTheNextFramesFollowTheGame)
{
    frame(renderer, game);
    snake::GameConfig bigger = flatConfig();
    bigger.width = 20;
    bigger.height = 16;
    gl.clear();
    renderer.setConfig(bigger);
    EXPECT_TRUE(gl.calls.empty());
    // A new game on the new board: the renderer rebuilds its board.
    snake::Game other(bigger, 4);
    for (int i = 0; i < 3; ++i) frame(renderer, other);
    EXPECT_TRUE(hasTexture(gl, 20, 16, GL_R8));   // the puddles, one texel per cell
}

TEST(Renderer, ChangingTheBoardAndQualityLeaksNothing)
{
    FakeGl gl;
    {
        Renderer r;
        r.init(flatConfig(), Quality::Low);
        snake::Game a(flatConfig(), 1);
        frame(r, a);
        snake::Game b(terrainConfig(true), 2);
        r.setConfig(b.config());
        r.setQuality(Quality::High);
        frame(r, b);
        snake::Game c(terrainConfig(false), 3);
        r.setConfig(c.config());
        r.setQuality(Quality::Medium);
        frame(r, c);
    }
    EXPECT_EQ(gl.liveTotal(), 0);
}

TEST_F(RendererTest, ThirtyApplesMakeTheSnakeShedItsSkin)
{
    frame(renderer, game);
    EXPECT_FALSE(renderer.takeShedEvent());
    for (int i = 0; i < 29; ++i) renderer.onEvents(ate(game), game);
    EXPECT_FALSE(renderer.takeShedEvent());
    renderer.onEvents(ate(game, snake::FoodKind::Golden), game);
    EXPECT_TRUE(renderer.takeShedEvent());
    EXPECT_FALSE(renderer.takeShedEvent());   // taken once
    frame(renderer, game);   // the shed skin is drawn
}

TEST_F(RendererTest, ResetStartsTheSheddingCountAgain)
{
    frame(renderer, game);
    for (int i = 0; i < 29; ++i) renderer.onEvents(ate(game), game);
    snake::GameEvents reset;
    reset.reset = true;
    renderer.onEvents(reset, game);
    renderer.onEvents(ate(game), game);
    EXPECT_FALSE(renderer.takeShedEvent());
}

TEST_F(RendererTest, EveryKindOfEventIsHandled)
{
    frame(renderer, game);
    const snake::Cell c = game.trail().front().cell;
    for (snake::FoodKind k : { snake::FoodKind::Apple, snake::FoodKind::Golden, snake::FoodKind::Mouse,
                               snake::FoodKind::Frog, snake::FoodKind::Rabbit, snake::FoodKind::Windfall,
                               snake::FoodKind::Hedgehog, snake::FoodKind::Fish }) {
        renderer.onEvents(ate(game, k), game);
    }
    snake::GameEvents e;
    e.bonusSpawned = true;
    e.bonusAt = c;
    e.bonusGone = true;
    e.bonusGoneAt = c;
    e.splash = true;
    e.splashAt = c;
    e.ateRotten = true;
    e.bearAteApple = true;
    e.bearAteAt = c;
    e.crowAte = true;
    e.crowAteAt = c;
    e.wildSnakeAte = true;
    e.wildSnakeAteAt = c;
    e.wildSnakeComing = true;
    e.floodRising = true;
    e.foxCaught = true;
    e.foxCaughtAt = c;
    e.slide = true;
    e.eagleCaught = true;
    e.eagleCaughtAt = c;
    e.scorchGone = true;
    e.scorchGoneAt = c;
    e.newBest = true;
    e.won = true;
    e.snake = 5;   // out of range: clamped to the snakes there are
    renderer.onEvents(e, game);
    snake::GameEvents died;
    died.died = true;
    renderer.onEvents(died, game);
    const long long before = gl.drawnElements;
    frame(renderer, game);
    EXPECT_GT(gl.drawnElements, before);
}

TEST_F(RendererTest, EffectsAddParticlesToTheFrame)
{
    // Two renderers in the same state, one frame each; then one of them gets
    // an explosion: its next frame draws more points. (Two fresh renderers,
    // so that everything else they draw is the same.)
    snake::Game a(config, 11), b(config, 11);
    Renderer plainR, effectsR;
    plainR.init(config, Quality::Medium);
    effectsR.init(config, Quality::Medium);
    frame(plainR, a);
    frame(effectsR, b);
    snake::GameEvents won;
    won.won = true;   // five explosions
    effectsR.onEvents(won, b);
    // (the points only: the particles; the rest of the frame may differ a
    // little, as the explosion uses random numbers other effects then don't)
    const long long n0 = gl.drawnPoints;
    frame(plainR, a);
    const long long plain = gl.drawnPoints - n0;
    const long long n1 = gl.drawnPoints;
    frame(effectsR, b);
    const long long withEffects = gl.drawnPoints - n1;
    EXPECT_GE(withEffects, plain + 5 * 90 / 2);
}

TEST_F(RendererTest, LightningOnTheBoardThundersAlmostAtOnce)
{
    frame(renderer, game);
    float delay = -1.0f, volume = -1.0f, pan = -2.0f;
    EXPECT_FALSE(renderer.takeThunder(&delay, &volume, &pan));
    const glm::vec3 hit(1.0f, 1.0f, 0.0f);
    renderer.lightning(&hit);
    ASSERT_TRUE(renderer.takeThunder(&delay, &volume, &pan));
    EXPECT_FLOAT_EQ(delay, 0.25f);
    EXPECT_FLOAT_EQ(volume, 1.0f);
    EXPECT_LE(std::fabs(pan), 0.8f);
    EXPECT_FALSE(renderer.takeThunder(&delay, &volume, &pan));
}

TEST_F(RendererTest, LightningInTheMeadowThundersLater)
{
    frame(renderer, game);
    renderer.lightning(nullptr);
    float delay = -1.0f, volume = -1.0f, pan = -2.0f;
    ASSERT_TRUE(renderer.takeThunder(&delay, &volume, &pan));
    // The meadow is further away: the thunder comes noticeably later.
    EXPECT_GE(delay, 0.6f);
    EXPECT_LE(delay, 3.5f);
    EXPECT_GE(volume, 0.45f);
    EXPECT_LE(volume, 1.0f);
    EXPECT_LE(std::fabs(pan), 0.8f);
    frame(renderer, game);   // the bolt is drawn while it flashes
}

TEST_F(RendererTest, NoSoundEventsAtTheStart)
{
    EXPECT_FALSE(renderer.takeHiss());
    float v = 0.0f, p = 0.0f;
    EXPECT_FALSE(renderer.takeWingFlap(&v, &p));
    EXPECT_FALSE(renderer.takeShedEvent());
    float d = 0.0f;
    EXPECT_FALSE(renderer.takeThunder(&d, &v, &p));
}

TEST_F(RendererTest, ScreenPanIsClampedProjectedX)
{
    // Before any frame the view is the identity: the pan is x, clamped.
    EXPECT_FLOAT_EQ(renderer.screenPan(glm::vec3(0.5f, 3.0f, 0.0f)), 0.5f);
    EXPECT_FLOAT_EQ(renderer.screenPan(glm::vec3(5.0f, 0.0f, 0.0f)), 1.0f);
    EXPECT_FLOAT_EQ(renderer.screenPan(glm::vec3(-5.0f, 0.0f, 0.0f)), -1.0f);
}

TEST_F(RendererTest, ScreenPanOfWhatTheCameraLooksAtIsCentred)
{
    for (int i = 0; i < 3; ++i) frame(renderer, game);
    EXPECT_NEAR(renderer.screenPan(renderer.camera().target()), 0.0f, 0.05f);
    // Behind the camera: no pan.
    const glm::vec3 eye = renderer.camera().position();
    const glm::vec3 behind = eye + (eye - renderer.camera().target());
    EXPECT_FLOAT_EQ(renderer.screenPan(behind), 0.0f);
}

TEST_F(RendererTest, AmbienceOfAFlatBoardIsInRange)
{
    frame(renderer, game);
    const Renderer::Ambience a = renderer.ambience(game);
    EXPECT_GE(a.brook, 0.0f);
    EXPECT_LE(a.brook, 1.0f);
    EXPECT_GE(a.brookPan, -1.0f);
    EXPECT_LE(a.brookPan, 1.0f);
    EXPECT_GE(a.altitude, 0.0f);
    EXPECT_LE(a.altitude, 1.0f);
    EXPECT_GE(a.birdPan, -0.9f);
    EXPECT_LE(a.birdPan, 0.9f);
    EXPECT_FLOAT_EQ(a.rock, 0.1f);   // the rain falls on grass
}

TEST(Renderer, AmbienceOfTheThreeDimensionalMapHasRock)
{
    FakeGl gl;
    snake::GameConfig cfg = terrainConfig(false);
    snake::Game game(cfg, 9);
    Renderer r;
    r.init(cfg, Quality::Low);
    frame(r, game);
    const Renderer::Ambience a = r.ambience(game);
    EXPECT_GE(a.rock, 0.35f);
    EXPECT_LE(a.rock, 0.8f);
}

TEST_F(RendererTest, RainIsDrawn)
{
    frame(renderer, game);
    const long long n0 = gl.drawnElements;
    frame(renderer, game);
    const long long dry = gl.drawnElements - n0;
    renderer.weather().force(render::Weather::Kind::Rain, true);
    frame(renderer, game);
    const long long n1 = gl.drawnElements;
    frame(renderer, game);
    const long long wet = gl.drawnElements - n1;
    EXPECT_GT(wet, dry + 1000);   // two vertices a drop
}

TEST_F(RendererTest, NightWinterStormAndAutumnDuskRender)
{
    renderer.clock().setHour(23.0f);
    renderer.clock().setSeason(render::Clock::Winter);
    renderer.weather().force(render::Weather::Kind::Snow, true, true);
    renderer.setSpecies(3);
    renderer.setSpecies2(99);   // clamped
    for (int i = 0; i < 3; ++i) frame(renderer, game);
    renderer.clock().setHour(19.5f);
    renderer.clock().setSeason(render::Clock::Autumn);
    const int before = gl.drawCalls;
    for (int i = 0; i < 3; ++i) frame(renderer, game);
    EXPECT_GT(gl.drawCalls, before);
}

TEST_F(RendererTest, TheSkyLifeCostsNothingUntilItIsThere)
{
    // Noon in summer: no starlings, geese nor bats; their program is not used.
    renderer.clock().setHour(12.0f);
    renderer.clock().setSeason(render::Clock::Summer);
    for (int i = 0; i < 3; ++i) frame(renderer, game);
    EXPECT_EQ(gl.uniformNamesAsked.count("uAmbient"), 0u);
    EXPECT_FALSE(renderer.startLife("whales"));
    for (const char* name : { "starlings", "geese", "bats" }) {
        EXPECT_TRUE(renderer.startLife(name)) << name;
        const int instanced = gl.count("glDrawArraysInstanced");
        frame(renderer, game);
        EXPECT_GT(gl.count("glDrawArraysInstanced"), instanced) << name;
    }
    EXPECT_EQ(gl.uniformNamesAsked.count("uAmbient"), 1u);
}

TEST_F(RendererTest, TheOwlHasABranchOutsideTheBoard)
{
    float x = 0.0f, y = 0.0f, z = 0.0f;
    frame(renderer, game);
    ASSERT_TRUE(renderer.owlPerch(&x, &y, &z));
    const float W = static_cast<float>(config.width), H = static_cast<float>(config.height);
    EXPECT_TRUE(x < 0.0f || y < 0.0f || x > W || y > H) << x << " " << y;
    EXPECT_GT(z, 0.2f);
    EXPECT_LT(z, 4.0f);
    // The game takes off from there at night.
    game.setOwlPerch(x, y, z);
    game.setNight(true);
    renderer.clock().setHour(23.0f);
    ASSERT_TRUE(game.sendBonus(snake::FoodKind::Mouse));
    ASSERT_TRUE(game.sendEagle(&game.mouse()));
    EXPECT_TRUE(game.eagle().fromPerch);
    const int before = gl.drawCalls;
    for (int i = 0; i < 3; ++i) frame(renderer, game);
    EXPECT_GT(gl.drawCalls, before);
}

TEST_F(RendererTest, TheFrogsChorusSingsOnARainyNight)
{
    renderer.clock().setHour(23.0f);
    renderer.weather().force(render::Weather::Kind::Rain, true, true);
    EXPECT_TRUE(renderer.startLife("chorus"));
    bool sang = false;
    float pan = 2.0f;
    for (int i = 0; i < 40 && !sang; ++i) {
        frame(renderer, game);
        sang = renderer.takeChorus(&pan);
    }
    EXPECT_TRUE(sang);
    EXPECT_GE(pan, -1.0f);
    EXPECT_LE(pan, 1.0f);
}

TEST(Renderer, FishInTheFloodAreDrawn)
{
    FakeGl gl;
    snake::GameConfig cfg = flatConfig();
    cfg.terrain = true;
    snake::Game game(cfg, 5);
    Renderer r;
    r.init(cfg, Quality::Medium);
    r.setViewportSize(kW, kH);
    game.floodNow();
    game.setDownpour(true);
    frame(r, game);
    const int none = gl.drawCalls;
    frame(r, game);
    const int without = gl.drawCalls - none;
    ASSERT_GT(game.sendFish(), 0);
    const int start = gl.drawCalls;
    frame(r, game);
    EXPECT_GT(gl.drawCalls - start, without);
}

TEST_F(RendererTest, HudOverlayIsCalledWithTheWindowSize)
{
    UiState ui;
    float w = 0.0f, h = 0.0f;
    int calls = 0;
    ui.overlay = [&](render::Hud& hud, float width, float height, float) {
        ++calls;
        w = width;
        h = height;
        hud.rect(0.0f, 0.0f, 10.0f, 10.0f, glm::vec4(1.0f));
    };
    frame(renderer, game, ui, 900, 500);
    EXPECT_EQ(calls, 1);
    EXPECT_FLOAT_EQ(w, 900.0f);
    EXPECT_FLOAT_EQ(h, 500.0f);
}

// --- Light and materials: soft shadows, clouds, relief, anti-aliasing ------

namespace {

bool hasHistory(const FakeGl& gl, int w, int h)
{
    return hasTexture(gl, w, h, GL_RGBA16F);
}

} // namespace

TEST_F(RendererTest, TaaIsOffUntilAskedThenKeepsAHistory)
{
    EXPECT_FALSE(renderer.taa());
    frame(renderer, game);
    EXPECT_FALSE(hasHistory(gl, kW, kH));
    renderer.setTaa(true);
    EXPECT_TRUE(renderer.taa());
    frame(renderer, game);
    EXPECT_TRUE(hasHistory(gl, kW, kH));
    EXPECT_EQ(gl.uniforms["uHistoryOn"], std::vector<float>{ 0.0f });   // the first frame
    frame(renderer, game);
    EXPECT_EQ(gl.uniforms["uHistoryOn"], std::vector<float>{ 1.0f });
    EXPECT_GT(gl.uniforms["uSharpen"][0], 0.0f);
    // Off again: the history goes.
    const int live = gl.liveTotal();
    renderer.setTaa(false);
    frame(renderer, game);
    EXPECT_LE(gl.liveTotal(), live - 4 + 3);   // (the snow thread may add a little)
    EXPECT_EQ(gl.uniforms["uSharpen"], std::vector<float>{ 0.0f });
}

TEST_F(RendererTest, TaaShiftsTheProjectionEveryFrame)
{
    renderer.setTaa(true);
    frame(renderer, game);
    std::vector<std::vector<float>> skies;
    for (int i = 0; i < 3; ++i) {
        // Without moving the game, only the sub-pixel shift changes the sky's matrix.
        renderer.render(game, kW, kH, 0, UiState());
        skies.push_back(gl.uniforms["uInvViewProj"]);
    }
    EXPECT_NE(skies[0], skies[1]);
    EXPECT_NE(skies[1], skies[2]);
    // ... and the reprojection of a still camera is (almost) the identity.
    const std::vector<float>& m = gl.uniforms["uReproject"];
    ASSERT_EQ(m.size(), 16u);
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r) EXPECT_NEAR(m[static_cast<size_t>(c * 4 + r)], c == r ? 1.0f : 0.0f, 1e-3f);
}

TEST_F(RendererTest, WithoutTaaTheProjectionStaysPut)
{
    frame(renderer, game);
    renderer.render(game, kW, kH, 0, UiState());
    const std::vector<float> a = gl.uniforms["uInvViewProj"];
    renderer.render(game, kW, kH, 0, UiState());
    EXPECT_EQ(gl.uniforms["uInvViewProj"], a);
}

TEST(Renderer, TaaIsNotUsedOnASplitScreen)
{
    FakeGl gl;
    snake::GameConfig cfg = twoPlayers();
    snake::Game game(cfg, 5);
    Renderer r;
    r.init(cfg, Quality::High);
    r.setSplitScreen(true);
    r.setTaa(true);
    for (int i = 0; i < 2; ++i) frame(r, game);
    EXPECT_FALSE(hasHistory(gl, kW / 2, kH));
    EXPECT_FALSE(hasHistory(gl, kW, kH));
}

TEST(Renderer, LightAndMaterialsFollowTheQuality)
{
    struct Expect { Quality q; float soft, relief, clouds; };
    for (const Expect& e : { Expect{ Quality::Low, 1.0f, 0.0f, 5.0f }, Expect{ Quality::Medium, 1.0f, 5.0f, 7.0f },
                             Expect{ Quality::High, 2.0f, 8.0f, 10.0f } }) {
        FakeGl gl;
        snake::GameConfig cfg = flatConfig();
        snake::Game game(cfg, 5);
        Renderer r;
        r.init(cfg, e.q);
        frame(r, game);
        EXPECT_EQ(gl.uniforms["uSoftShadows"], std::vector<float>{ e.soft });
        EXPECT_EQ(gl.uniforms["uRelief"], std::vector<float>{ e.relief });
        EXPECT_EQ(gl.uniforms["uCloudSteps"], std::vector<float>{ e.clouds });
    }
}

TEST_F(RendererTest, CloudsAreLitAndStandOnTheHaze)
{
    frame(renderer, game);
    // No lightning: nothing lights the clouds from inside.
    const std::vector<float>& flash = gl.uniforms["uSkyFlash"];
    ASSERT_EQ(flash.size(), 4u);
    EXPECT_EQ(flash[3], 0.0f);
    EXPECT_NEAR(std::hypot(flash[0], flash[1]), 1.0f, 1e-4f);
    // The light comes from above the horizon, the haze line is below it.
    const std::vector<float>& dir = gl.uniforms["uCloudLightDir"];
    ASSERT_EQ(dir.size(), 3u);
    EXPECT_GT(dir[2], 0.0f);
    EXPECT_NEAR(std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]), 1.0f, 1e-4f);
    const float drop = gl.uniforms["uCloudDrop"][0];
    EXPECT_GE(drop, 0.03f);
    EXPECT_LE(drop, 0.45f);
}

TEST_F(RendererTest, ShadowMapsTellTheirSizeInTheWorld)
{
    frame(renderer, game);
    const std::vector<float>& far = gl.uniforms["uShadowFarWorld"];
    const std::vector<float>& near = gl.uniforms["uShadowNearWorld"];
    ASSERT_EQ(far.size(), 2u);
    ASSERT_EQ(near.size(), 2u);
    // A texel of the far map covers more ground than one of the near map.
    EXPECT_GT(far[0], near[0]);
    EXPECT_GT(far[1], 0.0f);
    EXPECT_GT(near[1], 0.0f);
}

TEST_F(RendererTest, TheLowCloudsAreDrawnSmallOnceAViewAndRead)
{
    frame(renderer, game);
    // A quarter of the size each way, light kept (half floats).
    EXPECT_TRUE(hasTexture(gl, kW / 4, kH / 4, GL_RGBA16F));
    EXPECT_EQ(gl.uniforms["uCloudTexOn"], std::vector<float>{ 1.0f });
    EXPECT_EQ(gl.uniforms["uCloudTex"], std::vector<float>{ 6.0f });
    const int live = gl.liveTotal();
    for (int i = 0; i < 3; ++i) frame(renderer, game);
    EXPECT_LE(gl.liveTotal(), live + 3);
}

// After a crash the new board has other levels: the autumn leaves along the
// walls must lie on them, not float at the old heights.
TEST(RendererNewBoard, AutumnLeavesLieOnTheNewBoard)
{
    FakeGl gl;
    snake::GameConfig cfg;
    cfg.terrain = true;
    cfg.visitors = false;
    Renderer r;
    r.init(cfg, Quality::Medium);
    r.clock().setSeasonCycle(false);
    r.clock().setSeason(render::Clock::Autumn);
    snake::Game game(cfg, 7);
    for (int i = 0; i < 30 * 20; ++i) frame(r, game);
    ASSERT_GT(r.leafPositions().size(), 20u);
    // A new board (another game): other levels, same size.
    snake::Game next(cfg, 8);
    ASSERT_NE(next.board().revision(), game.board().revision());
    frame(r, next);
    const snake::Board& b = next.board();
    const float hw = 0.5f * static_cast<float>(b.width()), hh = 0.5f * static_cast<float>(b.height());
    int checked = 0;
    for (const glm::vec3& p : r.leafPositions()) {
        const int x = static_cast<int>(std::floor(p.x + hw)), y = static_cast<int>(std::floor(p.y + hh));
        if (x < 0 || y < 0 || x >= b.width() || y >= b.height()) continue;
        // Away from the edges of the cell (the step between two levels).
        if (std::fabs(p.x + hw - static_cast<float>(x) - 0.5f) > 0.35f || std::fabs(p.y + hh - static_cast<float>(y) - 0.5f) > 0.35f) continue;
        EXPECT_NEAR(p.z, static_cast<float>(b.level(x, y)) + 0.01f, 0.02f) << p.x << "," << p.y;
        ++checked;
    }
    EXPECT_GT(checked, 5);
}

namespace {

// A renderer whose meadow has its paddocks (the scenery goes elsewhere
// with every game: the first game that has them).
snake::Game gameWithAFarm(Renderer& r, const snake::GameConfig& cfg, unsigned* seed)
{
    for (;; ++*seed) {
        snake::Game game(cfg, *seed);
        frame(r, game);
        if (r.sceneryLayout().farm && !r.herd().animals().empty()) return game;
    }
}

} // namespace

TEST(RendererFarm, HoofprintsOnSoftGroundOnly)
{
    FakeGl gl;
    snake::GameConfig cfg = flatConfig();
    cfg.visitors = false;
    Renderer r;
    r.init(cfg, Quality::Medium);
    r.setViewportSize(kW, kH);
    r.clock().setSeasonCycle(false);
    r.clock().setSeason(render::Clock::Summer);
    r.weather().setChanging(false);
    r.weather().force(Weather::Kind::Sunny, true);
    unsigned seed = 1;
    snake::Game game = gameWithAFarm(r, cfg, &seed);
    // Dry grass: no print, however much they walk.
    size_t walked = 0;
    for (int i = 0; i < 30 * 90; ++i) {
        frame(r, game);
        walked += r.herd().steps().size();
    }
    EXPECT_GT(walked, 10u);
    EXPECT_TRUE(r.farmPrintPositions().empty());
    // Snow: the hooves leave their prints, where they were set down.
    r.clock().setSeason(render::Clock::Winter);
    r.weather().force(Weather::Kind::Snow, true);
    std::vector<glm::vec2> hooves;
    for (int i = 0; i < 30 * 25; ++i) {
        r.weather().setSnowCover(1.0f);
        frame(r, game);
        for (const render::farm::Step& st : r.herd().steps()) hooves.push_back(st.pos);
    }
    const std::vector<glm::vec2> prints = r.farmPrintPositions();
    ASSERT_FALSE(prints.empty());
    EXPECT_LE(prints.size(), 600u);
    for (const glm::vec2& p : prints) {
        float nearest = 1e9f;
        for (const glm::vec2& h : hooves) nearest = std::min(nearest, glm::length(h - p));
        EXPECT_LT(nearest, 0.05f);
    }
    // A new board: the paddocks and the horses go elsewhere, their prints too.
    snake::Game next(cfg, seed + 100);
    frame(r, next);
    for (const glm::vec2& p : r.farmPrintPositions())
        for (const glm::vec2& old : prints) EXPECT_NE(p, old);
    EXPECT_LT(r.farmPrintPositions().size(), 20u);
}

TEST(RendererFarm, AnimalsFromTheForestGoRoundThePaddocks)
{
    // Their way in the meadow, from the forest to the board and back: never
    // through a fence, the pond nor the cottage; no jump.
    FakeGl gl;
    for (int size : { 8, 14, 20 }) {
        snake::GameConfig cfg;
        cfg.width = size;
        cfg.height = size * 3 / 4;
        cfg.visitors = false;
        Renderer r;
        r.init(cfg, Quality::Low);
        r.setViewportSize(kW, kH);
        int checked = 0;
        for (unsigned seed = 1; seed <= 14; ++seed) {
            snake::Game game(cfg, seed);
            frame(r, game);
            const render::scenery::Layout& l = r.sceneryLayout();
            for (snake::VisitorKind kind : { snake::VisitorKind::Rabbit, snake::VisitorKind::Deer, snake::VisitorKind::Bear, snake::VisitorKind::Fox }) {
                snake::Game g(cfg, seed);
                if (!g.sendVisitor(kind)) continue;
                const snake::Visitor& v = g.visitor();
                ASSERT_TRUE(v.active);
                const float n = static_cast<float>(v.last());
                glm::vec2 prev = r.visitorAt(v, -v.approach - 2.0f);
                for (float p = -v.approach - 2.0f; p <= n + v.approach + 2.0f; p += 0.05f) {
                    const glm::vec2 at = r.visitorAt(v, p);
                    EXPECT_LT(glm::length(at - prev), 0.08f) << p;
                    prev = at;
                    if (p >= 0.0f && p <= n) continue;
                    if (l.farm) {
                        ASSERT_LT(render::scenery::paddockInside(l.cows, at), -0.9f) << seed << " " << p;
                        ASSERT_LT(render::scenery::paddockInside(l.sheep, at), -0.9f) << seed << " " << p;
                    }
                    ASSERT_LT(render::scenery::pondDepth(l, at), -0.9f) << seed << " " << p;
                    ASSERT_FALSE(render::scenery::nearCottage(l, at, 0.9f)) << seed << " " << p;
                }
                ++checked;
            }
        }
        EXPECT_GT(checked, 20);
    }
}

TEST(RendererFarm, AnimalsFromTheForestGoRoundTheTreesAndTheRocks)
{
    // Every animal of the forest and the wild snake, over many boards: in
    // the meadow and the forest, never through a fence, the pond, the
    // cottage, a tree trunk or a big rock (with room for its body, nearly
    // always; beyond the wall it jumps), never appearing in a trunk; at an
    // even pace.
    FakeGl gl;
    using render::scenery::MeadowWay;
    int ways = 0, roomy = 0;
    for (int size : { 8, 12, 16, 20, 24 }) {
        snake::GameConfig cfg;
        cfg.width = size;
        cfg.height = size * 3 / 4;
        cfg.visitors = false;
        Renderer r;
        r.init(cfg, Quality::Low);
        r.setViewportSize(kW, kH);
        for (unsigned seed = 1; seed <= 12; ++seed) {
            snake::Game game(cfg, seed);
            frame(r, game);
            const render::scenery::Layout& l = r.sceneryLayout();
            const render::scenery::MeadowObstacles& o = r.meadowObstacles();
            ASSERT_GT(o.firm.size(), 60u);   // (the trees, and the big rocks)
            ASSERT_FALSE(o.loose.empty());
            for (snake::VisitorKind kind : { snake::VisitorKind::Rabbit, snake::VisitorKind::Deer, snake::VisitorKind::Bear,
                                             snake::VisitorKind::Fox, snake::VisitorKind::WildSnake }) {
                snake::Game g(cfg, seed);
                const bool wild = kind == snake::VisitorKind::WildSnake;
                if (wild ? !g.sendWildSnake() : !g.sendVisitor(kind)) continue;
                const snake::Visitor& v = wild ? g.wildSnake() : g.visitor();
                const float n = static_cast<float>(v.last());
                const float body = Renderer::meadowBody(kind);
                float firm = 1e9f;
                glm::vec2 prev = r.visitorAt(v, -v.approach - 2.0f);
                for (float p = -v.approach - 1.95f; p <= n + v.approach + 2.0f; p += 0.05f) {
                    const glm::vec2 at = r.visitorAt(v, p);
                    const bool meadow = p < -0.05f || p > n + 0.05f;
                    if (meadow) {
                        EXPECT_NEAR(glm::length(at - prev), 0.05f, 0.003f) << seed << " " << p;
                    }
                    prev = at;
                    if (!meadow) continue;
                    if (l.farm) {
                        ASSERT_LT(render::scenery::paddockInside(l.cows, at), -0.9f) << seed << " " << p;
                        ASSERT_LT(render::scenery::paddockInside(l.sheep, at), -0.9f) << seed << " " << p;
                    }
                    ASSERT_LT(render::scenery::pondDepth(l, at), -0.9f) << seed << " " << p;
                    ASSERT_FALSE(render::scenery::nearCottage(l, at, 0.9f)) << seed << " " << p;
                    for (const render::scenery::Obstacle& t : o.firm) {
                        const float room = glm::length(at - t.pos) - t.radius;
                        ASSERT_GT(room, p > -1.25f && p < n + 1.25f ? 0.1f : MeadowWay::kTouch * body - 0.01f)
                            << size << " " << seed << " " << static_cast<int>(kind) << " " << p;
                        firm = std::min(firm, room);
                    }
                }
                ++ways;
                roomy += firm >= body - 0.01f ? 1 : 0;
            }
        }
    }
    EXPECT_GT(ways, 200);
    EXPECT_GT(roomy, ways * 9 / 10) << roomy << " of " << ways;
}

TEST(RendererFarm, TheWildSnakeFollowsItsWayInTheMeadow)
{
    // Its whole body, from the forest to the board and back: round the
    // paddocks, the pond, the cottage, the trunks and the big rocks, as its
    // head goes (no jump along it).
    FakeGl gl;
    snake::GameConfig cfg;
    cfg.width = 14;
    cfg.height = 10;
    cfg.visitors = false;
    Renderer r;
    r.init(cfg, Quality::Low);
    r.setViewportSize(kW, kH);
    int seen = 0;
    for (unsigned seed = 1; seed <= 4; ++seed) {
        snake::Game game(cfg, seed);
        frame(r, game);
        if (!game.sendWildSnake()) continue;
        const render::scenery::Layout& l = r.sceneryLayout();
        const render::scenery::MeadowObstacles& o = r.meadowObstacles();
        const glm::vec2 half(0.5f * static_cast<float>(cfg.width) + 0.5f, 0.5f * static_cast<float>(cfg.height) + 0.5f);
        for (int f = 0; f < 600 && game.wildSnake().active && game.state() == snake::GameState::Playing; ++f) {
            game.update(kDt);
            r.onEvents(game.takeEvents(), game);
            r.update(kDt, game);
            if (!game.wildSnake().active || f % 5 != 0) continue;
            const render::SnakePath& path = r.wildSnakePath();
            glm::vec2 before(path.point(0.0f));
            for (float s = 0.05f; s <= path.length(); s += 0.05f) {
                const glm::vec2 p(path.point(s));
                ASSERT_LT(glm::length(p - before), 0.08f) << seed << " " << f << " " << s;
                before = p;
                if (render::scenery::edgeDistance(p, half) < 0.0f) continue;   // (on the board, over the wall)
                ++seen;
                if (l.farm) {
                    ASSERT_LT(render::scenery::paddockInside(l.cows, p), -0.9f) << seed << " " << f << " " << s;
                    ASSERT_LT(render::scenery::paddockInside(l.sheep, p), -0.9f) << seed << " " << f << " " << s;
                }
                ASSERT_LT(render::scenery::pondDepth(l, p), -0.9f) << seed << " " << f << " " << s;
                ASSERT_FALSE(render::scenery::nearCottage(l, p, 0.9f)) << seed << " " << f << " " << s;
                for (const render::scenery::Obstacle& t : o.firm)
                    ASSERT_GT(glm::length(p - t.pos) - t.radius, 0.2f) << seed << " " << f << " " << s;
            }
        }
    }
    EXPECT_GT(seen, 1000);
}

// --- Ropes on the walls (3D map) -------------------------------------------

namespace {
struct RopeStats
{
    int onWall = 0, onWallTied = 0;      // frames with the head on a wall, and tied to a rope then
    int offWall = 0, offWallTied = 0;
    int down = 0, up = 0, along = 0;     // frames on a wall, by the way it goes
    int twoRopes = 0;                    // frames with a rope let go still hanging
    bool reeledIn = false;               // all ropes gone again after some were there
};

RopeStats playWithRopes(bool ladders, uint32_t seed, int seconds)
{
    FakeGl gl;
    snake::GameConfig cfg;
    cfg.terrain = true;
    cfg.ladders = ladders;
    cfg.visitors = false;
    Renderer r;
    r.init(cfg, Quality::Medium);
    snake::Game game(cfg, seed);
    RopeStats s;
    bool hadRopes = false;
    int wallFrames = 0;
    for (int i = 0; i < 30 * seconds && game.state() == snake::GameState::Playing; ++i) {
        frame(r, game);
        const snake::Segment& h = game.snake(0).trail.front();
        const bool wall = !snake::isVertical(h.down);
        wallFrames = wall ? wallFrames + 1 : 0;
        const bool tied = r.ropesTied() > 0;
        // (the drawn head follows the game's a frame later)
        if (wall && wallFrames > 2) {
            ++s.onWall;
            s.onWallTied += tied ? 1 : 0;
            const int z = snake::dirZ(h.out);
            (z < 0 ? s.down : z > 0 ? s.up : s.along) += 1;
        } else if (!wall) {
            ++s.offWall;
            s.offWallTied += tied ? 1 : 0;
        }
        s.twoRopes += r.ropeCount() >= 2 ? 1 : 0;
        hadRopes = hadRopes || r.ropeCount() > 0;
        if (hadRopes && r.ropeCount() == 0) s.reeledIn = true;
    }
    EXPECT_LE(r.ropesTied(), 1);
    return s;
}
}

// Down, up and along the walls the snake is on a rope; on the ground it is
// not; ropes let go hang a while and are pulled up.
TEST(RendererRopes, OnARopeOnTheWallsOfThe3DMap)
{
    const RopeStats s = playWithRopes(false, 3, 60);
    ASSERT_GT(s.onWall, 30);
    EXPECT_GT(s.down + s.up, 0);
    EXPECT_GT(s.along, 0);
    EXPECT_GE(s.onWallTied, s.onWall * 9 / 10);
    EXPECT_LE(s.offWallTied, s.offWall / 10);
    EXPECT_GT(s.twoRopes, 0);
    EXPECT_TRUE(s.reeledIn);
}

// On ladders (half 3D) there is no rope.
TEST(RendererRopes, NoRopeOnLadders)
{
    const RopeStats s = playWithRopes(true, 3, 40);
    ASSERT_GT(s.onWall, 10);
    EXPECT_EQ(s.onWallTied, 0);
    EXPECT_EQ(s.twoRopes, 0);
}
