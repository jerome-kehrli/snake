// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#include "render/farm.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

namespace render::farm {

namespace {

constexpr float kPi = 3.14159265358979f;

// The legs at rest (radians, + is backwards): the upper part, and the bend
// of the knee (front) or the hock (hind) under it.
constexpr float kFrontSwing = 0.0f, kFrontBend = 0.05f;
constexpr float kHindSwing = 0.2f, kHindBend = -0.22f;

glm::mat4 rotY(const glm::mat4& m, float a) { return glm::rotate(m, a, glm::vec3(0, 1, 0)); }

float approach(float v, float target, float step)
{
    return v < target ? std::min(target, v + step) : std::max(target, v - step);
}

float wrapAngle(float a)
{
    a = std::fmod(a, 2.0f * kPi);
    if (a > kPi) a -= 2.0f * kPi;
    if (a < -kPi) a += 2.0f * kPi;
    return a;
}

// --- Faceted shapes --------------------------------------------------------
// Every face is flat (its own normal); u is the part (its colour), v runs
// along `grain` (the wood of the fences).

struct Builder
{
    MeshData& m;
    int part = kPartCoat;
    glm::vec4 grain{ 0.0f };   // xyz: direction, w: offset

    void face(std::vector<glm::vec3> pts, const glm::vec3& inside)
    {
        if (pts.size() < 3) return;
        glm::vec3 centroid(0.0f);
        for (const glm::vec3& p : pts) centroid += p;
        centroid /= static_cast<float>(pts.size());
        glm::vec3 n(0.0f);
        for (size_t i = 1; i + 1 < pts.size(); ++i) n += glm::cross(pts[i] - pts[0], pts[i + 1] - pts[0]);
        if (glm::length(n) < 1e-10f) return;
        n = glm::normalize(n);
        if (glm::dot(n, centroid - inside) < 0.0f) {
            std::reverse(pts.begin(), pts.end());
            n = -n;
        }
        glm::vec3 t = pts[1] - pts[0];
        t = glm::length(t) > 1e-9f ? glm::normalize(t) : glm::vec3(1.0f, 0.0f, 0.0f);
        const uint32_t base = static_cast<uint32_t>(m.vertices.size());
        for (const glm::vec3& p : pts) {
            Vertex v;
            v.position = p;
            v.normal = n;
            v.tangent = t;
            v.uv = glm::vec2(static_cast<float>(part), glm::dot(p, glm::vec3(grain)) + grain.w);
            m.vertices.push_back(v);
        }
        for (uint32_t i = 1; i + 1 < static_cast<uint32_t>(pts.size()); ++i) m.indices.insert(m.indices.end(), { base, base + i, base + i + 1 });
    }

    // A rounded lump: an ellipsoid (squareness < 1: boxier), turned by `axes`.
    void blob(const glm::vec3& c, const glm::vec3& r, float square = 1.0f, int slices = 8, int stacks = 5,
              const glm::mat3& axes = glm::mat3(1.0f))
    {
        auto at = [&](int i, int j) {
            const float th = -0.5f * kPi + kPi * static_cast<float>(i) / static_cast<float>(stacks);
            const float ph = 2.0f * kPi * static_cast<float>(j) / static_cast<float>(slices);
            glm::vec3 u(std::cos(th) * std::cos(ph), std::cos(th) * std::sin(ph), std::sin(th));
            for (int k = 0; k < 3; ++k) u[k] = (u[k] < 0.0f ? -1.0f : 1.0f) * std::pow(std::fabs(u[k]), square);
            return c + axes * (u * r);
        };
        for (int i = 0; i < stacks; ++i)
            for (int j = 0; j < slices; ++j) {
                if (i == 0) face({ at(0, 0), at(1, j + 1), at(1, j) }, c);
                else if (i == stacks - 1) face({ at(i, j), at(i, j + 1), at(stacks, 0) }, c);
                else face({ at(i, j), at(i, j + 1), at(i + 1, j + 1), at(i + 1, j) }, c);
            }
    }

    // A tapering prism from a to b, closed at both ends.
    void tube(const glm::vec3& a, const glm::vec3& b, float ra, float rb, int sides = 6, float flat = 1.0f)
    {
        const glm::vec3 d = b - a;
        const float len = glm::length(d);
        if (len < 1e-6f) return;
        const glm::vec3 z = d / len;
        const glm::vec3 x = glm::normalize(glm::cross(std::fabs(z.y) < 0.9f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0), z));
        const glm::vec3 y = glm::cross(z, x);
        std::vector<glm::vec3> ca, cb;
        for (int i = 0; i < sides; ++i) {
            const float t = 2.0f * kPi * (static_cast<float>(i) + 0.5f) / static_cast<float>(sides);
            const glm::vec3 o = x * std::cos(t) * flat + y * std::sin(t);
            ca.push_back(a + o * ra);
            cb.push_back(b + o * rb);
        }
        const glm::vec3 mid = 0.5f * (a + b);
        for (int i = 0; i < sides; ++i) {
            const int j = (i + 1) % sides;
            face({ ca[static_cast<size_t>(i)], ca[static_cast<size_t>(j)], cb[static_cast<size_t>(j)], cb[static_cast<size_t>(i)] }, mid);
        }
        face(ca, mid);
        face(cb, mid);
    }

