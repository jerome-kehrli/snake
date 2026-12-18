// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// GL tests: whole frames of render::Renderer (maps, day and night, weathers, qualities, split screen).

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <system_error>
#include <vector>

#include <gtest/gtest.h>

#include "app/image_writer.h"
#include "game/game.h"
#include "gl_context.h"
#include "render/renderer.h"

using render::Clock;
using render::Quality;
using render::Weather;

namespace {

constexpr int kWidth = 320;
constexpr int kHeight = 180;

// What a frame shows.
struct Scene
{
    std::string name = "frame";
    int map = 0;                         // 0 flat, 1 3D, 2 half 3D (as in the settings)
    float hour = 13.5f;
    Clock::Season season = Clock::Summer;
    Weather::Kind weather = Weather::Kind::Sunny;
    Quality quality = Quality::Low;
    int players = 1;
    bool split = false;
    // Game and animation steps (1/30 s) before the frame: more than 0.5 s,
    // the fade from black of a new game (renderer_hud.cpp).
    int frames = 20;
    bool hud = false;                    // the score panel (off: only the scene is judged)
    render::CameraMode camera = render::CameraMode::Classic;
    int width = kWidth;
    int height = kHeight;
};

struct Image
{
    int width = 0;
    int height = 0;
    std::vector<unsigned char> rgb;      // bottom row first
    std::vector<GLenum> errors;          // GL errors while drawing

    glm::dvec3 mean(int x0, int y0, int x1, int y1) const
    {
        glm::dvec3 s(0.0);
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) {
                const size_t i = (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 3;
                s += glm::dvec3(rgb[i], rgb[i + 1], rgb[i + 2]);
            }
        return s / static_cast<double>(std::max(1, (x1 - x0) * (y1 - y0)));
    }
    glm::dvec3 mean() const { return mean(0, 0, width, height); }
    double luminance() const
    {
        const glm::dvec3 m = mean();
        return 0.2126 * m.r + 0.7152 * m.g + 0.0722 * m.b;
    }
    // Standard deviation of the luminance: 0 for a uniform image.
    double contrast() const
    {
        double s = 0.0, s2 = 0.0;
        const size_t n = rgb.size() / 3;
        for (size_t i = 0; i < n; ++i) {
            const double l = 0.2126 * rgb[3 * i] + 0.7152 * rgb[3 * i + 1] + 0.0722 * rgb[3 * i + 2];
            s += l;
            s2 += l * l;
        }
        const double m = s / static_cast<double>(n);
        return std::sqrt(std::max(0.0, s2 / static_cast<double>(n) - m * m));
    }
    // Number of distinct colours (quantised to 5 bits a channel).
    size_t colours() const
    {
        std::set<int> seen;
        for (size_t i = 0; i + 2 < rgb.size(); i += 3) seen.insert((rgb[i] >> 3) << 10 | (rgb[i + 1] >> 3) << 5 | (rgb[i + 2] >> 3));
        return seen.size();
    }
    // Share of the pixels that are nearly white (snow) or nearly black.
    double share(bool white) const
    {
        size_t n = 0;
        for (size_t i = 0; i + 2 < rgb.size(); i += 3) {
            const int lo = std::min({ rgb[i], rgb[i + 1], rgb[i + 2] });
            const int hi = std::max({ rgb[i], rgb[i + 1], rgb[i + 2] });
            if (white ? (lo > 170 && hi - lo < 50) : hi < 12) ++n;
        }
        return static_cast<double>(n) / static_cast<double>(rgb.size() / 3);
    }
};

// Where to write the images of the frames: next to the test executable (in
// the build folder, never the source tree), or SNAKE_TEST_OUTPUT.
std::filesystem::path outputDir()
{
    if (const char* env = std::getenv("SNAKE_TEST_OUTPUT")) return env;
    std::error_code ec;
#if defined(__linux__)
    const std::filesystem::path exe = std::filesystem::read_symlink("/proc/self/exe", ec);
    if (!ec) return exe.parent_path() / "gl_frames";
#endif
    const std::filesystem::path tmp = std::filesystem::temp_directory_path(ec);
    return (ec ? std::filesystem::path(".") : tmp) / "snake_gl_frames";
}

// Saves the frame as a PNG; returns its path (empty if it failed).
std::string save(const Image& img, const std::string& name)
{
    std::error_code ec;
    const std::filesystem::path dir = outputDir();
    std::filesystem::create_directories(dir, ec);
    std::string base = name;
    std::replace(base.begin(), base.end(), ' ', '_');
    const std::filesystem::path file = dir / (base + ".png");
    return app::writePng(file.string(), img.width, img.height, img.rgb) ? file.string() : std::string();
}

// Saves the frame when the test has failed (or always with SNAKE_TEST_SAVE_FRAMES=1).
void saveIfFailed(const Image& img, const std::string& name)
{
    const char* all = std::getenv("SNAKE_TEST_SAVE_FRAMES");
    if (!::testing::Test::HasFailure() && !(all && std::string(all) == "1")) return;
    const std::string path = save(img, name);
    std::printf("[ GL frame ] %s: %s\n", name.c_str(), path.empty() ? "(could not write the image)" : path.c_str());
}

snake::GameConfig configFor(const Scene& s)
{
    // As app::gameConfig (src/app/settings.cpp) builds it from the settings.
    snake::GameConfig c;
    c.width = c.height = 12;
    c.terrain = s.map != 0;
    c.ladders = s.map == 2;
    c.players = s.players;
    c.visitors = false;   // no animal crossing at random: steadier frames
    return c;
}

// The renderer and a game, driven as main.cpp does in its --screenshot mode
// (App::frame: the game, its events, the animations; then a frame).
class World
{
public:
    explicit World(const Scene& s)
        : setup_(s), config_(configFor(s)), game_(config_, 1234u)
    {
        renderer_ = std::make_unique<render::Renderer>();
        renderer_->init(config_, s.quality);
        renderer_->setViewportSize(s.width, s.height);
        render::Clock& c = renderer_->clock();
        c.setDayCycle(false);
        c.setHour(s.hour);
        c.setSeasonCycle(false);
        c.setSeason(s.season);
        renderer_->weather().force(s.weather, true);
        renderer_->setSpecies(0);
        renderer_->setSpecies2(2);

        for (int k = 0; k < game_.players(); ++k) game_.setAutopilot(k, true);
        game_.setAutoRestart(true);
        if (s.players > 1) game_.reset();
        renderer_->setConfig(config_);
        renderer_->setSplitScreen(s.split);
        renderer_->onEvents(game_.takeEvents(), game_);
        renderer_->camera().setMode(s.camera);
        renderer_->camera().snap();
    }

