// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/app/settings.h (defaults, the settings file path, save / load, clamping, gameConfig).

#include <gtest/gtest.h>

#include <algorithm>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>

#include "app/settings.h"
#include "temp_dir.h"

namespace fs = std::filesystem;
using app::Settings;

namespace {

#if defined(_WIN32)
constexpr const char* kConfigVar = "APPDATA";
constexpr const char* kFolder = "Snake";
#else
constexpr const char* kConfigVar = "XDG_CONFIG_HOME";
constexpr const char* kFolder = "snake";
#endif

void setEnv(const char* name, const std::optional<std::string>& value)
{
#if defined(_WIN32)
    _putenv_s(name, value ? value->c_str() : "");
#else
    if (value) setenv(name, value->c_str(), 1);
    else unsetenv(name);
#endif
}

// Sets an environment variable for the scope, then puts the old value back.
class EnvGuard
{
public:
    EnvGuard(const char* name, const std::optional<std::string>& value) : name_(name)
    {
        if (const char* old = std::getenv(name)) old_ = std::string(old);
        setEnv(name, value);
    }
    ~EnvGuard() { setEnv(name_, old_); }
    EnvGuard(const EnvGuard&) = delete;
    EnvGuard& operator=(const EnvGuard&) = delete;

private:
    const char* name_;
    std::optional<std::string> old_;
};

// The settings file is redirected into a temporary folder: the user's own
// settings are never read nor written.
class SettingsFile : public ::testing::Test
{
protected:
    SettingsFile() : guard_(kConfigVar, dir_.path().string()) {}

    std::string path() const { return (dir_.path() / kFolder / "settings.ini").string(); }
    void write(const std::string& text) const
    {
        fs::create_directories(dir_.path() / kFolder);
        std::ofstream out(path(), std::ios::binary);
        out << text;
    }
    std::string read() const
    {
        std::ifstream in(path(), std::ios::binary);
        std::ostringstream s;
        s << in.rdbuf();
        return s.str();
    }
    // Loads the given file over default settings.
    Settings load(const std::string& text) const
    {
        write(text);
        Settings s;
        EXPECT_TRUE(app::loadSettings(s));
        return s;
    }

    TempDir dir_;
    EnvGuard guard_;
};

void expectSame(const Settings& a, const Settings& b)
{
    EXPECT_EQ(a.boardSize, b.boardSize);
    EXPECT_EQ(a.speed, b.speed);
    EXPECT_EQ(a.map, b.map);
    EXPECT_EQ(a.wrap, b.wrap);
    EXPECT_EQ(a.obstacles, b.obstacles);
    EXPECT_EQ(a.bonuses, b.bonuses);
    EXPECT_EQ(a.animals, b.animals);
    EXPECT_EQ(a.p1Computer, b.p1Computer);
    EXPECT_EQ(a.p2Computer, b.p2Computer);
    EXPECT_EQ(a.matchRounds, b.matchRounds);
    EXPECT_EQ(a.splitScreen, b.splitScreen);
    EXPECT_EQ(a.weather, b.weather);
    EXPECT_EQ(a.dayNight, b.dayNight);
    EXPECT_EQ(a.seasons, b.seasons);
    EXPECT_EQ(a.species, b.species);
    EXPECT_EQ(a.goldenUnlocked, b.goldenUnlocked);
    EXPECT_EQ(a.deathReplay, b.deathReplay);
    EXPECT_EQ(a.sound, b.sound);
    EXPECT_EQ(a.volume, b.volume);
    EXPECT_EQ(a.musicVolume, b.musicVolume);
    EXPECT_EQ(a.quality, b.quality);
    EXPECT_EQ(a.taa, b.taa);
    EXPECT_EQ(a.vsync, b.vsync);
    EXPECT_EQ(a.frameCap, b.frameCap);
    EXPECT_EQ(a.performance, b.performance);
    EXPECT_EQ(a.fullscreen, b.fullscreen);
    EXPECT_EQ(a.windowX, b.windowX);
    EXPECT_EQ(a.windowY, b.windowY);
    EXPECT_EQ(a.windowW, b.windowW);
    EXPECT_EQ(a.windowH, b.windowH);
    EXPECT_EQ(a.camera, b.camera);
    EXPECT_EQ(a.showPath, b.showPath);
}

// Every field away from its default (and valid).
Settings nonDefault()
{
    Settings s;
    s.boardSize = 24;
    s.speed = 2;
    s.map = 0;
    s.wrap = true;
    s.obstacles = 2;
    s.bonuses = false;
    s.animals = false;
    s.p1Computer = true;
    s.p2Computer = false;
    s.matchRounds = 5;
    s.splitScreen = true;
    s.weather = false;
    s.dayNight = false;
    s.seasons = false;
    s.species = 5;
    s.goldenUnlocked = true;
    s.deathReplay = false;
    s.sound = false;
    s.volume = 33;
    s.musicVolume = 77;
    s.quality = 0;
    s.taa = 1;
    s.vsync = false;
    s.frameCap = 144;
    s.performance = false;
    s.fullscreen = true;
    s.windowX = -50;
    s.windowY = 1200;
    s.windowW = 1920;
    s.windowH = 1080;
    s.camera = 2;
    s.showPath = true;
    return s;
}

} // namespace