    // A squared beam (posts, rails): `w` wide across, `h` high, from a to b.
    void beam(const glm::vec3& a, const glm::vec3& b, float w, float h, const glm::vec3& up = glm::vec3(0, 0, 1))
    {
        const glm::vec3 z = glm::normalize(b - a);
        glm::vec3 x = glm::cross(up, z);
        if (glm::length(x) < 1e-4f) x = glm::vec3(1, 0, 0);
        x = glm::normalize(x);
        const glm::vec3 y = glm::cross(z, x);
        grain = glm::vec4(z, grain.w);
        glm::vec3 c[8];
        for (int k = 0; k < 4; ++k) {
            const float sx = (k == 1 || k == 2) ? 0.5f : -0.5f;
            const float sy = (k >= 2) ? 0.5f : -0.5f;
            c[k] = a + x * (sx * w) + y * (sy * h);
            c[k + 4] = b + x * (sx * w) + y * (sy * h);
        }
        const glm::vec3 mid = 0.5f * (a + b);
        face({ c[0], c[1], c[2], c[3] }, mid);
        face({ c[4], c[5], c[6], c[7] }, mid);
        for (int k = 0; k < 4; ++k) {
            const int j = (k + 1) % 4;
            face({ c[k], c[j], c[j + 4], c[k + 4] }, mid);
        }
    }
};

// A frame whose x axis runs from a to b (y to the side, horizontal).
glm::mat3 along(const glm::vec3& a, const glm::vec3& b)
{
    const glm::vec3 x = glm::normalize(b - a);
    const glm::vec3 y(0.0f, 1.0f, 0.0f);
    return glm::mat3(x, y, glm::cross(x, y));
}

Skeleton makeSkeleton(Species s)
{
    Skeleton k;
    if (s == Species::Cow) {
        k.hips[0] = { 0.47f, 0.16f, 0.62f };
        k.hips[1] = { 0.47f, -0.16f, 0.62f };
        k.hips[2] = { -0.50f, 0.16f, 0.62f };
        k.hips[3] = { -0.50f, -0.16f, 0.62f };
        k.legLength = 0.62f;
        k.legRadius = 0.07f;
        k.neckBase = { 0.58f, 0.0f, 0.80f };
        k.poll = { 0.36f, 0.0f, -0.02f };
        k.muzzle = { 0.36f, 0.0f, -0.26f };
        k.neckRest = 0.10f;
        k.headRest = 0.35f;
        k.headGraze = -0.25f;
        k.tailBase = { -0.74f, 0.0f, 0.90f };
        k.radius = 0.62f;
        k.reach = 1.3f;
        k.lieDrop = 0.42f;
        k.walkSpeed = 0.32f;
        k.stride = 0.95f;
    } else if (s == Species::Sheep) {
        k.hips[0] = { 0.24f, 0.11f, 0.37f };
        k.hips[1] = { 0.24f, -0.11f, 0.37f };
        k.hips[2] = { -0.25f, 0.11f, 0.37f };
        k.hips[3] = { -0.25f, -0.11f, 0.37f };
        k.legLength = 0.37f;
        k.legRadius = 0.035f;
        k.neckBase = { 0.34f, 0.0f, 0.50f };
        k.poll = { 0.19f, 0.0f, 0.03f };
        k.muzzle = { 0.25f, 0.0f, -0.14f };
        k.neckRest = -0.1f;
        k.headRest = 0.35f;
        k.headGraze = -0.45f;
        k.tailBase = { -0.40f, 0.0f, 0.56f };
        k.radius = 0.42f;
        k.reach = 0.8f;
        k.lieDrop = 0.25f;
        k.walkSpeed = 0.36f;
        k.stride = 0.6f;
    } else {
        k.hips[0] = { 0.45f, 0.12f, 0.80f };
        k.hips[1] = { 0.45f, -0.12f, 0.80f };
        k.hips[2] = { -0.47f, 0.12f, 0.80f };
        k.hips[3] = { -0.47f, -0.12f, 0.80f };
        k.legLength = 0.80f;
        k.legRadius = 0.06f;
        k.neckBase = { 0.52f, 0.0f, 0.95f };
        k.poll = { 0.30f, 0.0f, 0.42f };
        k.muzzle = { 0.26f, 0.0f, -0.34f };
        k.neckRest = 0.0f;
        k.headRest = 0.0f;
        k.headGraze = -1.6f;
        k.tailBase = { -0.70f, 0.0f, 1.02f };
        k.radius = 0.68f;
        k.reach = 1.45f;
        k.lieDrop = 0.62f;
        k.walkSpeed = 0.5f;
        k.stride = 1.2f;
    }
    return k;
}

} // namespace

const Skeleton& skeleton(Species s)
{
    static const Skeleton k[kSpeciesCount] = { makeSkeleton(Species::Cow), makeSkeleton(Species::Sheep), makeSkeleton(Species::Horse) };
    return k[static_cast<int>(s)];
}

glm::vec3 muzzleAt(Species s, float neckPitch, float headPitch)
{
    const Skeleton& k = skeleton(s);
    glm::mat4 m = rotY(glm::translate(glm::mat4(1.0f), k.neckBase), neckPitch);
    m = rotY(glm::translate(m, k.poll), headPitch);
    return glm::vec3(m * glm::vec4(k.muzzle, 1.0f));
}

float grazePitch(Species s)
{
    static float cached[kSpeciesCount] = { -1.0f, -1.0f, -1.0f };
    float& c = cached[static_cast<int>(s)];
    if (c >= 0.0f) return c;
    // Lower the neck until the muzzle is in the grass.
    const float head = skeleton(s).headGraze;
    float lo = 0.0f, hi = 2.6f;
    for (int i = 0; i < 40; ++i) {
        const float mid = 0.5f * (lo + hi);
        if (muzzleAt(s, mid, head).z > 0.05f) lo = mid;
        else hi = mid;
    }
    c = 0.5f * (lo + hi);
    return c;
}

float legSegment(Species s)
{
    // Both parts alike; the leg stands its full length at rest.
    const float front = std::cos(kFrontSwing) + std::cos(kFrontSwing + kFrontBend);
    const float hind = std::cos(kHindSwing) + std::cos(kHindSwing + kHindBend);
    return skeleton(s).legLength / (0.5f * (front + hind));
}

