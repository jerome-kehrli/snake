// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// The command line.

#include "app/options.h"
#include "app/settings.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <string>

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

void fatal(const std::string& message)
{
    std::fprintf(stderr, "Snake: %s\n", message.c_str());
#if defined(_WIN32)
    MessageBoxA(nullptr, message.c_str(), "Snake", MB_OK | MB_ICONERROR);
#endif
    std::exit(1);
}


void usage()
{
    std::printf(
        "Snake %s\n\n"
        "Usage: snake [options]\n\n"
        "Any game option starts a game at once (watching the auto-pilot, unless\n"
        "--mode says otherwise). The values apply to this run only: the saved\n"
        "settings are not changed.\n\n"
        "How it starts:\n"
        "  --mode NAME         title, auto (watch the auto-pilot), manual (play),\n"
        "                      duel (two players) or showcase (the auto-pilot showcase)\n"
        "  --play, --manual, --showcase   the same as --mode auto, manual, showcase\n\n"
        "Game:\n"
        "  --map NAME          flat, 3d or half3d   (also --flat, --map3d, --half3d)\n"
        "  --board N           board size: 12, 18 or 24\n"
        "  --speed NAME        slow, normal or fast\n"
        "  --wrap, --no-wrap   connected edges or solid walls (flat map only)\n"
        "  --rocks N           rocks on the board: 0 none, 1 few, 2 many\n"
        "  --bonus on|off      golden apples and mice   (also --no-bonus)\n"
        "  --animals on|off    animals from the forest\n"
        "  --players N         1 or 2\n"
        "  --p1 WHO, --p2 WHO  two players: human or computer\n"
        "  --match N           two players: 1 round, best of 3 or best of 5\n"
        "  --split, --no-split two players: split screen or not\n"
        "  --species NAME      grass, python, coral, albino, viper or golden (or 0 to 5)\n"
        "  --replay on|off     slow motion replay of a crash\n"
        "  --seed N            random seed\n\n"
        "World:\n"
        "  --weather NAME      changing, or one that stays: sunny, cloudy, windy, rain,\n"
        "                      storm, hail, snow or clearing\n"
        "  --day-night on|off  the day goes by   (--hour H: that time, and it stays)\n"
        "  --seasons on|off    the seasons go by (--season NAME: spring, summer,\n"
        "                      autumn or winter, and it stays)\n"
        "  --animal NAME       an animal crosses the board at once: rabbit, deer, bear, fox\n"
        "  --critter NAME      one comes out at once: mouse, frog, hedgehog or windfall,\n"
        "                      or fish (in the flood: with --map 3d --flood)\n"
        "  --life NAME         at once: starlings (a murmuration), geese, bats or chorus\n"
        "                      (frogs croaking around the board)\n"
        "  --eagle             and the eagle (or the owl) comes for it\n"
        "  --crow              a crow comes for the apple at once\n"
        "  --wild-snake        the wild snake comes out at once\n"
        "  --flood             the ground level of the 3D map is flooded\n"
        "  --fog               fog banks roll over the board at once\n"
        "  --frost             the frost has grown over the stones and the puddles\n"
        "  --spindrift         winter gusts blow the snow off the wall tops\n"
        "  --world FILE        show a world memory file (not saved)\n\n"
        "Display:\n"
        "  --camera NAME       chase, classic, top, head or animal\n"
        "  --watch NAME        look at the scenery: cottage, pond, vane, town, cows,\n"
        "                      sheep or horses\n"
        "  --rotate on|off     the classic camera circles the board\n"
        "  --zoom STEPS        zoom in (positive) or out (negative)\n"
        "  --quality NAME      low, medium or high\n"
        "  --taa on|off        temporal anti-aliasing (smooths the shimmering grass)\n"
        "  --size WxH          window size\n"
        "  --fullscreen, --windowed\n"
        "  --vsync on|off      wait for the screen refresh\n"
        "  --fps N             frame limit, 0 for none\n"
        "  --power on|off      Linux: hold the performance power profile\n"
        "  --path              show the auto-pilot plan\n"
        "  --show-help         show the keys at start\n\n"
        "Sound:\n"
        "  --sound on|off      (also --mute)\n"
        "  --volume N          sound effects, 0 to 100\n"
        "  --music N           music, 0 to 100\n\n"
        "Tools:\n"
        "  --screenshot FILE   render offscreen to a PNG file and exit\n"
        "  --after SECONDS     game time simulated before the screenshot\n"
        "  --screen NAME       with --screenshot: title, pause, options or gameover\n"
        "  --bench N           with --screenshot: time N frames first, print the timings\n"
        "  --profile           with --bench: the GPU time of each rendering pass\n"
        "  --dump-sounds DIR   write every sound effect as a WAV file, then exit\n"
        "  --record FILE       record a video (needs ffmpeg): the auto-pilot plays, nothing\n"
        "                      shows on the screen nor plays in the speakers\n"
        "  --duration SECONDS  with --record: then it ends at the next crash (1800)\n"
        "  --encoder NAME      with --record: x264, x265 (the CPU), vaapi (H.264) or\n"
        "                      vaapi-hevc (HEVC) (the GPU's)\n"
        "  --crf N             with --record: quality, 0 to 51, lower is better (18)\n"
        "  --preset NAME       with --record: x264 speed, ultrafast .. veryslow (medium)\n"
        "  --no-settings       do not read or save the settings file\n"
        "  --version           print the version and exit\n"
        "  --help              this text\n\n"
        "Settings are saved in %s\n"
        "Press F1 in the game for the keys.\n",
        SNAKE_VERSION, app::settingsPath().c_str());
}

