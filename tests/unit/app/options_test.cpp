// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/app/options.h (the command line: parse() into Options, the start mode,
// applyOptions() into the settings, errors, --help, --version).

#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <vector>

#if !defined(_WIN32)
#include <unistd.h>
#endif

#include "app/options.h"

using app::Options;
using app::Settings;
using app::StartMode;

namespace {

// parse() over "snake" followed by the given arguments.
Options parse(const std::vector<const char*>& args)
{
    std::vector<std::string> storage = { "snake" };
    for (const char* a : args) storage.emplace_back(a);
    std::vector<char*> argv;
    for (std::string& s : storage) argv.push_back(&s[0]);
    argv.push_back(nullptr);
    return app::parse(static_cast<int>(storage.size()), argv.data());
}

} // namespace

TEST(Options, NoArgumentsGivesTheDefaults)
{
    const Options o = parse({});
    EXPECT_TRUE(o.screenshot.empty());
    EXPECT_EQ(o.bench, 0);
    EXPECT_FALSE(o.crow);
    EXPECT_FALSE(o.wildSnake);
    EXPECT_FALSE(o.flood);
    EXPECT_FALSE(o.fog);
    EXPECT_FALSE(o.frost);
    EXPECT_FALSE(o.spindrift);
    EXPECT_TRUE(o.world.empty());
    EXPECT_TRUE(o.dumpSounds.empty());
    EXPECT_EQ(o.split, -1);
    EXPECT_EQ(o.match, 0);
    EXPECT_FLOAT_EQ(o.after, 6.0f);
    EXPECT_EQ(o.width, 0);
    EXPECT_EQ(o.height, 0);
    EXPECT_EQ(o.seed, 0u);
    EXPECT_FALSE(o.manual);
    EXPECT_FALSE(o.play);
    EXPECT_TRUE(o.screen.empty());
    EXPECT_FALSE(o.showPath);
    EXPECT_FALSE(o.showHelp);
    EXPECT_FALSE(o.fullscreen);
    EXPECT_EQ(o.camera, -1);
    EXPECT_FLOAT_EQ(o.zoom, 0.0f);
    EXPECT_EQ(o.board, 0);
    EXPECT_EQ(o.wrap, -1);
    EXPECT_EQ(o.map, -1);
    EXPECT_EQ(o.obstacles, -1);
    EXPECT_EQ(o.bonuses, -1);
    EXPECT_EQ(o.quality, -1);
    EXPECT_EQ(o.taa, -1);
    EXPECT_EQ(o.speed, -1);
    EXPECT_EQ(o.sound, -1);
    EXPECT_EQ(o.volume, -1);
    EXPECT_EQ(o.music, -1);
    EXPECT_EQ(o.animals, -1);
    EXPECT_EQ(o.p1, -1);
    EXPECT_EQ(o.p2, -1);
    EXPECT_EQ(o.replay, -1);
    EXPECT_EQ(o.dayNight, -1);
    EXPECT_EQ(o.seasons, -1);
    EXPECT_EQ(o.rotate, -1);
    EXPECT_EQ(o.vsync, -1);
    EXPECT_EQ(o.fps, -1);
    EXPECT_EQ(o.power, -1);
    EXPECT_FALSE(o.windowed);
    EXPECT_TRUE(o.mode.empty());
    EXPECT_FALSE(o.noSettings);
    EXPECT_TRUE(o.weather.empty());
    EXPECT_FLOAT_EQ(o.hour, -1.0f);
    EXPECT_EQ(o.season, -1);
    EXPECT_EQ(o.species, -1);
    EXPECT_EQ(o.animal, -1);
    EXPECT_EQ(o.players, 0);
    EXPECT_TRUE(o.critter.empty());
    EXPECT_FALSE(o.eagle);
    EXPECT_FALSE(o.showcase);
}

