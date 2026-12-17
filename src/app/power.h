// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#pragma once

namespace app {

// Asks the system for its "performance" power profile while the game runs,
// and gives it back afterwards.
//
// On laptops the graphics chip lowers its clock when it believes the load is
// light; with a game that is just under that threshold the clock keeps
// changing, frames miss the screen refresh, and the motion stutters. Holding
// the performance profile avoids it.
//
// Linux: through power-profiles-daemon (powerprofilesctl), when present. The
// hold is tied to the game's process: it ends when the game ends, even if it
// crashes. Elsewhere: nothing (Windows manages the graphics clock itself).
class PerformanceHold
{
public:
    ~PerformanceHold() { release(); }
    void set(bool on) { on ? acquire() : release(); }
    static bool supported();

private:
    void acquire();
    void release();
#if defined(__linux__)
    int pid_ = 0;
#endif
};

} // namespace app