namespace {

// The position of `v` in `names`, or a fatal error listing them.
int choice(const std::string& option, const std::string& v, std::initializer_list<const char*> names)
{
    int i = 0;
    std::string list;
    for (const char* n : names) {
        if (v == n) return i;
        list += (i ? ", " : "") + std::string(n);
        ++i;
    }
    fatal("invalid value \"" + v + "\" for " + option + " (expected " + list + ")");
    return -1;
}

int onOff(const std::string& option, const std::string& v)
{
    if (v == "on" || v == "yes" || v == "true" || v == "1") return 1;
    if (v == "off" || v == "no" || v == "false" || v == "0") return 0;
    fatal("invalid value \"" + v + "\" for " + option + " (expected on or off)");
    return -1;
}

int number(const std::string& option, const std::string& v, int lo, int hi)
{
    char* end = nullptr;
    const long n = std::strtol(v.c_str(), &end, 10);
    if (v.empty() || *end != 0 || n < lo || n > hi)
        fatal("invalid value \"" + v + "\" for " + option + " (expected " + std::to_string(lo) + " to "
              + std::to_string(hi) + ")");
    return static_cast<int>(n);
}

float real(const std::string& option, const std::string& v)
{
    char* end = nullptr;
    const float f = std::strtof(v.c_str(), &end);
    if (v.empty() || *end != 0) fatal("invalid number \"" + v + "\" for " + option);
    return f;
}

} // namespace