TEST(Options, FlagsSetTheirField)
{
    const Options o = parse({ "--manual", "--play", "--path", "--show-help", "--fullscreen", "--crow", "--wild-snake",
                              "--flood", "--eagle", "--showcase", "--mute", "--no-settings", "--split", "--no-bonus" });
    EXPECT_TRUE(o.manual);
    EXPECT_TRUE(o.play);
    EXPECT_TRUE(o.showPath);
    EXPECT_TRUE(o.showHelp);
    EXPECT_TRUE(o.fullscreen);
    EXPECT_TRUE(o.crow);
    EXPECT_TRUE(o.wildSnake);
    EXPECT_TRUE(o.flood);
    EXPECT_TRUE(o.eagle);
    EXPECT_TRUE(o.showcase);
    EXPECT_EQ(o.sound, 0);
    EXPECT_TRUE(o.noSettings);
    EXPECT_EQ(o.split, 1);
    EXPECT_EQ(o.bonuses, 0);
}

TEST(Options, WeatherEffectFlagsSetTheirField)
{
    const Options o = parse({ "--fog", "--frost", "--spindrift" });
    EXPECT_TRUE(o.fog);
    EXPECT_TRUE(o.frost);
    EXPECT_TRUE(o.spindrift);
    EXPECT_FALSE(parse({ "--fog" }).frost);
    EXPECT_FALSE(parse({ "--frost" }).spindrift);
    EXPECT_FALSE(parse({ "--spindrift" }).fog);
}

TEST(Options, StringValuesAreCopiedAsGiven)
{
    const Options o = parse({ "--screenshot", "out dir/shot.png", "--screen", "gameover", "--dump-sounds", "/tmp/s",
                              "--world", "w.mem", "--weather", "storm", "--critter", "frog" });
    EXPECT_EQ(o.screenshot, "out dir/shot.png");
    EXPECT_EQ(o.screen, "gameover");
    EXPECT_EQ(o.dumpSounds, "/tmp/s");
    EXPECT_EQ(o.world, "w.mem");
    EXPECT_EQ(o.weather, "storm");
    EXPECT_EQ(o.critter, "frog");
}

TEST(Options, FishAndSkyLife)
{
    EXPECT_EQ(parse({ "--critter", "fish", "--flood" }).critter, "fish");
    for (const char* v : { "starlings", "geese", "bats", "chorus" }) EXPECT_EQ(parse({ "--life", v }).life, v);
    EXPECT_TRUE(parse({}).life.empty());
}

TEST(Options, NumericValues)
{
    const Options o = parse({ "--after", "12.5", "--seed", "4000000000", "--zoom", "-3.5", "--board", "24", "--hour",
                              "21.25", "--match", "3", "--bench", "120" });
    EXPECT_FLOAT_EQ(o.after, 12.5f);
    EXPECT_EQ(o.seed, 4000000000u);
    EXPECT_FLOAT_EQ(o.zoom, -3.5f);
    EXPECT_EQ(o.board, 24);
    EXPECT_FLOAT_EQ(o.hour, 21.25f);
    EXPECT_EQ(o.match, 3);
    EXPECT_EQ(o.bench, 120);
}

TEST(Options, SizeIsWidthByHeight)
{
    const Options o = parse({ "--size", "1920x1080" });
    EXPECT_EQ(o.width, 1920);
    EXPECT_EQ(o.height, 1080);
    const Options small = parse({ "--size", "64x64" });
    EXPECT_EQ(small.width, 64);
    EXPECT_EQ(small.height, 64);
}

TEST(Options, CameraNames)
{
    EXPECT_EQ(parse({ "--camera", "classic" }).camera, 0);
    EXPECT_EQ(parse({ "--camera", "chase" }).camera, 1);
    EXPECT_EQ(parse({ "--camera", "top" }).camera, 2);
    EXPECT_EQ(parse({ "--camera", "head" }).camera, 3);
    EXPECT_EQ(parse({ "--camera", "animal" }).camera, 4);
}

