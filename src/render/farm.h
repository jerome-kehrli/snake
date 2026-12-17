// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#pragma once

// The farm animals around the board (CPU side, no OpenGL): cows in one fenced
// paddock, sheep in another, and two horses wandering in the meadow. They
// graze, walk about, stop and look around, lie down at night and stand with
// their heads low in the rain. Their bodies, the fences, and the pose of
// every part (legs walking, head grazing, tail flicking) for the renderer.

#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

#include <glm/glm.hpp>

#include "render/mesh.h"
#include "render/scenery.h"

namespace render::farm {

enum class Species { Cow, Sheep, Horse };
constexpr int kSpeciesCount = 3;

// The parts of a mesh, kept in the texture coordinate u (the shader gives
// each its colour; v runs along the wood of the fences).
enum Part : int
{
    kPartCoat = 0,    // the colour of the animal (with patches for the cows)
    kPartDark = 1,    // hooves, mane and tail, the sheep's face and legs
    kPartPink = 2,    // muzzle and udder
    kPartHorn = 3,
    kPartEye = 4,
    kPartWool = 5,
    kPartWhite = 6,   // the horse's blaze
    kPartWood = 7,    // the fences
};

// The body plan of an animal, in its own frame: x forward, y to its left,
// z up, the origin on the ground under the middle of the body.
struct Skeleton
{
    glm::vec3 hips[4];       // front left, front right, hind left, hind right
    float legLength = 0.6f;  // from the hips to the ground
    float legRadius = 0.06f;
    glm::vec3 neckBase{ 0.0f };   // where the neck turns
    glm::vec3 poll{ 0.0f };       // where the head turns, in the neck's frame
    glm::vec3 muzzle{ 0.0f };     // in the head's frame
    float neckRest = 0.0f;   // pitch of the neck, the head up (radians, + is down)
    float headRest = 0.0f;   // pitch of the head on the neck
    float headGraze = 0.0f;  // ... while grazing
    glm::vec3 tailBase{ 0.0f };
    float radius = 0.5f;     // keeps the others that far (separation)
    float reach = 1.0f;      // from the origin to the farthest point of it (head, tail)
    float lieDrop = 0.0f;    // how far the body goes down when it lies
    float walkSpeed = 0.4f;  // units per second
    float stride = 0.9f;     // ground covered by one cycle of the legs
};
const Skeleton& skeleton(Species s);

// Where the muzzle is (animal frame) for these pitches of the neck and head.
glm::vec3 muzzleAt(Species s, float neckPitch, float headPitch);
// The pitch of the neck that brings the muzzle down to the grass.
float grazePitch(Species s);

// The meshes, in the animal's frame. The neck turns at the origin of its
// mesh (placed at neckBase), the head at the origin of its own (placed at
// poll), the tail hangs from its origin (at tailBase).
// The legs: the upper part from the hip down along +z (the knee at the
// end), the lower part from the knee to the bottom of the hoof, along +z.
struct AnimalMeshes
{
    MeshData body;
    MeshData neck;
    MeshData head;
    MeshData tail;
    MeshData upper;
    MeshData lower;
};
AnimalMeshes buildAnimal(Species s);
// The length of the two parts of a leg.
float legSegment(Species s);
// The fence of a paddock (world coordinates): posts, rails, a gate.
// `rails`: 2 for the cows, 3 for the sheep (they would slip under).
MeshData buildFence(const scenery::Paddock& p, int rails, uint32_t seed);
constexpr float kFenceHeight = 0.66f;

struct Animal
{
    enum class Act { Graze, Walk, Stand, Trot };
    Species species = Species::Cow;
    int pen = -1;               // 0 the cows' paddock, 1 the sheep's, -1 free in the meadow
    glm::vec2 pos{ 0.0f };
    float yaw = 0.0f;           // radians: where it faces (x forward)
    float speed = 0.0f;
    Act act = Act::Graze;
    glm::vec2 target{ 0.0f };
    float timer = 0.0f;
    float phase = 0.0f;         // of the legs
    float graze = 0.0f;         // 0 head up .. 1 head down, grazing
    float lie = 0.0f;           // 0 standing .. 1 lying
    float look = 0.0f;          // head turned to the side (radians)
    float lookTarget = 0.0f;
    float flick = 0.0f;         // a tail flick going on (1 .. 0)
    float flickTimer = 2.0f;
    float shake = 0.0f;         // a head shake going on (1 .. 0): flies; a horse tosses its head
    float shakeTimer = 8.0f;
    float sleepAt = 0.6f;       // how dark it must be for it to lie down
    float size = 1.0f;
    int coat = 0;               // which colour
    float seed = 0.0f;          // 0..1: its own rhythm
};

// The pose of an animal: where every mesh goes (world matrices).
struct Pose
{
    glm::mat4 body{ 1.0f };
    glm::mat4 neck{ 1.0f };
    glm::mat4 head{ 1.0f };
    glm::mat4 tail{ 1.0f };
    glm::mat4 upper[4];
    glm::mat4 lower[4];
};
Pose pose(const Animal& a, float time);
// The bottom of each hoof (world), for the tests and the dust.
void feet(const Animal& a, float time, glm::vec3 out[4]);

// A hoof set down on the ground, as the animal walks (see Herd::steps).
struct Step
{
    Species species = Species::Cow;
    size_t animal = 0;       // which one (in Herd::animals)
    int leg = 0;             // front left, front right, hind left, hind right
    glm::vec2 pos{ 0.0f };   // under the hoof
    float yaw = 0.0f;        // where the animal faces
    float size = 1.0f;       // of the animal
};
// The print a hoof leaves in the snow or the mud: an ellipse turned by
// `angle` (length along it, then width), filled (shape 0) or the rim of a
// horseshoe (shape 1).
struct Hoofprint
{
    glm::vec2 pos{ 0.0f };
    float angle = 0.0f;
    glm::vec2 size{ 0.0f };
    int shape = 0;
};
// The prints of a step: the two halves of a cloven hoof (a cow, larger, a
// sheep, small), or the round print of a shod horse. Returns how many.
int hoofprints(const Step& s, Hoofprint out[2]);

class Herd
{
public:
    struct Conditions
    {
        float night = 0.0f;       // 0 day .. 1 dark
        float rain = 0.0f;
        float snow = 0.0f;        // snow falling
        glm::vec2 windDir{ 1.0f, 0.0f };   // where it blows to
        float wind = 0.0f;
    };