Options parse(int argc, char** argv)
{
    Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc) fatal("missing value after " + a);
            return argv[++i];
        };
        if (a == "--help" || a == "-h") {
            usage();
            std::exit(0);
        } else if (a == "--version") {
            std::printf("Snake %s\n", SNAKE_VERSION);
            std::exit(0);
        // How it starts.
        } else if (a == "--mode") {
            const std::string v = next();
            choice(a, v, { "title", "auto", "manual", "duel", "showcase" });
            o.mode = v;
        } else if (a == "--play") {
            o.play = true;
        } else if (a == "--manual") {
            o.manual = true;
        } else if (a == "--showcase") {
            o.showcase = true;
        // Game.
        } else if (a == "--map") {
            o.map = choice(a, next(), { "flat", "3d", "half3d" });
        } else if (a == "--flat") {
            o.map = 0;
        } else if (a == "--map3d") {
            o.map = 1;
        } else if (a == "--half3d") {
            o.map = 2;
        } else if (a == "--board") {
            o.board = 12 + 6 * choice(a, next(), { "12", "18", "24" });
        } else if (a == "--speed") {
            o.speed = choice(a, next(), { "slow", "normal", "fast" });
        } else if (a == "--wrap") {
            o.wrap = 1;
            if (o.map < 0) o.map = 0;
        } else if (a == "--no-wrap") {
            o.wrap = 0;
        } else if (a == "--rocks") {
            const std::string v = next();
            o.obstacles = v == "none" ? 0 : v == "few" ? 1 : v == "many" ? 2 : number(a, v, 0, 2);
        } else if (a == "--bonus") {
            o.bonuses = onOff(a, next());
        } else if (a == "--no-bonus") {
            o.bonuses = 0;
        } else if (a == "--animals") {
            o.animals = onOff(a, next());
        } else if (a == "--players") {
            o.players = number(a, next(), 1, 2);
        } else if (a == "--p1") {
            o.p1 = choice(a, next(), { "human", "computer" });
        } else if (a == "--p2") {
            o.p2 = choice(a, next(), { "human", "computer" });
        } else if (a == "--match") {
            o.match = 1 + 2 * choice(a, next(), { "1", "3", "5" });
        } else if (a == "--split") {
            o.split = 1;
        } else if (a == "--no-split") {
            o.split = 0;
        } else if (a == "--species") {
            const std::string v = next();
            o.species = (v.size() == 1 && v[0] >= '0' && v[0] <= '5')
                ? v[0] - '0' : choice(a, v, { "grass", "python", "coral", "albino", "viper", "golden" });
        } else if (a == "--replay") {
            o.replay = onOff(a, next());
        } else if (a == "--seed") {
            o.seed = static_cast<uint32_t>(std::strtoul(next().c_str(), nullptr, 10));
        // World.
        } else if (a == "--weather") {
            const std::string v = next();
            choice(a, v, { "changing", "sunny", "cloudy", "windy", "rain", "storm", "hail", "snow", "clearing" });
            o.weather = v;
        } else if (a == "--hour") {
            o.hour = real(a, next());
            if (o.hour < 0.0f || o.hour > 24.0f) fatal("--hour: 0 to 24");
        } else if (a == "--day-night") {
            o.dayNight = onOff(a, next());
        } else if (a == "--season") {
            o.season = choice(a, next(), { "spring", "summer", "autumn", "winter" });
        } else if (a == "--seasons") {
            o.seasons = onOff(a, next());
        } else if (a == "--animal") {
            o.animal = choice(a, next(), { "rabbit", "deer", "bear", "fox" });
        } else if (a == "--critter") {
            const std::string v = next();
            choice(a, v, { "mouse", "frog", "hedgehog", "windfall", "fish" });
            o.critter = v;
        } else if (a == "--life") {
            const std::string v = next();
            choice(a, v, { "starlings", "geese", "bats", "chorus" });
            o.life = v;
        } else if (a == "--eagle") {
            o.eagle = true;
        } else if (a == "--crow") {
            o.crow = true;
        } else if (a == "--wild-snake") {
            o.wildSnake = true;
        } else if (a == "--flood") {
            o.flood = true;
        } else if (a == "--fog") {
            o.fog = true;
        } else if (a == "--frost") {
            o.frost = true;
        } else if (a == "--spindrift") {
            o.spindrift = true;
        } else if (a == "--world") {
            o.world = next();
        // Display.
        } else if (a == "--camera") {
            o.camera = choice(a, next(), { "classic", "chase", "top", "head", "animal" });
        } else if (a == "--watch") {
            o.watch = choice(a, next(), { "cottage", "pond", "vane", "town", "cows", "sheep", "horses" });
        } else if (a == "--rotate") {
            o.rotate = onOff(a, next());
        } else if (a == "--zoom") {
            o.zoom = real(a, next());
        } else if (a == "--quality") {
            o.quality = choice(a, next(), { "low", "medium", "high" });
        } else if (a == "--taa") {
            o.taa = onOff(a, next());
        } else if (a == "--size") {
            const std::string v = next();
            if (std::sscanf(v.c_str(), "%dx%d", &o.width, &o.height) != 2 || o.width < 64 || o.height < 64)
                fatal("invalid size " + v);
        } else if (a == "--fullscreen") {
            o.fullscreen = true;
            o.windowed = false;
        } else if (a == "--windowed") {
            o.windowed = true;
            o.fullscreen = false;
        } else if (a == "--vsync") {
            o.vsync = onOff(a, next());
        } else if (a == "--fps") {
            o.fps = number(a, next(), 0, 1000);
        } else if (a == "--power") {
            o.power = onOff(a, next());
        } else if (a == "--path") {
            o.showPath = true;
        } else if (a == "--show-help") {
            o.showHelp = true;
        // Sound.
        } else if (a == "--sound") {
            o.sound = onOff(a, next());
        } else if (a == "--mute") {
            o.sound = 0;
        } else if (a == "--volume") {
            o.volume = number(a, next(), 0, 100);
        } else if (a == "--music") {
            o.music = number(a, next(), 0, 100);
        // Tools.
        } else if (a == "--screenshot") {
            o.screenshot = next();
        } else if (a == "--after") {
            o.after = real(a, next());
        } else if (a == "--screen") {
            o.screen = next();
        } else if (a == "--bench") {
            o.bench = number(a, next(), 0, 1000000);
        } else if (a == "--record") {
            o.record = next();
        } else if (a == "--duration") {
            o.duration = real(a, next());
            if (o.duration <= 0.0f) fatal("--duration: more than 0 seconds");
        } else if (a == "--encoder") {
            const std::string v = next();
            choice(a, v, { "x264", "x265", "vaapi", "vaapi-hevc" });
            o.encoder = v;
        } else if (a == "--crf") {
            o.crf = number(a, next(), 0, 51);
        } else if (a == "--preset") {
            const std::string v = next();
            choice(a, v, { "ultrafast", "superfast", "veryfast", "faster", "fast", "medium", "slow", "slower", "veryslow" });
            o.preset = v;
        } else if (a == "--profile") {
            o.profile = true;
        } else if (a == "--dump-sounds") {
            o.dumpSounds = next();
        } else if (a == "--no-settings") {
            o.noSettings = true;
        } else {
            std::fprintf(stderr, "Unknown option %s\n\n", a.c_str());
            usage();
            std::exit(2);
        }
    }
    return o;
}

