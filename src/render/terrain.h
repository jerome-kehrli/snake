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

// The 3D map, as meshes.
struct TerrainMeshes
{
    MeshData tops;     // the raised levels (drawn like the board's ground)
    MeshData cliffs;   // the walls between two levels: cells of rock the snake climbs
    MeshData rock;     // outside of the board: raw rock, under the rim
    MeshData rims;     // the low stone wall around the board, at every level
};

// Level of the top of the ground under the rim, next to cell x, y of the
// edge of the board (the highest of the cell and its neighbours).
int rimBase(const snake::Board& b, int x, int y);

TerrainMeshes buildTerrain(const snake::Board& b, float rimThickness, float rimHeight);

} // namespace render