TEST(Options, WatchNames)
{
    EXPECT_EQ(Options().watch, -1);
    EXPECT_EQ(parse({ "--watch", "cottage" }).watch, 0);
    EXPECT_EQ(parse({ "--watch", "pond" }).watch, 1);
    EXPECT_EQ(parse({ "--watch", "vane" }).watch, 2);
    EXPECT_EQ(parse({ "--watch", "town" }).watch, 3);
    // The farm: the cows' and the sheep's paddocks, a horse in the meadow.
    EXPECT_EQ(parse({ "--watch", "cows" }).watch, 4);
    EXPECT_EQ(parse({ "--watch", "sheep" }).watch, 5);
    EXPECT_EQ(parse({ "--watch", "horses" }).watch, 6);
}

TEST(Options, SpeedNames)
{
    EXPECT_EQ(parse({ "--speed", "slow" }).speed, 0);
    EXPECT_EQ(parse({ "--speed", "normal" }).speed, 1);
    EXPECT_EQ(parse({ "--speed", "fast" }).speed, 2);
}

TEST(Options, QualityNames)
{
    EXPECT_EQ(parse({ "--quality", "low" }).quality, 0);
    EXPECT_EQ(parse({ "--quality", "medium" }).quality, 1);
    EXPECT_EQ(parse({ "--quality", "high" }).quality, 2);
}

TEST(Options, SeasonNames)
{
    EXPECT_EQ(parse({ "--season", "spring" }).season, 0);
    EXPECT_EQ(parse({ "--season", "summer" }).season, 1);
    EXPECT_EQ(parse({ "--season", "autumn" }).season, 2);
    EXPECT_EQ(parse({ "--season", "winter" }).season, 3);
}

TEST(Options, AnimalNames)
{
    EXPECT_EQ(parse({ "--animal", "rabbit" }).animal, 0);
    EXPECT_EQ(parse({ "--animal", "deer" }).animal, 1);
    EXPECT_EQ(parse({ "--animal", "bear" }).animal, 2);
    EXPECT_EQ(parse({ "--animal", "fox" }).animal, 3);
}

TEST(Options, MapFlags)
{
    EXPECT_EQ(parse({ "--flat" }).map, 0);
    EXPECT_EQ(parse({ "--map3d" }).map, 1);
    EXPECT_EQ(parse({ "--half3d" }).map, 2);
    EXPECT_EQ(parse({ "--map3d", "--flat" }).map, 0);   // the last one wins
}

TEST(Options, WrapImpliesTheFlatMapUnlessOneWasChosen)
{
    const Options alone = parse({ "--wrap" });
    EXPECT_EQ(alone.wrap, 1);
    EXPECT_EQ(alone.map, 0);
    const Options before = parse({ "--map3d", "--wrap" });
    EXPECT_EQ(before.wrap, 1);
    EXPECT_EQ(before.map, 1);
    const Options after = parse({ "--wrap", "--half3d" });
    EXPECT_EQ(after.map, 2);
}

TEST(Options, RocksByNumberOrName)
{
    EXPECT_EQ(parse({ "--rocks", "0" }).obstacles, 0);
    EXPECT_EQ(parse({ "--rocks", "1" }).obstacles, 1);
    EXPECT_EQ(parse({ "--rocks", "2" }).obstacles, 2);
    EXPECT_EQ(parse({ "--rocks", "none" }).obstacles, 0);
    EXPECT_EQ(parse({ "--rocks", "few" }).obstacles, 1);
    EXPECT_EQ(parse({ "--rocks", "many" }).obstacles, 2);
}

TEST(Options, PlayersAreOneOrTwo)
{
    EXPECT_EQ(parse({ "--players", "2" }).players, 2);
    EXPECT_EQ(parse({ "--players", "1" }).players, 1);
}

