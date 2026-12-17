// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/app/menu.h (navigation, wrap-around, change / activate, mouse hit testing after a draw).

#include <gtest/gtest.h>

#include <map>
#include <string>
#include <vector>

#include "app/menu.h"
#include "fake_gl.h"
#include "render/hud.h"

using app::Menu;
using app::MenuItem;

namespace {

// A menu of `n` items; each records what happened to it.
struct Recorder
{
    std::vector<int> activated;                 // item index, in order
    std::vector<std::pair<int, int>> changed;   // item index, delta
};

MenuItem action(Recorder& r, int i, const std::string& label = "Action")
{
    MenuItem it;
    it.label = label;
    it.activate = [&r, i]() { r.activated.push_back(i); };
    return it;
}

MenuItem setting(Recorder& r, int i, const std::string& label = "Setting")
{
    MenuItem it;
    it.label = label;
    it.value = []() { return std::string("On"); };
    it.change = [&r, i](int d) { r.changed.emplace_back(i, d); };
    return it;
}

MenuItem inert(const std::string& label = "Text")
{
    MenuItem it;
    it.label = label;
    return it;
}

// Draws the menu into a fake HUD so that it knows where its items are.
class DrawnMenu : public ::testing::Test
{
protected:
    static constexpr float kW = 800.0f;
    static constexpr float kH = 600.0f;

    void draw(Menu& m)
    {
        hud_.begin(kW, kH);
        m.draw(hud_, kW, kH, 1.0f, 0.0f);
    }
    // For every item, a point inside it, found by hovering down the middle
    // of the window (hover selects the item under the mouse).
    std::map<int, float> itemRows(Menu& m)
    {
        std::map<int, float> rows;
        const int keep = m.selected;
        for (float y = 0.0f; y < kH; y += 0.5f) {
            m.selected = -1;
            m.hover(kW * 0.5f, y);
            if (m.selected >= 0 && !rows.count(m.selected)) rows[m.selected] = y + 2.0f;   // a little inside
        }
        m.selected = keep;
        return rows;
    }

    FakeGl gl_;
    render::Hud hud_;
};

} // namespace

TEST(Menu, MoveOnAnEmptyMenuDoesNothing)
{
    Menu m;
    EXPECT_FALSE(m.move(1));
    EXPECT_FALSE(m.move(-1));
    EXPECT_EQ(m.selected, 0);
}

TEST(Menu, MoveStepsThroughTheItems)
{
    Recorder r;
    Menu m;
    for (int i = 0; i < 4; ++i) m.items.push_back(action(r, i));
    EXPECT_TRUE(m.move(1));
    EXPECT_EQ(m.selected, 1);
    EXPECT_TRUE(m.move(2));
    EXPECT_EQ(m.selected, 3);
    EXPECT_TRUE(m.move(-1));
    EXPECT_EQ(m.selected, 2);
}

TEST(Menu, MoveWrapsAroundBothWays)
{
    Recorder r;
    Menu m;
    for (int i = 0; i < 4; ++i) m.items.push_back(action(r, i));
    EXPECT_TRUE(m.move(-1));
    EXPECT_EQ(m.selected, 3);
    EXPECT_TRUE(m.move(1));
    EXPECT_EQ(m.selected, 0);
    EXPECT_TRUE(m.move(-9));   // more than a whole turn
    EXPECT_EQ(m.selected, 3);
    EXPECT_TRUE(m.move(8));
    EXPECT_EQ(m.selected, 3);
}

TEST(Menu, MoveOnASingleItemStaysOnIt)
{
    Recorder r;
    Menu m;
    m.items.push_back(action(r, 0));
    EXPECT_TRUE(m.move(1));
    EXPECT_EQ(m.selected, 0);
    EXPECT_TRUE(m.move(-1));
    EXPECT_EQ(m.selected, 0);
}

TEST(Menu, ChangeCallsTheSelectedItemWithTheDelta)
{
    Recorder r;
    Menu m;
    m.items.push_back(setting(r, 0));
    m.items.push_back(setting(r, 1));
    m.selected = 1;
    EXPECT_TRUE(m.change(-1));
    EXPECT_TRUE(m.change(1));
    ASSERT_EQ(r.changed.size(), 2u);
    EXPECT_EQ(r.changed[0], std::make_pair(1, -1));
    EXPECT_EQ(r.changed[1], std::make_pair(1, 1));
    EXPECT_TRUE(r.activated.empty());
}

