// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#pragma once

#include <string>

#include "game/game.h"

namespace app {

// Everything the player can change, saved between runs in a small text file
// (Windows: %APPDATA%\Snake\settings.ini, Linux: ~/.config/snake/settings.ini).
struct Settings
{
    // Game rules.
    int boardSize = 18;        // 12, 18 or 24
    int speed = 1;             // 0 slow, 1 normal, 2 fast
    int map = 2;               // 0 flat, 1 3D (walls to climb anywhere), 2 half 3D (ladders)
    bool wrap = false;         // connected edges (flat map only)
    int obstacles = 0;         // 0 none, 1 few, 2 many
    bool bonuses = true;       // golden apples and mice
    bool animals = true;       // rabbits, deer and bears crossing the board
    bool p1Computer = false;   // two players games: who steers each snake
    bool p2Computer = true;
    int matchRounds = 1;       // two players: a single round, best of 3 or best of 5
    bool splitScreen = false;  // two players: one half of the window each
    bool weather = true;       // the weather changes (otherwise: always sunny)
    bool dayNight = true;      // the day goes by (otherwise: always early afternoon)
    bool seasons = true;       // the seasons go by (otherwise: always summer)
    int species = 0;           // the snake: see render::Renderer::setSpecies
    bool goldenUnlocked = false;  // the golden snake, earned by filling a whole board
    bool deathReplay = true;   // slow motion replay of a crash

    // Sound.
    bool sound = true;
    int volume = 80;           // sound effects, percent
    int musicVolume = 50;      // percent

    // Display.
    int quality = 2;           // 0 low, 1 medium, 2 high
    // Temporal anti-aliasing: 0 off, 1 on, 2 with the quality (on for Medium
    // and High). Off by default: it smooths the grass a little but softens
    // what moves (the snake), see the notes of the change.
    int taa = 0;
    bool vsync = true;
    int frameCap = 0;          // frames per second, 0 = no limit
    bool performance = true;   // Linux: hold the performance power profile while playing
    bool fullscreen = false;
    int windowX = -1;          // -1: let the system choose
    int windowY = -1;
    int windowW = 1280;
    int windowH = 720;
    int camera = 1;            // render::CameraMode
    bool showPath = false;
};

// Every setting, for code that goes through them all.
#define SNAKE_SETTINGS_FIELDS(X) \
    X(boardSize) X(speed) X(map) X(wrap) X(obstacles) X(bonuses) X(animals) X(p1Computer) \
    X(p2Computer) X(matchRounds) X(splitScreen) X(weather) X(dayNight) X(seasons) X(species) \
    X(goldenUnlocked) X(deathReplay) X(sound) X(volume) X(musicVolume) X(quality) X(vsync) \
    X(taa) X(frameCap) X(performance) X(fullscreen) X(windowX) X(windowY) X(windowW) X(windowH) \
    X(camera) X(showPath)

// What to save at the end of a run started with command line options: the
// values changed during the run, and the file's own values for the rest (a
// value given on the command line is for that run only).
//   file: as read from the file; atStart: after the command line; now: now.
Settings mergeForSaving(const Settings& file, const Settings& atStart, const Settings& now);

std::string settingsPath();
bool loadSettings(Settings& s);
bool saveSettings(const Settings& s);

// The game rules described by the settings.
snake::GameConfig gameConfig(const Settings& s);

// Whether the temporal anti-aliasing is used, with these settings.
bool taaOn(const Settings& s);

} // namespace app