AnimalMeshes buildAnimal(Species s)
{
    AnimalMeshes a;
    const Skeleton& k = skeleton(s);
    const float seg = legSegment(s);
    const float r = k.legRadius;
    Builder body{ a.body }, neck{ a.neck }, head{ a.head }, tail{ a.tail }, upper{ a.upper }, lower{ a.lower };
    // The legs: a thigh, a knee, a slimmer shank and the hoof.
    upper.tube(glm::vec3(0.0f, 0.0f, -0.04f), glm::vec3(0.0f, 0.0f, seg), r * 1.25f, r * 0.8f, 6);
    upper.blob(glm::vec3(0.0f, 0.0f, seg), glm::vec3(r * 0.85f), 1.0f, 6, 4);
    if (s == Species::Sheep) lower.part = kPartDark;
    const float hoof = s == Species::Sheep ? 0.05f : 0.08f;
    lower.tube(glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, seg - hoof), r * 0.75f, r * 0.62f, 6);
    lower.part = kPartDark;
    lower.tube(glm::vec3(0.0f, 0.0f, seg - hoof), glm::vec3(0.0f, 0.0f, seg), r * 0.7f, r * 0.85f, 6);

    if (s == Species::Cow) {
        // A boxy body, the hip bones and the withers showing, the udder.
        body.blob({ 0.0f, 0.0f, 0.74f }, { 0.74f, 0.28f, 0.26f }, 0.7f, 10, 6);
        for (float y : { -0.14f, 0.14f }) body.blob({ -0.52f, y, 0.93f }, { 0.11f, 0.08f, 0.06f }, 1.0f, 6, 4);
        body.blob({ 0.36f, 0.0f, 0.94f }, { 0.22f, 0.15f, 0.08f }, 1.0f, 6, 4);
        body.part = kPartPink;
        body.blob({ -0.32f, 0.0f, 0.48f }, { 0.14f, 0.12f, 0.09f }, 0.9f, 7, 4);
        for (float x : { -0.37f, -0.27f })
            for (float y : { -0.05f, 0.05f }) body.tube({ x, y, 0.44f }, { x, y, 0.37f }, 0.018f, 0.014f, 5);
        // The neck, with the dewlap under it.
        neck.tube({ -0.10f, 0.0f, 0.0f }, k.poll, 0.21f, 0.13f, 8);
        neck.blob({ 0.12f, 0.0f, -0.15f }, { 0.17f, 0.06f, 0.10f }, 1.0f, 6, 4);
        // The head: long, the muzzle pink, short horns.
        head.tube({ -0.02f, 0.0f, 0.02f }, { 0.30f, 0.0f, -0.21f }, 0.12f, 0.085f, 7);
        head.blob({ 0.02f, 0.0f, 0.02f }, { 0.10f, 0.12f, 0.10f }, 1.0f, 7, 4);
        for (float sd : { -1.0f, 1.0f }) {
            head.blob({ -0.02f, 0.17f * sd, 0.0f }, { 0.04f, 0.08f, 0.035f }, 1.0f, 6, 3);
            head.part = kPartHorn;
            head.tube({ 0.0f, 0.09f * sd, 0.09f }, { 0.02f, 0.2f * sd, 0.14f }, 0.03f, 0.022f, 5);
            head.tube({ 0.02f, 0.2f * sd, 0.14f }, { 0.07f, 0.24f * sd, 0.24f }, 0.022f, 0.007f, 5);
            head.part = kPartEye;
            head.blob({ 0.10f, 0.105f * sd, -0.03f }, glm::vec3(0.022f), 1.0f, 5, 3);
            head.part = kPartCoat;
        }
        head.part = kPartPink;
        head.blob({ 0.34f, 0.0f, -0.24f }, { 0.075f, 0.095f, 0.08f }, 0.9f, 7, 4);
        // The tail, with its tuft.
        tail.tube({ 0.0f, 0.0f, 0.0f }, { -0.05f, 0.0f, -0.62f }, 0.026f, 0.015f, 5);
        tail.part = kPartDark;
        tail.blob({ -0.05f, 0.0f, -0.66f }, { 0.04f, 0.04f, 0.08f }, 1.0f, 5, 4);
    } else if (s == Species::Sheep) {
        // A round fleece of lumps.
        body.part = kPartWool;
        body.blob({ 0.0f, 0.0f, 0.50f }, { 0.40f, 0.27f, 0.23f }, 0.9f, 9, 6);
        for (int i = 0; i < 22; ++i) {
            const float fx = std::fmod(static_cast<float>(i) * 0.618034f + 0.1f, 1.0f);
            const float fa = std::fmod(static_cast<float>(i) * 0.381966f + 0.27f, 1.0f);
            const float x = -0.34f + 0.68f * fx;
            const float th = -1.7f + 3.4f * fa;
            const float w = std::sqrt(std::max(0.0f, 1.0f - (x / 0.42f) * (x / 0.42f)));
            const glm::vec3 c(x, 0.25f * w * std::sin(th), 0.50f + 0.21f * w * std::cos(th));
            const float rr = 0.10f + 0.04f * std::fmod(static_cast<float>(i) * 0.7548f, 1.0f);
            body.blob(c, glm::vec3(rr, rr, rr * 0.85f), 1.0f, 6, 4);
        }
        neck.part = kPartWool;
        neck.tube({ -0.05f, 0.0f, -0.02f }, k.poll, 0.15f, 0.11f, 7);
        neck.blob({ 0.06f, 0.0f, 0.02f }, glm::vec3(0.14f), 1.0f, 6, 4);
        // A dark face, a cap of wool, ears out to the sides.
        head.part = kPartDark;
        head.tube({ 0.0f, 0.0f, 0.0f }, { 0.22f, 0.0f, -0.12f }, 0.075f, 0.05f, 6);
        head.blob({ 0.06f, 0.0f, -0.02f }, { 0.10f, 0.075f, 0.085f }, 1.0f, 6, 4);
        head.blob({ 0.23f, 0.0f, -0.125f }, { 0.045f, 0.045f, 0.04f }, 1.0f, 5, 3);
        for (float sd : { -1.0f, 1.0f }) {
            head.part = kPartDark;
            head.blob({ -0.01f, 0.11f * sd, 0.01f }, { 0.03f, 0.075f, 0.02f }, 1.0f, 5, 3);
            head.part = kPartEye;
            head.blob({ 0.08f, 0.07f * sd, 0.0f }, glm::vec3(0.016f), 1.0f, 5, 3);
        }
        head.part = kPartWool;
        head.blob({ -0.01f, 0.0f, 0.06f }, { 0.09f, 0.09f, 0.07f }, 1.0f, 6, 4);
        tail.part = kPartWool;
        tail.tube({ 0.0f, 0.0f, 0.0f }, { -0.03f, 0.0f, -0.16f }, 0.05f, 0.04f, 5);
    } else {
        // A slender, deep-chested body, the rump rounded.
        body.blob({ 0.0f, 0.0f, 0.95f }, { 0.62f, 0.22f, 0.23f }, 0.8f, 10, 6);
        body.blob({ 0.40f, 0.0f, 0.93f }, { 0.26f, 0.21f, 0.25f }, 1.0f, 8, 5);
        body.blob({ -0.42f, 0.0f, 0.98f }, { 0.27f, 0.215f, 0.24f }, 1.0f, 8, 5);
        body.blob({ 0.30f, 0.0f, 1.08f }, { 0.18f, 0.10f, 0.08f }, 1.0f, 6, 4);
        // The neck, rising, with the mane along its top.
        neck.tube({ -0.05f, 0.0f, -0.05f }, k.poll, 0.17f, 0.095f, 7, 0.85f);
        neck.part = kPartDark;
        const glm::vec3 m0(-0.16f, 0.0f, 0.07f), m1(0.24f, 0.0f, 0.48f);
        for (int i = 0; i < 10; ++i) {
            const float t = static_cast<float>(i) / 9.0f;
            neck.blob(glm::mix(m0, m1, t), { 0.07f, 0.028f, 0.075f - 0.02f * t }, 1.0f, 6, 3, along(m0, m1));
        }
        // The head: long, the muzzle dark, a white blaze, upright ears.
        const glm::vec3 nose(0.23f, 0.0f, -0.30f);
        head.tube({ 0.0f, 0.0f, 0.0f }, nose, 0.085f, 0.06f, 7);
        head.blob({ 0.03f, 0.0f, -0.07f }, { 0.10f, 0.07f, 0.10f }, 1.0f, 6, 4);
        head.part = kPartDark;
        head.blob({ 0.25f, 0.0f, -0.33f }, { 0.07f, 0.06f, 0.07f }, 1.0f, 6, 4);
        head.blob({ 0.02f, 0.0f, 0.08f }, { 0.05f, 0.04f, 0.04f }, 1.0f, 5, 3);
        head.part = kPartWhite;
        {
            const glm::vec3 ax = glm::normalize(nose);
            const glm::vec3 out = glm::normalize(glm::vec3(-ax.z, 0.0f, ax.x));   // the front of the face
            head.blob(0.45f * nose + out * 0.065f, { 0.11f, 0.022f, 0.02f }, 1.0f, 6, 3,
                      glm::mat3(ax, glm::vec3(0, 1, 0), out));
        }
        for (float sd : { -1.0f, 1.0f }) {
            head.part = kPartCoat;
            head.tube({ -0.02f, 0.05f * sd, 0.05f }, { -0.01f, 0.065f * sd, 0.17f }, 0.026f, 0.008f, 5);
            head.part = kPartEye;
            head.blob({ 0.05f, 0.075f * sd, -0.04f }, glm::vec3(0.02f), 1.0f, 5, 3);
        }
        tail.part = kPartDark;
        tail.tube({ 0.0f, 0.0f, 0.0f }, { -0.12f, 0.0f, -0.10f }, 0.05f, 0.07f, 6);
        tail.tube({ -0.12f, 0.0f, -0.10f }, { -0.17f, 0.0f, -0.66f }, 0.07f, 0.035f, 6, 0.7f);
    }
    return a;
}

