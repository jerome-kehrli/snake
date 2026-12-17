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

// Mesa's OpenGL, for the computers whose graphics driver offers no OpenGL
// 3.3: virtual machines without 3D acceleration, Remote Desktop, a card
// running on "Microsoft Basic Display Adapter".
//
// The Windows package carries it in a "mesa" folder next to snake.exe. When
// the window cannot be made, the game starts itself again with Mesa loaded
// in place of Windows' opengl32.dll. Mesa then draws with the graphics card
// through DirectX 12 or Vulkan when it can, otherwise with the processor.
//
// The variable SNAKE_MESA_GL=1 asks for Mesa from the start. Elsewhere than on
// Windows, none of this does anything.

// True when this run uses Mesa.
bool onMesa();

// Before glfwInit(): loads Mesa when this run is meant to use it. GLFW then
// gets Mesa when it asks for opengl32.dll. False if Mesa was asked for but
// could not be loaded.
bool loadMesaIfAsked();

// Runs the game again, with the same arguments, on Mesa, and returns its exit
// code. -1 when that is not possible: not on Windows, already on Mesa, or no
// Mesa next to the game.
int relaunchOnMesa();

// True for a renderer that draws with the processor (llvmpipe, softpipe,
// Microsoft's WARP): the game then needs its low quality.
bool softwareRenderer(const char* renderer);

} // namespace app
