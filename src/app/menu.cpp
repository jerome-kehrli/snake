// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#include "app/menu.h"

#include <algorithm>
#include <cmath>

#include "render/hud.h"

namespace app {

bool Menu::move(int delta)
{
    if (items.empty()) return false;
    const int n = static_cast<int>(items.size());
    selected = ((selected + delta) % n + n) % n;
    return true;
}

bool Menu::change(int delta)
{
    if (items.empty()) return false;
    MenuItem& it = items[static_cast<size_t>(selected)];
    if (!it.change) return false;
    it.change(delta);
    return true;
}

bool Menu::activate()
{
    if (items.empty()) return false;
    MenuItem& it = items[static_cast<size_t>(selected)];
    if (it.activate) {
        it.activate();
        return true;
    }
    if (it.change) {
        it.change(1);
        return true;
    }
    return false;
}

bool Menu::hover(float x, float y)
{
    for (size_t i = 0; i < rects_.size(); ++i) {
        const glm::vec4& r = rects_[i];
        if (x >= r.x && x <= r.x + r.z && y >= r.y && y <= r.y + r.w) {
            if (selected == static_cast<int>(i)) return false;
            selected = static_cast<int>(i);
            return true;
        }
    }
    return false;
}

bool Menu::click(float x, float y, int button)
{
    for (size_t i = 0; i < rects_.size() && i < items.size(); ++i) {
        const glm::vec4& r = rects_[i];
        if (x < r.x || x > r.x + r.z || y < r.y || y > r.y + r.w) continue;
        selected = static_cast<int>(i);
        MenuItem& it = items[i];
        if (it.change) {
            it.change(button == 1 ? -1 : 1);
            return true;
        }
        if (it.activate && button == 0) {
            it.activate();
            return true;
        }
        return false;
    }
    return false;
}

void Menu::draw(render::Hud& hud, float W, float H, float s0, float time)
{
    const glm::vec4 white(1.0f, 1.0f, 1.0f, 1.0f);
    const glm::vec4 gold(1.0f, 0.86f, 0.40f, 1.0f);
    const glm::vec4 soft(0.85f, 0.90f, 0.85f, 0.85f);
    const glm::vec4 dim(0.75f, 0.80f, 0.75f, 0.7f);

    // Long menus (the options) are made smaller until they fit the window.
    float s = s0;
    float titleScale = 0.0f, itemScale = 0.0f, lineH = 0.0f, itemH = 0.0f, titleH = 0.0f, h = 0.0f;
    auto measure = [&]() {
        titleScale = s * (bigTitle ? 6.0f : 2.5f);
        itemScale = s * 1.4f;
        lineH = 16.0f * s;
        itemH = 17.0f * s;
        titleH = hud.lineHeight(titleScale) + (subtitle.empty() ? 10.0f * s : 24.0f * s);
        h = titleH + static_cast<float>(lines.size()) * lineH + (lines.empty() ? 0.0f : 8.0f * s)
          + static_cast<float>(items.size()) * itemH + (note.empty() ? 10.0f * s : 26.0f * s) + 10.0f * s;
    };
    measure();
    while (h > H - 16.0f && s > s0 * 0.4f) {
        s *= 0.94f;
        measure();
    }

    // Measure.
    float wItems = 0.0f;
    for (const MenuItem& it : items) {
        std::string t = it.label;
        if (it.value) t += "   < " + it.value() + " >";
        wItems = std::max(wItems, hud.textWidth(t, itemScale));
    }
    float wLines = 0.0f;
    for (const std::string& l : lines) wLines = std::max(wLines, hud.textWidth(l, s * 1.3f));
    const float w = std::max({ wItems + 60.0f * s, wLines + 40.0f * s, hud.textWidth(title, titleScale) + 40.0f * s,
                               hud.textWidth(note, s) + 40.0f * s, 200.0f * s });
    const float x = std::round((W - w) * 0.5f);
    const float y = std::round(std::max(4.0f, (H - h) * 0.5f));

    hud.panel(x, y, w, h, 0.78f);

    float cy = y + 10.0f * s;
    // Title, with a gentle shimmer on the big one.
    {
        const float tw = hud.textWidth(title, titleScale);
        glm::vec4 c = gold;
        if (bigTitle) c = glm::vec4(0.55f + 0.1f * std::sin(time * 1.5f), 0.95f, 0.35f, 1.0f);
        hud.text(std::round(x + (w - tw) * 0.5f), cy, title, titleScale, c);
        cy += hud.lineHeight(titleScale) + 4.0f * s;
        if (!subtitle.empty()) {
            const float sw = hud.textWidth(subtitle, s * 1.2f);
            hud.text(std::round(x + (w - sw) * 0.5f), cy, subtitle, s * 1.2f, dim);
            cy += 20.0f * s;
        } else {
            cy += 6.0f * s;
        }
    }
    for (const std::string& l : lines) {
        const float lw = hud.textWidth(l, s * 1.3f);
        hud.text(std::round(x + (w - lw) * 0.5f), cy, l, s * 1.3f, white);
        cy += lineH;
    }
    if (!lines.empty()) cy += 8.0f * s;

    rects_.clear();
    for (size_t i = 0; i < items.size(); ++i) {
        const MenuItem& it = items[i];
        const bool sel = static_cast<int>(i) == selected;
        const glm::vec4 r(x + 12.0f * s, cy - 3.0f * s, w - 24.0f * s, itemH - 2.0f * s);
        rects_.push_back(r);
        if (sel) {
            const float pulse = 0.18f + 0.06f * std::sin(time * 5.0f);
            hud.rect(r.x, r.y, r.z, r.w, glm::vec4(0.45f, 0.85f, 0.35f, pulse));
        }
        const glm::vec4 c = sel ? gold : white;
        if (it.value) {
            hud.text(r.x + 10.0f * s, cy, it.label, itemScale, c);
            const std::string v = "< " + it.value() + " >";
            hud.text(r.x + r.z - 10.0f * s - hud.textWidth(v, itemScale), cy, v, itemScale, sel ? gold : soft);
        } else {
            const float tw = hud.textWidth(it.label, itemScale);
            hud.text(std::round(x + (w - tw) * 0.5f), cy, it.label, itemScale, c);
        }
        cy += itemH;
    }
    if (!note.empty()) {
        cy += 8.0f * s;
        const float nw = hud.textWidth(note, s);
        hud.text(std::round(x + (w - nw) * 0.5f), cy, note, s, dim);
    }
}

} // namespace app