TEST(Settings, DefaultsAreTheDocumentedOnes)
{
    const Settings s;
    EXPECT_EQ(s.boardSize, 18);
    EXPECT_EQ(s.speed, 1);
    EXPECT_EQ(s.map, 2);
    EXPECT_FALSE(s.wrap);
    EXPECT_EQ(s.obstacles, 0);
    EXPECT_TRUE(s.bonuses);
    EXPECT_TRUE(s.animals);
    EXPECT_FALSE(s.p1Computer);
    EXPECT_TRUE(s.p2Computer);
    EXPECT_EQ(s.matchRounds, 1);
    EXPECT_FALSE(s.splitScreen);
    EXPECT_TRUE(s.weather);
    EXPECT_TRUE(s.dayNight);
    EXPECT_TRUE(s.seasons);
    EXPECT_EQ(s.species, 0);
    EXPECT_FALSE(s.goldenUnlocked);
    EXPECT_TRUE(s.deathReplay);
    EXPECT_TRUE(s.sound);
    EXPECT_EQ(s.volume, 80);
    EXPECT_EQ(s.musicVolume, 50);
    EXPECT_EQ(s.quality, 2);
    EXPECT_TRUE(s.vsync);
    EXPECT_EQ(s.frameCap, 0);
    EXPECT_TRUE(s.performance);
    EXPECT_FALSE(s.fullscreen);
    EXPECT_EQ(s.windowX, -1);
    EXPECT_EQ(s.windowY, -1);
    EXPECT_EQ(s.windowW, 1280);
    EXPECT_EQ(s.windowH, 720);
    EXPECT_EQ(s.camera, 1);
    EXPECT_FALSE(s.showPath);
}

TEST_F(SettingsFile, PathIsInTheConfigFolder)
{
    EXPECT_EQ(fs::path(app::settingsPath()), dir_.path() / kFolder / "settings.ini");
}

#if !defined(_WIN32)
TEST(SettingsPath, FallsBackToHomeDotConfigWithoutXdg)
{
    TempDir home;
    EnvGuard xdg("XDG_CONFIG_HOME", std::string());   // empty counts as unset
    EnvGuard h("HOME", home.path().string());
    EXPECT_EQ(fs::path(app::settingsPath()), home.path() / ".config" / "snake" / "settings.ini");
}

TEST(SettingsPath, FallsBackToTheCurrentFolderWithoutHome)
{
    EnvGuard xdg("XDG_CONFIG_HOME", std::nullopt);
    EnvGuard h("HOME", std::nullopt);
    EXPECT_EQ(app::settingsPath(), "snake_settings.ini");
}
#else
TEST(SettingsPath, FallsBackToTheCurrentFolderWithoutAppData)
{
    EnvGuard a("APPDATA", std::nullopt);
    EXPECT_EQ(app::settingsPath(), "snake_settings.ini");
}
#endif