MeshData buildFence(const scenery::Paddock& p, int rails, uint32_t seed)
{
    MeshData m;
    Builder b{ m, kPartWood };
    std::mt19937 rng(seed * 2246822519u + 3266489917u);
    auto rnd = [&rng](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(rng); };
    const float H = kFenceHeight;
    const float heights3[3] = { 0.17f, 0.36f, 0.55f };
    const float heights2[2] = { 0.28f, 0.52f };
    const float* heights = rails >= 3 ? heights3 : heights2;
    const int n = rails >= 3 ? 3 : 2;
    const float gateHalf = 0.62f;
    // Around the rectangle (local frame), side by side: bottom, right, top, left.
    const glm::vec2 c[4] = { { -p.half.x, -p.half.y }, { p.half.x, -p.half.y }, { p.half.x, p.half.y }, { -p.half.x, p.half.y } };
    struct Post { glm::vec3 foot, top; bool gate; };
    for (int side = 0; side < 4; ++side) {
        const glm::vec2 a = c[side], e = c[(side + 1) % 4];
        const float len = glm::length(e - a);
        const glm::vec2 dir = (e - a) / len;
        const glm::vec2 out = glm::vec2(dir.y, -dir.x);   // away from the middle
        const bool gateSide = (side == 0 && p.gate < 0) || (side == 2 && p.gate > 0);
        // Where the posts stand along this side (the gate in the middle,
        // between two stouter posts).
        std::vector<float> at;
        std::vector<bool> gatePost;
        auto run = [&](float from, float to, bool firstIsGate) {
            const int k = std::max(1, static_cast<int>(std::ceil((to - from) / 1.15f)));
            for (int i = 0; i < k; ++i) {
                float t = from + (to - from) * static_cast<float>(i) / static_cast<float>(k);
                if (i > 0) t += rnd(-0.08f, 0.08f);
                at.push_back(t);
                gatePost.push_back(i == 0 && firstIsGate);
            }
        };
        if (gateSide) {
            run(0.0f, 0.5f * len - gateHalf, false);
            run(0.5f * len - gateHalf, 0.5f * len - gateHalf + 0.01f, true);
            run(0.5f * len + gateHalf, len, true);
        } else {
            run(0.0f, len, false);
        }
        at.push_back(len);
        gatePost.push_back(false);
        std::vector<Post> posts;
        for (size_t i = 0; i < at.size(); ++i) {
            const glm::vec2 q = a + dir * at[i];
            const glm::vec2 w = scenery::paddockWorld(p, q);
            const glm::vec2 lean = glm::vec2(rnd(-0.035f, 0.035f), rnd(-0.035f, 0.035f));
            const float h = H + rnd(-0.03f, 0.03f) + (gatePost[i] ? 0.08f : 0.0f);
            posts.push_back({ glm::vec3(w, -0.05f), glm::vec3(w + lean, h), gatePost[i] });
        }
        // The posts (each corner once: the last of a side is the first of the next).
        for (size_t i = 0; i + 1 < posts.size(); ++i) {
            const float w = posts[i].gate ? 0.12f : 0.09f;
            b.grain.w = rnd(0.0f, 10.0f);
            b.beam(posts[i].foot, posts[i].top, w, w, glm::vec3(scenery::paddockWorld(p, out) - p.centre, 0.0f));
        }
        // The rails, on the outer side of the posts, sagging a little.
        const glm::vec3 shift(scenery::paddockWorld(p, out * 0.065f) - p.centre, 0.0f);
        for (size_t i = 0; i + 1 < posts.size(); ++i) {
            const Post& p0 = posts[i];
            const Post& p1 = posts[i + 1];
            const bool gate = p0.gate && p1.gate;
            for (int r = 0; r < (gate ? 3 : n); ++r) {
                const float hz = gate ? heights3[r] + 0.02f : heights[r];
                auto onPost = [&](const Post& q) {
                    const float f = hz / std::max(0.01f, q.top.z - q.foot.z);
                    return glm::mix(q.foot, q.top, f) + glm::vec3(0.0f, 0.0f, 0.05f) + shift;
                };
                const glm::vec3 r0 = onPost(p0) + glm::vec3(0.0f, 0.0f, rnd(-0.015f, 0.015f));
                const glm::vec3 r1 = onPost(p1) + glm::vec3(0.0f, 0.0f, rnd(-0.015f, 0.015f));
                b.grain.w = rnd(0.0f, 10.0f);
                b.beam(r0, r1, 0.035f, gate ? 0.06f : 0.075f);
            }
            if (gate) {
                // The gate: a frame with a brace across it.
                const glm::vec3 lo0 = glm::mix(p0.foot, p0.top, heights3[0] / p0.top.z) + glm::vec3(0, 0, 0.07f) + shift;
                const glm::vec3 hi1 = glm::mix(p1.foot, p1.top, heights3[2] / p1.top.z) + glm::vec3(0, 0, 0.07f) + shift;
                const glm::vec3 d = glm::normalize(p1.foot - p0.foot) * 0.1f;
                b.beam(lo0 + d, hi1 - d, 0.03f, 0.06f);
                for (const glm::vec3& s : { p0.foot + d * 1.2f, p1.foot - d * 1.2f })
                    b.beam(glm::vec3(glm::vec2(s), 0.12f) + shift, glm::vec3(glm::vec2(s), heights3[2] + 0.1f) + shift, 0.05f, 0.04f);
            }
        }
    }
    return m;
}