TEST(Options, SpeciesByNumberOrName)
{
    for (int i = 0; i <= 5; ++i) EXPECT_EQ(parse({ "--species", std::to_string(i).c_str() }).species, i);
    EXPECT_EQ(parse({ "--species", "grass" }).species, 0);
    EXPECT_EQ(parse({ "--species", "python" }).species, 1);
    EXPECT_EQ(parse({ "--species", "coral" }).species, 2);
    EXPECT_EQ(parse({ "--species", "albino" }).species, 3);
    EXPECT_EQ(parse({ "--species", "viper" }).species, 4);
    EXPECT_EQ(parse({ "--species", "golden" }).species, 5);
}

TEST(Options, ModeNames)
{
    for (const char* m : { "title", "auto", "manual", "duel", "showcase" }) EXPECT_EQ(parse({ "--mode", m }).mode, m);
}

TEST(Options, MapNames)
{
    EXPECT_EQ(parse({ "--map", "flat" }).map, 0);
    EXPECT_EQ(parse({ "--map", "3d" }).map, 1);
    EXPECT_EQ(parse({ "--map", "half3d" }).map, 2);
}

TEST(Options, OnOffValues)
{
    const Options on = parse({ "--bonus", "on", "--animals", "yes", "--replay", "true", "--day-night", "1",
                               "--seasons", "on", "--rotate", "on", "--vsync", "on", "--power", "on", "--sound", "on" });
    EXPECT_EQ(on.bonuses, 1);
    EXPECT_EQ(on.animals, 1);
    EXPECT_EQ(on.replay, 1);
    EXPECT_EQ(on.dayNight, 1);
    EXPECT_EQ(on.seasons, 1);
    EXPECT_EQ(on.rotate, 1);
    EXPECT_EQ(on.vsync, 1);
    EXPECT_EQ(on.power, 1);
    EXPECT_EQ(on.sound, 1);
    const Options off = parse({ "--bonus", "off", "--animals", "no", "--replay", "false", "--day-night", "0",
                                "--seasons", "off", "--rotate", "off", "--vsync", "off", "--power", "off", "--sound", "off" });
    EXPECT_EQ(off.bonuses, 0);
    EXPECT_EQ(off.animals, 0);
    EXPECT_EQ(off.replay, 0);
    EXPECT_EQ(off.dayNight, 0);
    EXPECT_EQ(off.seasons, 0);
    EXPECT_EQ(off.rotate, 0);
    EXPECT_EQ(off.vsync, 0);
    EXPECT_EQ(off.power, 0);
    EXPECT_EQ(off.sound, 0);
}

TEST(Options, PlayersAndWhoSteers)
{
    const Options o = parse({ "--p1", "computer", "--p2", "human", "--no-split" });
    EXPECT_EQ(o.p1, 1);
    EXPECT_EQ(o.p2, 0);
    EXPECT_EQ(o.split, 0);
}

TEST(Options, SoundAndDisplayNumbers)
{
    const Options o = parse({ "--volume", "35", "--music", "0", "--fps", "144", "--windowed" });
    EXPECT_EQ(o.volume, 35);
    EXPECT_EQ(o.music, 0);
    EXPECT_EQ(o.fps, 144);
    EXPECT_TRUE(o.windowed);
    EXPECT_FALSE(o.fullscreen);
    EXPECT_TRUE(parse({ "--windowed", "--fullscreen" }).fullscreen);   // the last one wins
    EXPECT_FALSE(parse({ "--fullscreen", "--windowed" }).fullscreen);
}

TEST(Options, WeatherNamesIncludeChanging)
{
    for (const char* w : { "changing", "sunny", "cloudy", "windy", "rain", "storm", "hail", "snow", "clearing" })
        EXPECT_EQ(parse({ "--weather", w }).weather, w);
}

// --- How the game starts ------------------------------------------------------

TEST(StartMode, NothingShowsTheTitle)
{
    EXPECT_EQ(app::startMode(parse({})), StartMode::Title);
}

