// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#pragma once

#include "render/mesh.h"

// Stylized trees, built in code: faceted (flat shaded) foliage on a slightly
// bent trunk. Origin at the foot of the trunk, z up. In the UVs, u is the
// height relative to the whole tree (0 at the foot, 1 at the top) and v a
// random value per clump of leaves (colour variation).
namespace render::geometry {

enum class TreeKind { Round, Conifer };

struct TreeMeshes
{
    MeshData trunk;
    MeshData foliage;
    float height = 1.0f;   // top of the foliage
};

TreeMeshes tree(TreeKind kind, unsigned seed);

} // namespace render::geometry
