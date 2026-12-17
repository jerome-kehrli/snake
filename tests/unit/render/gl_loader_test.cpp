// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/render/gl.h/.cpp (the OpenGL entry point loader).

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "fake_gl.h"
#include "render/gl.h"

namespace {

// Every entry point the loader must fetch, in the order of the list.
std::vector<std::string> expectedNames()
{
    std::vector<std::string> names;
#define SNAKE_TEST_NAME(ret, name, params) names.push_back("gl" #name);
    SNAKE_GL_FUNCTIONS(SNAKE_TEST_NAME)
#undef SNAKE_TEST_NAME
    return names;
}

// A loader that records the names it is asked for, and fails on one of them.
std::vector<std::string> g_asked;
std::string g_failOn;

void dummyProc() {}

gl::GenericProc recordingLoader(const char* name)
{
    g_asked.emplace_back(name);
    if (g_failOn == "*" || g_failOn == name) return nullptr;
    return &dummyProc;
}

class GlLoader : public ::testing::Test
{
protected:
    void SetUp() override
    {
        g_asked.clear();
        g_failOn.clear();
    }
    void TearDown() override
    {
        // Leave valid (fake) entry points behind for the next tests.
        FakeGl restore;
    }
};

} // namespace

TEST_F(GlLoader, AsksForEveryEntryPointOnceInOrder)
{
    const char* missing = nullptr;
    EXPECT_TRUE(gl::load(&recordingLoader, &missing));
    EXPECT_EQ(missing, nullptr);
    EXPECT_EQ(g_asked, expectedNames());
}

TEST_F(GlLoader, EveryNameHasTheGlPrefixAndIsUnique)
{
    const std::vector<std::string> names = expectedNames();
    ASSERT_FALSE(names.empty());
    for (size_t i = 0; i < names.size(); ++i) {
        EXPECT_EQ(names[i].compare(0, 2, "gl"), 0) << names[i];
        for (size_t j = i + 1; j < names.size(); ++j) EXPECT_NE(names[i], names[j]);
    }
}

TEST_F(GlLoader, ReportsTheFirstEntryPointWhenNothingIsFound)
{
    g_failOn = "*";
    const char* missing = nullptr;
    EXPECT_FALSE(gl::load(&recordingLoader, &missing));
    ASSERT_NE(missing, nullptr);
    EXPECT_EQ(std::string(missing), expectedNames().front());
    // It stops at the first failure.
    EXPECT_EQ(g_asked.size(), 1u);
}

TEST_F(GlLoader, ReportsTheMissingEntryPointAndStopsThere)
{
    const std::vector<std::string> names = expectedNames();
    ASSERT_GT(names.size(), 3u);
    const size_t k = names.size() / 2;
    g_failOn = names[k];
    const char* missing = nullptr;
    EXPECT_FALSE(gl::load(&recordingLoader, &missing));
    ASSERT_NE(missing, nullptr);
    EXPECT_EQ(std::string(missing), names[k]);
    EXPECT_EQ(g_asked.size(), k + 1);
}

TEST_F(GlLoader, ReportsTheLastEntryPoint)
{
    const std::vector<std::string> names = expectedNames();
    g_failOn = names.back();
    const char* missing = nullptr;
    EXPECT_FALSE(gl::load(&recordingLoader, &missing));
    ASSERT_NE(missing, nullptr);
    EXPECT_EQ(std::string(missing), names.back());
    EXPECT_EQ(g_asked.size(), names.size());
}

TEST_F(GlLoader, MissingOutputIsOptional)
{
    g_failOn = "*";
    EXPECT_FALSE(gl::load(&recordingLoader, nullptr));
    g_failOn.clear();
    EXPECT_TRUE(gl::load(&recordingLoader, nullptr));
}

TEST_F(GlLoader, SucceedsWithTheFakeAndRoutesTheCalls)
{
    FakeGl* installed = nullptr;
    {
        FakeGl gl;   // throws if the fake lacks an entry point
        installed = FakeGl::current;
        EXPECT_EQ(installed, &gl);
        glClear(GL_COLOR_BUFFER_BIT);
        glViewport(1, 2, 30, 40);
        const GLubyte* version = glGetString(GL_VERSION);
        ASSERT_NE(version, nullptr);
        EXPECT_STREQ(reinterpret_cast<const char*>(version), "FakeGL 3.3");
        EXPECT_EQ(gl.count("glClear"), 1);
        EXPECT_EQ(gl.count("glViewport"), 1);
        EXPECT_EQ(gl.viewport[2], 30);
        EXPECT_EQ(gl.viewport[3], 40);
    }
    EXPECT_EQ(FakeGl::current, nullptr);
}
