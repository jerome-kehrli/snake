// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// A real OpenGL 3.3 core context for the tests in tests/gl, created without
// showing anything:
//
//   - Linux: EGL, headless (Mesa's surfaceless platform, or the GPU device),
//     so it works without a display, in CI, over SSH. With
//     LIBGL_ALWAYS_SOFTWARE=1 Mesa renders on the CPU (llvmpipe): the same
//     pixels on any machine.
//   - Elsewhere, or when EGL is not there: a hidden GLFW window.
//
// When no context can be made (no GPU nor Mesa, Wine without a display...),
// the GL tests are skipped, not failed: SNAKE_REQUIRE_GL() does that.
// SNAKE_TEST_GL=egl|glfw|none chooses the way.

#pragma once

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "render/gl.h"

class GlContext
{
public:
    // The shared context of the test process, made current; null if none.
    static GlContext* get();
    static const std::string& whyNot();

    const std::string& description() const { return description_; }

    virtual ~GlContext() = default;

protected:
    std::string description_;
};

// An offscreen colour + depth target to render into and read back.
class Target
{
public:
    Target(int width, int height);
    ~Target();
    Target(const Target&) = delete;
    Target& operator=(const Target&) = delete;

    GLuint fbo() const { return fbo_; }
    bool complete() const { return complete_; }
    int width() const { return w_; }
    int height() const { return h_; }
    // RGB, bottom row first.
    std::vector<unsigned char> read() const;

private:
    int w_, h_;
    GLuint fbo_ = 0, color_ = 0, depth_ = 0;
    bool complete_ = false;
};

// Every error the GL reported since the last call (and clears them).
std::vector<GLenum> glErrors();

#define SNAKE_REQUIRE_GL()                                                   \
    do {                                                                     \
        if (!GlContext::get()) GTEST_SKIP() << "no OpenGL 3.3 context: " << GlContext::whyNot(); \
    } while (0)