namespace {

// The phase of each leg in the cycle (front left, front right, hind left,
// hind right): a walk sets the feet down one after the other, a trot by
// diagonal pairs.
constexpr float kWalkPhase[4] = { 0.5f * kPi, 1.5f * kPi, 0.0f, kPi };
constexpr float kTrotPhase[4] = { 0.0f, kPi, kPi, 0.0f };

} // namespace

Pose pose(const Animal& a, float time)
{
    Pose p;
    const Skeleton& k = skeleton(a.species);
    const float seg = legSegment(a.species);
    const bool trot = a.act == Animal::Act::Trot;
    const float lie = a.lie * a.lie * (3.0f - 2.0f * a.lie);
    // How much the legs swing: with the speed.
    const float pace = glm::clamp(a.speed / (k.walkSpeed * (trot ? 2.6f : 1.0f)), 0.0f, 1.0f);
    const float amp = (trot ? 0.3f : 0.24f) * pace * (1.0f - lie);
    glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(a.pos, 0.0f));
    m = glm::rotate(m, a.yaw, glm::vec3(0, 0, 1));
    m = glm::scale(m, glm::vec3(a.size));
    // The body: down when lying, it rolls a little with the steps.
    const float bob = trot ? 0.04f * amp * std::fabs(std::sin(a.phase * 2.0f)) : 0.0f;
    glm::mat4 b = glm::translate(m, glm::vec3(0.0f, 0.0f, -lie * k.lieDrop + bob));
    b = glm::rotate(b, 0.08f * amp * std::sin(a.phase), glm::vec3(1, 0, 0));
    p.body = b;
    // Each foot is on the ground most of the cycle (the leg sweeps back
    // under the body), then lifts and swings forward, the knee bent.
    const float duty = trot ? 0.5f : 0.7f;
    for (int i = 0; i < 4; ++i) {
        const bool front = i < 2;
        float cyc = std::fmod((a.phase + (trot ? kTrotPhase[i] : kWalkPhase[i])) / (2.0f * kPi), 1.0f);
        if (cyc < 0.0f) cyc += 1.0f;
        float sweep, lift = 0.0f;
        if (cyc < duty) {
            sweep = -1.0f + 2.0f * cyc / duty;
        } else {
            const float u = (cyc - duty) / (1.0f - duty);
            sweep = 1.0f - 2.0f * u * u * (3.0f - 2.0f * u);
            lift = std::sin(kPi * u);
        }
        const float gait = amp / 0.24f;
        float swing = (front ? kFrontSwing : kHindSwing) + amp * sweep;
        float bend = front ? kFrontBend + 0.9f * gait * lift : kHindBend - 0.7f * gait * lift;
        // Lying: the legs folded under the body.
        swing = glm::mix(swing, front ? -1.45f : 1.35f, lie);
        bend = glm::mix(bend, front ? 2.85f : -2.75f, lie);
        const float side = (i % 2 == 0) ? 1.0f : -1.0f;
        glm::mat4 u = glm::translate(b, k.hips[i]);
        u = glm::rotate(u, -side * 0.25f * lie, glm::vec3(1, 0, 0));
        u = rotY(u, kPi + swing);
        p.upper[i] = u;
        p.lower[i] = rotY(glm::translate(u, glm::vec3(0.0f, 0.0f, seg)), bend);
    }
    // The neck and the head: grazing (with little nibbles), looking about.
    const float g = a.graze * (1.0f - lie);
    float neck = glm::mix(k.neckRest, grazePitch(a.species), g) + 0.03f * g * std::sin(time * 5.0f + a.seed * 20.0f);
    neck = glm::mix(neck, k.neckRest + 0.1f, lie);
    const float headPitch = glm::mix(k.headRest, k.headGraze, g);
    // A head shake against the flies; a horse tosses its head up instead.
    const float sh = a.shake * (1.0f - lie);
    if (a.species == Species::Horse) neck -= 0.35f * sh * std::sin(kPi * (1.0f - a.shake));
    const float roll = sh * (a.species == Species::Horse ? 0.12f : 0.3f) * std::sin(time * 22.0f + a.seed * 9.0f);
    glm::mat4 n = glm::translate(b, k.neckBase);
    n = glm::rotate(n, a.look * (1.0f - g), glm::vec3(0, 0, 1));
    n = glm::rotate(n, roll, glm::vec3(1, 0, 0));
    p.neck = rotY(n, neck);
    p.head = rotY(glm::translate(p.neck, k.poll), headPitch);
    // The tail: swaying, and flicked now and then (flies).
    const float sway = 0.08f * std::sin(time * 1.1f + a.seed * 6.0f)
                     + a.flick * (a.species == Species::Sheep ? 0.35f * std::sin(time * 30.0f) : 0.6f * std::sin(time * 13.0f));
    glm::mat4 t = glm::translate(b, k.tailBase);
    t = glm::rotate(t, sway, glm::vec3(1, 0, 0));
    p.tail = rotY(t, 0.12f + 0.25f * a.flick * (1.0f - lie) + 0.85f * lie);   // (lying: along the grass)
    return p;
}

