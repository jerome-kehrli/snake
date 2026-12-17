// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/app/gl_fallback.h (Mesa's OpenGL when the driver has no
// OpenGL 3.3). Nothing here starts a process: a relaunch is only tried where
// it must be refused.

#include <gtest/gtest.h>

#include <cstdlib>

#include "app/gl_fallback.h"

#if defined(_WIN32)
#include <windows.h>
#endif

namespace {

#if defined(_WIN32)
// Sets SNAKE_MESA_GL for one test, and removes it afterwards.
struct MesaVariable
{
    explicit MesaVariable(const char* value) { SetEnvironmentVariableA("SNAKE_MESA_GL", value); }
    ~MesaVariable() { SetEnvironmentVariableA("SNAKE_MESA_GL", nullptr); }
};
#endif

} // namespace

TEST(GlFallback, SoftwareRenderers)
{
    EXPECT_TRUE(app::softwareRenderer("llvmpipe (LLVM 21.1.8, 256 bits)"));
    EXPECT_TRUE(app::softwareRenderer("softpipe"));
    EXPECT_TRUE(app::softwareRenderer("D3D12 (Microsoft Basic Render Driver)"));
    EXPECT_TRUE(app::softwareRenderer("WARP"));
    EXPECT_FALSE(app::softwareRenderer("AMD Radeon 780M (radeonsi, gfx1103, LLVM 21.1.8, DRM 3.64)"));
    EXPECT_FALSE(app::softwareRenderer("D3D12 (NVIDIA GeForce RTX 4060)"));
    EXPECT_FALSE(app::softwareRenderer("zink Vulkan 1.3(Intel(R) UHD Graphics 620)"));
    EXPECT_FALSE(app::softwareRenderer(""));
    EXPECT_FALSE(app::softwareRenderer(nullptr));
}

TEST(GlFallback, NotOnMesaUnlessAsked)
{
    EXPECT_FALSE(app::onMesa());
    EXPECT_TRUE(app::loadMesaIfAsked());   // nothing asked, nothing to load
#if defined(_WIN32)
    {
        MesaVariable off("0");
        EXPECT_FALSE(app::onMesa());
    }
    {
        MesaVariable on("1");
        EXPECT_TRUE(app::onMesa());
    }
    EXPECT_FALSE(app::onMesa());
#endif
}

TEST(GlFallback, NoRelaunchFromMesaNorOffWindows)
{
#if defined(_WIN32)
    // Already on Mesa: starting again would loop.
    MesaVariable on("1");
#endif
    EXPECT_EQ(app::relaunchOnMesa(), -1);
}
