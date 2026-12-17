// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#pragma once

#include <functional>
#include <string>
#include <vector>

#include <glm/glm.hpp>

namespace render {
class Hud;
}

namespace app {

// One line of a menu: an action (activate), or a setting with a value that
// left / right change.
struct MenuItem
{
    std::string label;
    std::function<void()> activate;
    std::function<std::string()> value;
    std::function<void(int)> change;   // -1 or +1
};

// A list of items drawn with the HUD, driven by the keyboard, the mouse or a
// gamepad. Returns true from the input functions when something happened
// (for the sounds).
class Menu
{
public:
    std::string title;
    std::string subtitle;
    std::vector<std::string> lines;   // text between the title and the items
    std::string note;                 // small text under the items
    std::vector<MenuItem> items;
    int selected = 0;
    bool bigTitle = false;

    bool move(int delta);
    bool change(int delta);
    bool activate();
    bool hover(float x, float y);
    bool click(float x, float y, int button);   // 0 left, 1 right

    void draw(render::Hud& hud, float width, float height, float scale, float time);

private:
    std::vector<glm::vec4> rects_;   // x, y, w, h of each item, from the last draw
};

} // namespace app
