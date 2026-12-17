// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#include "app/power.h"

#if defined(__linux__)
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <spawn.h>
#include <string>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace app {

namespace {
bool onPath(const char* name)
{
    const char* path = std::getenv("PATH");
    if (!path) return false;
    std::string p(path);
    size_t start = 0;
    while (start <= p.size()) {
        const size_t end = p.find(':', start);
        const std::string dir = p.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (!dir.empty() && access((dir + "/" + name).c_str(), X_OK) == 0) return true;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return false;
}
} // namespace

bool PerformanceHold::supported() { return onPath("powerprofilesctl"); }

void PerformanceHold::acquire()
{
    if (pid_ > 0 || !supported()) return;
    // powerprofilesctl holds the profile as long as the command it runs;
    // that command waits for the game to end.
    const std::string me = std::to_string(getpid());
    const std::string wait = "--pid=" + me;
    const char* argv[] = { "powerprofilesctl", "launch", "-p", "performance", "-r", "Snake (smooth frame rate)", "--",
                           "tail", wait.c_str(), "-f", "/dev/null", nullptr };
    posix_spawn_file_actions_t files;
    posix_spawn_file_actions_init(&files);
    posix_spawn_file_actions_addopen(&files, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&files, 2, "/dev/null", O_WRONLY, 0);
    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&attr, 0);   // its own group: released all at once
    pid_t pid = 0;
    if (posix_spawnp(&pid, "powerprofilesctl", &files, &attr, const_cast<char* const*>(argv), environ) == 0) pid_ = pid;
    posix_spawn_file_actions_destroy(&files);
    posix_spawnattr_destroy(&attr);
}

void PerformanceHold::release()
{
    if (pid_ <= 0) return;
    kill(-pid_, SIGTERM);
    waitpid(pid_, nullptr, 0);
    pid_ = 0;
}

} // namespace app

#else

namespace app {
bool PerformanceHold::supported() { return false; }
void PerformanceHold::acquire() {}
void PerformanceHold::release() {}
} // namespace app

#endif
