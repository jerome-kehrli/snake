// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// The application: games, the replay, events and the frame.

#include "app/app.h"

namespace app {

void App::sfx(audio::Sound s)
{
    if (audio) audio->play(s);
}

std::string App::rulesKey() const
{
    const snake::GameConfig& c = game->config();
    char buf[96];
    std::snprintf(buf, sizeof(buf), "%d/%.2f/%d/%d/%d%s%s", c.width, c.baseSpeed, c.wrap ? 1 : 0, c.obstacles,
                  c.bonuses ? 1 : 0, c.terrain ? (c.ladders ? "/half3d" : "/3d") : "", c.players > 1 ? "/2p" : "");
    return buf;
}

void App::rememberBest()
{
    if (!game) return;
    int& b = bests[rulesKey()];
    b = std::max(b, game->best());
}

void App::newGame(bool manual)
{
    snake::GameConfig c = app::gameConfig(settings);
    c.players = players;
    newGameWith(c, manual);
}

bool App::humanPlaying() const
{
    if (!game) return false;
    for (int k = 0; k < game->players(); ++k)
        if (!game->autopilot(k)) return true;
    return false;
}

void App::startDuel()
{
    players = 2;
    showcase = false;
    matchWins[0] = matchWins[1] = 0;
    round = 1;
    newGame(false);
    game->setAutopilot(0, settings.p1Computer);
    game->setAutopilot(1, settings.p2Computer);
    game->setAutoRestart(false);   // the rounds are counted here
    game->reset();
    renderer->setSplitScreen(settings.splitScreen);
    renderer->onEvents(game->takeEvents(), *game);
    renderer->camera().setMode(playCamera);
    renderer->camera().snap();
    screen = Screen::Playing;
    setOverlay(false);
    ui.showGameHud = true;
    diary = Diary();
    startFlyover();
}

void App::endRound()
{
    const int loser = game->loser();
    if (loser >= 0) ++matchWins[1 - loser];
    const int need = settings.matchRounds / 2 + 1;
    const bool decided = settings.matchRounds <= 1 || matchWins[0] >= need || matchWins[1] >= need;
    if (decided) {
        if (humanPlaying()) {
            showGameOver();
            return;
        }
        // The computer against itself: a new match.
        matchWins[0] = matchWins[1] = 0;
        round = 1;
    } else {
        ++round;
    }
    game->reset();
    renderer->onEvents(game->takeEvents(), *game);
}

void App::updateMatchUi()
{
    ui.matchLine.clear();
    ui.roundTitle.clear();
    if (players < 2 || !game) return;
    const bool match = settings.matchRounds > 1;
    char buf[96];
    if (match) {
        std::snprintf(buf, sizeof(buf), "ROUND %d  -  %d : %d   (best of %d)", round, matchWins[0], matchWins[1], settings.matchRounds);
        ui.matchLine = buf;
    }
    if (game->state() == snake::GameState::Dying && game->loser() >= 0) {
        const int winner = 1 - game->loser();
        const int need = settings.matchRounds / 2 + 1;
        const bool decides = !match || matchWins[winner] + 1 >= need;
        std::snprintf(buf, sizeof(buf), "PLAYER %d WINS%s", winner + 1, decides ? (match ? " THE MATCH!" : "!") : " THE ROUND");
        ui.roundTitle = buf;
    }
}

void App::newGameWith(const snake::GameConfig& config, bool manual)
{
    rememberBest();
    history.clear();
    replayed = false;
    const uint32_t s = seed != 0 ? seed : static_cast<uint32_t>(std::random_device{}());
    game = std::make_unique<snake::Game>(config, s);
    game->setBest(bests[rulesKey()]);
    bestBefore = game->best();
    game->setAutopilot(!manual);
    game->setAutoRestart(!manual);
    if (manual) game->reset();   // so that the first move is a manual one too
    rulesPending = false;
    renderer->setConfig(config);
    renderer->onEvents(game->takeEvents(), *game);
}

void App::applyDisplay()
{
    if (!offscreen) {
        glfwSwapInterval(settings.vsync ? 1 : 0);
        power.set(settings.performance);
    }
    renderer->setQuality(static_cast<render::Quality>(settings.quality));
    renderer->setTaa(taaOn(settings));
}

void App::applyWeather()
{
    render::Weather& w = renderer->weather();
    if (settings.weather) {
        w.setChanging(true);
    } else {
        w.force(render::Weather::Kind::Sunny, false);
    }
}

void App::applySound()
{
    if (!audio) return;
    audio->setMuted(!settings.sound);
    audio->setVolume(static_cast<float>(settings.volume) / 100.0f);
    audio->setMusicVolume(static_cast<float>(settings.musicVolume) / 100.0f);
}

void App::applyWorld()
{
    render::Clock& c = renderer->clock();
    c.setDayCycle(settings.dayNight);
    if (!settings.dayNight) c.setHour(13.5f);
    c.setSeasonCycle(settings.seasons);
    if (!settings.seasons) c.setSeason(render::Clock::Summer);
    renderer->setSpecies(settings.species);
    renderer->setSpecies2(settings.species == 2 ? 1 : 2);   // the second player: another colour
}

void App::save()
{
    // The command line's values are for this run: they are not saved, unless
    // changed in the menus since.
    if (persist) app::saveSettings(app::mergeForSaving(fileSettings, startSettings, settings));
    saveMemory();
}

void App::saveMemory()
{
    if (!memoryPath.empty()) memory.save(memoryPath);
}

void App::startFlyover()
{
    if (!offscreen) renderer->camera().startFlyover(4.0f);
}

void App::startDiary()
{
    diary = Diary();
    diary.on = true;
    diary.w = game->config().width;
    diary.h = game->config().height;
    diary.visits.assign(static_cast<size_t>(diary.w * diary.h), 0);
    diary.levels.assign(static_cast<size_t>(diary.w * diary.h), 0);
    for (int y = 0; y < diary.h; ++y)
        for (int x = 0; x < diary.w; ++x) diary.levels[static_cast<size_t>(y * diary.w + x)] = game->board().level(x, y);
}

void App::trackDiary(const snake::GameEvents& e, float dt)
{
    if (!diary.on) return;
    auto meet = [&](const std::string& name) {
        if (std::find(diary.animals.begin(), diary.animals.end(), name) == diary.animals.end()) diary.animals.push_back(name);
    };
    static const char* kVisitor[] = { "a rabbit", "a deer", "a bear", "a fox", "the wild snake" };
    if (e.visitorComing) meet(kVisitor[static_cast<int>(e.visitorKind)]);
    if (e.foxComing) meet("a fox");
    if (e.wildSnakeComing) meet("the wild snake");
    if (e.eagleComing) meet(game->eagle().owl ? "an owl" : "an eagle");
    if (e.crowComing) meet("a crow");
    if (e.bonusSpawned && e.bonusKind == snake::FoodKind::Mouse) meet("a mouse");
    if (e.bonusSpawned && e.bonusKind == snake::FoodKind::Frog) meet("a frog");
    if (e.bonusSpawned && e.bonusKind == snake::FoodKind::Hedgehog) meet("a hedgehog");
    if (e.ate) {
        if (e.ateKind == snake::FoodKind::Golden) ++diary.golden;
        else if (e.ateKind == snake::FoodKind::Apple || e.ateKind == snake::FoodKind::Windfall) ++diary.apples;
        else ++diary.prey;
    }
    const std::string w = renderer->weather().name();
    if (std::find(diary.weathers.begin(), diary.weathers.end(), w) == diary.weathers.end()) diary.weathers.push_back(w);
    if (game->state() == snake::GameState::Playing) {
        diary.time += dt;
        diary.maxLength = std::max(diary.maxLength, game->length());
        const snake::Cell c = game->trail().front().cell;
        if (!(c == diary.lastHead)) {
            diary.lastHead = c;
            if (c.x >= 0 && c.y >= 0 && c.x < diary.w && c.y < diary.h) ++diary.visits[static_cast<size_t>(c.y * diary.w + c.x)];
            // A near miss: something deadly right next to the head.
            if (diary.nearCooldown <= 0.0f) {
                bool close = false;
                for (snake::Dir d : { snake::Dir::Up, snake::Dir::Down, snake::Dir::Left, snake::Dir::Right }) {
                    const snake::Cell n = snake::step(c, d);
                    if (game->isObstacle(n)) close = true;
                    for (const snake::Visitor* v : { &game->visitor(), &game->fox(), &game->wildSnake() })
                        if (v->active && v->kind != snake::VisitorKind::Rabbit && v->covers(n)) close = true;
                    if (game->hedgehog().active && game->hedgehog().cell == n) close = true;
                }
                if (close) {
                    ++diary.nearMisses;
                    diary.nearCooldown = 3.0f;
                }
            }
        }
        diary.nearCooldown -= dt;
    }
    if (e.died || e.won) {
        if (e.won) diary.ending = "Filled the whole board!";
        else if (e.hitWildSnake) diary.ending = "Ran into the wild snake";
        else if (e.hitVisitor) diary.ending = std::string("Ran into ") + kVisitor[static_cast<int>(game->visitor().kind)];
        else if (e.hitHedgehog) diary.ending = "Bit a hedgehog";
        else diary.ending = "Crashed";
        diary.on = false;
    }
}

void App::drawDiary(render::Hud& h, float W, float H, float s) const
{
    if (diary.w == 0 || diary.time <= 0.0f) return;
    const float pw = std::min(W * 0.30f, 240.0f * s);
    const float x = W * 0.03f, y = H * 0.10f;
    const float lh = 11.0f * s;
    std::vector<std::string> lines;
    char buf[160];
    const int secs = static_cast<int>(diary.time);
    std::snprintf(buf, sizeof(buf), "Lived %d min %02d s, longest %d", secs / 60, secs % 60, diary.maxLength);
    lines.push_back(buf);
    std::snprintf(buf, sizeof(buf), "Ate %d apple%s, %d golden, %d other", diary.apples, diary.apples == 1 ? "" : "s", diary.golden, diary.prey);
    lines.push_back(buf);
    std::snprintf(buf, sizeof(buf), "Near misses: %d", diary.nearMisses);
    lines.push_back(buf);
    auto wrapList = [&](const std::string& head, const std::vector<std::string>& items) {
        std::string line = head;
        for (size_t i = 0; i < items.size(); ++i) {
            const std::string piece = items[i] + (i + 1 < items.size() ? ", " : "");
            if (h.textWidth(line + piece, s) > pw - 12.0f * s) {
                lines.push_back(line);
                line = "  ";
            }
            line += piece;
        }
        lines.push_back(line);
    };
    wrapList("Met: ", diary.animals.empty() ? std::vector<std::string>{ "nobody" } : diary.animals);
    wrapList("Weather: ", diary.weathers);
    lines.push_back(diary.ending);
    // The minimap: the levels, and where the head went (warmer: more often).
    const float cell = std::max(2.0f, (pw - 16.0f * s) / static_cast<float>(diary.w));
    const float mapH = cell * static_cast<float>(diary.h);
    const float ph = 22.0f * s + static_cast<float>(lines.size()) * lh + mapH + 10.0f * s;
    h.panel(x, y, pw, ph, 0.6f);
    h.text(x + 8.0f * s, y + 6.0f * s, "THE STORY OF THIS GAME", s * 1.1f, glm::vec4(1.0f, 0.85f, 0.4f, 1.0f));
    float ty = y + 20.0f * s;
    for (const std::string& l : lines) {
        h.text(x + 8.0f * s, ty, l, s, glm::vec4(0.92f, 0.92f, 0.88f, 1.0f));
        ty += lh;
    }
    int most = 1;
    for (int v : diary.visits) most = std::max(most, v);
    const float mx = x + 8.0f * s, my = ty + 4.0f * s;
    for (int cy = 0; cy < diary.h; ++cy)
        for (int cx = 0; cx < diary.w; ++cx) {
            const size_t i = static_cast<size_t>(cy * diary.w + cx);
            const float lv = static_cast<float>(diary.levels[i]);
            glm::vec4 c(0.16f + 0.05f * lv, 0.30f + 0.06f * lv, 0.12f + 0.03f * lv, 0.95f);
            if (diary.visits[i] > 0) {
                const float t = std::log(1.0f + static_cast<float>(diary.visits[i])) / std::log(1.0f + static_cast<float>(most));
                c = glm::mix(glm::vec4(0.95f, 0.85f, 0.35f, 0.95f), glm::vec4(0.95f, 0.35f, 0.15f, 0.95f), t);
            }
            // (y grows downwards on the screen: the top row of the board first)
            h.rect(mx + static_cast<float>(cx) * cell, my + static_cast<float>(diary.h - 1 - cy) * cell, cell - 0.5f, cell - 0.5f, c);
        }
}

void App::setOverlay(bool on)
{
    if (on) ui.overlay = [this](render::Hud& h, float w, float hgt, float s) { menu.draw(h, w, hgt, s, time); };
    else ui.overlay = nullptr;
}

void App::startPlaying(bool manual)
{
    players = 1;
    renderer->setSplitScreen(false);
    showcase = false;
    newGame(manual);
    renderer->camera().setMode(playCamera);
    renderer->camera().snap();
    screen = Screen::Playing;
    setOverlay(false);
    ui.showGameHud = true;
    if (manual) startDiary();
    else diary = Diary();
    startFlyover();
}

const snake::Game& App::displayGame() const
{
    if (screen == Screen::Replay && replayIndex < replayFrames.size()) return replayFrames[replayIndex].first;
    return *game;
}

void App::startReplay()
{
    replayFrames.assign(history.begin(), history.end());
    history.clear();
    replayed = true;
    replayIndex = 0;
    replayTime = 0.0f;
    replayTotal = 0.0f;
    for (const auto& f : replayFrames) replayTotal += f.second;
    screen = Screen::Replay;
    renderer->camera().setMode(render::CameraMode::Portrait);
    renderer->camera().snap();
    renderer->setReplayLabel(true);
    ui.showGameHud = false;
    setOverlay(false);
}

void App::endReplay()
{
    replayFrames.clear();
    renderer->setReplayLabel(false);
    renderer->camera().setMode(playCamera);
    renderer->camera().snap();
    showGameOver();
}

void App::playEvents(const snake::GameEvents& e)
{
    if (!audio) return;
    auto at = [&](snake::Cell c) {
        return renderer->screenPan(render::cellBase(game->board(), c)) * 0.7f;
    };
    if (e.ate) {
        const audio::Sound s = e.ateKind == snake::FoodKind::Apple    ? audio::Sound::Eat
                             : e.ateKind == snake::FoodKind::Golden ? audio::Sound::Golden
                             : e.ateKind == snake::FoodKind::Fish   ? audio::Sound::Eat
                             : e.ateKind == snake::FoodKind::Frog   ? audio::Sound::Croak
                                                                    : audio::Sound::MouseCaught;
        audio->play(s, 1.0f, at(e.ateAt));
        if (e.ateKind == snake::FoodKind::Fish) audio->play(audio::Sound::Splash, 0.7f, at(e.ateAt));
    }
    if (e.bonusSpawned && e.bonusKind != snake::FoodKind::Windfall && e.bonusKind != snake::FoodKind::Hedgehog)
        audio->play(e.bonusKind == snake::FoodKind::Golden ? audio::Sound::BonusAppears
                    : e.bonusKind == snake::FoodKind::Frog ? audio::Sound::Croak
                                                           : audio::Sound::MouseAppears,
                    0.8f, at(e.bonusAt));
    if (e.bonusGone) audio->play(audio::Sound::BonusGone, 0.7f, at(e.bonusGoneAt));
    if (e.eagleComing) audio->play(game->eagle().owl ? audio::Sound::Hoot : audio::Sound::HawkCry, game->eagle().owl ? 0.6f : 0.35f, 0.0f);
    if (e.wildSnakeComing) audio->play(audio::Sound::Hiss, 0.6f, 0.0f);
    if (e.wildSnakeAte) audio->play(audio::Sound::Eat, 0.7f, at(e.wildSnakeAteAt));
    if (e.floodRising) audio->play(audio::Sound::Splash, 1.0f, 0.0f);
    if (e.visitorEnters)
        audio->play(e.visitorKind == snake::VisitorKind::Bear ? audio::Sound::Growl
                    : e.visitorKind == snake::VisitorKind::Deer ? audio::Sound::DeerCall
                                                                : audio::Sound::Thump,
                    0.8f, 0.0f);
    if (e.climbStep) audio->play(audio::Sound::Creak, 0.5f, 0.0f);
    if (e.splash) audio->play(audio::Sound::Splash, 0.8f, at(e.splashAt));
    if (e.burrow) audio->play(audio::Sound::Burrow, 0.7f, at(e.burrowAt));
    if (e.bonusSpawned && e.bonusKind != snake::FoodKind::Golden && e.bonusKind != snake::FoodKind::Windfall)
        audio->play(audio::Sound::Burrow, 0.7f, at(e.bonusAt));
    if (e.windfall) audio->play(audio::Sound::Thump, 0.6f, at(e.bonusAt));
    if (e.crowComing || e.crowScared) audio->play(audio::Sound::Caw, e.crowScared ? 0.8f : 0.5f, 0.0f);
    if (e.crowAte) audio->play(audio::Sound::Caw, 0.6f, at(e.crowAteAt));
    if (e.foxComing) audio->play(audio::Sound::Yip, 0.6f, 0.0f);
    if (e.foxCaught) audio->play(audio::Sound::MouseCaught, 0.7f, at(e.foxCaughtAt));
    if (e.bearAteApple) {
        audio->play(audio::Sound::Growl, 0.6f, at(e.bearAteAt));
        audio->play(audio::Sound::Eat, 0.8f, at(e.bearAteAt), 0.3f);
    }
    if (e.slide) audio->play(audio::Sound::Slide, 0.7f, 0.0f);
    if (e.eagleDives && !game->eagle().owl) audio->play(audio::Sound::HawkCry, 0.8f, 0.0f, 0.0f);   // the owl is silent
    // The bird's call as it seizes its prey.
    if (e.eagleCaught)
        audio->play(game->eagle().owl ? audio::Sound::Hoot : audio::Sound::HawkCry, 0.6f, at(e.eagleCaughtAt), 0.25f);
    if (e.died) audio->play(audio::Sound::Death);
    if (e.won) audio->play(audio::Sound::Win);
    if (e.newBest) audio->play(audio::Sound::NewBest, 0.8f);
}

void App::frame(float dt)
{
    time += dt;

    // The replay of a crash, in slow motion; the game itself waits.
    if (screen == Screen::Replay) {
        const float slow = dt * 0.35f;
        replayTime += slow;
        float t = 0.0f;
        replayIndex = 0;
        while (replayIndex + 1 < replayFrames.size() && t + replayFrames[replayIndex].second < replayTime) {
            t += replayFrames[replayIndex].second;
            ++replayIndex;
        }
        renderer->update(slow, displayGame());
        if (replayTime > replayTotal + 0.5f) endReplay();
        return;
    }

    // The weather plays its part: frogs in the rain, slower in the snow,
    // and lightning that sometimes strikes the board.
    render::Weather& w = renderer->weather();
    if (pendingEagle && game->mouse().age > 1.0f + 0.0f * dt) pendingEagle = !game->sendEagle();
    game->setRaining(w.rain() > 0.4f);
    game->setDownpour(w.storm() && w.kind() == render::Weather::Kind::Rain && w.rain() > 0.6f);
    game->setOrchard(memory.matureTrees());
    game->setWinter(renderer->clock().season() == render::Clock::Winter);
    {
        // The seasons change the rules a little.
        const glm::vec4 sw = renderer->clock().seasonWeights();
        const float day = renderer->clock().daylight();
        const float hour = renderer->clock().hour();
        const float afternoon = std::clamp(1.0f - std::fabs(hour - 15.0f) / 4.0f, 0.0f, 1.0f);
        const float heat = sw.y * day * afternoon * (1.0f - w.clouds());
        game->setSeasonRules(sw.w, heat, sw.y > 0.5f, sw.z * renderer->wind().strength());
        game->setNight(day < 0.3f);
        game->setDaylight(day > 0.5f);
        game->setSnowing(w.snow() > 0.4f);
        game->setFreezing(sw.w > 0.5f && w.rain() < 0.2f);
    }
    game->setSpeedFactor(1.0f - 0.18f * w.snowCover());
    if (w.takeStrike()) {
        snake::Cell cell;
        const bool onBoard = std::uniform_real_distribution<float>(0.0f, 1.0f)(boardRng) < 0.35f
                             && game->strikeBoard(&cell);
        if (onBoard) {
            const glm::vec3 at = render::cellBase(game->board(), cell);
            renderer->lightning(&at);
        } else {
            renderer->lightning(nullptr);
        }
    }

    // Keep the last moments, for the replay.
    const bool recording = screen == Screen::Playing && players == 1 && !game->autopilot() && settings.deathReplay && !replayed;
    if (recording && (game->state() == snake::GameState::Playing || game->stateTime() < 0.35f)) {
        history.emplace_back(*game, dt);
        float kept = 0.0f;
        for (const auto& f : history) kept += f.second;
        while (kept > 1.6f && history.size() > 1) {
            kept -= history.front().second;
            history.pop_front();
        }
    }

    // During the fly-over the game waits.
    if (!(screen == Screen::Playing && renderer->camera().flying())) game->update(dt);
    const snake::GameEvents events = game->takeEvents();
    if (screen == Screen::Playing) {
        memory.observe(*game, events, dt);
        if (events.died || events.won) saveMemory();
        trackDiary(events, dt);
        // A new game after a crash (watching the auto-pilot): fly over again.
        if (events.reset) startFlyover();
    }
    renderer->onEvents(events, *game);
    // The title screen is a demo: it stays quiet, apart from the wind.
    if (screen != Screen::Title) playEvents(events);
    if (events.won && !settings.goldenUnlocked && screen != Screen::Title) {
        settings.goldenUnlocked = true;   // the golden snake is earned
        save();
    }
    renderer->update(dt, *game);
    if (renderer->takeShedEvent() && audio && screen != Screen::Title) audio->play(audio::Sound::Shed, 0.8f);
    float delay = 0.0f, volume = 1.0f, pan = 0.0f;
    {
        float clinkPan = 0.0f;
        if (renderer->takeClink(&clinkPan) && audio) audio->play(audio::Sound::Clink, 0.6f, clinkPan);
    }
    if (renderer->takeThunder(&delay, &volume, &pan) && audio) audio->play(audio::Sound::Thunder, volume * 1.8f, pan, delay);   // the mixer's limiter keeps it clean
    glm::vec3 chirpAt;
    if (renderer->takeChirp(&chirpAt) && audio) audio->play(audio::Sound::Chirp, 0.35f, renderer->screenPan(chirpAt) * 0.8f);
    if (renderer->takeCry() && audio) audio->play(audio::Sound::HawkCry, 0.4f, 0.0f);
    if (renderer->takeHiss() && audio) audio->play(audio::Sound::Hiss, 0.7f, 0.0f);
    {
        // Geese far up, frogs croaking on a rainy night; the owl's branch.
        float side = 0.0f;
        if (renderer->takeHonk(&side) && audio) audio->play(audio::Sound::Honk, 0.3f, side * 0.8f);
        if (renderer->takeChorus(&side) && audio) audio->play(audio::Sound::FrogChorus, 0.45f, side * 0.7f);
        // A cow, a sheep or a horse calls, fainter far away.
        int kind = 0;
        float loud = 0.0f;
        if (renderer->takeFarmCall(&kind, &loud, &side) && audio) {
            const audio::Sound calls[3] = { audio::Sound::Moo, audio::Sound::Baa, audio::Sound::Neigh };
            audio->play(calls[kind % 3], 0.3f * loud, side * 0.8f);
        }
        float ox = 0.0f, oy = 0.0f, oz = 0.0f;
        if (renderer->owlPerch(&ox, &oy, &oz)) game->setOwlPerch(ox, oy, oz);
    }
    {
        float vol = 0.0f, pan = 0.0f;
        if (renderer->takeWingFlap(&vol, &pan) && audio) audio->play(audio::Sound::WingFlap, vol, pan);
    }
    rememberBest();

    if (screen == Screen::Showcase) updateShowcase(dt, events);

    ui.fadeOnRestart = !humanPlaying() || players > 1;
    updateMatchUi();
    if (screen == Screen::Playing && players > 1 && game->over()) {
        if (game->stateTime() >= game->config().deathDuration) endRound();
    } else if (screen == Screen::Playing && humanPlaying() && game->over()) {
        if (game->state() == snake::GameState::Dying && !replayed && settings.deathReplay && history.size() > 10
            && game->stateTime() >= 0.3f) {
            startReplay();
            return;
        }
        const float wait = game->state() == snake::GameState::Won ? 2.5f : 2.0f;
        if (game->stateTime() >= wait) showGameOver();
    }

    if (audio) {
        audio->setWind(renderer->wind().strength());
        const bool moving = screen == Screen::Playing && game->state() == snake::GameState::Playing && !game->paused();
        audio->setSlither(moving ? game->speed() / game->config().maxSpeed() : 0.0f);
        audio->setRain(w.rain());
        // Hail drums on everything: the sound again and again, overlapping.
        hailSound -= dt;
        if (w.hail() > 0.05f && hailSound <= 0.0f) {
            hailSound = 1.5f;
            const float pan = 0.4f * std::sin(time * 1.7f);
            if (screen != Screen::Title) audio->play(audio::Sound::Hail, 0.2f + 0.6f * w.hail(), pan);
        }
        const render::Renderer::Ambience place = renderer->ambience(*game);
        audio->setPlace(place.brook, place.brookPan, place.altitude, place.birdPan, place.rock);
        const float day = renderer->clock().daylight();
        audio->setAmbience(day > 0.5f && w.clouds() < 0.5f && w.rain() < 0.05f && w.snow() < 0.05f);
        const float pace = (game->speed() / game->config().baseSpeed - 1.0f) / (game->config().maxSpeedFactor - 1.0f);
        audio->setMusicMood(day, w.rain(), w.snow(), std::clamp(pace, 0.0f, 1.0f));
    }
}

} // namespace app