void feet(const Animal& a, float time, glm::vec3 out[4])
{
    const Pose p = pose(a, time);
    const float seg = legSegment(a.species);
    for (int i = 0; i < 4; ++i) out[i] = glm::vec3(p.lower[i] * glm::vec4(0.0f, 0.0f, seg, 1.0f));
}

int hoofprints(const Step& s, Hoofprint out[2])
{
    const glm::vec2 fwd(std::cos(s.yaw), std::sin(s.yaw));
    const glm::vec2 side(-fwd.y, fwd.x);
    if (s.species == Species::Horse) {
        // Round, a little longer than wide: the shoe's rim, open at the heel.
        out[0] = Hoofprint{ s.pos, s.yaw, glm::vec2(0.17f, 0.155f) * s.size, 1 };
        return 1;
    }
    // Two claws side by side, a little apart at the toe.
    const bool cow = s.species == Species::Cow;
    const glm::vec2 claw = (cow ? glm::vec2(0.17f, 0.07f) : glm::vec2(0.085f, 0.036f)) * s.size;
    const float apart = (cow ? 0.036f : 0.019f) * s.size;
    const float splay = 0.12f;
    out[0] = Hoofprint{ s.pos + side * apart, s.yaw + splay, claw, 0 };
    out[1] = Hoofprint{ s.pos - side * apart, s.yaw - splay, claw, 0 };
    return 2;
}

// --- The herd ----------------------------------------------------------------

bool Herd::allowed(const Animal& a, const glm::vec2& p) const
{
    const Skeleton& k = skeleton(a.species);
    if (a.pen >= 0) return scenery::paddockInside(a.pen == 0 ? layout_.cows : layout_.sheep, p) >= k.reach * a.size;
    const float e = scenery::edgeDistance(p, boardHalf_);
    if (e < scenery::kMeadowMinEdge || e > scenery::kMeadowMaxEdge) return false;
    const float r = 0.85f * a.size;
    if (scenery::paddockInside(layout_.cows, p) > -(k.reach + 0.4f)) return false;
    if (scenery::paddockInside(layout_.sheep, p) > -(k.reach + 0.4f)) return false;
    if (scenery::pondDepth(layout_, p) > -(r + 0.6f)) return false;
    if (scenery::nearCottage(layout_, p, k.reach + 0.3f)) return false;
    for (const scenery::Obstacle& o : obstacles_)
        if (glm::length(o.pos - p) < o.radius + r) return false;
    return true;
}

bool Herd::pathClear(const Animal& a, const glm::vec2& from, const glm::vec2& to) const
{
    const float len = glm::length(to - from);
    const int n = static_cast<int>(len / 0.3f) + 1;
    for (int i = 1; i <= n; ++i)
        if (!allowed(a, glm::mix(from, to, static_cast<float>(i) / static_cast<float>(n)))) return false;
    return true;
}

bool Herd::pickTarget(Animal& a, float minDist, float maxDist)
{
    // Rather ahead; facing a fence or a corner, it turns round.
    for (int tries = 0; tries < 60; ++tries) {
        const float ang = a.yaw + (tries < 30 ? rnd(-2.4f, 2.4f) : rnd(-kPi, kPi));
        const float lo = tries < 30 ? minDist : 0.5f * minDist;
        const glm::vec2 t = a.pos + glm::vec2(std::cos(ang), std::sin(ang)) * rnd(lo, std::max(lo, maxDist));
        if (allowed(a, t) && pathClear(a, a.pos, t)) {
            a.target = t;
            return true;
        }
    }
    return false;
}

glm::vec2 Herd::randomSpot(const Animal& a)
{
    for (int tries = 0; tries < 600; ++tries) {
        glm::vec2 p;
        if (a.pen >= 0) {
            const scenery::Paddock& pen = a.pen == 0 ? layout_.cows : layout_.sheep;
            p = scenery::paddockWorld(pen, glm::vec2(rnd(-pen.half.x, pen.half.x), rnd(-pen.half.y, pen.half.y)));
        } else {
            const float m = scenery::kMeadowMaxEdge;
            p = glm::vec2(rnd(-boardHalf_.x - m, boardHalf_.x + m), rnd(-boardHalf_.y - m, boardHalf_.y + m));
        }
        if (!allowed(a, p)) continue;
        bool apart = true;
        for (const Animal& o : animals_)
            if (glm::length(o.pos - p) < (skeleton(o.species).radius * o.size + skeleton(a.species).radius * a.size) * 1.3f) apart = false;
        if (apart || tries > 400) return p;
    }
    return a.pen >= 0 ? (a.pen == 0 ? layout_.cows.centre : layout_.sheep.centre) : a.pos;
}

void Herd::init(const scenery::Layout& l, const glm::vec2& boardHalf, const std::vector<scenery::Obstacle>& obstacles)
{
    layout_ = l;
    boardHalf_ = boardHalf;
    obstacles_ = obstacles;
    animals_.clear();
    steps_.clear();
    rng_.seed(l.seed * 2891336453u + 1013904223u);
    time_ = 0.0f;
    call_ = false;
    callTimer_[0] = rnd(8.0f, 30.0f);
    callTimer_[1] = rnd(5.0f, 20.0f);
    callTimer_[2] = rnd(15.0f, 45.0f);
    if (!l.farm) return;
    auto add = [&](Species s, int pen, int coat, float size) {
        Animal a;
        a.species = s;
        a.pen = pen;
        a.coat = coat;
        a.size = size;
        a.seed = rnd(0.0f, 1.0f);
        a.sleepAt = rnd(0.45f, 0.75f);
        a.yaw = rnd(-kPi, kPi);
        a.pos = randomSpot(a);
        if (!allowed(a, a.pos)) return;   // (no room)
        a.act = rnd(0.0f, 1.0f) < 0.6f ? Animal::Act::Graze : Animal::Act::Stand;
        a.graze = a.act == Animal::Act::Graze ? 1.0f : 0.0f;
        a.timer = rnd(1.0f, 8.0f);
        a.flickTimer = rnd(1.0f, 6.0f);
        a.shakeTimer = rnd(3.0f, 20.0f);
        animals_.push_back(a);
    };
    // Black and white, or brown cows.
    const int cows = 3 + static_cast<int>(rng_() % 2u);
    for (int i = 0; i < cows; ++i) add(Species::Cow, 0, static_cast<int>(rng_() % 3u), rnd(0.93f, 1.05f));
    // White sheep, now and then a black one.
    const int sheep = 4 + static_cast<int>(rng_() % 3u);
    const int black = rnd(0.0f, 1.0f) < 0.4f ? static_cast<int>(rng_() % static_cast<unsigned>(sheep)) : -1;
    for (int i = 0; i < sheep; ++i) add(Species::Sheep, 1, i == black ? 1 : 0, rnd(0.9f, 1.08f));
    // A chestnut and a bay horse.
    const int first = static_cast<int>(rng_() % 2u);
    for (int i = 0; i < 2; ++i) add(Species::Horse, -1, (first + i) % 2, rnd(0.97f, 1.05f));
}