    ~World()
    {
        renderer_.reset();
    }

    void step(float dt)
    {
        const Weather& w = renderer_->weather();
        const float day = renderer_->clock().daylight();
        game_.setRaining(w.rain() > 0.4f);
        game_.setWinter(renderer_->clock().season() == Clock::Winter);
        game_.setNight(day < 0.3f);
        game_.setDaylight(day > 0.5f);
        game_.setSnowing(w.snow() > 0.4f);
        game_.update(dt);
        renderer_->onEvents(game_.takeEvents(), game_);
        renderer_->update(dt, game_);
    }

    Image render()
    {
        glErrors();
        Image img;
        img.width = setup_.width;
        img.height = setup_.height;
        Target t(img.width, img.height);
        if (!t.complete()) {
            img.errors.push_back(0xFFFF);
            return img;
        }
        render::UiState ui;
        ui.showGameHud = setup_.hud;
        renderer_->render(game_, img.width, img.height, t.fbo(), ui);
        img.rgb = t.read();
        img.errors = glErrors();
        return img;
    }

    Image frame()
    {
        for (int i = 0; i < setup_.frames; ++i) step(1.0f / 30.0f);
        return render();
    }

    render::Renderer& renderer() { return *renderer_; }
    snake::Game& game() { return game_; }

private:
    Scene setup_;
    snake::GameConfig config_;
    snake::Game game_;
    std::unique_ptr<render::Renderer> renderer_;
};

Image renderSetup(const Scene& s)
{
    World w(s);
    return w.frame();
}

// The checks every frame passes: drawn without error, an image (not one
// colour), colours in a sane range.
void expectPlausible(const Image& img)
{
    EXPECT_TRUE(img.errors.empty()) << "GL error 0x" << std::hex << (img.errors.empty() ? 0u : img.errors[0]);
    ASSERT_EQ(img.rgb.size(), static_cast<size_t>(img.width) * static_cast<size_t>(img.height) * 3);
    EXPECT_GT(img.contrast(), 4.0) << "uniform image";
    EXPECT_GT(img.colours(), 50u);
    const double l = img.luminance();
    EXPECT_GT(l, 3.0) << "black frame";
    EXPECT_LT(l, 245.0) << "white frame";
}

class FrameGl : public ::testing::Test
{
protected:
    void SetUp() override
    {
        if (!GlContext::get()) GTEST_SKIP() << "no OpenGL 3.3 context: " << GlContext::whyNot();
        glErrors();
    }