TEST_F(SettingsFile, MissingFileKeepsTheDefaultsAndReturnsFalse)
{
    Settings s;
    EXPECT_FALSE(app::loadSettings(s));
    expectSame(s, Settings());
}

TEST_F(SettingsFile, MissingFileKeepsWhatWasAlreadyThere)
{
    Settings s = nonDefault();
    EXPECT_FALSE(app::loadSettings(s));
    expectSame(s, nonDefault());
}

TEST_F(SettingsFile, SaveCreatesTheFolderAndTheFile)
{
    ASSERT_FALSE(fs::exists(dir_.path() / kFolder));
    EXPECT_TRUE(app::saveSettings(Settings()));
    EXPECT_TRUE(fs::is_regular_file(path()));
}

TEST_F(SettingsFile, DefaultsRoundTrip)
{
    ASSERT_TRUE(app::saveSettings(Settings()));
    Settings s = nonDefault();
    ASSERT_TRUE(app::loadSettings(s));
    expectSame(s, Settings());
}

TEST_F(SettingsFile, EveryFieldRoundTrips)
{
    ASSERT_TRUE(app::saveSettings(nonDefault()));
    Settings s;
    ASSERT_TRUE(app::loadSettings(s));
    expectSame(s, nonDefault());
}

TEST_F(SettingsFile, SaveOverwritesThePreviousFile)
{
    ASSERT_TRUE(app::saveSettings(nonDefault()));
    ASSERT_TRUE(app::saveSettings(Settings()));
    Settings s = nonDefault();
    ASSERT_TRUE(app::loadSettings(s));
    expectSame(s, Settings());
}

TEST_F(SettingsFile, FileIsReadableKeyValueText)
{
    Settings s;
    s.boardSize = 12;
    s.wrap = true;
    ASSERT_TRUE(app::saveSettings(s));
    // Text mode: \r\n line ends on Windows, \n elsewhere.
    std::string text = read();
    text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
    EXPECT_EQ(text.rfind("# Snake settings\n", 0), 0u);
    EXPECT_NE(text.find("\nboard=12\n"), std::string::npos);
    EXPECT_NE(text.find("\nwrap=1\n"), std::string::npos);
    EXPECT_NE(text.find("\nshow_path=0\n"), std::string::npos);
}

TEST_F(SettingsFile, SaveFailsWhenTheFolderCannotBeCreated)
{
    // A plain file where the config folder should be.
    const fs::path blocker = dir_.path() / "blocker";
    { std::ofstream(blocker.string()) << "x"; }
    EnvGuard g(kConfigVar, blocker.string());
    EXPECT_FALSE(app::saveSettings(Settings()));
}

TEST_F(SettingsFile, MissingKeysKeepTheirValue)
{
    Settings s = nonDefault();
    write("speed=0\n");
    ASSERT_TRUE(app::loadSettings(s));
    Settings expected = nonDefault();
    expected.speed = 0;
    expectSame(s, expected);
}

TEST_F(SettingsFile, CommentsUnknownKeysAndGarbageAreIgnored)
{
    const Settings s = load("# board=12\n"
                            "\n"
                            "garbage line without equal sign\n"
                            "unknown_key=42\n"
                            "=7\n"
                            "speed=2\n"
                            "\x01\x02\xff\n"
                            "volume=10\n");
    Settings expected;
    expected.speed = 2;
    expected.volume = 10;
    expectSame(s, expected);
}

TEST_F(SettingsFile, KeysAreCaseAndSpaceSensitive)
{
    const Settings s = load("Board=12\n board=12\nboard =12\n");
    EXPECT_EQ(s.boardSize, 18);
}

TEST_F(SettingsFile, TrailingSpacesAndWindowsLineEndingsAreAccepted)
{
    const Settings s = load("board=24 \r\nvolume=5\r\nwrap=1  \r\n");
    EXPECT_EQ(s.boardSize, 24);
    EXPECT_EQ(s.volume, 5);
    EXPECT_TRUE(s.wrap);
}

TEST_F(SettingsFile, TheLastValueOfAKeyWins)
{
    const Settings s = load("volume=10\nvolume=20\n");
    EXPECT_EQ(s.volume, 20);
}

