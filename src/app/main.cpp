// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Snake: a snake finding its way to the apples on its own, or under your
// control. Started in 2010 to learn OpenGL, rewritten in 2026 for modern
// OpenGL (3.3 core profile).

#include <algorithm>
#include <chrono>
#include <csignal>
#include <filesystem>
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

#include "app/app.h"
#include "app/image_writer.h"
#include "app/options.h"
#include "app/menu.h"
#include "app/settings.h"
#include "audio/audio.h"
#include "game/game.h"
#include "render/gl.h"
#include "app/gl_fallback.h"
#include "render/hud.h"
#include "render/renderer.h"
#include "render/gpu_profile.h"
#include "app/recorder.h"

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

namespace {

using app::App;
using app::fatal;
using app::parse;
using app::usage;
using app::Options;
using app::Screen;

const char* const kTitle = "Snake - by Jerome Kehrli (2010-2026)";


// --- command line --------------------------------------------------------------

// --- the application -------------------------------------------------------------

App* appOf(GLFWwindow* w) { return static_cast<App*>(glfwGetWindowUserPointer(w)); }

void keyCallback(GLFWwindow* w, int key, int /*scancode*/, int action, int mods)
{
    if (action == GLFW_PRESS || (action == GLFW_REPEAT && appOf(w)->inMenu())) appOf(w)->onKey(key, mods);
}

void scrollCallback(GLFWwindow* w, double /*dx*/, double dy)
{
    if (!appOf(w)->inMenu()) appOf(w)->renderer->camera().zoom(static_cast<float>(dy));
}

void cursorCallback(GLFWwindow* w, double, double) { appOf(w)->onMouseMove(); }

void mouseButtonCallback(GLFWwindow* w, int button, int action, int /*mods*/)
{
    if (action == GLFW_PRESS) appOf(w)->onMouseButton(button);
}

std::string g_lastGlfwError;

void errorCallback(int code, const char* description)
{
    std::fprintf(stderr, "GLFW error %d: %s\n", code, description);
    g_lastGlfwError = description ? description : "";
}

// Why no OpenGL 3.3 window could be made: what the driver offers instead,
// from a hidden window with no version asked, and what usually causes it.
std::string noGl33Message()
{
    const std::string why = g_lastGlfwError;
    std::string version, renderer;
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    if (GLFWwindow* probe = glfwCreateWindow(64, 64, "probe", nullptr, nullptr)) {
        glfwMakeContextCurrent(probe);
        using GetString = const unsigned char* (*)(unsigned int);
        if (auto get = reinterpret_cast<GetString>(glfwGetProcAddress("glGetString"))) {
            if (const unsigned char* v = get(GL_VERSION)) version = reinterpret_cast<const char*>(v);
            if (const unsigned char* r = get(GL_RENDERER)) renderer = reinterpret_cast<const char*>(r);
        }
        glfwMakeContextCurrent(nullptr);
        glfwDestroyWindow(probe);
    }

    std::string m = "Cannot create an OpenGL 3.3 window: this computer's graphics driver does not offer it.\n\n";
    if (!renderer.empty()) m += "The driver found: OpenGL " + version + " on " + renderer + ".\n";
    if (!why.empty()) m += "Reason given: " + why + "\n";
    m += "\n";
    if (renderer.find("GDI Generic") != std::string::npos || renderer.find("Basic Render") != std::string::npos) {
        m += "That is Windows' own OpenGL 1.1, used when no graphics card driver provides OpenGL. "
             "It happens:\n"
             "  - in a virtual machine without 3D acceleration (turn it on in the VM settings),\n"
             "  - over Remote Desktop,\n"
             "  - when the card runs on \"Microsoft Basic Display Adapter\" (install the card maker's driver),\n"
             "  - on Windows on ARM: install the \"OpenCL, OpenGL, and Vulkan Compatibility Pack\" "
             "from the Microsoft Store.";
    } else {
        m += "Please install the latest driver from the graphics card maker (AMD, NVIDIA or Intel).";
    }
    return m;
}

// Multisampled offscreen target, for the screenshot mode.
struct Offscreen
{
    GLuint fbo = 0, color = 0;