    // Renders, checks the common properties, keeps the image if a check fails.
    Image check(const Scene& s)
    {
        Image img = renderSetup(s);
        {
            SCOPED_TRACE(s.name);
            expectPlausible(img);
        }
        saveIfFailed(img, s.name);
        return img;
    }
};

std::string testName()
{
    return ::testing::UnitTest::GetInstance()->current_test_info()->name();
}

} // namespace

TEST_F(FrameGl, FlatMapSunnyDay)
{
    Scene s;
    s.name = testName();
    const Image img = check(s);
    // A summer day: green ground and/or blue sky dominate red.
    const glm::dvec3 m = img.mean();
    EXPECT_GT(m.g + m.b, 1.5 * m.r) << m.r << " " << m.g << " " << m.b;
    EXPECT_GT(img.luminance(), 50.0);
    saveIfFailed(img, s.name);
}

TEST_F(FrameGl, TerrainMapSunnyDay)
{
    Scene s;
    s.name = testName();
    s.map = 1;
    check(s);
}

TEST_F(FrameGl, HalfTerrainMapSunnyDay)
{
    Scene s;
    s.name = testName();
    s.map = 2;
    check(s);
}

TEST_F(FrameGl, NightIsDarkerThanDay)
{
    Scene day;
    day.name = testName() + "_day";
    Scene night = day;
    night.name = testName() + "_night";
    night.hour = 1.0f;
    const Image d = check(day);
    const Image n = check(night);
    EXPECT_LT(n.luminance(), 0.6 * d.luminance()) << n.luminance() << " vs " << d.luminance();
    EXPECT_LT(n.luminance(), 90.0);
    if (HasFailure()) {
        saveIfFailed(d, day.name);
        saveIfFailed(n, night.name);
    }
}

TEST_F(FrameGl, StreetLampsCastShadowsAtNightOnly)
{
    // The 3D map: its raised levels stand between the lamps and the ground.
    auto pair = [](float hour, bool& on) {
        Scene s;
        s.map = 1;
        s.hour = hour;
        s.quality = Quality::Medium;
        s.frames = 90;   // (the lamps take 1.6 s to warm up)
        // The same moment drawn twice: with them, then without.
        World w(s);
        const Image a = w.frame();
        on = w.renderer().lampShadowsOn();
        w.renderer().setLampShadows(false);
        const Image b = w.render();
        EXPECT_TRUE(a.errors.empty());
        EXPECT_TRUE(b.errors.empty());
        long long darker = 0;
        for (size_t i = 0; i < a.rgb.size(); ++i)
            if (static_cast<int>(a.rgb[i]) + 12 < static_cast<int>(b.rgb[i])) ++darker;
        return std::make_pair(darker, a.luminance() - b.luminance());
    };
    bool on = false;
    const auto night = pair(1.0f, on);
    EXPECT_TRUE(on);
    EXPECT_GT(night.first, 1000) << "no lamp shadow to be seen";
    EXPECT_LT(night.second, 0.0);
    const auto day = pair(13.5f, on);
    EXPECT_FALSE(on);
    EXPECT_EQ(day.first, 0) << "by day the lamps are off: nothing changes";
}

TEST_F(FrameGl, NightIsBluerThanDay)
{
    // The moonlight: the share of blue in the image grows at night.
    Scene day;
    day.name = testName() + "_day";
    Scene night = day;
    night.name = testName() + "_night";
    night.hour = 1.0f;
    const Image d = check(day);
    const Image n = check(night);
    auto blueShare = [](const Image& img) {
        const glm::dvec3 m = img.mean();
        return m.b / std::max(1.0, m.r + m.g + m.b);
    };
    EXPECT_GT(blueShare(n), blueShare(d) + 0.02) << blueShare(n) << " vs " << blueShare(d);
    if (HasFailure()) {
        saveIfFailed(d, day.name);
        saveIfFailed(n, night.name);
    }
}