void Herd::decide(size_t i, const Conditions& c)
{
    Animal& a = animals_[i];
    const Skeleton& k = skeleton(a.species);
    const float wet = std::max(c.rain, 0.7f * c.snow);
    // By a dry day they move about a good deal; in the rain much less.
    const float trotP = a.species == Species::Horse && wet < 0.2f ? 0.13f : 0.0f;
    const float walkP = 0.42f * (1.0f - 0.75f * wet);
    const float standP = 0.14f + 0.4f * wet;
    const float r = rnd(0.0f, 1.0f);
    (void)k;
    // The others of its kind may come along: most sheep, some cows, the
    // other horse (to trot together).
    auto followers = [&](Animal::Act act, float chance) {
        for (size_t j = 0; j < animals_.size(); ++j) {
            Animal& o = animals_[j];
            if (j == i || o.species != a.species || o.pen != a.pen || o.lie > 0.0f || o.act == Animal::Act::Walk
                || o.act == Animal::Act::Trot || rnd(0.0f, 1.0f) > chance)
                continue;
            // Beside the leader's goal, not on it: at least a body's room away.
            const float room = 1.4f * (skeleton(a.species).radius * a.size + skeleton(o.species).radius * o.size);
            glm::vec2 off = (o.pos - a.pos) * 0.5f;
            const float len = glm::length(off);
            off = len > 1e-4f ? off * (std::max(len, room) / len) : glm::vec2(room, 0.0f);
            const glm::vec2 t = a.target + off;
            if (allowed(o, t) && pathClear(o, o.pos, t)) {
                o.target = t;
                o.act = act;
                o.timer = act == Animal::Act::Trot ? 15.0f : 25.0f;
            }
        }
    };
    if (r < trotP && pickTarget(a, 4.0f, 9.0f)) {
        a.act = Animal::Act::Trot;
        a.timer = 15.0f;
        followers(Animal::Act::Trot, 0.6f);
    } else if (r < trotP + walkP && pickTarget(a, 1.5f, a.pen >= 0 ? 5.0f : 8.0f)) {
        a.act = Animal::Act::Walk;
        a.timer = 25.0f;
        if (a.species == Species::Sheep) followers(Animal::Act::Walk, 0.6f);
        if (a.species == Species::Cow) followers(Animal::Act::Walk, 0.35f);
    } else if (r < trotP + walkP + standP) {
        a.act = Animal::Act::Stand;
        a.timer = rnd(3.0f, 8.0f);
        a.lookTarget = rnd(-0.6f, 0.6f);
    } else {
        a.act = Animal::Act::Graze;
        a.timer = rnd(6.0f, 16.0f);
    }
}