    void create(int w, int h)
    {
        glGenFramebuffers(1, &fbo);
        glGenRenderbuffers(1, &color);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glBindRenderbuffer(GL_RENDERBUFFER, color);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) fatal("offscreen framebuffer incomplete");
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    std::vector<uint8_t> read(int w, int h)
    {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
        std::vector<uint8_t> pixels(static_cast<size_t>(w) * static_cast<size_t>(h) * 3);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return pixels;
    }
};

// Puts the window back where it was, if that place is still on a screen.
void placeWindow(GLFWwindow* window, int x, int y)
{
    if (x == -1 && y == -1) return;
    int count = 0;
    GLFWmonitor** monitors = glfwGetMonitors(&count);
    for (int i = 0; i < count; ++i) {
        int mx = 0, my = 0, mw = 0, mh = 0;
        glfwGetMonitorWorkarea(monitors[i], &mx, &my, &mw, &mh);
        if (x + 40 >= mx && y + 20 >= my && x + 40 < mx + mw && y + 20 < my + mh) {
            glfwSetWindowPos(window, x, y);
            return;
        }
    }
}

} // namespace

// Set by Ctrl+C while recording a video.
volatile std::sig_atomic_t g_stopRecording = 0;

int main(int argc, char** argv)
{
    const Options opt = parse(argc, argv);
    if (!opt.dumpSounds.empty()) return audio::Audio::writeSounds(opt.dumpSounds) ? 0 : 1;
    const bool recording = !opt.record.empty();
    const bool offscreen = !opt.screenshot.empty() || recording;

    // Settings: from the file, then the command line on top (for this run
    // only: what is saved at the end keeps the file's values for them).
    app::Settings fileSettings;
    const bool persist = !offscreen && !opt.noSettings;
    if (persist) app::loadSettings(fileSettings);
    app::Settings settings = fileSettings;
    app::applyOptions(opt, settings);
    const int width = opt.width > 0 ? opt.width : (offscreen ? 1280 : settings.windowW);
    const int height = opt.height > 0 ? opt.height : (offscreen ? 720 : settings.windowH);

    glfwSetErrorCallback(errorCallback);
    if (!app::loadMesaIfAsked()) fatal("Cannot load Mesa's OpenGL (mesa\\opengl32.dll next to the game).");
    if (!glfwInit()) fatal("Cannot initialise the window system (GLFW).");

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    glfwWindowHint(GLFW_SAMPLES, 0);   // the scene is multisampled offscreen
    glfwWindowHint(GLFW_VISIBLE, offscreen ? GLFW_FALSE : GLFW_TRUE);

    GLFWwindow* window = glfwCreateWindow(width, height, kTitle, nullptr, nullptr);
    if (!window) {
        // No OpenGL 3.3 from the driver: start again on Mesa, if it is there.
        std::string message = noGl33Message();
        glfwTerminate();
        const int code = app::relaunchOnMesa();
        if (code >= 0) return code;
        if (app::onMesa()) message += "\n\n(Mesa's OpenGL, the fallback, did not work either.)";
        fatal(message);
    }
    if (!offscreen && opt.width <= 0) placeWindow(window, settings.windowX, settings.windowY);
    glfwMakeContextCurrent(window);

    const char* missing = nullptr;
    if (!gl::load(glfwGetProcAddress, &missing))
        fatal(std::string("The OpenGL driver lacks the function ") + (missing ? missing : "?"));

    const char* glRenderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    std::printf("Snake %s - OpenGL %s on %s%s\n", SNAKE_VERSION,
                reinterpret_cast<const char*>(glGetString(GL_VERSION)), glRenderer,
                app::onMesa() ? " (Mesa, the fallback)" : "");
    // Drawn by the processor: the low quality, unless one was asked for. As
    // with any command line value, it is not saved.
    if (app::onMesa() && app::softwareRenderer(glRenderer) && opt.quality < 0) settings.quality = 0;
    if (app::onMesa() && !offscreen) {
        glfwSetWindowTitle(window, (std::string(kTitle) + " - OpenGL by Mesa ("
                                    + (glRenderer ? glRenderer : "?") + ")").c_str());
    }

    // Owned by a pointer so that it is destroyed while the GL context lives.
    auto rendererPtr = std::make_unique<render::Renderer>();
    render::Renderer& renderer = *rendererPtr;
    try {
        renderer.init(app::gameConfig(settings), static_cast<render::Quality>(settings.quality));
    } catch (const std::exception& e) {
        fatal(e.what());
    }
    renderer.setViewportSize(width, height);

    std::unique_ptr<audio::Audio> sound;
    if (recording) {
        // The sound of the video: mixed here, frame by frame, not played.
        sound = std::make_unique<audio::Audio>();
        sound->initOffline(48000);
    } else if (!offscreen) {
        sound = std::make_unique<audio::Audio>();
        if (!sound->init()) sound.reset();
    }

    App app;
    app.window = window;
    app.settings = settings;
    app.fileSettings = fileSettings;
    app.startSettings = settings;
    app.persist = persist;
    if (persist) {
        // The world memory lives next to the settings.
        app.memoryPath = (std::filesystem::path(app::settingsPath()).parent_path() / "world.ini").string();
        app.memory.load(app.memoryPath);
    }
    if (!opt.world.empty()) app.memory.load(opt.world);
    renderer.setMemory(&app.memory);
    app.offscreen = offscreen;
    app.seed = opt.seed;
    app.renderer = &renderer;
    app.audio = sound.get();
    app.ui.showPath = settings.showPath;
    app.playCamera = static_cast<render::CameraMode>(opt.camera >= 0 ? std::min(opt.camera, 3) : settings.camera);
    app.windowedW = settings.windowW;
    app.windowedH = settings.windowH;
    glfwGetWindowPos(window, &app.windowedX, &app.windowedY);
    glfwSetWindowUserPointer(window, &app);
    app.applySound();
    app.applyDisplay();
    app.applyWeather();
    app.applyWorld();
    if (opt.hour >= 0.0f) {
        renderer.clock().setHour(opt.hour);
        renderer.clock().setDayCycle(false);
    }
    if (opt.season >= 0) {
        renderer.clock().setSeason(static_cast<render::Clock::Season>(opt.season));
        renderer.clock().setSeasonCycle(false);
    }
    if (!opt.weather.empty() && opt.weather != "changing") {
        using K = render::Weather::Kind;
        const K k = opt.weather == "cloudy" ? K::Cloudy : opt.weather == "windy" ? K::Windy
                  : opt.weather == "rain" || opt.weather == "storm" ? K::Rain
                  : opt.weather == "snow" ? K::Snow : opt.weather == "clearing" ? K::Clearing : K::Sunny;
        renderer.weather().force(k, true, opt.weather == "storm");
        if (opt.weather == "hail") renderer.weather().forceHail(true);
    }
    if (opt.fog) renderer.weatherFx().forceFog();
    if (opt.frost) renderer.weatherFx().forceFrost();
    if (opt.spindrift) {
        // Winter, the snow lying on the walls, and the wind blowing.
        if (opt.season < 0) {
            renderer.clock().setSeason(render::Clock::Winter);
            renderer.clock().setSeasonCycle(false);
        }
        if (opt.weather.empty()) renderer.weather().force(render::Weather::Kind::Windy, true);
        renderer.weather().setSnowCover(1.0f);
        renderer.wind().gust();
    }

    // First screen.
    // Any game option on the command line starts that game at once.
    const app::StartMode start = app::startMode(opt);
    if (opt.screen == "options") {
        app.showTitle();
        app.showOptions(Screen::Title);
    } else if (opt.screen == "title") {
        app.showTitle();
    } else if (start == app::StartMode::Duel) {
        app.startDuel();
    } else if (start == app::StartMode::Showcase) {
        app.startShowcase();
    } else if (start == app::StartMode::Manual || opt.screen == "gameover") {
        app.startPlaying(true);
    } else if (start == app::StartMode::Auto || offscreen) {
        app.startPlaying(false);
    } else {
        app.showTitle();
    }
    if (opt.rotate >= 0 && renderer.camera().rotating() != (opt.rotate == 1)) renderer.camera().toggleRotation();
    renderer.camera().zoom(opt.zoom);
    app.ui.showHelp = opt.showHelp;
    if (opt.animal >= 0 && app.game) {
        // The fox comes after a rabbit, at night.
        if (opt.animal == 3) app.game->setNight(true);
        app.game->sendVisitor(opt.animal == 3 ? snake::VisitorKind::Rabbit : static_cast<snake::VisitorKind>(opt.animal));
    }
    if (!opt.critter.empty() && opt.critter != "fish" && app.game)
        app.game->sendBonus(opt.critter == "frog"       ? snake::FoodKind::Frog
                            : opt.critter == "hedgehog" ? snake::FoodKind::Hedgehog
                            : opt.critter == "windfall" ? snake::FoodKind::Windfall
                                                        : snake::FoodKind::Mouse);
    if (opt.crow && app.game) app.game->sendCrow();
    if (opt.wildSnake && app.game) app.game->sendWildSnake();
    if (opt.flood && app.game) app.game->floodNow();
    if (opt.critter == "fish" && app.game) app.game->sendFish();   // (in the flood: with --flood)
    if (!opt.life.empty()) renderer.startLife(opt.life);
    if (opt.eagle && app.game) app.pendingEagle = true;
    if (opt.camera == 4) {
        renderer.setWatchAnimal(true);
        renderer.camera().setMode(render::CameraMode::Portrait);
    }
    if (opt.watch >= 0) {
        renderer.setWatchScenery(opt.watch + 1);
        renderer.camera().setMode(render::CameraMode::Portrait);
    }

    // ("F1: help" means nothing in a video or a picture)
    if (offscreen) app.ui.showKeysHint = false;

    // --- video recording ---------------------------------------------------------
    // Exactly 60 frames for each second of game, whatever the time it takes
    // to draw them: the video is perfectly smooth. Nothing on the screen (the
    // window is never shown), nothing in the speakers (no sound device).
    if (recording) {
        app::VideoRecorder::Settings rs;
        rs.path = opt.record;
        rs.width = width;
        rs.height = height;
        rs.encoder = opt.encoder;
        rs.crf = opt.crf;
        rs.preset = opt.preset;
        app::VideoRecorder rec;
        if (!rec.open(rs)) return 1;
        Offscreen target;
        target.create(width, height);
        const float dt = 1.0f / 60.0f;
        const int samplesPerFrame = rs.sampleRate / 60;
        std::vector<float> pcm(static_cast<size_t>(samplesPerFrame) * 2);
        double t = 0.0;
        double crashAt = -1.0;
        const double hardEnd = opt.duration + 3600.0;   // (a game that never ends)
        const auto start = std::chrono::steady_clock::now();
        auto clockText = [](double s) {
            char buf[32];
            const int x = static_cast<int>(s);
            std::snprintf(buf, sizeof buf, "%d:%02d:%02d", x / 3600, (x / 60) % 60, x % 60);
            return std::string(buf);
        };
        // Ctrl+C (or kill): the video ends there, and is still a good file.
        std::signal(SIGINT, [](int) { g_stopRecording = 1; });
        std::signal(SIGTERM, [](int) { g_stopRecording = 1; });
        for (long long frame = 1;; ++frame) {
            if (g_stopRecording) {
                std::fprintf(stderr, "\nStopped.");
                break;
            }
            app.frame(dt);
            renderer.render(app.displayGame(), width, height, target.fbo, app.ui);
            rec.frame(target.fbo);
            sound->renderOffline(pcm.data(), samplesPerFrame);
            rec.sound(pcm.data(), samplesPerFrame);
            t += dt;
            // After the duration: the next crash, and a moment to see it.
            if (crashAt < 0.0 && t >= opt.duration && app.game && app.game->state() != snake::GameState::Playing) crashAt = t;
            if ((crashAt >= 0.0 && t - crashAt >= 2.5) || t >= hardEnd) break;
            if (frame % 300 == 0) {
                const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
                std::fprintf(stderr, "\rRecording: %s of video (%s asked)%s, %.0f frames/s  ", clockText(t).c_str(),
                             clockText(opt.duration).c_str(), t >= opt.duration ? ", waiting for a crash" : "",
                             static_cast<double>(frame) / std::max(wall, 1e-3));
            }
        }
        std::fprintf(stderr, "\nFinishing the video (sound, index)...\n");
        const bool ok = rec.close();
        const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        std::printf("%s %s: %s of video, %d frames at 60 fps, %dx%d, made in %s\n", ok ? "Wrote" : "FAILED to write",
                    opt.record.c_str(), clockText(t).c_str(), rec.framesWritten(), width, height, clockText(wall).c_str());
        return ok ? 0 : 1;
    }

    // --- screenshot mode -------------------------------------------------------
    if (offscreen) {
        const float dt = 1.0f / 60.0f;
        const int frames = static_cast<int>(opt.after / dt);
        Offscreen target;  // released with the context
        target.create(width, height);
        // The temporal anti-aliasing builds up over frames: the last ones
        // are drawn too, as in the game.
        const int warm = renderer.taa() ? 24 : 0;
        for (int i = 0; i < frames; ++i) {
            app.frame(dt);
            if (i >= frames - warm) renderer.render(app.displayGame(), width, height, target.fbo, app.ui);
        }
        if (opt.screen == "pause") app.showPause();
        if (opt.bench > 0) {
            // Timing: the game and the animations, then the drawing (until
            // the GPU is done).
            using Clock = std::chrono::steady_clock;
            double tFrame = 0.0, tRender = 0.0, tSubmit = 0.0;
            std::vector<double> cpu, total;   // per frame: to see the slow ones
            double tGpu = 0.0;                // the GPU's own time (its clock changes: wall time misleads)
            GLuint query = 0;
            glGenQueries(1, &query);
            render::GpuProfile::get().on = opt.profile;
            for (int i = 0; i < opt.bench; ++i) {
                const auto t0 = Clock::now();
                app.frame(dt);
                const auto t1 = Clock::now();
                // (per pass with --profile: timer queries cannot be nested)
                if (!opt.profile) glBeginQuery(GL_TIME_ELAPSED, query);
                renderer.render(app.displayGame(), width, height, target.fbo, app.ui);
                if (!opt.profile) glEndQuery(GL_TIME_ELAPSED);
                const auto t15 = Clock::now();
                glFinish();
                if (opt.profile) {
                    render::GpuProfile::get().frameDone();
                } else {
                    GLuint64 ns = 0;
                    glGetQueryObjectui64v(query, GL_QUERY_RESULT, &ns);
                    tGpu += static_cast<double>(ns) / 1e6;
                }
                const auto t2 = Clock::now();
                tFrame += std::chrono::duration<double, std::milli>(t1 - t0).count();
                tRender += std::chrono::duration<double, std::milli>(t2 - t1).count();
                tSubmit += std::chrono::duration<double, std::milli>(t15 - t1).count();
                cpu.push_back(std::chrono::duration<double, std::milli>(t15 - t0).count());
                total.push_back(std::chrono::duration<double, std::milli>(t2 - t0).count());
            }
            std::printf("bench %d frames: update %.2f ms, render %.2f ms (of which CPU %.2f ms), total %.2f ms (%.0f fps)\n",
                        opt.bench, tFrame / opt.bench, tRender / opt.bench, tSubmit / opt.bench, (tFrame + tRender) / opt.bench,
                        1000.0 * opt.bench / (tFrame + tRender));
            auto pct = [](std::vector<double> v, double q) {
                std::sort(v.begin(), v.end());
                return v[std::min(v.size() - 1, static_cast<size_t>(q * static_cast<double>(v.size())))];
            };
            if (opt.profile) render::GpuProfile::get().print(opt.bench);
            else std::printf("GPU time %.2f ms per frame\n", tGpu / opt.bench);
            glDeleteQueries(1, &query);
            std::printf("slowest frames: CPU p99 %.2f ms, max %.2f ms; total p99 %.2f ms, max %.2f ms\n", pct(cpu, 0.99),
                        pct(cpu, 1.0), pct(total, 0.99), pct(total, 1.0));
        }
        renderer.render(app.displayGame(), width, height, target.fbo, app.ui);
        const std::vector<uint8_t> pixels = target.read(width, height);
        const bool ok = app::writePng(opt.screenshot, width, height, pixels);
        const snake::Segment& hs = app.game->trail().front();
        const snake::Eagle& eg = app.game->eagle();
        std::printf("%s %s (score %d, length %d, head %d,%d,%d on %d going %d, eagle %d, flood %.2f, wild snake %s)\n",
                    ok ? "Wrote" : "FAILED to write", opt.screenshot.c_str(), app.game->score(), app.game->length(), hs.cell.x,
                    hs.cell.y, hs.cell.z, static_cast<int>(hs.down), static_cast<int>(hs.out),
                    eg.active ? static_cast<int>(eg.state) + (eg.carrying ? 10 : 0) : -1, app.game->flood(),
                    app.game->wildSnake().active ? "out" : "away");
        app.game.reset();
        rendererPtr.reset();
        glfwDestroyWindow(window);
        glfwTerminate();
        return ok ? 0 : 1;
    }

    // --- interactive mode ------------------------------------------------------
    glfwSetKeyCallback(window, keyCallback);
    glfwSetScrollCallback(window, scrollCallback);
    glfwSetCursorPosCallback(window, cursorCallback);
    glfwSetMouseButtonCallback(window, mouseButtonCallback);
    if (settings.fullscreen) app.toggleFullscreen();

    double last = glfwGetTime();
    double fpsTimer = 0.0;
    int fpsFrames = 0;
    while (!glfwWindowShouldClose(window)) {
        const double frameStart = glfwGetTime();
        glfwPollEvents();
        app.pollGamepad();
        const double now = glfwGetTime();
        const float dt = static_cast<float>(std::min(now - last, 0.1));
        last = now;

        app.frame(dt);

        int w = 0;
        int h = 0;
        glfwGetFramebufferSize(window, &w, &h);
        if (w > 0 && h > 0) {
            renderer.render(app.displayGame(), w, h, 0, app.ui);
            glfwSwapBuffers(window);
        } else {
            glfwWaitEventsTimeout(0.05);  // minimised
        }

        // Frame limit: sleep most of the remaining time, then wait precisely.
        if (app.settings.frameCap > 0) {
            const double until = frameStart + 1.0 / static_cast<double>(app.settings.frameCap);
            while (true) {
                const double left = until - glfwGetTime();
                if (left <= 0.0) break;
                if (left > 0.002) std::this_thread::sleep_for(std::chrono::microseconds(static_cast<long long>((left - 0.0015) * 1e6)));
            }
        }

        ++fpsFrames;
        fpsTimer += dt;
        if (fpsTimer >= 0.5) {
            app.ui.fps = static_cast<float>(fpsFrames / fpsTimer);
            fpsFrames = 0;
            fpsTimer = 0.0;
        }
    }

    app.rememberWindow();
    app.save();
    app.game.reset();
    sound.reset();
    rendererPtr.reset();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
