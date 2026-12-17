// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// The application: the title screen, the menus, the showcase.

#include "app/app.h"

namespace app {

void App::showTitle()
{
    renderer->setSplitScreen(false);
    screen = Screen::Title;
    ui.showHelp = false;
    newGame(false);
    renderer->camera().setMode(render::CameraMode::Classic);
    menu = app::Menu();
    menu.title = "SNAKE";
    menu.bigTitle = true;
    menu.subtitle = "2010 - 2026";
    menu.items = {
        { "Play", [this] { startPlaying(true); }, nullptr, nullptr },
        { "2 players", [this] { startDuel(); }, nullptr, nullptr },
        { "Watch the auto-pilot", [this] { startPlaying(false); }, nullptr, nullptr },
        { "Auto-pilot showcase", [this] { startShowcase(); }, nullptr, nullptr },
        { "Options", [this] { showOptions(Screen::Title); }, nullptr, nullptr },
        { "Quit", [this] { if (window) glfwSetWindowShouldClose(window, GLFW_TRUE); }, nullptr, nullptr },
    };
    menu.note = "Arrows and Enter, the mouse or a gamepad.  In the game: F1 for the keys.";
    setOverlay(true);
    ui.showGameHud = false;
}

void App::startShowcase()
{
    renderer->setSplitScreen(false);
    snake::GameConfig c;
    c.width = c.height = 30;
    c.baseSpeed = 8.0f;
    c.maxSpeedFactor = 1.8f;
    c.bonuses = false;
    c.terrain = settings.map != 0;
    c.ladders = settings.map == 2;
    newGameWith(c, false);
    showcase = true;
    stats = ShowcaseStats();
    renderer->camera().setMode(render::CameraMode::Classic);
    renderer->camera().snap();
    screen = Screen::Showcase;
    ui.showGameHud = true;
    ui.overlay = [this](render::Hud& h, float w, float hgt, float s) { drawShowcase(h, w, hgt, s); };
}

void App::drawShowcase(render::Hud& hud, float W, float H, float s)
{
    const float w = 250.0f * s;
    const float h = 118.0f * s;
    const float x = W - w - 8.0f * s;
    const float y = H - h - 8.0f * s;
    hud.panel(x, y, w, h, 0.45f);
    const glm::vec4 gold(1.0f, 0.86f, 0.4f, 1.0f);
    const glm::vec4 soft(0.85f, 0.9f, 0.85f, 0.9f);
    char buf[160];
    hud.text(x + 6.0f * s, y + 5.0f * s, "AUTO-PILOT SHOWCASE  30 x 30", s, gold);
    const float avg = stats.games ? static_cast<float>(stats.totalLength) / static_cast<float>(stats.games) : 0.0f;
    std::snprintf(buf, sizeof(buf), "games %d   best %d   average %.0f", stats.games, stats.best, avg);
    hud.text(x + 6.0f * s, y + 17.0f * s, buf, s, soft);
    long long total = 0;
    for (long long d : stats.decisions) total += d;
    const auto pct = [&](int k) { return total ? 100.0 * static_cast<double>(stats.decisions[k]) / static_cast<double>(total) : 0.0; };
    std::snprintf(buf, sizeof(buf), "moves: food %.0f%%  stall %.0f%%  survive %.0f%%", pct(0), pct(1), pct(2) + pct(3));
    hud.text(x + 6.0f * s, y + 29.0f * s, buf, s, soft);

    // Length over time, for the current game.
    const float cx = x + 6.0f * s;
    const float cy = y + 42.0f * s;
    const float cw = w - 12.0f * s;
    const float ch = h - 48.0f * s;
    hud.rect(cx, cy, cw, ch, glm::vec4(0.0f, 0.0f, 0.0f, 0.35f));
    const float cells = static_cast<float>(game->board().nodeCount());
    const size_t n = stats.lengths.size();
    if (n > 0) {
        const float bw = cw / static_cast<float>(std::max<size_t>(n, 60));
        for (size_t i = 0; i < n; ++i) {
            const float v = stats.lengths[i] / cells;
            const float bh = ch * v;
            hud.rect(cx + bw * static_cast<float>(i), cy + ch - bh, std::max(bw, 1.0f), bh,
                     glm::vec4(0.35f + 0.6f * v, 0.9f - 0.3f * v, 0.35f, 0.9f));
        }
    }
    if (stats.best > 0) {
        const float by = cy + ch - ch * static_cast<float>(stats.best) / cells;
        hud.rect(cx, by, cw, 1.0f * s, glm::vec4(1.0f, 0.86f, 0.4f, 0.8f));
    }
    std::snprintf(buf, sizeof(buf), "length %d / %d", game->length(), static_cast<int>(cells));
    hud.text(cx + 4.0f * s, cy + 3.0f * s, buf, s, soft);
}

void App::showPause()
{
    screen = Screen::Paused;
    game->setPaused(true);
    menu = app::Menu();
    menu.title = "PAUSED";
    char buf[64];
    std::snprintf(buf, sizeof(buf), "Score %d   -   Length %d", game->score(), game->length());
    menu.lines = { buf };
    menu.items = {
        { "Resume", [this] { resume(); }, nullptr, nullptr },
        { "Restart", [this] { if (showcase) startShowcase(); else startPlaying(!game->autopilot()); }, nullptr, nullptr },
        { "Options", [this] { showOptions(Screen::Paused); }, nullptr, nullptr },
        { "Main menu", [this] { showTitle(); }, nullptr, nullptr },
        { "Quit", [this] { if (window) glfwSetWindowShouldClose(window, GLFW_TRUE); }, nullptr, nullptr },
    };
    if (rulesPending) menu.note = "The new rules apply from the next game.";
    setOverlay(true);
    ui.showGameHud = true;
}

void App::resume()
{
    game->setPaused(false);
    if (showcase) {
        screen = Screen::Showcase;
        ui.overlay = [this](render::Hud& h, float w, float hgt, float s) { drawShowcase(h, w, hgt, s); };
    } else {
        screen = Screen::Playing;
        setOverlay(false);
    }
}

void App::showGameOver()
{
    screen = Screen::GameOver;
    rememberBest();
    menu = app::Menu();
    const bool won = game->state() == snake::GameState::Won;
    if (game->players() > 1) {
        // Two players: the one who did not crash wins (the round, or the match).
        const int loser = game->loser();
        const bool match = settings.matchRounds > 1;
        const int winner = match ? (matchWins[0] > matchWins[1] ? 0 : 1) : 1 - loser;
        menu.title = !match && loser < 0 ? "BOARD COMPLETE!"
                   : std::string("PLAYER ") + std::to_string(winner + 1) + (match ? " WINS THE MATCH!" : " WINS!");
        char a[96];
        char b[96];
        std::snprintf(a, sizeof(a), "Player 1: %d points   -   Player 2: %d points", game->score(0), game->score(1));
        std::snprintf(b, sizeof(b), "Rounds won: %d - %d", matchWins[0], matchWins[1]);
        menu.lines = { a };
        if (match) menu.lines.push_back(b);
        menu.items = {
            { "Play again", [this] { startDuel(); }, nullptr, nullptr },
            { "Main menu", [this] { showTitle(); }, nullptr, nullptr },
        };
        setOverlay(true);
        ui.showGameHud = false;
        return;
    }
    menu.title = won ? "BOARD COMPLETE!" : "GAME OVER";
    if (game->score() > bestBefore && bestBefore > 0) menu.subtitle = "NEW BEST!";
    else if (game->score() > bestBefore) menu.subtitle = "first game with these rules";
    char a[64];
    char b[64];
    std::snprintf(a, sizeof(a), "Score %d", game->score());
    std::snprintf(b, sizeof(b), "Best %d   -   Length %d", game->best(), game->length());
    menu.lines = { a, b };
    menu.items = {
        { "Play again", [this] { startPlaying(true); }, nullptr, nullptr },
        { "Watch the auto-pilot", [this] { startPlaying(false); }, nullptr, nullptr },
        { "Main menu", [this] { showTitle(); }, nullptr, nullptr },
    };
    setOverlay(true);
    // The story of the game, beside the menu.
    ui.overlay = [this](render::Hud& h, float w, float hgt, float s) {
        menu.draw(h, w, hgt, s, time);
        drawDiary(h, w, hgt, s);
    };
    ui.showGameHud = false;
}

void App::markRules()
{
    rulesPending = true;
    if (optionsReturn == Screen::Paused) menu.note = "The new rules apply from the next game.";
}

void App::showOptions(Screen back)
{
    optionsReturn = back;
    screen = Screen::Options;
    menu = app::Menu();
    menu.title = "OPTIONS";
    auto cycle = [](int v, int d, int n) { return ((v + d) % n + n) % n; };
    menu.items = {
        { "Board size", nullptr,
          [this] { return std::to_string(settings.boardSize) + " x " + std::to_string(settings.boardSize); },
          [this, cycle](int d) {
              const int sizes[3] = { 12, 18, 24 };
              int i = settings.boardSize == 12 ? 0 : (settings.boardSize == 24 ? 2 : 1);
              settings.boardSize = sizes[cycle(i, d, 3)];
              markRules();
          } },
        { "Speed", nullptr,
          [this] { const char* n[3] = { "Slow", "Normal", "Fast" }; return std::string(n[settings.speed]); },
          [this, cycle](int d) { settings.speed = cycle(settings.speed, d, 3); markRules(); } },
        { "Map", nullptr,
          [this] { const char* n[3] = { "Flat", "3D", "Half 3D (ladders)" }; return std::string(n[settings.map]); },
          [this, cycle](int d) {
              settings.map = cycle(settings.map, d, 3);
              if (settings.map != 0) settings.wrap = false;
              markRules();
          } },
        { "Walls", nullptr,
          [this] { return std::string(settings.wrap && settings.map == 0 ? "Wrap-around" : "Solid"); },
          [this](int) {
              // Wrap-around only exists on the flat map.
              settings.wrap = !(settings.wrap && settings.map == 0);
              if (settings.wrap) settings.map = 0;
              markRules();
          } },
        { "Rocks on the board", nullptr,
          [this] { const char* n[3] = { "None", "A few", "Many" }; return std::string(n[settings.obstacles]); },
          [this, cycle](int d) { settings.obstacles = cycle(settings.obstacles, d, 3); markRules(); } },
        { "Golden apples and mice", nullptr, [this] { return std::string(kOnOff[settings.bonuses ? 1 : 0]); },
          [this](int) { settings.bonuses = !settings.bonuses; markRules(); } },
        { "Player 1 (2 players)", nullptr, [this] { return std::string(settings.p1Computer ? "Computer" : "Human (arrows)"); },
          [this](int) { settings.p1Computer = !settings.p1Computer; } },
        { "Player 2 (2 players)", nullptr, [this] { return std::string(settings.p2Computer ? "Computer" : "Human (W A S D)"); },
          [this](int) { settings.p2Computer = !settings.p2Computer; } },
        { "Match (2 players)", nullptr,
          [this] { return std::string(settings.matchRounds == 1 ? "Single round" : (settings.matchRounds == 3 ? "Best of 3" : "Best of 5")); },
          [this](int d) {
              const int r[3] = { 1, 3, 5 };
              int i = settings.matchRounds == 1 ? 0 : (settings.matchRounds == 3 ? 1 : 2);
              i = ((i + d) % 3 + 3) % 3;
              settings.matchRounds = r[i];
          } },
        { "Split screen (2 players)", nullptr, [this] { return std::string(kOnOff[settings.splitScreen ? 1 : 0]); },
          [this](int) {
              settings.splitScreen = !settings.splitScreen;
              if (players > 1) renderer->setSplitScreen(settings.splitScreen);
          } },
        { "Forest animals", nullptr, [this] { return std::string(kOnOff[settings.animals ? 1 : 0]); },
          [this](int) { settings.animals = !settings.animals; markRules(); } },
        { "Snake", nullptr,
          [this] {
              const char* n[6] = { "Grass snake", "Green tree python", "Coral snake", "Albino", "Viper", "Golden" };
              return std::string(n[settings.species]);
          },
          [this](int d) {
              const int count = settings.goldenUnlocked ? 6 : 5;
              settings.species = ((settings.species + d) % count + count) % count;
              applyWorld();
          } },
        { "Weather", nullptr, [this] { return std::string(settings.weather ? "Changing" : "Always sunny"); },
          [this](int) { settings.weather = !settings.weather; applyWeather(); } },
        { "Day and night", nullptr, [this] { return std::string(settings.dayNight ? "Cycle" : "Always day"); },
          [this](int) { settings.dayNight = !settings.dayNight; applyWorld(); } },
        { "Seasons", nullptr, [this] { return std::string(settings.seasons ? "Changing" : "Always summer"); },
          [this](int) { settings.seasons = !settings.seasons; applyWorld(); } },
        { "Death replay", nullptr, [this] { return std::string(kOnOff[settings.deathReplay ? 1 : 0]); },
          [this](int) { settings.deathReplay = !settings.deathReplay; } },
        { "Sound", nullptr, [this] { return std::string(kOnOff[settings.sound ? 1 : 0]); },
          [this](int) { settings.sound = !settings.sound; applySound(); } },
        { "Effects volume", nullptr, [this] { return std::to_string(settings.volume) + "%"; },
          [this](int d) { settings.volume = std::clamp(settings.volume + 10 * d, 0, 100); applySound(); } },
        { "Music volume", nullptr, [this] { return std::to_string(settings.musicVolume) + "%"; },
          [this](int d) { settings.musicVolume = std::clamp(settings.musicVolume + 10 * d, 0, 100); applySound(); } },
        { "Graphics", nullptr,
          [this] { const char* n[3] = { "Low", "Medium", "High" }; return std::string(n[settings.quality]); },
          [this, cycle](int d) { settings.quality = cycle(settings.quality, d, 3); applyDisplay(); } },
        { "Anti-aliasing (TAA)", nullptr,
          [this] {
              const char* n[3] = { "Off", "On", "" };
              if (settings.taa != 2) return std::string(n[settings.taa]);
              return std::string(taaOn(settings) ? "Auto (on)" : "Auto (off)");
          },
          [this, cycle](int d) { settings.taa = cycle(settings.taa, d, 3); applyDisplay(); } },
        { "V-sync", nullptr, [this] { return std::string(kOnOff[settings.vsync ? 1 : 0]); },
          [this](int) { settings.vsync = !settings.vsync; applyDisplay(); } },
        { "Frame limit", nullptr,
          [this] { return settings.frameCap == 0 ? std::string("None") : std::to_string(settings.frameCap) + " fps"; },
          [this, cycle](int d) {
              const int caps[5] = { 0, 30, 60, 120, 144 };
              int i = 0;
              for (int k = 0; k < 5; ++k)
                  if (caps[k] == settings.frameCap) i = k;
              settings.frameCap = caps[cycle(i, d, 5)];
          } },
        { "Full screen", nullptr, [this] { return std::string(kOnOff[fullscreen ? 1 : 0]); },
          [this](int) { toggleFullscreen(); } },
        { "Back", [this] { leaveOptions(); }, nullptr, nullptr },
    };
    // Linux laptops: keep the graphics clock up while playing.
    if (PerformanceHold::supported()) {
        menu.items.insert(menu.items.end() - 2,
                          { "Power", nullptr, [this] { return std::string(settings.performance ? "Performance" : "System"); },
                            [this](int) { settings.performance = !settings.performance; applyDisplay(); } });
    }
    if (rulesPending && back == Screen::Paused) menu.note = "The new rules apply from the next game.";
    else menu.note = "Left / right to change.  Settings are saved.";
    setOverlay(true);
    ui.showGameHud = false;
}

void App::leaveOptions()
{
    save();
    if (optionsReturn == Screen::Paused) {
        showPause();
    } else {
        const bool rebuild = rulesPending;
        if (rebuild) {
            showTitle();
        } else {
            screen = Screen::Title;
            showTitleMenuOnly();
        }
    }
}

void App::showTitleMenuOnly()
{
    menu = app::Menu();
    menu.title = "SNAKE";
    menu.bigTitle = true;
    menu.subtitle = "2010 - 2026";
    menu.items = {
        { "Play", [this] { startPlaying(true); }, nullptr, nullptr },
        { "Watch the auto-pilot", [this] { startPlaying(false); }, nullptr, nullptr },
        { "Auto-pilot showcase", [this] { startShowcase(); }, nullptr, nullptr },
        { "Options", [this] { showOptions(Screen::Title); }, nullptr, nullptr },
        { "Quit", [this] { if (window) glfwSetWindowShouldClose(window, GLFW_TRUE); }, nullptr, nullptr },
    };
    menu.selected = 3;
    menu.note = "Arrows and Enter, the mouse or a gamepad.  In the game: F1 for the keys.";
    setOverlay(true);
    ui.showGameHud = false;
}

void App::back()
{
    switch (screen) {
    case Screen::Title:
        if (window) glfwSetWindowShouldClose(window, GLFW_TRUE);
        break;
    case Screen::Paused: resume(); break;
    case Screen::Options: leaveOptions(); break;
    case Screen::GameOver: showTitle(); break;
    case Screen::Playing:
    case Screen::Showcase: showPause(); break;
    case Screen::Replay: endReplay(); break;
    }
}

void App::updateShowcase(float dt, const snake::GameEvents& e)
{
    if (e.died || e.won) {
        ++stats.games;
        stats.totalLength += game->length();
        stats.best = std::max(stats.best, game->length());
    }
    if (e.reset) stats.lengths.clear();
    // What the auto-pilot decided, once per move.
    const long long step = static_cast<long long>(game->distanceTravelled());
    if (step != stats.lastStep && game->state() == snake::GameState::Playing) {
        stats.lastStep = step;
        ++stats.decisions[static_cast<int>(game->plannedKind())];
    }
    stats.sampleTimer -= dt;
    if (stats.sampleTimer <= 0.0f && game->state() == snake::GameState::Playing) {
        stats.sampleTimer = 0.5f;
        stats.lengths.push_back(static_cast<float>(game->length()));
        // Keep the chart readable: halve the samples when it is full.
        if (stats.lengths.size() > 220) {
            std::vector<float> half;
            for (size_t i = 0; i < stats.lengths.size(); i += 2) half.push_back(stats.lengths[i]);
            stats.lengths.swap(half);
        }
    }
}

} // namespace app
