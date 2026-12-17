// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#pragma once

#include <cstdint>
#include <string>

#include "app/settings.h"

namespace app {

// What the command line asks for. Every field left at its "not given" value
// (-1, empty) keeps what the settings say. The values given apply to this
// run only: the settings file keeps its own (see mergeForSaving).
struct Options
{
    // How the game starts: "", title, auto, manual, duel or showcase.
    // Without --mode, any game option (map, board, rules, players, world...)
    // starts a game right away, with the auto-pilot.
    std::string mode;
    bool manual = false;         // = --mode manual
    bool play = false;           // = --mode auto
    bool showcase = false;       // = --mode showcase

    // Game rules.
    int board = 0;               // 12, 18 or 24 (0: not given)
    int speed = -1;              // 0 slow, 1 normal, 2 fast
    int map = -1;                // 0 flat, 1 3D, 2 half 3D
    int wrap = -1;
    int obstacles = -1;          // rocks: 0 none, 1 few, 2 many
    int bonuses = -1;            // golden apples and mice
    int animals = -1;            // forest animals
    int players = 0;             // 1 or 2 (0: not given)
    int p1 = -1;                 // two players: 0 person, 1 computer
    int p2 = -1;
    int match = 0;               // two players: rounds of the match (1, 3, 5)
    int split = -1;              // two players: split screen
    int species = -1;            // the snake, 0 .. 5
    int replay = -1;             // slow motion replay of a crash
    uint32_t seed = 0;

    // The world.
    std::string weather;         // changing, or a kind that stays: sunny, cloudy...
    float hour = -1.0f;          // time of day (and it stays)
    int dayNight = -1;           // the day goes by
    int season = -1;             // 0 spring .. 3 winter (and it stays)
    int seasons = -1;            // the seasons go by
    int animal = -1;             // send an animal from the forest at once
    std::string critter;         // "mouse", "frog", "hedgehog", "windfall" or "fish": one comes out at once
    std::string life;            // "starlings", "geese", "bats" or "chorus": that sky or night life at once
    bool eagle = false;          // and the eagle comes for it
    bool crow = false;           // a crow comes for the apple at once
    bool wildSnake = false;      // the wild snake comes out at once
    bool flood = false;          // the ground level of the 3D map is flooded
    bool fog = false;            // fog banks roll over the board at once
    bool frost = false;          // the frost crystals have grown (a cold clear night)
    bool spindrift = false;      // winter, snow on the walls, and a gust blowing it off
    std::string world;           // a world memory file to show (not saved)

    // Display.
    int camera = -1;             // 0 classic, 1 chase, 2 top, 3 head, 4 animal
    int watch = -1;              // a close look at the scenery: 0 cottage, 1 pond, 2 vane, 3 town, 4 cows, 5 sheep, 6 horses
    int rotate = -1;             // the classic camera circles the board
    float zoom = 0.0f;           // mouse wheel steps
    int quality = -1;            // 0 low, 1 medium, 2 high
    int taa = -1;                // temporal anti-aliasing: 0 off, 1 on
    int width = 0;               // 0: from the settings
    int height = 0;
    bool fullscreen = false;
    bool windowed = false;
    int vsync = -1;
    int fps = -1;                // frame limit, 0: none
    int power = -1;              // Linux: the performance power profile
    bool showPath = false;
    bool showHelp = false;

    // Sound.
    int sound = -1;
    int volume = -1;             // effects, percent
    int music = -1;              // percent

    // Tools.
    std::string screenshot;      // offscreen render to a PNG file, then exit
    float after = 6.0f;          // simulated seconds before the screenshot
    std::string screen;          // screenshot of a menu: title, pause, options, gameover
    int bench = 0;               // with --screenshot: time that many frames first
    bool profile = false;        // with --bench: GPU time of each rendering pass
    std::string dumpSounds;      // write the sound effects as WAV files there, then exit
    // Video recording: nothing on the screen nor in the speakers.
    std::string record;          // the video file (.mp4)
    float duration = 1800.0f;    // seconds of game; then it ends at the next crash
    std::string encoder = "x264";
    int crf = 18;
    std::string preset = "medium";
    bool noSettings = false;     // neither read nor write the settings file
};

// How the game starts.
enum class StartMode { Title, Auto, Manual, Duel, Showcase };
StartMode startMode(const Options& o);

// Puts the values given on the command line into the settings.
void applyOptions(const Options& o, Settings& s);

// Shows the message (in a box on Windows) and exits.
void fatal(const std::string& message);
void usage();
Options parse(int argc, char** argv);

} // namespace app
