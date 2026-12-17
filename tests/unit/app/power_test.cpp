// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/app/power.h (the performance power profile hold). The real powerprofilesctl is
// never run: on Linux PATH points to a folder with a harmless stand-in of that name.

#include <gtest/gtest.h>

#include <cstdlib>
#include <optional>
#include <string>

#include "app/power.h"
#include "temp_dir.h"

#if defined(__linux__)
#include <cerrno>
#include <fstream>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

using app::PerformanceHold;

TEST(Power, ReleaseWithoutAcquireIsHarmless)
{
    PerformanceHold h;
    h.set(false);
    h.set(false);
    SUCCEED();
}

TEST(Power, DestroyingAnUnusedHoldIsHarmless)
{
    for (int i = 0; i < 3; ++i) {
        PerformanceHold h;
    }
    SUCCEED();
}

#if !defined(__linux__)

TEST(Power, NotSupportedOffLinux)
{
    EXPECT_FALSE(PerformanceHold::supported());
}

TEST(Power, AcquireOffLinuxDoesNothing)
{
    PerformanceHold h;
    h.set(true);
    h.set(true);
    h.set(false);
    EXPECT_FALSE(PerformanceHold::supported());
}

#else

namespace {

// PATH for the scope, then the old one back.
class PathGuard
{
public:
    explicit PathGuard(const std::optional<std::string>& value)
    {
        if (const char* old = std::getenv("PATH")) old_ = std::string(old);
        if (value) setenv("PATH", value->c_str(), 1);
        else unsetenv("PATH");
    }
    ~PathGuard()
    {
        if (old_) setenv("PATH", old_->c_str(), 1);
        else unsetenv("PATH");
    }
    PathGuard(const PathGuard&) = delete;
    PathGuard& operator=(const PathGuard&) = delete;

private:
    std::optional<std::string> old_;
};

// A stand-in "powerprofilesctl" script in `dir`.
void writeFake(const TempDir& dir, const std::string& body, mode_t mode = 0755)
{
    const std::string path = dir.file("powerprofilesctl");
    {
        std::ofstream out(path);
        out << "#!/bin/sh\n" << body << "\n";
    }
    chmod(path.c_str(), mode);
}

// True when the test process has no child left (all reaped).
bool noChildren()
{
    errno = 0;
    return waitpid(-1, nullptr, WNOHANG) == -1 && errno == ECHILD;
}

} // namespace

TEST(Power, NotSupportedWithoutPowerprofilesctlOnThePath)
{
    TempDir empty;
    PathGuard p(empty.path().string());
    EXPECT_FALSE(PerformanceHold::supported());
}

TEST(Power, NotSupportedWithoutAPath)
{
    PathGuard p(std::nullopt);
    EXPECT_FALSE(PerformanceHold::supported());
}

TEST(Power, NotSupportedWhenItIsNotExecutable)
{
    TempDir dir;
    writeFake(dir, "exit 0", 0644);
    PathGuard p(dir.path().string());
    EXPECT_FALSE(PerformanceHold::supported());
}

TEST(Power, SupportedWhenFoundInAnyFolderOfThePath)
{
    TempDir empty, dir;
    writeFake(dir, "exit 0");
    PathGuard p("::" + empty.path().string() + ":" + dir.path().string());
    EXPECT_TRUE(PerformanceHold::supported());
}

TEST(Power, AcquireWhenNotSupportedSpawnsNothing)
{
    TempDir empty;
    PathGuard p(empty.path().string());
    ASSERT_TRUE(noChildren());
    PerformanceHold h;
    h.set(true);
    EXPECT_TRUE(noChildren());
    h.set(false);
}

TEST(Power, ReleaseStopsAndReapsTheHolder)
{
    // The stand-in waits like the real command would; release must end it
    // (otherwise this test hangs) and reap it.
    TempDir dir;
    const std::string fifo = dir.file("never_written");
    ASSERT_EQ(mkfifo(fifo.c_str(), 0600), 0);
    writeFake(dir, "read -r x < '" + fifo + "'");   // blocks: nobody opens the pipe to write
    PathGuard p(dir.path().string());
    ASSERT_TRUE(PerformanceHold::supported());
    ASSERT_TRUE(noChildren());
    PerformanceHold h;
    h.set(true);
    EXPECT_FALSE(noChildren());   // the holder runs
    h.set(false);
    EXPECT_TRUE(noChildren());
}

TEST(Power, AcquireTwiceHoldsOnce)
{
    TempDir dir;
    writeFake(dir, "exit 0");
    PathGuard p(dir.path().string());
    ASSERT_TRUE(noChildren());
    {
        PerformanceHold h;
        h.set(true);
        h.set(true);   // no second holder
        h.set(false);
        EXPECT_TRUE(noChildren());   // released once: nothing left
        h.set(false);
    }
    EXPECT_TRUE(noChildren());
}

TEST(Power, TheDestructorReleases)
{
    TempDir dir;
    writeFake(dir, "exit 0");
    PathGuard p(dir.path().string());
    ASSERT_TRUE(noChildren());
    {
        PerformanceHold h;
        h.set(true);
    }
    EXPECT_TRUE(noChildren());
}

#endif
