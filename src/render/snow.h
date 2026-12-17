// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#pragma once

#include "game/board.h"
#include "render/mesh.h"

namespace render {

// Snow with some volume, where it gathers on and around the walls: a
// rounded, lumpy cap on the top of the low walls (overhanging a little), a
// cornice along the edges of the levels, clumps sliding down the faces, and
// drifts banked against the outside of the walls. Everything grows with the
// snow cover (0..1). The board itself only gets the thin layer of the shader.
MeshData buildSnow(const snake::Board& board, float wallThickness, float wallHeight, float cover);

} // namespace render