TEST(StartMode, DisplayAndSoundOptionsDoNotStartAGame)
{
    EXPECT_EQ(app::startMode(parse({ "--camera", "top", "--quality", "low", "--size", "800x600", "--fullscreen",
                                     "--vsync", "off", "--fps", "60", "--volume", "20", "--music", "10", "--mute",
                                     "--rotate", "off", "--zoom", "2", "--path", "--show-help", "--power", "off" })),
              StartMode::Title);
}

TEST(StartMode, AnyGameOptionStartsTheAutoPilot)
{
    // A vector, not nested initializer lists: the inner lists' arrays are
    // temporaries that Visual Studio frees before the loop body runs.
    const std::vector<std::vector<const char*>> cases = {
             { "--board", "12" }, { "--speed", "fast" }, { "--map", "flat" }, { "--map3d" }, { "--wrap" },
             { "--rocks", "2" }, { "--no-bonus" }, { "--animals", "off" }, { "--species", "viper" },
             { "--replay", "off" }, { "--seed", "7" }, { "--weather", "snow" }, { "--hour", "22" },
             { "--day-night", "off" }, { "--season", "winter" }, { "--seasons", "off" }, { "--animal", "bear" },
             { "--critter", "mouse" }, { "--critter", "fish" }, { "--life", "bats" }, { "--eagle" }, { "--crow" }, { "--wild-snake" }, { "--flood" },
             { "--fog" }, { "--frost" }, { "--spindrift" }, { "--weather", "hail" } };
    for (const auto& args : cases)
        EXPECT_EQ(app::startMode(parse(args)), StartMode::Auto) << args.front();
}

TEST(StartMode, ExplicitModes)
{
    EXPECT_EQ(app::startMode(parse({ "--mode", "auto" })), StartMode::Auto);
    EXPECT_EQ(app::startMode(parse({ "--play" })), StartMode::Auto);
    EXPECT_EQ(app::startMode(parse({ "--mode", "manual" })), StartMode::Manual);
    EXPECT_EQ(app::startMode(parse({ "--manual", "--board", "24" })), StartMode::Manual);
    EXPECT_EQ(app::startMode(parse({ "--mode", "duel" })), StartMode::Duel);
    EXPECT_EQ(app::startMode(parse({ "--mode", "showcase" })), StartMode::Showcase);
    EXPECT_EQ(app::startMode(parse({ "--showcase" })), StartMode::Showcase);
    // --mode title stays on the title screen, whatever else is given.
    EXPECT_EQ(app::startMode(parse({ "--mode", "title", "--board", "12" })), StartMode::Title);
}

TEST(StartMode, TwoPlayerOptionsStartADuel)
{
    EXPECT_EQ(app::startMode(parse({ "--players", "2" })), StartMode::Duel);
    EXPECT_EQ(app::startMode(parse({ "--p2", "human" })), StartMode::Duel);
    EXPECT_EQ(app::startMode(parse({ "--match", "3" })), StartMode::Duel);
    EXPECT_EQ(app::startMode(parse({ "--split" })), StartMode::Duel);
    EXPECT_EQ(app::startMode(parse({ "--players", "2", "--mode", "auto" })), StartMode::Duel);
    // One player said explicitly: the two players options are only settings.
    EXPECT_EQ(app::startMode(parse({ "--players", "1", "--split" })), StartMode::Auto);
}

// --- Into the settings ---------------------------------------------------------

TEST(ApplyOptions, NothingGivenChangesNothing)
{
    Settings s;
    s.boardSize = 24;
    s.species = 3;
    s.volume = 40;
    Settings before = s;
    app::applyOptions(parse({}), s);
#define SNAKE_SAME(f) EXPECT_EQ(s.f, before.f) << #f;
    SNAKE_SETTINGS_FIELDS(SNAKE_SAME)
#undef SNAKE_SAME
}