namespace {

// Options that describe a game: given one, the game starts at once.
bool gameOptionGiven(const Options& o)
{
    return o.board || o.speed >= 0 || o.map >= 0 || o.wrap >= 0 || o.obstacles >= 0 || o.bonuses >= 0
        || o.animals >= 0 || o.players || o.p1 >= 0 || o.p2 >= 0 || o.match || o.split >= 0 || o.species >= 0
        || o.replay >= 0 || o.seed || !o.weather.empty() || o.hour >= 0.0f || o.dayNight >= 0 || o.season >= 0
        || o.seasons >= 0 || o.animal >= 0 || !o.critter.empty() || !o.life.empty() || o.eagle || o.crow || o.wildSnake || o.flood
        || o.fog || o.frost || o.spindrift || !o.world.empty();
}

} // namespace

StartMode startMode(const Options& o)
{
    const bool two = o.players == 2 || (o.players == 0 && (o.p1 >= 0 || o.p2 >= 0 || o.match || o.split >= 0));
    if (o.mode == "title") return StartMode::Title;
    if (o.mode == "showcase" || o.showcase) return StartMode::Showcase;
    if (o.mode == "duel" || two) return StartMode::Duel;
    if (o.mode == "manual" || o.manual) return StartMode::Manual;
    if (o.mode == "auto" || o.play || gameOptionGiven(o)) return StartMode::Auto;
    return StartMode::Title;
}

void applyOptions(const Options& o, Settings& s)
{
    // Game.
    if (o.board) s.boardSize = o.board;
    if (o.speed >= 0) s.speed = o.speed;
    if (o.map >= 0) s.map = o.map;
    if (o.wrap >= 0) s.wrap = o.wrap != 0;
    if (o.obstacles >= 0) s.obstacles = o.obstacles;
    if (o.bonuses >= 0) s.bonuses = o.bonuses != 0;
    if (o.animals >= 0) s.animals = o.animals != 0;
    if (o.match) s.matchRounds = o.match;
    if (o.split >= 0) s.splitScreen = o.split != 0;
    if (o.species >= 0) s.species = o.species;
    if (o.replay >= 0) s.deathReplay = o.replay != 0;
    // Two players: who steers. Watching (--mode auto): the computer steers
    // both, unless said otherwise; playing (--mode manual): player 1 is you.
    if (startMode(o) == StartMode::Duel) {
        const bool watching = o.mode == "auto" || o.play;
        const bool playing = o.mode == "manual" || o.manual;
        if (watching) s.p1Computer = s.p2Computer = true;
        if (playing) s.p1Computer = false;
    }
    if (o.p1 >= 0) s.p1Computer = o.p1 == 1;
    if (o.p2 >= 0) s.p2Computer = o.p2 == 1;
    // World.
    if (o.weather == "changing") s.weather = true;
    else if (!o.weather.empty()) s.weather = false;   // one kind, that stays
    if (o.dayNight >= 0) s.dayNight = o.dayNight != 0;
    if (o.seasons >= 0) s.seasons = o.seasons != 0;
    // Display.
    if (o.camera >= 0 && o.camera <= 2) s.camera = o.camera;
    if (o.quality >= 0) s.quality = o.quality;
    if (o.taa >= 0) s.taa = o.taa;
    if (o.fullscreen) s.fullscreen = true;
    if (o.windowed) s.fullscreen = false;
    if (o.vsync >= 0) s.vsync = o.vsync != 0;
    if (o.fps >= 0) s.frameCap = o.fps;
    if (o.power >= 0) s.performance = o.power != 0;
    if (o.showPath) s.showPath = true;
    // Sound.
    if (o.sound >= 0) s.sound = o.sound != 0;
    if (o.volume >= 0) s.volume = o.volume;
    if (o.music >= 0) s.musicVolume = o.music;
}

} // namespace app