TEST(Menu, ChangeOnAnItemWithoutChangeDoesNothing)
{
    Recorder r;
    Menu m;
    m.items.push_back(action(r, 0));
    m.items.push_back(inert());
    EXPECT_FALSE(m.change(1));
    m.selected = 1;
    EXPECT_FALSE(m.change(-1));
    EXPECT_TRUE(r.changed.empty());
    EXPECT_TRUE(r.activated.empty());
}

TEST(Menu, ChangeAndActivateOnAnEmptyMenuDoNothing)
{
    Menu m;
    EXPECT_FALSE(m.change(1));
    EXPECT_FALSE(m.activate());
}

TEST(Menu, ActivateCallsTheSelectedAction)
{
    Recorder r;
    Menu m;
    for (int i = 0; i < 3; ++i) m.items.push_back(action(r, i));
    m.selected = 2;
    EXPECT_TRUE(m.activate());
    m.move(1);
    EXPECT_TRUE(m.activate());
    EXPECT_EQ(r.activated, (std::vector<int>{ 2, 0 }));
}

TEST(Menu, ActivateOnASettingStepsItForward)
{
    Recorder r;
    Menu m;
    m.items.push_back(setting(r, 0));
    EXPECT_TRUE(m.activate());
    ASSERT_EQ(r.changed.size(), 1u);
    EXPECT_EQ(r.changed[0], std::make_pair(0, 1));
}

TEST(Menu, ActivatePrefersTheActionOverTheChange)
{
    Recorder r;
    Menu m;
    MenuItem both = setting(r, 0);
    both.activate = [&r]() { r.activated.push_back(0); };
    m.items.push_back(both);
    EXPECT_TRUE(m.activate());
    EXPECT_EQ(r.activated, (std::vector<int>{ 0 }));
    EXPECT_TRUE(r.changed.empty());
}

TEST(Menu, ActivateOnAnInertItemDoesNothing)
{
    Menu m;
    m.items.push_back(inert());
    EXPECT_FALSE(m.activate());
}

TEST(Menu, MouseDoesNothingBeforeTheFirstDraw)
{
    Recorder r;
    Menu m;
    m.items.push_back(action(r, 0));
    m.items.push_back(action(r, 1));
    m.selected = 1;
    EXPECT_FALSE(m.hover(400.0f, 300.0f));
    EXPECT_FALSE(m.click(400.0f, 300.0f, 0));
    EXPECT_EQ(m.selected, 1);
    EXPECT_TRUE(r.activated.empty());
}

TEST_F(DrawnMenu, EveryItemCanBeHoveredTopToBottom)
{
    Recorder r;
    Menu m;
    m.title = "Snake";
    m.lines = { "A line", "Another" };
    for (int i = 0; i < 5; ++i) m.items.push_back(action(r, i, "Item " + std::to_string(i)));
    draw(m);
    const std::map<int, float> rows = itemRows(m);
    ASSERT_EQ(rows.size(), 5u);
    for (int i = 1; i < 5; ++i) EXPECT_GT(rows.at(i), rows.at(i - 1)) << i;   // in order, downwards
}

TEST_F(DrawnMenu, HoverSelectsAndReportsOnlyAChange)
{
    Recorder r;
    Menu m;
    for (int i = 0; i < 3; ++i) m.items.push_back(action(r, i));
    draw(m);
    const std::map<int, float> rows = itemRows(m);
    ASSERT_EQ(rows.size(), 3u);
    EXPECT_TRUE(m.hover(kW * 0.5f, rows.at(2)));
    EXPECT_EQ(m.selected, 2);
    EXPECT_FALSE(m.hover(kW * 0.5f, rows.at(2)));   // already selected
    EXPECT_EQ(m.selected, 2);
    EXPECT_TRUE(r.activated.empty());               // hovering never activates
}

TEST_F(DrawnMenu, HoverOutsideTheItemsKeepsTheSelection)
{
    Recorder r;
    Menu m;
    for (int i = 0; i < 3; ++i) m.items.push_back(action(r, i));
    m.selected = 1;
    draw(m);
    EXPECT_FALSE(m.hover(1.0f, 1.0f));
    EXPECT_FALSE(m.hover(kW - 1.0f, kH - 1.0f));
    EXPECT_FALSE(m.hover(-100.0f, 300.0f));
    EXPECT_EQ(m.selected, 1);
}

TEST_F(DrawnMenu, LeftClickActivatesTheItemUnderTheMouse)
{
    Recorder r;
    Menu m;
    for (int i = 0; i < 3; ++i) m.items.push_back(action(r, i));
    draw(m);
    const std::map<int, float> rows = itemRows(m);
    ASSERT_EQ(rows.size(), 3u);
    EXPECT_TRUE(m.click(kW * 0.5f, rows.at(1), 0));
    EXPECT_EQ(m.selected, 1);
    EXPECT_EQ(r.activated, (std::vector<int>{ 1 }));
}

