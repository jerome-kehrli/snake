// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#pragma once

// The application: screens, menus, input, and the game loop. Split in
// app.cpp (games and the frame), app_menus.cpp and app_input.cpp.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <random>
#include <exception>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <GLFW/glfw3.h>

#include "app/image_writer.h"
#include "app/menu.h"
#include "app/power.h"
#include "game/memory.h"
#include "app/settings.h"
#include "audio/audio.h"
#include "game/game.h"
#include "render/gl.h"
#include "render/hud.h"
#include "render/renderer.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#ifndef SNAKE_VERSION
#define SNAKE_VERSION "dev"
#endif

namespace app {

enum class Screen { Title, Playing, Paused, GameOver, Options, Replay, Showcase };

const char* const kOnOff[2] = { "Off", "On" };

struct App
{
    GLFWwindow* window = nullptr;
    app::Settings settings;
    app::Settings fileSettings;           // as read from the file
    app::Settings startSettings;          // after the command line
    bool persist = true;                  // save the settings
    bool offscreen = false;
    uint32_t seed = 0;
    std::unique_ptr<snake::Game> game;
    PerformanceHold power;      // smooth frame rate on laptops (Linux)
    // What the games leave behind (worn paths, flowers, moss, the orchard).
    snake::WorldMemory memory;
    std::string memoryPath;     // empty: not saved
    void saveMemory();
    // The story of a game, told on the game over screen.
    struct Diary
    {
        bool on = false;
        float time = 0.0f;
        int maxLength = 0;
        int apples = 0, golden = 0, prey = 0;   // prey: mice, frogs, rabbits
        int nearMisses = 0;
        float nearCooldown = 0.0f;
        std::vector<std::string> animals;
        std::vector<std::string> weathers;
        std::vector<int> visits;
        std::vector<int> levels;
        int w = 0, h = 0;
        snake::Cell lastHead{ -1, -1, -1 };
        std::string ending;
    } diary;
    void startDiary();
    void trackDiary(const snake::GameEvents& e, float dt);
    void drawDiary(render::Hud& h, float width, float height, float scale) const;
    void startFlyover();
    render::Renderer* renderer = nullptr;
    audio::Audio* audio = nullptr;
    render::UiState ui;

    Screen screen = Screen::Title;
    Screen optionsReturn = Screen::Title;
    bool rulesPending = false;
    app::Menu menu;
    float time = 0.0f;
    std::map<std::string, int> bests;     // best score of each set of rules
    int bestBefore = 0;                   // best score when the game started
    render::CameraMode playCamera = render::CameraMode::Classic;

    // Death replay: the last moments of the game, kept frame by frame.
    std::deque<std::pair<snake::Game, float>> history;
    std::vector<std::pair<snake::Game, float>> replayFrames;
    size_t replayIndex = 0;
    float replayTime = 0.0f;
    float replayTotal = 0.0f;
    bool replayed = false;

    // Auto-pilot showcase.
    bool showcase = false;
    int players = 1;           // in the current game
    int matchWins[2] = { 0, 0 };   // two players: rounds won in the match
    int round = 1;
    bool pendingEagle = false; // screenshots: the eagle comes once the mouse is out
    float hailSound = 0.0f;    // seconds before the hail drumming is played again
    struct ShowcaseStats
    {
        int games = 0;
        int best = 0;
        long long totalLength = 0;
        int lastLength = 0;
        std::vector<float> lengths;     // the current game, sampled
        float sampleTimer = 0.0f;
        long long lastStep = -1;
        long long decisions[4] = { 0, 0, 0, 0 };   // food, follow the tail, survive, desperate
    } stats;

    bool fullscreen = false;
    int windowedX = 100, windowedY = 100, windowedW = 1280, windowedH = 720;

    // Gamepad state, for the edges.
    unsigned char padButtons[GLFW_GAMEPAD_BUTTON_LAST + 1] = {};
    std::mt19937 boardRng{ 2468u };
    int padDir = -1;

    // --- helpers -------------------------------------------------------------

    void sfx(audio::Sound s);

    std::string rulesKey() const;

    void rememberBest();

    void newGame(bool manual);

    // Two players: is a person steering one of the snakes?
    bool humanPlaying() const;

    void startDuel();
    // Two players: a round is over; the next one, or the end of the match.
    void endRound();
    void updateMatchUi();

    void newGameWith(const snake::GameConfig& config, bool manual);

    void applyDisplay();

    void applyWeather();

    void applySound();

    void applyWorld();

    void save();

    // --- screens ---------------------------------------------------------------

    void setOverlay(bool on);

    void showTitle();

    // The auto-pilot on a big board, fast, with live statistics.
    void startShowcase();

    void drawShowcase(render::Hud& hud, float W, float H, float s);

    void startPlaying(bool manual);

    void showPause();

    void resume();

    void showGameOver();

    void markRules();

    void showOptions(Screen back);

    void leaveOptions();

    // Back to the title menu without restarting the demo game.
    void showTitleMenuOnly();

    void back();

    bool inMenu() const { return screen != Screen::Playing && screen != Screen::Showcase && screen != Screen::Replay; }
    bool inGame() const { return screen == Screen::Playing || screen == Screen::Showcase; }

    // The game shown on screen: the live one, or a frame of the replay.
    const snake::Game& displayGame() const;

    void startReplay();

    void endReplay();

    // --- window ----------------------------------------------------------------

    void toggleFullscreen();

    void rememberWindow();

    // --- input -----------------------------------------------------------------

    void steer(snake::Dir d, int player = 0);

    void menuMove(int d);
    void menuChange(int d);
    void menuActivate();

    void direction(snake::Dir d);

    void toggleSound();

    void onKey(int key, int mods);

    // Mouse position in framebuffer pixels (they differ from window
    // coordinates on high density screens).
    glm::vec2 cursor() const;

    void onMouseMove();

    void onMouseButton(int button);

    void pollGamepad();

    // --- frame -------------------------------------------------------------------

    void playEvents(const snake::GameEvents& e);

    void frame(float dt);

    void updateShowcase(float dt, const snake::GameEvents& e);
};

} // namespace app