    // Everything placed again (a new board): `obstacles` are the trees and
    // the rocks around (the horses go round them).
    void init(const scenery::Layout& l, const glm::vec2& boardHalf, const std::vector<scenery::Obstacle>& obstacles);
    void clear() { animals_.clear(); }
    void update(float dt, const Conditions& c);

    const std::vector<Animal>& animals() const { return animals_; }
    const scenery::Layout& layout() const { return layout_; }
    // May the animal stand there (all of it in its paddock, or for a horse
    // in the open meadow: not on the board, in a paddock, the pond, the
    // cottage, a tree or a rock)?
    bool allowed(const Animal& a, const glm::vec2& p) const;
    // A call to play: a cow mooing, a sheep bleating, a horse neighing.
    bool takeCall(Species* s, glm::vec2* at);
    // The hooves set down during the last update (walking: none while
    // standing or lying).
    const std::vector<Step>& steps() const { return steps_; }

private:
    float rnd(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng_); }
    bool pathClear(const Animal& a, const glm::vec2& from, const glm::vec2& to) const;
    bool pickTarget(Animal& a, float minDist, float maxDist);
    glm::vec2 randomSpot(const Animal& a);
    void decide(size_t i, const Conditions& c);

    std::vector<Animal> animals_;
    std::vector<Step> steps_;
    struct Cycle { float phase; bool trot; };
    std::vector<Cycle> cycles_;   // of the legs, before the update
    scenery::Layout layout_;
    glm::vec2 boardHalf_{ 9.0f };
    std::vector<scenery::Obstacle> obstacles_;
    std::mt19937 rng_{ 1u };
    float time_ = 0.0f;
    float callTimer_[kSpeciesCount] = { 20.0f, 12.0f, 30.0f };
    bool call_ = false;
    Species callSpecies_ = Species::Cow;
    glm::vec2 callAt_{ 0.0f };
};

} // namespace render::farm
