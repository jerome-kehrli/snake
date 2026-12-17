// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#pragma once

// GLSL sources, embedded in the executable (no file to deploy next to it).
namespace render::shaders {

// Material identifiers understood by the "lit" program.
enum Material : int
{
    kMatPlain = 0,
    kMatSkin = 1,
    kMatHead = 2,
    kMatEye = 3,
    kMatApple = 4,
    kMatLeaf = 5,
    kMatStem = 6,
    kMatGround = 7,
    kMatStone = 8,
    kMatRock = 9,
    kMatGold = 10,
    kMatShedSkin = 11,
    kMatFur = 12,
    kMatFoliage = 13,
    kMatBark = 14,
    kMatScorched = 15,
    kMatCliff = 16,      // walls between the levels of the 3D map
    kMatRawRock = 17,    // outside of the 3D map
    kMatMushroom = 18,   // fly agaric cap: red with white dots
    kMatSnow = 19,       // heaped snow (on and around the walls)
    kMatFarm = 20,       // farm animals and their fences: the colour of each part from the mesh (uv.x)
};

extern const char* const kLitVertex;
extern const char* kLitFragment();
// The weather effects that cost on every pixel are built into variants of
// the lit and grass programs, used only while they show.
enum WeatherFxBits : int
{
    kFxWater = 1,   // rain rings, ice cracks and bubbles, frost crystals
    kFxFog = 2,     // fog banks
};
extern const char* kLitFragment(int fx);
extern const char* kLitVertexFx(int fx);
extern const char* kGrassVertex(int fx);     // (only the fog banks: per vertex)

extern const char* const kShadowVertex;
extern const char* const kShadowFragment;

extern const char* const kSkyVertex;
extern const char* kSkyFragment();
extern const char* kCloudFragment();   // the low clouds, with kSkyVertex

extern const char* const kOverlayVertex;
extern const char* const kOverlayFragment;

extern const char* const kParticleVertex;
extern const char* const kParticleFragment;

extern const char* kGrassVertex();
extern const char* kGrassFragment();

extern const char* const kPostVertex;
extern const char* const kDownsampleFragment;
extern const char* const kUpsampleFragment;
extern const char* const kCompositeFragment;
extern const char* const kTaaFragment;      // temporal anti-aliasing (with kPostVertex)

extern const char* const kPrecipFragment;   // with kParticleVertex

// Water running off the levels: waterfalls, streams down the ladders, foam.
extern const char* const kWaterFxVertex;
extern const char* const kWaterFxFragment;

extern const char* const kHudVertex;
extern const char* const kHudFragment;

} // namespace render::shaders