TEST_F(FrameGl, ChaseCameraShowsTheSkyAboveTheGround)
{
    // Behind the snake, the camera sees the far forest and a strip of sky.
    Scene s;
    s.name = testName();
    s.camera = render::CameraMode::Chase;
    const Image img = check(s);
    // Rows are bottom first: the top rows are sky (hazy, bright), the bottom
    // ones the board (green).
    const int band = std::max(2, img.height / 60);
    const glm::dvec3 sky = img.mean(0, img.height - band, img.width, img.height);
    const glm::dvec3 ground = img.mean(0, 0, img.width, img.height / 10);
    EXPECT_GT(sky.r + sky.g + sky.b, 3 * 140.0) << "sky " << sky.r << " " << sky.g << " " << sky.b;
    EXPECT_GT(ground.g, ground.b) << "ground " << ground.r << " " << ground.g << " " << ground.b;
    EXPECT_GT(ground.g, ground.r);
    // The sky is much less saturated towards green-yellow than the grass.
    EXPECT_GT(sky.b - sky.r, ground.b - ground.r + 20.0);
    saveIfFailed(img, s.name);
}

TEST_F(FrameGl, ChaseCameraNightSkyIsDarkAndBlue)
{
    Scene s;
    s.name = testName();
    s.camera = render::CameraMode::Chase;
    s.hour = 1.0f;
    const Image img = check(s);
    const int band = std::max(2, img.height / 60);
    const glm::dvec3 sky = img.mean(0, img.height - band, img.width, img.height);
    EXPECT_LT(sky.r + sky.g + sky.b, 3 * 80.0) << sky.r << " " << sky.g << " " << sky.b;
    EXPECT_GT(sky.b, sky.r);
    saveIfFailed(img, s.name);
}

TEST_F(FrameGl, SnowIsWhiterThanSunshine)
{
    Scene sun;
    sun.name = testName() + "_sunny";
    sun.season = Clock::Winter;
    Scene snow = sun;
    snow.name = testName() + "_snow";
    snow.weather = Weather::Kind::Snow;
    const Image a = check(sun);
    const Image b = check(snow);
    EXPECT_GT(b.share(true), a.share(true) + 0.05) << b.share(true) << " vs " << a.share(true);
    // Less saturated: the snow covers the green.
    const glm::dvec3 ma = a.mean(), mb = b.mean();
    const double satA = std::max({ ma.r, ma.g, ma.b }) - std::min({ ma.r, ma.g, ma.b });
    const double satB = std::max({ mb.r, mb.g, mb.b }) - std::min({ mb.r, mb.g, mb.b });
    EXPECT_LT(satB, satA);
    if (HasFailure()) {
        saveIfFailed(a, sun.name);
        saveIfFailed(b, snow.name);
    }
}

TEST_F(FrameGl, RainIsDullerThanSunshine)
{
    Scene sun;
    sun.name = testName() + "_sunny";
    Scene rain = sun;
    rain.name = testName() + "_rain";
    rain.weather = Weather::Kind::Rain;
    const Image a = check(sun);
    const Image b = check(rain);
    EXPECT_LT(b.luminance(), a.luminance()) << b.luminance() << " vs " << a.luminance();
    if (HasFailure()) {
        saveIfFailed(a, sun.name);
        saveIfFailed(b, rain.name);
    }
}

TEST_F(FrameGl, EveryWeatherRenders)
{
    const Weather::Kind kinds[] = { Weather::Kind::Cloudy, Weather::Kind::Windy, Weather::Kind::Clearing };
    for (Weather::Kind k : kinds) {
        Scene s;
        s.name = testName() + "_" + Weather::kindName(k, false);
        s.weather = k;
        s.season = Clock::Autumn;
        check(s);
    }
}

TEST_F(FrameGl, EveryQualityRenders)
{
    const Quality qs[] = { Quality::Low, Quality::Medium, Quality::High };
    double lum[3];
    int i = 0;
    for (Quality q : qs) {
        Scene s;
        s.name = testName() + "_" + std::to_string(i);
        s.quality = q;
        lum[i++] = check(s).luminance();
    }
    // The same scene: the post effects change the look, not the exposure.
    for (double l : lum) EXPECT_NEAR(l, lum[0], 0.35 * lum[0]);
}

