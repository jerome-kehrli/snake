// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#include "render/gl.h"

#define SNAKE_GL_DEFINE(ret, name, params) PFN_snake_gl##name snake_gl##name = nullptr;
SNAKE_GL_FUNCTIONS(SNAKE_GL_DEFINE)
#undef SNAKE_GL_DEFINE

namespace gl {

bool load(ProcLoader loader, const char** missing)
{
#define SNAKE_GL_LOAD(ret, name, params) \
    snake_gl##name = reinterpret_cast<PFN_snake_gl##name>(loader("gl" #name)); \
    if (!snake_gl##name) { if (missing) *missing = "gl" #name; return false; }
    SNAKE_GL_FUNCTIONS(SNAKE_GL_LOAD)
#undef SNAKE_GL_LOAD
    return true;
}

} // namespace gl