TEST_F(SettingsFile, BooleansAcceptOneAndTrueOnly)
{
    EXPECT_TRUE(load("wrap=1\n").wrap);
    EXPECT_TRUE(load("wrap=true\n").wrap);
    EXPECT_FALSE(load("wrap=yes\n").wrap);
    EXPECT_FALSE(load("wrap=TRUE\n").wrap);
    EXPECT_FALSE(load("bonuses=0\n").bonuses);
    EXPECT_FALSE(load("bonuses=\n").bonuses);
}

TEST_F(SettingsFile, BoardSizeMustBeOneOfTheThreeSizes)
{
    EXPECT_EQ(load("board=12\n").boardSize, 12);
    EXPECT_EQ(load("board=24\n").boardSize, 24);
    EXPECT_EQ(load("board=13\n").boardSize, 18);
    EXPECT_EQ(load("board=20\n").boardSize, 18);
    EXPECT_EQ(load("board=5\n").boardSize, 12);     // clamped to 12 first
    EXPECT_EQ(load("board=1000\n").boardSize, 24);  // clamped to 24 first
    EXPECT_EQ(load("board=abc\n").boardSize, 12);   // atoi: 0, clamped
}

TEST_F(SettingsFile, MatchRoundsMustBeOneThreeOrFive)
{
    EXPECT_EQ(load("match_rounds=3\n").matchRounds, 3);
    EXPECT_EQ(load("match_rounds=5\n").matchRounds, 5);
    EXPECT_EQ(load("match_rounds=2\n").matchRounds, 1);
    EXPECT_EQ(load("match_rounds=4\n").matchRounds, 1);
    EXPECT_EQ(load("match_rounds=99\n").matchRounds, 5);
    EXPECT_EQ(load("match_rounds=-3\n").matchRounds, 1);
}

TEST_F(SettingsFile, IntegersAreClampedToTheirRange)
{
    const Settings lo = load("speed=-5\nmap=-1\nobstacles=-2\nspecies=-1\nmusic_volume=-10\nvolume=-1\n"
                             "quality=-3\nframe_cap=-60\nwindow_x=-999999\nwindow_y=-999999\nwindow_w=10\n"
                             "window_h=10\ncamera=-1\n");
    EXPECT_EQ(lo.speed, 0);
    EXPECT_EQ(lo.map, 0);
    EXPECT_EQ(lo.obstacles, 0);
    EXPECT_EQ(lo.species, 0);
    EXPECT_EQ(lo.musicVolume, 0);
    EXPECT_EQ(lo.volume, 0);
    EXPECT_EQ(lo.quality, 0);
    EXPECT_EQ(lo.frameCap, 0);
    EXPECT_EQ(lo.windowX, -100000);
    EXPECT_EQ(lo.windowY, -100000);
    EXPECT_EQ(lo.windowW, 320);
    EXPECT_EQ(lo.windowH, 240);
    EXPECT_EQ(lo.camera, 0);

    const Settings hi = load("speed=9\nmap=9\nobstacles=9\nspecies=4\nmusic_volume=500\nvolume=101\n"
                             "quality=9\nframe_cap=5000\nwindow_x=999999\nwindow_y=999999\nwindow_w=99999\n"
                             "window_h=99999\ncamera=9\n");
    EXPECT_EQ(hi.speed, 2);
    EXPECT_EQ(hi.map, 2);
    EXPECT_EQ(hi.obstacles, 2);
    EXPECT_EQ(hi.species, 4);
    EXPECT_EQ(hi.musicVolume, 100);
    EXPECT_EQ(hi.volume, 100);
    EXPECT_EQ(hi.quality, 2);
    EXPECT_EQ(hi.frameCap, 1000);
    EXPECT_EQ(hi.windowX, 100000);
    EXPECT_EQ(hi.windowY, 100000);
    EXPECT_EQ(hi.windowW, 16384);
    EXPECT_EQ(hi.windowH, 16384);
    EXPECT_EQ(hi.camera, 2);
}

