// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// The application: keyboard, mouse, gamepad and the window.

#include "app/app.h"

namespace app {

void App::toggleFullscreen()
{
    if (!window) return;
    if (!fullscreen) {
        glfwGetWindowPos(window, &windowedX, &windowedY);
        glfwGetWindowSize(window, &windowedW, &windowedH);
        GLFWmonitor* monitor = glfwGetPrimaryMonitor();
        const GLFWvidmode* mode = glfwGetVideoMode(monitor);
        glfwSetWindowMonitor(window, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
    } else {
        glfwSetWindowMonitor(window, nullptr, windowedX, windowedY, windowedW, windowedH, 0);
    }
    fullscreen = !fullscreen;
    settings.fullscreen = fullscreen;
    glfwSwapInterval(settings.vsync ? 1 : 0);
}

void App::rememberWindow()
{
    if (!window) return;
    if (!fullscreen) {
        glfwGetWindowPos(window, &windowedX, &windowedY);
        glfwGetWindowSize(window, &windowedW, &windowedH);
    }
    settings.windowX = windowedX;
    settings.windowY = windowedY;
    settings.windowW = windowedW;
    settings.windowH = windowedH;
    settings.fullscreen = fullscreen;
    const render::CameraMode m = screen == Screen::Title || screen == Screen::Replay || showcase ? playCamera : renderer->camera().mode();
    if (m != render::CameraMode::Portrait) settings.camera = static_cast<int>(m);
    settings.showPath = ui.showPath;
}

void App::steer(snake::Dir d, int player)
{
    if (player >= game->players()) return;
    // Behind the snake (chase camera, or the close-up), the keys are the
    // snake's own left and right; up and down do nothing.
    const render::CameraMode view = player == 1 && renderer->splitScreen() ? render::CameraMode::Chase : renderer->camera().mode();
    const bool relative = view == render::CameraMode::Chase || view == render::CameraMode::Portrait;
    if (relative && d != snake::Dir::Left && d != snake::Dir::Right) return;
    // Steering takes the controls, like grabbing the wheel.
    if (game->autopilot(player)) {
        game->setAutopilot(player, false);
        game->setAutoRestart(false);
    }
    if (relative) game->requestTurn(player, d == snake::Dir::Left ? -1 : 1);
    else game->requestDirection(player, d);
}

void App::menuMove(int d)
{
    if (menu.move(d)) sfx(audio::Sound::MenuMove);
}

void App::menuChange(int d)
{
    if (menu.change(d)) sfx(audio::Sound::MenuMove);
}

void App::menuActivate()
{
    sfx(audio::Sound::MenuSelect);
    menu.activate();
}

void App::direction(snake::Dir d)
{
    if (screen == Screen::Playing) {
        steer(d);
        return;
    }
    if (screen == Screen::Showcase || screen == Screen::Replay) return;
    switch (d) {
    case snake::Dir::Up: menuMove(-1); break;
    case snake::Dir::Down: menuMove(1); break;
    case snake::Dir::Left: menuChange(-1); break;
    case snake::Dir::Right: menuChange(1); break;
    default: break;
    }
}

void App::toggleSound()
{
    settings.sound = !settings.sound;
    applySound();
}

void App::onKey(int key, int mods)
{
    // Any key cuts the fly-over short.
    if (renderer->camera().flying() && screen == Screen::Playing) renderer->camera().endFlyover();
    if (screen == Screen::Replay) {
        if (key != GLFW_KEY_F11) {
            endReplay();
            return;
        }
    }
    // Everywhere.
    switch (key) {
    case GLFW_KEY_F6: renderer->clock().skipHours(2.0f); return;
    case GLFW_KEY_F7: renderer->clock().nextSeason(); return;
    case GLFW_KEY_F11: toggleFullscreen(); return;
    case GLFW_KEY_ENTER:
    case GLFW_KEY_KP_ENTER:
        if (mods & GLFW_MOD_ALT) {
            toggleFullscreen();
            return;
        }
        break;
    case GLFW_KEY_F3: ui.showStats = !ui.showStats; return;
    case GLFW_KEY_F5:
        renderer->weather().next();
        return;
    case GLFW_KEY_M: toggleSound(); return;
    default: break;
    }

    if (inMenu()) {
        switch (key) {
        case GLFW_KEY_UP:
        case GLFW_KEY_W: menuMove(-1); break;
        case GLFW_KEY_DOWN:
        case GLFW_KEY_S: menuMove(1); break;
        case GLFW_KEY_LEFT:
        case GLFW_KEY_A: menuChange(-1); break;
        case GLFW_KEY_RIGHT:
        case GLFW_KEY_D: menuChange(1); break;
        case GLFW_KEY_ENTER:
        case GLFW_KEY_KP_ENTER:
        case GLFW_KEY_SPACE: menuActivate(); break;
        case GLFW_KEY_ESCAPE:
        case GLFW_KEY_BACKSPACE: back(); break;
        case GLFW_KEY_P:
            if (screen == Screen::Paused) resume();
            break;
        default: break;
        }
        return;
    }

    switch (key) {
    case GLFW_KEY_ESCAPE:
        if (ui.showHelp) ui.showHelp = false;
        else showPause();
        break;
    case GLFW_KEY_P:
    case GLFW_KEY_SPACE: showPause(); break;
    case GLFW_KEY_W:
        if (players > 1) steer(snake::Dir::Up, 1);
        break;
    case GLFW_KEY_A:
        if (players > 1) steer(snake::Dir::Left, 1);
        break;
    case GLFW_KEY_D:
        if (players > 1) steer(snake::Dir::Right, 1);
        break;
    case GLFW_KEY_S:
        if (players > 1) steer(snake::Dir::Down, 1);
        else renderer->camera().toggleRotation();
        break;
    case GLFW_KEY_O:
        if (showcase) break;
        game->setAutopilot(!game->autopilot());
        game->setAutoRestart(!humanPlaying());
        break;
    case GLFW_KEY_C:
        renderer->camera().cycleMode();
        playCamera = renderer->camera().mode();
        break;
    case GLFW_KEY_V: ui.showPath = !ui.showPath; break;
    case GLFW_KEY_R:
        if (showcase) startShowcase();
        else if (players > 1) startDuel();
        else startPlaying(!game->autopilot());
        break;
    case GLFW_KEY_F1: ui.showHelp = !ui.showHelp; break;
    case GLFW_KEY_UP:
    case GLFW_KEY_U: direction(snake::Dir::Up); break;
    case GLFW_KEY_DOWN:
    case GLFW_KEY_J: direction(snake::Dir::Down); break;
    case GLFW_KEY_LEFT:
    case GLFW_KEY_H: direction(snake::Dir::Left); break;
    case GLFW_KEY_RIGHT:
    case GLFW_KEY_K: direction(snake::Dir::Right); break;
    case GLFW_KEY_EQUAL:
    case GLFW_KEY_KP_ADD: renderer->camera().zoom(1.0f); break;
    case GLFW_KEY_MINUS:
    case GLFW_KEY_KP_SUBTRACT: renderer->camera().zoom(-1.0f); break;
    default: break;
    }
}

glm::vec2 App::cursor() const
{
    double x = 0.0;
    double y = 0.0;
    glfwGetCursorPos(window, &x, &y);
    int ww = 1, wh = 1, fw = 1, fh = 1;
    glfwGetWindowSize(window, &ww, &wh);
    glfwGetFramebufferSize(window, &fw, &fh);
    return glm::vec2(static_cast<float>(x) * static_cast<float>(fw) / static_cast<float>(std::max(ww, 1)),
                     static_cast<float>(y) * static_cast<float>(fh) / static_cast<float>(std::max(wh, 1)));
}

void App::onMouseMove()
{
    if (!inMenu()) return;
    const glm::vec2 c = cursor();
    if (menu.hover(c.x, c.y)) sfx(audio::Sound::MenuMove);
}

void App::onMouseButton(int button)
{
    if (screen == Screen::Replay) {
        endReplay();
        return;
    }
    if (!inMenu()) return;
    const glm::vec2 c = cursor();
    const int b = button == GLFW_MOUSE_BUTTON_RIGHT ? 1 : 0;
    if (menu.click(c.x, c.y, b)) sfx(audio::Sound::MenuSelect);
}

void App::pollGamepad()
{
    GLFWgamepadstate merged{};
    bool any = false;
    for (int jid = GLFW_JOYSTICK_1; jid <= GLFW_JOYSTICK_LAST; ++jid) {
        if (!glfwJoystickIsGamepad(jid)) continue;
        GLFWgamepadstate st;
        if (!glfwGetGamepadState(jid, &st)) continue;
        any = true;
        for (int b = 0; b <= GLFW_GAMEPAD_BUTTON_LAST; ++b) merged.buttons[b] |= st.buttons[b];
        for (int a = 0; a <= GLFW_GAMEPAD_AXIS_LAST; ++a)
            if (std::fabs(st.axes[a]) > std::fabs(merged.axes[a])) merged.axes[a] = st.axes[a];
    }
    if (!any) {
        padDir = -1;
        std::fill(std::begin(padButtons), std::end(padButtons), 0);
        return;
    }
    auto pressed = [&](int b) { return merged.buttons[b] == GLFW_PRESS && padButtons[b] != GLFW_PRESS; };

    // Direction: d-pad, or the left stick past half way.
    int dir = -1;
    if (merged.buttons[GLFW_GAMEPAD_BUTTON_DPAD_UP]) dir = 0;
    else if (merged.buttons[GLFW_GAMEPAD_BUTTON_DPAD_LEFT]) dir = 1;
    else if (merged.buttons[GLFW_GAMEPAD_BUTTON_DPAD_DOWN]) dir = 2;
    else if (merged.buttons[GLFW_GAMEPAD_BUTTON_DPAD_RIGHT]) dir = 3;
    else {
        const float x = merged.axes[GLFW_GAMEPAD_AXIS_LEFT_X];
        const float y = merged.axes[GLFW_GAMEPAD_AXIS_LEFT_Y];
        if (std::max(std::fabs(x), std::fabs(y)) > 0.6f) {
            if (std::fabs(x) > std::fabs(y)) dir = x > 0.0f ? 3 : 1;
            else dir = y > 0.0f ? 2 : 0;   // the stick's y axis points down
        }
    }
    if (dir != padDir && dir >= 0) direction(snake::kAllDirs[dir]);
    padDir = dir;

    if (screen == Screen::Replay) {
        if (pressed(GLFW_GAMEPAD_BUTTON_A) || pressed(GLFW_GAMEPAD_BUTTON_B) || pressed(GLFW_GAMEPAD_BUTTON_START)) endReplay();
    } else if (inMenu()) {
        if (pressed(GLFW_GAMEPAD_BUTTON_A)) menuActivate();
        else if (pressed(GLFW_GAMEPAD_BUTTON_B)) back();
        else if (pressed(GLFW_GAMEPAD_BUTTON_START) && screen == Screen::Paused) resume();
    } else {
        if (pressed(GLFW_GAMEPAD_BUTTON_START) || pressed(GLFW_GAMEPAD_BUTTON_B)) showPause();
        if (pressed(GLFW_GAMEPAD_BUTTON_Y) && !showcase) {
            game->setAutopilot(!game->autopilot());
            game->setAutoRestart(game->autopilot());
        }
        if (pressed(GLFW_GAMEPAD_BUTTON_X)) ui.showPath = !ui.showPath;
        if (pressed(GLFW_GAMEPAD_BUTTON_BACK)) {
            renderer->camera().cycleMode();
            playCamera = renderer->camera().mode();
        }
        if (pressed(GLFW_GAMEPAD_BUTTON_LEFT_BUMPER)) renderer->camera().zoom(-1.0f);
        if (pressed(GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER)) renderer->camera().zoom(1.0f);
    }
    std::copy(std::begin(merged.buttons), std::end(merged.buttons), std::begin(padButtons));
}

} // namespace app