TEST_F(DrawnMenu, RightClickOnAnActionSelectsButDoesNotActivate)
{
    Recorder r;
    Menu m;
    for (int i = 0; i < 3; ++i) m.items.push_back(action(r, i));
    draw(m);
    const std::map<int, float> rows = itemRows(m);
    EXPECT_FALSE(m.click(kW * 0.5f, rows.at(2), 1));
    EXPECT_EQ(m.selected, 2);
    EXPECT_TRUE(r.activated.empty());
}

TEST_F(DrawnMenu, ClicksOnASettingStepItLeftForwardRightBackward)
{
    Recorder r;
    Menu m;
    m.items.push_back(action(r, 0));
    m.items.push_back(setting(r, 1));
    draw(m);
    const std::map<int, float> rows = itemRows(m);
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_TRUE(m.click(kW * 0.5f, rows.at(1), 0));
    EXPECT_TRUE(m.click(kW * 0.5f, rows.at(1), 1));
    ASSERT_EQ(r.changed.size(), 2u);
    EXPECT_EQ(r.changed[0], std::make_pair(1, 1));
    EXPECT_EQ(r.changed[1], std::make_pair(1, -1));
    EXPECT_TRUE(r.activated.empty());
    EXPECT_EQ(m.selected, 1);
}

TEST_F(DrawnMenu, ClickOnAnInertItemSelectsItOnly)
{
    Recorder r;
    Menu m;
    m.items.push_back(action(r, 0));
    m.items.push_back(inert());
    draw(m);
    const std::map<int, float> rows = itemRows(m);
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_FALSE(m.click(kW * 0.5f, rows.at(1), 0));
    EXPECT_EQ(m.selected, 1);
    EXPECT_TRUE(r.activated.empty());
}

TEST_F(DrawnMenu, ClickOutsideTheItemsDoesNothing)
{
    Recorder r;
    Menu m;
    for (int i = 0; i < 3; ++i) m.items.push_back(action(r, i));
    m.selected = 2;
    draw(m);
    EXPECT_FALSE(m.click(1.0f, 1.0f, 0));
    EXPECT_FALSE(m.click(kW * 0.5f, kH - 1.0f, 0));
    EXPECT_EQ(m.selected, 2);
    EXPECT_TRUE(r.activated.empty());
}

TEST_F(DrawnMenu, ItemsRemovedAfterTheDrawAreNotClicked)
{
    Recorder r;
    Menu m;
    for (int i = 0; i < 3; ++i) m.items.push_back(action(r, i));
    draw(m);
    const std::map<int, float> rows = itemRows(m);
    ASSERT_EQ(rows.size(), 3u);
    m.items.pop_back();   // the menu changed, not redrawn yet
    EXPECT_FALSE(m.click(kW * 0.5f, rows.at(2), 0));
    EXPECT_TRUE(r.activated.empty());
}

TEST_F(DrawnMenu, ARedrawFollowsTheNewLayout)
{
    Recorder r;
    Menu m;
    for (int i = 0; i < 2; ++i) m.items.push_back(action(r, i));
    draw(m);
    ASSERT_EQ(itemRows(m).size(), 2u);
    for (int i = 2; i < 6; ++i) m.items.push_back(action(r, i));
    draw(m);
    EXPECT_EQ(itemRows(m).size(), 6u);
}

TEST_F(DrawnMenu, ALongMenuStillFitsInTheWindow)
{
    Recorder r;
    Menu m;
    m.title = "Options";
    m.subtitle = "Many of them";
    m.note = "A note";
    for (int i = 0; i < 40; ++i) m.items.push_back(setting(r, i, "Setting " + std::to_string(i)));
    draw(m);
    const std::map<int, float> rows = itemRows(m);
    ASSERT_EQ(rows.size(), 40u);   // all of them are on screen, and can be reached
    EXPECT_GE(rows.begin()->second, 0.0f);
    EXPECT_LT(rows.rbegin()->second, kH);
}

TEST_F(DrawnMenu, DrawCallsTheValueOfEverySetting)
{
    Menu m;
    int calls = 0;
    MenuItem it;
    it.label = "Volume";
    it.value = [&calls]() {
        ++calls;
        return std::string("80 %");
    };
    m.items.push_back(it);
    draw(m);
    EXPECT_GE(calls, 1);
}