TEST_F(SettingsFile, GoldenSnakeNeedsToBeUnlocked)
{
    EXPECT_EQ(load("species=5\n").species, 0);
    EXPECT_EQ(load("species=5\ngolden_unlocked=0\n").species, 0);
    EXPECT_EQ(load("species=5\ngolden_unlocked=1\n").species, 5);
    EXPECT_EQ(load("golden_unlocked=1\nspecies=5\n").species, 5);   // order in the file does not matter
    EXPECT_EQ(load("species=9\ngolden_unlocked=1\n").species, 5);
    EXPECT_EQ(load("species=3\n").species, 3);
}

TEST_F(SettingsFile, EmptyFileLoadsTheDefaults)
{
    const Settings s = load("");
    expectSame(s, Settings());
}

TEST(SettingsGameConfig, DefaultsGiveTheHalf3dBoardAtNormalSpeed)
{
    const snake::GameConfig c = app::gameConfig(Settings());
    EXPECT_EQ(c.width, 18);
    EXPECT_EQ(c.height, 18);
    EXPECT_FLOAT_EQ(c.baseSpeed, 2.5f);
    EXPECT_TRUE(c.terrain);
    EXPECT_TRUE(c.ladders);
    EXPECT_FALSE(c.wrap);
    EXPECT_EQ(c.obstacles, 0);
    EXPECT_TRUE(c.bonuses);
    EXPECT_TRUE(c.visitors);
}

TEST(SettingsGameConfig, BoardSizeGivesASquareBoard)
{
    for (int n : { 12, 18, 24 }) {
        Settings s;
        s.boardSize = n;
        const snake::GameConfig c = app::gameConfig(s);
        EXPECT_EQ(c.width, n);
        EXPECT_EQ(c.height, n);
    }
}

TEST(SettingsGameConfig, SpeedsIncreaseAndAreClamped)
{
    Settings s;
    float speeds[3];
    for (int i = 0; i < 3; ++i) {
        s.speed = i;
        speeds[i] = app::gameConfig(s).baseSpeed;
    }
    EXPECT_FLOAT_EQ(speeds[0], 2.0f);
    EXPECT_FLOAT_EQ(speeds[1], 2.5f);
    EXPECT_FLOAT_EQ(speeds[2], 3.2f);
    s.speed = -4;
    EXPECT_FLOAT_EQ(app::gameConfig(s).baseSpeed, 2.0f);
    s.speed = 17;
    EXPECT_FLOAT_EQ(app::gameConfig(s).baseSpeed, 3.2f);
}

TEST(SettingsGameConfig, MapSelectsTerrainAndLadders)
{
    Settings s;
    s.map = 0;
    EXPECT_FALSE(app::gameConfig(s).terrain);
    EXPECT_FALSE(app::gameConfig(s).ladders);
    s.map = 1;
    EXPECT_TRUE(app::gameConfig(s).terrain);
    EXPECT_FALSE(app::gameConfig(s).ladders);
    s.map = 2;
    EXPECT_TRUE(app::gameConfig(s).terrain);
    EXPECT_TRUE(app::gameConfig(s).ladders);
}

TEST(SettingsGameConfig, WrapOnlyOnTheFlatMap)
{
    Settings s;
    s.wrap = true;
    for (int map : { 0, 1, 2 }) {
        s.map = map;
        EXPECT_EQ(app::gameConfig(s).wrap, map == 0) << map;
    }
    s.wrap = false;
    s.map = 0;
    EXPECT_FALSE(app::gameConfig(s).wrap);
}

TEST(SettingsGameConfig, ObstacleCountGrowsWithTheBoardAndTheSetting)
{
    Settings s;
    s.boardSize = 18;   // 324 cells
    s.obstacles = 0;
    EXPECT_EQ(app::gameConfig(s).obstacles, 0);
    s.obstacles = 1;
    EXPECT_EQ(app::gameConfig(s).obstacles, 324 * 25 / 1000 + 1);
    s.obstacles = 2;
    EXPECT_EQ(app::gameConfig(s).obstacles, 324 * 6 / 100);
    for (int level : { 1, 2 }) {
        s.obstacles = level;
        s.boardSize = 12;
        const int small = app::gameConfig(s).obstacles;
        s.boardSize = 24;
        const int big = app::gameConfig(s).obstacles;
        EXPECT_GT(big, small) << level;
        EXPECT_GT(small, 0) << level;
    }
    s.boardSize = 12;
    s.obstacles = 1;
    const int few = app::gameConfig(s).obstacles;
    s.obstacles = 2;
    EXPECT_GT(app::gameConfig(s).obstacles, few);
}