TEST(ApplyOptions, EveryOptionSetsItsSetting)
{
    Settings s;
    app::applyOptions(parse({ "--board", "12", "--speed", "fast", "--map", "flat", "--wrap", "--rocks", "2",
                              "--bonus", "off", "--animals", "off", "--match", "5", "--split", "--species", "4",
                              "--replay", "off", "--p1", "computer", "--p2", "human", "--weather", "changing",
                              "--day-night", "off", "--seasons", "off", "--camera", "top", "--quality", "low",
                              "--fullscreen", "--vsync", "off", "--fps", "30", "--power", "off", "--path", "--mute",
                              "--volume", "10", "--music", "20" }),
                     s);
    EXPECT_EQ(s.boardSize, 12);
    EXPECT_EQ(s.speed, 2);
    EXPECT_EQ(s.map, 0);
    EXPECT_TRUE(s.wrap);
    EXPECT_EQ(s.obstacles, 2);
    EXPECT_FALSE(s.bonuses);
    EXPECT_FALSE(s.animals);
    EXPECT_EQ(s.matchRounds, 5);
    EXPECT_TRUE(s.splitScreen);
    EXPECT_EQ(s.species, 4);
    EXPECT_FALSE(s.deathReplay);
    EXPECT_TRUE(s.p1Computer);
    EXPECT_FALSE(s.p2Computer);
    EXPECT_TRUE(s.weather);
    EXPECT_FALSE(s.dayNight);
    EXPECT_FALSE(s.seasons);
    EXPECT_EQ(s.camera, 2);
    EXPECT_EQ(s.quality, 0);
    EXPECT_TRUE(s.fullscreen);
    EXPECT_FALSE(s.vsync);
    EXPECT_EQ(s.frameCap, 30);
    EXPECT_FALSE(s.performance);
    EXPECT_TRUE(s.showPath);
    EXPECT_FALSE(s.sound);
    EXPECT_EQ(s.volume, 10);
    EXPECT_EQ(s.musicVolume, 20);
}

TEST(ApplyOptions, AFixedWeatherStopsTheChanges)
{
    Settings s;
    app::applyOptions(parse({ "--weather", "snow" }), s);
    EXPECT_FALSE(s.weather);
}

TEST(ApplyOptions, WindowedTurnsFullScreenOff)
{
    Settings s;
    s.fullscreen = true;
    app::applyOptions(parse({ "--windowed" }), s);
    EXPECT_FALSE(s.fullscreen);
}

TEST(ApplyOptions, CloseCamerasAreNotSaved)
{
    // The head and animal close-ups are for one run (screenshots): the
    // camera setting keeps a board camera.
    Settings s;
    s.camera = 1;
    app::applyOptions(parse({ "--camera", "head" }), s);
    EXPECT_EQ(s.camera, 1);
}

TEST(ApplyOptions, WatchingADuelLetsTheComputerSteerBoth)
{
    Settings s;
    s.p1Computer = false;
    s.p2Computer = false;
    app::applyOptions(parse({ "--mode", "duel", "--play" }), s);
    EXPECT_TRUE(s.p1Computer);
    EXPECT_TRUE(s.p2Computer);
    Settings t;
    t.p1Computer = false;
    t.p2Computer = false;
    app::applyOptions(parse({ "--players", "2", "--mode", "auto", "--p2", "human" }), t);
    EXPECT_TRUE(t.p1Computer);
    EXPECT_FALSE(t.p2Computer);   // said explicitly
}

TEST(ApplyOptions, PlayingADuelGivesPlayerOneToYou)
{
    Settings s;
    s.p1Computer = true;
    app::applyOptions(parse({ "--players", "2", "--manual" }), s);
    EXPECT_FALSE(s.p1Computer);
}

TEST(ApplyOptions, ADuelWithoutAModeKeepsTheSettings)
{
    Settings s;
    s.p1Computer = false;
    s.p2Computer = true;
    app::applyOptions(parse({ "--players", "2" }), s);
    EXPECT_FALSE(s.p1Computer);
    EXPECT_TRUE(s.p2Computer);
}

