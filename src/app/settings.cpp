// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#include "app/settings.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace app {

namespace fs = std::filesystem;

std::string settingsPath()
{
#if defined(_WIN32)
    const char* base = std::getenv("APPDATA");
    if (!base || !*base) return "snake_settings.ini";
    return (fs::path(base) / "Snake" / "settings.ini").string();
#else
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg) return (fs::path(xdg) / "snake" / "settings.ini").string();
    const char* home = std::getenv("HOME");
    if (!home || !*home) return "snake_settings.ini";
    return (fs::path(home) / ".config" / "snake" / "settings.ini").string();
#endif
}

bool loadSettings(Settings& s)
{
    std::ifstream in(fs::u8path(settingsPath()));
    if (!in) return false;
    std::map<std::string, std::string> kv;
    std::string line;
    while (std::getline(in, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos || line[0] == '#') continue;
        std::string k = line.substr(0, eq);
        std::string v = line.substr(eq + 1);
        while (!v.empty() && (v.back() == '\r' || v.back() == ' ')) v.pop_back();
        kv[k] = v;
    }
    auto getInt = [&](const char* k, int& out, int lo, int hi) {
        auto it = kv.find(k);
        if (it == kv.end()) return;
        out = std::clamp(std::atoi(it->second.c_str()), lo, hi);
    };
    auto getBool = [&](const char* k, bool& out) {
        auto it = kv.find(k);
        if (it != kv.end()) out = it->second == "1" || it->second == "true";
    };
    getInt("board", s.boardSize, 12, 24);
    if (s.boardSize != 12 && s.boardSize != 18 && s.boardSize != 24) s.boardSize = 18;
    getInt("speed", s.speed, 0, 2);
    getInt("map", s.map, 0, 2);
    getBool("wrap", s.wrap);
    getInt("obstacles", s.obstacles, 0, 2);
    getBool("bonuses", s.bonuses);
    getBool("animals", s.animals);
    getBool("p1_computer", s.p1Computer);
    getBool("p2_computer", s.p2Computer);
    getInt("match_rounds", s.matchRounds, 1, 5);
    if (s.matchRounds != 1 && s.matchRounds != 3 && s.matchRounds != 5) s.matchRounds = 1;
    getBool("split_screen", s.splitScreen);
    getBool("weather", s.weather);
    getBool("day_night", s.dayNight);
    getBool("seasons", s.seasons);
    getInt("species", s.species, 0, 5);
    getBool("golden_unlocked", s.goldenUnlocked);
    if (s.species == 5 && !s.goldenUnlocked) s.species = 0;
    getBool("death_replay", s.deathReplay);
    getInt("music_volume", s.musicVolume, 0, 100);
    getBool("sound", s.sound);
    getInt("volume", s.volume, 0, 100);
    getInt("quality", s.quality, 0, 2);
    getInt("taa", s.taa, 0, 2);
    getBool("vsync", s.vsync);
    getBool("performance", s.performance);
    getInt("frame_cap", s.frameCap, 0, 1000);
    getBool("fullscreen", s.fullscreen);
    getInt("window_x", s.windowX, -100000, 100000);
    getInt("window_y", s.windowY, -100000, 100000);
    getInt("window_w", s.windowW, 320, 16384);
    getInt("window_h", s.windowH, 240, 16384);
    getInt("camera", s.camera, 0, 2);
    getBool("show_path", s.showPath);
    return true;
}

bool saveSettings(const Settings& s)
{
    const fs::path path = fs::u8path(settingsPath());
    std::error_code ec;
    if (path.has_parent_path()) fs::create_directories(path.parent_path(), ec);
    std::ostringstream o;
    o << "# Snake settings\n"
      << "board=" << s.boardSize << "\n"
      << "speed=" << s.speed << "\n"
      << "map=" << s.map << "\n"
      << "wrap=" << (s.wrap ? 1 : 0) << "\n"
      << "obstacles=" << s.obstacles << "\n"
      << "bonuses=" << (s.bonuses ? 1 : 0) << "\n"
      << "animals=" << (s.animals ? 1 : 0) << "\n"
      << "p1_computer=" << (s.p1Computer ? 1 : 0) << "\n"
      << "p2_computer=" << (s.p2Computer ? 1 : 0) << "\n"
      << "match_rounds=" << s.matchRounds << "\n"
      << "split_screen=" << (s.splitScreen ? 1 : 0) << "\n"
      << "weather=" << (s.weather ? 1 : 0) << "\n"
      << "day_night=" << (s.dayNight ? 1 : 0) << "\n"
      << "seasons=" << (s.seasons ? 1 : 0) << "\n"
      << "species=" << s.species << "\n"
      << "golden_unlocked=" << (s.goldenUnlocked ? 1 : 0) << "\n"
      << "death_replay=" << (s.deathReplay ? 1 : 0) << "\n"
      << "music_volume=" << s.musicVolume << "\n"
      << "sound=" << (s.sound ? 1 : 0) << "\n"
      << "volume=" << s.volume << "\n"
      << "quality=" << s.quality << "\n"
      << "taa=" << s.taa << "\n"
      << "vsync=" << (s.vsync ? 1 : 0) << "\n"
      << "performance=" << (s.performance ? 1 : 0) << "\n"
      << "frame_cap=" << s.frameCap << "\n"
      << "fullscreen=" << (s.fullscreen ? 1 : 0) << "\n"
      << "window_x=" << s.windowX << "\n"
      << "window_y=" << s.windowY << "\n"
      << "window_w=" << s.windowW << "\n"
      << "window_h=" << s.windowH << "\n"
      << "camera=" << s.camera << "\n"
      << "show_path=" << (s.showPath ? 1 : 0) << "\n";
    std::ofstream out(path);
    if (!out) return false;
    out << o.str();
    return static_cast<bool>(out);
}

snake::GameConfig gameConfig(const Settings& s)
{
    snake::GameConfig c;
    c.width = c.height = s.boardSize;
    const float speeds[3] = { 2.0f, 2.5f, 3.2f };
    c.baseSpeed = speeds[std::clamp(s.speed, 0, 2)];
    c.terrain = s.map != 0;
    c.ladders = s.map == 2;
    c.wrap = s.wrap && s.map == 0;
    const int cells = c.width * c.height;
    c.obstacles = s.obstacles == 0 ? 0 : (s.obstacles == 1 ? cells * 25 / 1000 + 1 : cells * 6 / 100);
    c.bonuses = s.bonuses;
    c.visitors = s.animals;
    return c;
}

bool taaOn(const Settings& s)
{
    return s.taa == 1 || (s.taa == 2 && s.quality >= 1);
}

Settings mergeForSaving(const Settings& file, const Settings& atStart, const Settings& now)
{
    Settings out = file;
#define SNAKE_MERGE(f) if (!(now.f == atStart.f)) out.f = now.f;
    SNAKE_SETTINGS_FIELDS(SNAKE_MERGE)
#undef SNAKE_MERGE
    return out;
}

} // namespace app