TEST(SettingsGameConfig, BonusesAndAnimalsAreCopied)
{
    Settings s;
    s.bonuses = false;
    s.animals = false;
    EXPECT_FALSE(app::gameConfig(s).bonuses);
    EXPECT_FALSE(app::gameConfig(s).visitors);
    s.bonuses = true;
    EXPECT_TRUE(app::gameConfig(s).bonuses);
    EXPECT_FALSE(app::gameConfig(s).visitors);
}

// --- What is saved after a run started with command line options ------------

TEST(SettingsMerge, CommandLineValuesAreNotSaved)
{
    Settings file;
    file.boardSize = 18;
    file.camera = 1;
    Settings atStart = file;
    atStart.boardSize = 12;    // --board 12
    atStart.camera = 2;        // --camera top
    const Settings now = atStart;   // nothing changed during the run
    const Settings out = app::mergeForSaving(file, atStart, now);
    EXPECT_EQ(out.boardSize, 18);
    EXPECT_EQ(out.camera, 1);
}

TEST(SettingsMerge, ChangesMadeDuringTheRunAreSaved)
{
    Settings file;
    Settings atStart = file;
    atStart.boardSize = 12;    // --board 12 ...
    Settings now = atStart;
    now.boardSize = 24;        // ... then 24 chosen in the options
    now.volume = 30;           // and the volume changed
    const Settings out = app::mergeForSaving(file, atStart, now);
    EXPECT_EQ(out.boardSize, 24);
    EXPECT_EQ(out.volume, 30);
}

TEST(SettingsMerge, WithoutCommandLineEverythingIsSaved)
{
    Settings file;
    Settings now = file;
    now.species = 4;
    now.windowW = 1600;
    now.musicVolume = 10;
    const Settings out = app::mergeForSaving(file, file, now);
#define SNAKE_SAME(f) EXPECT_EQ(out.f, now.f) << #f;
    SNAKE_SETTINGS_FIELDS(SNAKE_SAME)
#undef SNAKE_SAME
}

// --- Temporal anti-aliasing -------------------------------------------------

TEST(SettingsTaa, OffByDefault)
{
    Settings s;
    EXPECT_EQ(s.taa, 0);
    for (int q = 0; q < 3; ++q) {
        s.quality = q;
        EXPECT_FALSE(app::taaOn(s)) << q;
    }
}

TEST(SettingsTaa, AutoFollowsTheQuality)
{
    Settings s;
    s.taa = 2;
    s.quality = 2;
    EXPECT_TRUE(app::taaOn(s));
    s.quality = 1;
    EXPECT_TRUE(app::taaOn(s));
    s.quality = 0;
    EXPECT_FALSE(app::taaOn(s));
}

TEST(SettingsTaa, OnAndOffWhateverTheQuality)
{
    Settings s;
    for (int q = 0; q < 3; ++q) {
        s.quality = q;
        s.taa = 1;
        EXPECT_TRUE(app::taaOn(s)) << q;
        s.taa = 0;
        EXPECT_FALSE(app::taaOn(s)) << q;
    }
}

TEST_F(SettingsFile, TaaIsSavedAndClamped)
{
    EXPECT_EQ(load("taa=0\n").taa, 0);
    EXPECT_EQ(load("taa=1\n").taa, 1);
    EXPECT_EQ(load("taa=-4\n").taa, 0);
    EXPECT_EQ(load("taa=7\n").taa, 2);
    EXPECT_EQ(load("quality=1\n").taa, 0);   // missing: the default
    EXPECT_EQ(load("taa=2\n").taa, 2);
}