TEST(Options, LaterValuesOverrideEarlierOnes)
{
    const Options o = parse({ "--board", "12", "--board", "24", "--seed", "1", "--seed", "2" });
    EXPECT_EQ(o.board, 24);
    EXPECT_EQ(o.seed, 2u);
}

TEST(Options, AValueMayLookLikeAnOption)
{
    // The word after an option that takes a value is always that value.
    const Options o = parse({ "--screenshot", "--mute" });
    EXPECT_EQ(o.screenshot, "--mute");
    EXPECT_EQ(o.sound, -1);
}

// Errors exit the process: death tests, on Linux and other POSIX systems only
// (on Windows fatal() opens a message box, and Wine's process model makes
// them unreliable).
#if GTEST_HAS_DEATH_TEST && !defined(_WIN32)

namespace {
// Runs parse() with stdout sent to stderr, where the death test looks.
void parseToStderr(std::initializer_list<const char*> args)
{
    dup2(STDERR_FILENO, STDOUT_FILENO);
    parse(args);
}
} // namespace

TEST(OptionsDeathTest, VersionPrintsTheVersionAndExitsZero)
{
    EXPECT_EXIT(parseToStderr({ "--version" }), ::testing::ExitedWithCode(0), "^Snake [0-9A-Za-z.-]+\n");
}

TEST(OptionsDeathTest, VersionStopsTheParsing)
{
    EXPECT_EXIT(parseToStderr({ "--version", "--bogus" }), ::testing::ExitedWithCode(0), "Snake ");
}

TEST(OptionsDeathTest, HelpPrintsTheUsageAndExitsZero)
{
    EXPECT_EXIT(parseToStderr({ "--help" }), ::testing::ExitedWithCode(0), "Usage: snake \\[options\\]");
    EXPECT_EXIT(parseToStderr({ "-h" }), ::testing::ExitedWithCode(0), "--screenshot FILE");
}

TEST(OptionsDeathTest, UnknownOptionExitsTwoWithTheUsage)
{
    EXPECT_EXIT(parseToStderr({ "--bogus" }), ::testing::ExitedWithCode(2), "Unknown option --bogus");
    EXPECT_EXIT(parseToStderr({ "positional" }), ::testing::ExitedWithCode(2), "Usage: snake");
}

TEST(OptionsDeathTest, MissingValueIsFatal)
{
    for (const char* opt : { "--screenshot", "--after", "--size", "--seed", "--screen", "--zoom", "--camera",
                             "--board", "--speed", "--rocks", "--quality", "--dump-sounds", "--match", "--bench",
                             "--critter", "--life", "--world", "--players", "--animal", "--weather", "--hour", "--season",
                             "--species", "--mode", "--map", "--bonus", "--animals", "--p1", "--p2", "--replay",
                             "--day-night", "--seasons", "--rotate", "--vsync", "--fps", "--power", "--sound",
                             "--volume", "--music", "--watch", "--taa" }) {
        EXPECT_EXIT(parse({ opt }), ::testing::ExitedWithCode(1), std::string("Snake: missing value after ") + opt)
            << opt;
    }
}

TEST(OptionsDeathTest, InvalidSizeIsFatal)
{
    for (const char* v : { "800", "800x", "x600", "axb", "63x600", "800x63", "-800x600", "" })
        EXPECT_EXIT(parse({ "--size", v }), ::testing::ExitedWithCode(1), "Snake: invalid size") << v;
}