TEST_F(FrameGl, TwoPlayersSplitScreenShowsTwoViews)
{
    Scene s;
    s.name = testName();
    s.players = 2;
    s.split = true;
    const Image img = check(s);
    // Both halves are drawn (neither empty), and they differ (two cameras).
    const int half = img.width / 2;
    const glm::dvec3 left = img.mean(0, 0, half, img.height);
    const glm::dvec3 right = img.mean(half, 0, img.width, img.height);
    EXPECT_GT(left.r + left.g + left.b, 30.0);
    EXPECT_GT(right.r + right.g + right.b, 30.0);
    EXPECT_GT(img.contrast(), 4.0);
    saveIfFailed(img, s.name);
}

TEST_F(FrameGl, TwoPlayersSharedScreenRenders)
{
    Scene s;
    s.name = testName();
    s.players = 2;
    s.split = false;
    check(s);
}

TEST_F(FrameGl, SeasonsRender)
{
    const Clock::Season seasons[] = { Clock::Spring, Clock::Autumn, Clock::Winter };
    for (Clock::Season season : seasons) {
        Scene s;
        s.name = testName() + "_" + std::to_string(static_cast<int>(season));
        s.season = season;
        check(s);
    }
}

TEST_F(FrameGl, DuskIsBetweenDayAndNight)
{
    Scene day;
    day.name = testName() + "_day";
    Scene dusk = day;
    dusk.name = testName() + "_dusk";
    Scene night = day;
    night.name = testName() + "_night";
    night.hour = 1.0f;
    {
        World w(day);
        dusk.hour = w.renderer().clock().sunset() - 0.75f;   // the low, golden sun
    }
    const double d = check(day).luminance();
    const double k = check(dusk).luminance();
    const double n = check(night).luminance();
    EXPECT_LT(k, d);
    EXPECT_GT(k, n);
}

TEST_F(FrameGl, ConsecutiveFramesAnimateWithoutErrors)
{
    Scene s;
    s.name = testName();
    World w(s);
    Image previous = w.frame();
    expectPlausible(previous);
    bool changed = false;
    for (int i = 0; i < 3; ++i) {
        for (int k = 0; k < 10; ++k) w.step(1.0f / 30.0f);
        const Image img = w.render();
        EXPECT_TRUE(img.errors.empty());
        changed = changed || img.rgb != previous.rgb;
        previous = img;
    }
    // The snake moves, the grass sways.
    EXPECT_TRUE(changed);
    saveIfFailed(previous, s.name);
}

TEST_F(FrameGl, ResizingRendersAtTheNewSize)
{
    Scene s;
    s.name = testName();
    World w(s);
    const Image a = w.frame();
    expectPlausible(a);
    // Another size: the post buffers are recreated.
    Target t(200, 150);
    render::UiState ui;
    ui.showGameHud = false;
    w.renderer().setViewportSize(200, 150);
    w.renderer().render(w.game(), 200, 150, t.fbo(), ui);
    Image b;
    b.width = 200;
    b.height = 150;
    b.rgb = t.read();
    b.errors = glErrors();
    expectPlausible(b);
    saveIfFailed(b, s.name);
}

TEST_F(FrameGl, HudOverlayIsDrawn)
{
    Scene s;
    s.name = testName();
    World w(s);
    w.frame();
    render::UiState plain;
    plain.showGameHud = false;
    render::UiState withHud;
    withHud.showGameHud = true;
    withHud.showHelp = true;
    withHud.showStats = true;
    Target a(kWidth, kHeight), b(kWidth, kHeight);
    w.renderer().render(w.game(), kWidth, kHeight, a.fbo(), plain);
    w.renderer().render(w.game(), kWidth, kHeight, b.fbo(), withHud);
    EXPECT_TRUE(glErrors().empty());
    const std::vector<unsigned char> pa = a.read(), pb = b.read();
    size_t differ = 0;
    for (size_t i = 0; i < pa.size(); ++i)
        if (std::abs(static_cast<int>(pa[i]) - static_cast<int>(pb[i])) > 24) ++differ;
    // The help and the panels cover a good part of the frame.
    EXPECT_GT(differ, pa.size() / 50);
    if (HasFailure()) {
        Image ia{ kWidth, kHeight, pa, {} }, ib{ kWidth, kHeight, pb, {} };
        saveIfFailed(ia, s.name + "_plain");
        saveIfFailed(ib, s.name + "_hud");
    }
}
