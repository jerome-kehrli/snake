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

// Procedural meshes. Everything is built in code: the game needs no asset file.
// Units: one board cell is 1.0, Z is up.
namespace render::geometry {

MeshData sphere(float radius, int slices, int stacks);
MeshData box(const glm::vec3& size);                   // centred on the origin
MeshData plane(float halfSize);                        // z = 0, normal +z
MeshData cylinder(float radius, float height, int segments);  // along +z from 0
MeshData torus(float R, float r, int segments, int sides);      // around +z

// Low stone walls surrounding a width x height board centred on the origin.
MeshData walls(int width, int height, float thickness, float wallHeight);

// Unit apple (radius ~1, base at z = -0.9), poles along z.
MeshData apple();
// Leaf of length 1 along +x, lying in the xy plane.
MeshData leaf();

// Snake head. Origin at the neck joint, looking towards +x, z up. The UVs
// follow the same convention as the body tube (u along, v around).
MeshData snakeHead();
// Forked tongue (about 0.22 long) along +x.
MeshData tongue();

// Irregular rock of radius ~1.
MeshData rock(unsigned seed);

// A field mouse, about 0.5 long, looking towards +x, standing on z = 0:
// body and head (one mesh), an ear (to place twice) and a long tail.
MeshData mouseBody();
MeshData mouseEar();
MeshData mouseTail();

// A frog, about 0.35 long, looking towards +x, sitting on z = 0 (without
// its eyes: two spheres, placed by the renderer).
MeshData frogBody();

} // namespace render::geometry