TEST(OptionsDeathTest, InvalidValuesAreFatalAndListTheChoices)
{
    struct Case { const char* option; const char* value; const char* expected; };
    for (const Case& c : { Case{ "--camera", "nonsense", "expected classic, chase, top, head, animal" },
                           Case{ "--speed", "warp", "expected slow, normal, fast" },
                           Case{ "--quality", "ultra", "expected low, medium, high" },
                           Case{ "--season", "monsoon", "expected spring, summer, autumn, winter" },
                           Case{ "--animal", "unicorn", "expected rabbit, deer, bear, fox" },
                           Case{ "--mode", "party", "expected title, auto, manual, duel, showcase" },
                           Case{ "--map", "4d", "expected flat, 3d, half3d" },
                           Case{ "--board", "20", "expected 12, 18, 24" },
                           Case{ "--match", "2", "expected 1, 3, 5" },
                           Case{ "--p1", "robot", "expected human, computer" },
                           Case{ "--weather", "tornado", "expected changing, sunny" },
                           Case{ "--critter", "snail", "expected mouse, frog, hedgehog, windfall, fish" },
                           Case{ "--watch", "barn", "expected cottage, pond" },
                           Case{ "--life", "whales", "expected starlings, geese, bats, chorus" },
                           Case{ "--species", "cobra", "expected grass, python" },
                           Case{ "--bonus", "maybe", "expected on or off" },
                           Case{ "--taa", "auto", "expected on or off" },
                           Case{ "--rocks", "7", "expected 0 to 2" },
                           Case{ "--players", "3", "expected 1 to 2" },
                           Case{ "--volume", "101", "expected 0 to 100" },
                           Case{ "--fps", "-1", "expected 0 to 1000" },
                           Case{ "--bench", "-5", "expected 0 to" },
                           Case{ "--after", "soon", "invalid number" },
                           Case{ "--hour", "25", "--hour: 0 to 24" } })
        EXPECT_EXIT(parse({ c.option, c.value }), ::testing::ExitedWithCode(1), c.expected) << c.option;
}

TEST(OptionsDeathTest, FatalPrintsTheMessageAndExitsOne)
{
    EXPECT_EXIT(app::fatal("something broke"), ::testing::ExitedWithCode(1), "^Snake: something broke\n$");
}

TEST(OptionsDeathTest, UsageListsTheOptionsAndTheSettingsFile)
{
    EXPECT_EXIT(
        {
            dup2(STDERR_FILENO, STDOUT_FILENO);
            app::usage();
            std::fflush(stdout);
            std::exit(0);
        },
        ::testing::ExitedWithCode(0), "--version.*Settings are saved in [^\n]+\n");
}

TEST(OptionsDeathTest, UsageListsTheWeatherEffects)
{
    EXPECT_EXIT(
        {
            dup2(STDERR_FILENO, STDOUT_FILENO);
            app::usage();
            std::fflush(stdout);
            std::exit(0);
        },
        ::testing::ExitedWithCode(0), "storm, hail, snow.*--fog .*--frost .*--spindrift ");
}

#endif

TEST(Options, TaaOnOrOff)
{
    EXPECT_EQ(parse({ "--taa", "on" }).taa, 1);
    EXPECT_EQ(parse({ "--taa", "off" }).taa, 0);
    // A display option: no game starts for it.
    EXPECT_EQ(app::startMode(parse({ "--taa", "on" })), StartMode::Title);
}

TEST(ApplyOptions, TaaSetsItsSettingOnlyWhenGiven)
{
    Settings s;
    s.taa = 2;
    app::applyOptions(parse({}), s);
    EXPECT_EQ(s.taa, 2);
    app::applyOptions(parse({ "--taa", "off" }), s);
    EXPECT_EQ(s.taa, 0);
    app::applyOptions(parse({ "--taa", "on" }), s);
    EXPECT_EQ(s.taa, 1);
}

#if GTEST_HAS_DEATH_TEST && !defined(_WIN32)
TEST(OptionsDeathTest, UsageListsTheTaaOption)
{
    EXPECT_EXIT(parseToStderr({ "--help" }), ::testing::ExitedWithCode(0), "--taa on.off");
}
#endif