void Herd::update(float dt, const Conditions& c)
{
    steps_.clear();
    if (animals_.empty() || !(dt > 0.0f)) return;
    dt = std::min(dt, 0.1f);
    time_ += dt;
    const float wet = std::max(c.rain, 0.7f * c.snow);
    cycles_.resize(animals_.size());
    for (size_t i = 0; i < animals_.size(); ++i) {
        Animal& a = animals_[i];
        const Skeleton& k = skeleton(a.species);
        // At night the cows and the sheep lie down, the horses doze on their feet.
        const bool sleepy = c.night > a.sleepAt;
        const bool lies = sleepy && a.species != Species::Horse;
        a.lie = approach(a.lie, lies && a.speed < 0.05f ? 1.0f : 0.0f, dt / 3.0f);
        float want = 0.0f;
        float grazeTarget = 0.0f;
        if (sleepy || a.lie > 0.0f) {
            a.act = Animal::Act::Stand;
            a.timer = rnd(0.5f, 3.0f);
            grazeTarget = lies ? 0.0f : 0.55f;
            a.lookTarget = 0.0f;
        } else {
            a.timer -= dt;
            if (a.timer <= 0.0f) decide(i, c);
            switch (a.act) {
            case Animal::Act::Graze:
                grazeTarget = 1.0f;
                // A step forward now and then, to the next tuft.
                if (std::fmod(time_ * 0.2f + a.seed * 7.0f, 1.0f) < 0.22f) want = 0.3f * k.walkSpeed;
                break;
            case Animal::Act::Stand:
                // Heads low in the rain, the back turned to the wind.
                grazeTarget = 0.45f * wet;
                if (rnd(0.0f, 1.0f) < dt * 0.3f) a.lookTarget = rnd(-0.7f, 0.7f);
                if (c.rain > 0.3f && c.wind > 0.1f) {
                    const float away = std::atan2(c.windDir.y, c.windDir.x);
                    a.yaw = wrapAngle(a.yaw + glm::clamp(scenery::angleDelta(away, a.yaw), -0.15f * dt, 0.15f * dt));
                }
                break;
            case Animal::Act::Walk:
            case Animal::Act::Trot: {
                const bool trot = a.act == Animal::Act::Trot;
                const glm::vec2 d = a.target - a.pos;
                const float dist = glm::length(d);
                if (dist < 0.3f) {
                    a.act = rnd(0.0f, 1.0f) < 0.7f ? Animal::Act::Graze : Animal::Act::Stand;
                    a.timer = rnd(4.0f, 12.0f);
                    break;
                }
                const float err = scenery::angleDelta(std::atan2(d.y, d.x), a.yaw);
                const float turn = (a.species == Species::Sheep ? 1.5f : 0.9f) * (trot ? 1.5f : 1.0f);
                a.yaw = wrapAngle(a.yaw + glm::clamp(err, -turn * dt, turn * dt));
                // Well off to the side or behind: it turns round on the spot first
                // (it may be facing the fence).
                want = std::abs(err) > 1.2f ? 0.0f : (trot ? 2.6f : 1.0f) * k.walkSpeed * glm::clamp(std::cos(err), 0.15f, 1.0f);
                // A trot ends in a walk.
                if (trot && dist < 1.5f) want = k.walkSpeed;
                break;
            }
            }
        }
        a.lookTarget = a.act == Animal::Act::Stand ? a.lookTarget : 0.0f;
        a.look = approach(a.look, a.lookTarget, dt * 0.8f);
        a.speed = approach(a.speed, want, dt * (a.act == Animal::Act::Trot ? 1.2f : 0.5f));
        a.graze = approach(a.graze, grazeTarget, dt * 0.7f);
        // Move, never out of where it may be.
        if (a.speed > 0.0f) {
            const glm::vec2 np = a.pos + glm::vec2(std::cos(a.yaw), std::sin(a.yaw)) * (a.speed * dt);
            if (allowed(a, np)) {
                a.pos = np;
            } else {
                a.speed = 0.0f;
                if (a.act == Animal::Act::Walk || a.act == Animal::Act::Trot) {
                    a.act = Animal::Act::Stand;
                    a.timer = rnd(1.0f, 3.0f);
                }
            }
        }
        const bool trot = a.act == Animal::Act::Trot;
        cycles_[i] = Cycle{ a.phase, trot };
        a.phase = std::fmod(a.phase + a.speed * dt / (k.stride * (trot ? 1.3f : 1.0f)) * 2.0f * kPi, 2.0f * kPi);
        // A head shake now and then, by day.
        a.shake = std::max(0.0f, a.shake - dt * 1.6f);
        if (!sleepy && a.lie <= 0.0f) {
            a.shakeTimer -= dt;
            if (a.shakeTimer <= 0.0f) {
                a.shake = 1.0f;
                a.shakeTimer = rnd(8.0f, 25.0f) * (1.0f + wet);
            }
        }
        // The tail: flies in summer, now and then.
        a.flick = std::max(0.0f, a.flick - dt * 1.2f);
        a.flickTimer -= dt;
        if (a.flickTimer <= 0.0f) {
            a.flick = a.lie > 0.5f ? 0.4f : 1.0f;
            a.flickTimer = rnd(3.0f, 10.0f);
        }
    }
    // They keep apart: pushed gently away from each other, and one walking
    // into another stops.
    for (size_t i = 0; i < animals_.size(); ++i)
        for (size_t j = i + 1; j < animals_.size(); ++j) {
            Animal& a = animals_[i];
            Animal& o = animals_[j];
            if (a.pen != o.pen) continue;
            const glm::vec2 d = o.pos - a.pos;
            const float dist = glm::length(d);
            const float minD = skeleton(a.species).radius * a.size + skeleton(o.species).radius * o.size;
            if (dist > minD * 1.3f || dist < 1e-5f) continue;
            const glm::vec2 n = d / dist;
            for (int w = 0; w < 2; ++w) {
                Animal& walker = w == 0 ? a : o;
                const glm::vec2 ahead = (w == 0 ? n : -n);
                // (where it goes, not where it faces: it may be turning away)
                const glm::vec2 to = walker.target - walker.pos;
                const float toLen = glm::length(to);
                if ((walker.act == Animal::Act::Walk || walker.act == Animal::Act::Trot) && toLen > 1e-4f
                    && glm::dot(to / toLen, ahead) > 0.5f) {
                    walker.act = Animal::Act::Stand;
                    walker.timer = rnd(1.0f, 3.0f);
                    walker.speed = 0.0f;
                }
            }
            if (dist >= minD) continue;
            const float push = std::min(0.5f * (minD - dist), 0.6f * dt);
            const bool aFixed = a.lie > 0.0f, oFixed = o.lie > 0.0f;
            const float pa = oFixed ? 2.0f * push : push, po = aFixed ? 2.0f * push : push;
            if (!aFixed && allowed(a, a.pos - n * pa)) a.pos -= n * pa;
            if (!oFixed && allowed(o, o.pos + n * po)) o.pos += n * po;
        }
    // A hoof is set down where its cycle begins again (the leg ends its swing
    // forward): a step, while it walks (where it is now it has been pushed).
    for (size_t i = 0; i < animals_.size(); ++i) {
        const Animal& a = animals_[i];
        if (!(a.speed > 0.0f) || a.lie >= 0.05f) continue;
        const float before = cycles_[i].phase;
        const float after = a.phase < before ? a.phase + 2.0f * kPi : a.phase;
        glm::vec3 hooves[4];
        bool posed = false;
        for (int leg = 0; leg < 4; ++leg) {
            const float off = cycles_[i].trot ? kTrotPhase[leg] : kWalkPhase[leg];
            if (std::floor((after + off) / (2.0f * kPi)) <= std::floor((before + off) / (2.0f * kPi))) continue;
            if (!posed) {
                feet(a, time_, hooves);
                posed = true;
            }
            steps_.push_back(Step{ a.species, i, leg, glm::vec2(hooves[leg]), a.yaw, a.size });
        }
    }
    // Now and then a moo, a baa, a neigh (not at night).
    const float callRange[kSpeciesCount][2] = { { 25.0f, 70.0f }, { 15.0f, 45.0f }, { 35.0f, 90.0f } };
    for (int s = 0; s < kSpeciesCount; ++s) {
        callTimer_[s] -= dt;
        if (callTimer_[s] > 0.0f) continue;
        callTimer_[s] = rnd(callRange[s][0], callRange[s][1]);
        if (c.night > 0.5f) continue;
        std::vector<size_t> awake;
        for (size_t i = 0; i < animals_.size(); ++i)
            if (static_cast<int>(animals_[i].species) == s && animals_[i].lie < 0.1f) awake.push_back(i);
        if (awake.empty()) continue;
        const Animal& a = animals_[awake[rng_() % awake.size()]];
        call_ = true;
        callSpecies_ = a.species;
        callAt_ = a.pos;
    }
}

bool Herd::takeCall(Species* s, glm::vec2* at)
{
    if (!call_) return false;
    call_ = false;
    *s = callSpecies_;
    *at = callAt_;
    return true;
}

} // namespace render::farm
