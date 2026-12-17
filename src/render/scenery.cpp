// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#include "render/scenery.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <random>

#include <glm/gtc/matrix_transform.hpp>

#include "render/geometry.h"

namespace render::scenery {

namespace {

constexpr float kPi = 3.14159265358979f;

float smooth(float e0, float e1, float x)
{
    const float t = glm::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

glm::vec2 rotate(const glm::vec2& v, float a)
{
    const float c = std::cos(a), s = std::sin(a);
    return glm::vec2(c * v.x - s * v.y, s * v.x + c * v.y);
}

// The smoothing spline through `target`: the values closest to it (each
// as close as its weight asks) whose second differences are least (times
// `lambda`). A banded system, solved by Cholesky.
std::vector<double> splineThrough(const std::vector<double>& target, const std::vector<double>& weight, double lambda)
{
    const size_t n = target.size();
    // The three diagonals of the (symmetric) matrix: a[i][k] is (i, i - k).
    std::vector<std::array<double, 3>> a(n, std::array<double, 3>{ 0.0, 0.0, 0.0 });
    for (size_t i = 0; i < n; ++i) a[i][0] = weight[i];
    const double c[3] = { 1.0, -2.0, 1.0 };
    for (size_t k = 0; k + 2 < n; ++k)
        for (size_t p = 0; p < 3; ++p)
            for (size_t q = 0; q <= p; ++q) a[k + p][p - q] += lambda * c[p] * c[q];
    // L L^T, L lower with two diagonals below the main one.
    std::vector<std::array<double, 3>> L(n, std::array<double, 3>{ 0.0, 0.0, 0.0 });
    for (size_t i = 0; i < n; ++i)
        for (size_t k = std::min<size_t>(i, 2) + 1; k-- > 0;) {
            const size_t j = i - k;
            double sum = a[i][k];
            for (size_t m = 1; m <= 2; ++m) {
                // L(i, j - m) L(j, j - m)
                if (j < m || k + m > 2) continue;
                sum -= L[i][k + m] * L[j][m];
            }
            L[i][k] = k == 0 ? std::sqrt(std::max(sum, 1e-12)) : sum / L[j][0];
        }
    std::vector<double> y(n);
    for (size_t i = 0; i < n; ++i) {
        double sum = weight[i] * target[i];
        for (size_t k = 1; k <= 2 && k <= i; ++k) sum -= L[i][k] * y[i - k];
        y[i] = sum / L[i][0];
    }
    for (size_t i = n; i-- > 0;) {
        double sum = y[i];
        for (size_t k = 1; k <= 2 && i + k < n; ++k) sum -= L[i + k][k] * y[i + k];
        y[i] = sum / L[i][0];
    }
    return y;
}

// A flat (faceted) convex polygon, its normal pointing away from `inside`.
void addFace(MeshData& m, std::vector<glm::vec3> pts, const glm::vec3& inside)
{
    if (pts.size() < 3) return;
    glm::vec3 centroid(0.0f);
    for (const glm::vec3& p : pts) centroid += p;
    centroid /= static_cast<float>(pts.size());
    glm::vec3 n = glm::cross(pts[1] - pts[0], pts[2] - pts[0]);
    if (glm::length(n) < 1e-9f) return;
    n = glm::normalize(n);
    if (glm::dot(n, centroid - inside) < 0.0f) {
        std::reverse(pts.begin(), pts.end());
        n = -n;
    }
    const glm::vec3 t = glm::normalize(pts[1] - pts[0]);
    const glm::vec3 b = glm::cross(n, t);
    const uint32_t base = static_cast<uint32_t>(m.vertices.size());
    for (const glm::vec3& p : pts) {
        Vertex v;
        v.position = p;
        v.normal = n;
        v.tangent = t;
        v.uv = glm::vec2(glm::dot(p, t), glm::dot(p, b));
        m.vertices.push_back(v);
    }
    for (uint32_t i = 1; i + 1 < static_cast<uint32_t>(pts.size()); ++i)
        m.indices.insert(m.indices.end(), { base, base + i, base + i + 1 });
}

// Eight corners: a ring of four, then the ring above it (same order).
void addHexa(MeshData& m, const glm::vec3 c[8])
{
    glm::vec3 centre(0.0f);
    for (int i = 0; i < 8; ++i) centre += c[i];
    centre /= 8.0f;
    addFace(m, { c[0], c[1], c[2], c[3] }, centre);
    addFace(m, { c[4], c[5], c[6], c[7] }, centre);
    for (int i = 0; i < 4; ++i) {
        const int j = (i + 1) % 4;
        addFace(m, { c[i], c[j], c[j + 4], c[i + 4] }, centre);
    }
}

void addBlock(MeshData& m, const glm::vec3& lo, const glm::vec3& hi)
{
    const glm::vec3 c[8] = { { lo.x, lo.y, lo.z }, { hi.x, lo.y, lo.z }, { hi.x, hi.y, lo.z }, { lo.x, hi.y, lo.z },
                             { lo.x, lo.y, hi.z }, { hi.x, lo.y, hi.z }, { hi.x, hi.y, hi.z }, { lo.x, hi.y, hi.z } };
    addHexa(m, c);
}

// A convex outline in the x, z plane, `thick` deep along y (a flat plate of iron).
void addPlate(MeshData& m, const std::vector<glm::vec2>& outline, float thick)
{
    std::vector<glm::vec3> front, back;
    glm::vec3 centre(0.0f);
    for (const glm::vec2& p : outline) {
        front.emplace_back(p.x, thick, p.y);
        back.emplace_back(p.x, -thick, p.y);
        centre += glm::vec3(p.x, 0.0f, p.y);
    }
    centre /= static_cast<float>(outline.size());
    addFace(m, front, centre);
    addFace(m, back, centre);
    for (size_t i = 0; i < outline.size(); ++i) {
        const size_t j = (i + 1) % outline.size();
        addFace(m, { front[i], front[j], back[j], back[i] }, centre);
    }
}

// A thin round rod from a to b.
void addRod(MeshData& m, const glm::vec3& a, const glm::vec3& b, float r)
{
    static const MeshData unit = geometry::cylinder(1.0f, 1.0f, 6);
    const glm::vec3 d = b - a;
    const float len = glm::length(d);
    if (len < 1e-5f) return;
    const glm::vec3 z = d / len;
    const glm::vec3 x = glm::normalize(glm::cross(std::fabs(z.z) < 0.9f ? glm::vec3(0, 0, 1) : glm::vec3(1, 0, 0), z));
    const glm::vec3 y = glm::cross(z, x);
    glm::mat4 t(1.0f);
    t[0] = glm::vec4(x * r, 0.0f);
    t[1] = glm::vec4(y * r, 0.0f);
    t[2] = glm::vec4(d, 0.0f);
    t[3] = glm::vec4(a, 1.0f);
    m.append(unit, t);
}

void addBall(MeshData& m, const glm::vec3& at, const glm::vec3& size)
{
    static const MeshData unit = geometry::sphere(1.0f, 8, 6);
    m.append(unit, glm::scale(glm::translate(glm::mat4(1.0f), at), size));
}

// A blade of reed: a thin tapering strip, in 3 segments so that it bends.
void addBlade(MeshData& m, const glm::vec3& base, const glm::vec2& lean, float height, float width)
{
    const glm::vec2 facing = glm::length(lean) > 1e-4f ? glm::normalize(lean) : glm::vec2(1.0f, 0.0f);
    const glm::vec3 across(-facing.y, facing.x, 0.0f);
    const uint32_t first = static_cast<uint32_t>(m.vertices.size());
    for (int i = 0; i <= 3; ++i) {
        const float t = static_cast<float>(i) / 3.0f;
        const glm::vec3 c = base + glm::vec3(lean * (t * t), height * t);
        const float w = width * (1.0f - 0.9f * t);
        for (int s = -1; s <= 1; s += 2) {
            Vertex v;
            v.position = c + across * (0.5f * w * static_cast<float>(s));
            v.normal = glm::normalize(glm::vec3(facing, 0.35f));
            v.uv = glm::vec2(s < 0 ? 0.0f : 1.0f, t);
            v.tangent = glm::vec3(0.0f, 0.0f, 1.0f);
            m.vertices.push_back(v);
        }
    }
    for (uint32_t i = 0; i < 3; ++i) {
        const uint32_t a = first + i * 2;
        m.indices.insert(m.indices.end(), { a, a + 1, a + 2, a + 1, a + 3, a + 2 });
    }
}

// Strokes of the letters on the vane, in a unit square (u right, v up).
struct Stroke { glm::vec2 a, b; };
std::vector<Stroke> letter(char c)
{
    switch (c) {
    case 'N': return { { { -0.5f, -0.5f }, { -0.5f, 0.5f } }, { { -0.5f, 0.5f }, { 0.5f, -0.5f } }, { { 0.5f, -0.5f }, { 0.5f, 0.5f } } };
    case 'E': return { { { -0.5f, -0.5f }, { -0.5f, 0.5f } }, { { -0.5f, 0.5f }, { 0.5f, 0.5f } }, { { -0.5f, 0.0f }, { 0.3f, 0.0f } },
                       { { -0.5f, -0.5f }, { 0.5f, -0.5f } } };
    case 'S': return { { { 0.5f, 0.5f }, { -0.5f, 0.5f } }, { { -0.5f, 0.5f }, { -0.5f, 0.0f } }, { { -0.5f, 0.0f }, { 0.5f, 0.0f } },
                       { { 0.5f, 0.0f }, { 0.5f, -0.5f } }, { { 0.5f, -0.5f }, { -0.5f, -0.5f } } };
    default:  return { { { -0.5f, 0.5f }, { -0.25f, -0.5f } }, { { -0.25f, -0.5f }, { 0.0f, 0.2f } }, { { 0.0f, 0.2f }, { 0.25f, -0.5f } },
                       { { 0.25f, -0.5f }, { 0.5f, 0.5f } } };   // W
    }
}

} // namespace

float edgeDistance(const glm::vec2& p, const glm::vec2& half)
{
    return std::max(std::fabs(p.x) - half.x, std::fabs(p.y) - half.y);
}

float pondRadiusAt(const Layout& l, float a)
{
    const glm::vec4& s = l.pondShape;
    return l.pondRadius * (1.0f + s.x * std::sin(2.0f * a + s.y) + s.z * std::sin(3.0f * a + s.w)
                           + 0.04f * std::sin(5.0f * a + s.y + s.w));
}

float pondDepth(const Layout& l, const glm::vec2& p)
{
    const glm::vec2 d = p - l.pond;
    return pondRadiusAt(l, std::atan2(d.y, d.x)) - glm::length(d);
}

bool nearCottage(const Layout& l, const glm::vec2& p, float margin)
{
    const glm::vec2 local = rotate(p - l.cottage, -l.cottageYaw);
    return std::fabs(local.x) < kCottageHalfWidth + margin && std::fabs(local.y) < kCottageHalfDepth + margin;
}

glm::vec2 paddockLocal(const Paddock& p, const glm::vec2& world)
{
    return rotate(world - p.centre, -p.yaw);
}

glm::vec2 paddockWorld(const Paddock& p, const glm::vec2& local)
{
    return p.centre + rotate(local, p.yaw);
}

float paddockInside(const Paddock& p, const glm::vec2& world)
{
    const glm::vec2 l = paddockLocal(p, world);
    return std::min(p.half.x - std::fabs(l.x), p.half.y - std::fabs(l.y));
}

Layout place(uint32_t seed, const glm::vec2& half, const std::vector<Obstacle>& trees)
{
    Layout l;
    l.seed = seed;
    std::mt19937 rng(seed * 2654435761u + 12345u);
    auto rnd = [&rng](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); };
    const float reach = 16.0f;

    // The cottage: in a clearing at the edge of the forest, 9 to 14 cells
    // beyond the walls (the cameras look at the board from closer in).
    float best = -1e9f;
    for (int attempt = 0; attempt < 500; ++attempt) {
        const glm::vec2 p(rnd(-half.x - reach, half.x + reach), rnd(-half.y - reach, half.y + reach));
        const float d = edgeDistance(p, half);
        if (d < 9.0f || d > 14.0f) continue;
        float score = rnd(0.0f, 1.5f);
        for (const Obstacle& t : trees) {
            const float dist = glm::length(t.pos - p);
            if (dist < kCottageClearance + 0.5f * t.radius) score -= 6.0f;
            // The forest behind it.
            else if (dist < 9.0f && edgeDistance(t.pos, half) > d - 0.5f) score += 1.0f;
        }
        if (score > best) {
            best = score;
            l.cottage = p;
        }
    }
    {
        // The front faces the board (more or less).
        const glm::vec2 nearest = glm::clamp(l.cottage, -half, half);
        const glm::vec2 to = glm::normalize(nearest - l.cottage + glm::vec2(1e-4f));
        l.cottageYaw = std::atan2(to.x, -to.y) + rnd(-0.35f, 0.35f);
    }
    l.roofKind = static_cast<int>(rng() % 3u);
    l.paintKind = static_cast<int>(rng() % 4u);

    // The pond: in the open meadow, between the walls and the forest.
    l.pondRadius = rnd(1.9f, 2.6f);
    l.pondShape = glm::vec4(rnd(0.07f, 0.15f), rnd(0.0f, 2.0f * kPi), rnd(0.04f, 0.10f), rnd(0.0f, 2.0f * kPi));
    best = -1e9f;
    const float R = l.pondRadius * 1.25f;
    for (int attempt = 0; attempt < 500; ++attempt) {
        const glm::vec2 p(rnd(-half.x - reach, half.x + reach), rnd(-half.y - reach, half.y + reach));
        const float d = edgeDistance(p, half);
        if (d < 4.8f + R || d > 8.0f + R) continue;
        if (glm::length(p - l.cottage) < R + kCottageClearance + 4.0f) continue;
        float score = rnd(0.0f, 1.0f) - 0.15f * d;
        for (const Obstacle& t : trees)
            if (glm::length(t.pos - p) < R + 0.6f + 0.5f * t.radius) score -= 4.0f;
        if (score > best) {
            best = score;
            l.pond = p;
        }
    }

    l.townAzimuth = rnd(0.0f, 2.0f * kPi);
    l.vaneLamp = static_cast<int>(rng() % 4u);

    // The paddocks: in the meadow beyond the orchard, the long side along
    // the board, the gate towards it; clear of the pond, the cottage and
    // each other, rather where there are few trees (they are cut down).
    auto pen = [&](Paddock& out, const glm::vec2& size, const Paddock* other) {
        float top = -1e9f;
        for (int attempt = 0; attempt < 600; ++attempt) {
            Paddock c;
            c.half = size;
            c.centre = glm::vec2(rnd(-half.x - reach, half.x + reach), rnd(-half.y - reach, half.y + reach));
            const glm::vec2 to = glm::normalize(glm::clamp(c.centre, -half, half) - c.centre + glm::vec2(1e-4f));
            c.yaw = std::atan2(to.y, to.x) + 0.5f * kPi + rnd(-0.3f, 0.3f);
            c.gate = glm::dot(rotate(glm::vec2(0.0f, 1.0f), c.yaw), to) > 0.0f ? 1 : -1;
            float lo = 1e9f, hi = -1e9f;
            for (int k = 0; k < 4; ++k) {
                const float e = edgeDistance(paddockWorld(c, glm::vec2((k & 1) ? c.half.x : -c.half.x, (k & 2) ? c.half.y : -c.half.y)), half);
                lo = std::min(lo, e);
                hi = std::max(hi, e);
            }
            if (lo < kPaddockMinEdge || hi > kPaddockMaxEdge) continue;
            bool ok = true;
            for (int u = -3; u <= 3 && ok; ++u)
                for (int v = -3; v <= 3 && ok; ++v) {
                    const glm::vec2 s = paddockWorld(c, glm::vec2(static_cast<float>(u) / 3.0f * (c.half.x + 1.2f),
                                                                  static_cast<float>(v) / 3.0f * (c.half.y + 1.2f)));
                    if (pondDepth(l, s) > -1.0f || nearCottage(l, s, 1.2f) || (other && paddockInside(*other, s) > -2.5f)) ok = false;
                }
            if (!ok) continue;
            float score = rnd(0.0f, 1.5f) - 0.12f * lo;
            for (const Obstacle& t : trees)
                if (paddockInside(c, t.pos) > -1.0f) score -= 0.35f;
            if (score > top) {
                top = score;
                out = c;
            }
        }
        return top > -1e8f;
    };
    const glm::vec2 cowSize(rnd(3.3f, 3.9f), rnd(2.4f, 2.8f));
    const glm::vec2 sheepSize(rnd(2.6f, 3.0f), rnd(1.9f, 2.2f));
    l.farm = pen(l.cows, cowSize, nullptr);
    l.farm = l.farm && pen(l.sheep, sheepSize, &l.cows);
    l.valid = true;
    return l;
}

void MeadowWay::plan(const Layout& l, const MeadowObstacles& o, const glm::vec2& start, const glm::vec2& out, float clearance,
                     float body)
{
    const glm::vec2 side(-out.y, out.x);
    // The lattice: rows every kRow away from the board, in each row the way
    // kCol apart sideways of its wavy track (kCols on each side).
    constexpr float kRow = 0.25f;
    constexpr float kCol = 0.25f;
    constexpr int kCols = 48;
    constexpr int kWidth = 2 * kCols + 1;
    const int rows = static_cast<int>(std::lround(kLength / kRow)) + 1;
    const int fixed = static_cast<int>(std::lround(kStraight / kRow));   // (rows straight out)
    // The meander, none over the wall.
    auto meander = [](float d) { return std::sin(d * 0.35f + 1.3f) * 1.6f * smooth(kStraight, 6.0f, d); };
    // Local frame: x away from the board, y sideways.
    auto world = [&](float d, float lateral) { return start + out * d + side * lateral; };
    // What may be in the way: nearby only, in order away from the board.
    // (Farther than kFar, how far does not matter.)
    constexpr float kFar = 2.5f;
    struct Near { glm::vec2 p; float r; };
    struct Nearby { std::vector<Near> list; float widest = 0.0f; };
    Nearby firm, loose;
    const float reach = kCol * static_cast<float>(kCols) + 1.6f + body + kFar;
    auto gather = [&](const std::vector<Obstacle>& from, Nearby& to) {
        for (const Obstacle& ob : from) {
            const glm::vec2 q(glm::dot(ob.pos - start, out), glm::dot(ob.pos - start, side));
            const float r = ob.radius + body;
            if (q.x > -r - kFar && q.x < kLength + r + kFar && std::fabs(q.y) < reach + ob.radius) {
                to.list.push_back(Near{ q, r });
                to.widest = std::max(to.widest, r);
            }
        }
        std::sort(to.list.begin(), to.list.end(), [](const Near& a, const Near& b) { return a.p.x < b.p.x; });
    };
    gather(o.firm, firm);
    gather(o.loose, loose);
    auto nearest = [](const Nearby& n, const glm::vec2& q) {
        float r = kFar;
        const float lo = q.x - n.widest - kFar, hi = q.x + n.widest + kFar;
        auto it = std::lower_bound(n.list.begin(), n.list.end(), lo, [](const Near& a, float x) { return a.p.x < x; });
        for (; it != n.list.end() && it->p.x <= hi; ++it) r = std::min(r, glm::length(q - it->p) - it->r);
        return r;
    };
    // How far a point is from the paddocks, the pond and the cottage (as
    // paddockInside and nearCottage measure it).
    struct Box { glm::vec2 centre, half, x, y; };
    std::vector<Box> boxes;
    auto box = [&](const glm::vec2& centre, const glm::vec2& half, float yaw) {
        const glm::vec2 x(std::cos(yaw), std::sin(yaw));
        boxes.push_back(Box{ centre, half, x, glm::vec2(-x.y, x.x) });
    };
    if (l.valid) {
        if (l.farm) {
            box(l.cows.centre, l.cows.half, l.cows.yaw);
            box(l.sheep.centre, l.sheep.half, l.sheep.yaw);
        }
        box(l.cottage, glm::vec2(kCottageHalfWidth, kCottageHalfDepth), l.cottageYaw);
    }
    auto scenery = [&](const glm::vec2& p) {
        float r = 1e9f;
        if (!l.valid) return r;
        for (const Box& b : boxes) {
            const glm::vec2 v = p - b.centre;
            r = std::min(r, std::max(std::fabs(glm::dot(v, b.x)) - b.half.x, std::fabs(glm::dot(v, b.y)) - b.half.y));
        }
        if (glm::length(p - l.pond) < l.pondRadius * 1.3f + clearance + kFar) r = std::min(r, -pondDepth(l, p));
        return r;
    };
    // How much room a point (local) has beyond what it keeps (negative: too
    // close) from the scenery, the firm obstacles and the loose ones; and a
    // little to spare (wanted too: for the smoothing).
    constexpr float kSpare = 0.2f;
    struct Room
    {
        float scenery, firm, loose;
        // What it must keep: the clearance from the scenery, and at least
        // kTouch of its body from the firm obstacles (it would go through).
        float hard(float body) const { return std::min(scenery, firm + body * (1.0f - kTouch)); }
        // As much as `r` (nearly, where `r` brushes past something).
        bool atLeast(const Room& r, float body) const
        {
            constexpr float kGive = 0.08f;
            return scenery >= r.scenery && hard(body) >= r.hard(body) && firm >= r.firm - (r.firm < 0.0f ? kGive : 0.0f)
                && loose >= r.loose - (r.loose < 0.0f ? kGive : 0.0f);
        }
    };
    auto roomAt = [&](const glm::vec2& q) {
        return Room{ std::min(scenery(world(q.x, q.y)) - clearance, kFar), nearest(firm, q), nearest(loose, q) };
    };
    // The cost of a node: going through the fences, the water, the walls or
    // a trunk is far worse than brushing past a trunk or a big rock, which is
    // worse than stepping over a small rock, and any of them is worse than a
    // long detour; a little room to spare is wanted too, and the wavy track
    // is welcome.
    auto nodeCost = [body](const Room& r, float lateral) {
        float c = 0.06f * std::fabs(lateral);
        // (the fences, the water and the walls first of all)
        if (r.scenery < 0.0f) c += 8000.0f * (1.0f - r.scenery);
        const float hard = r.hard(body);
        if (hard < 0.0f) c += 4000.0f * (1.0f - hard);
        else if (hard < kSpare) c += 400.0f * (kSpare - hard);
        if (r.firm < 0.0f) c += 150.0f * (1.0f - r.firm);
        else if (r.firm < kSpare) c += 20.0f * (kSpare - r.firm);
        if (r.loose < 0.0f) c += 60.0f * (1.0f - r.loose);
        else if (r.loose < kSpare) c += 10.0f * (kSpare - r.loose);
        return c;
    };
    // The room of the points of a row (`count` of them, `step` apart,
    // `centre` on the wavy track): what is near the row marked on the points
    // it reaches (the others have room enough).
    auto measureRow = [&](float d, float m, float step, int count, int centre, std::vector<Room>& out) {
        out.resize(static_cast<size_t>(count));
        for (int j = 0; j < count; ++j) {
            const float y = m + static_cast<float>(j - centre) * step;
            out[static_cast<size_t>(j)] = Room{ std::min(scenery(world(d, y)) - clearance, kFar), kFar, kFar };
        }
        auto mark = [&](const Nearby& n, bool isFirm) {
            const float lo = d - n.widest - kFar, hi = d + n.widest + kFar;
            auto it = std::lower_bound(n.list.begin(), n.list.end(), lo, [](const Near& a, float x) { return a.p.x < x; });
            for (; it != n.list.end() && it->p.x <= hi; ++it) {
                const float dx = it->p.x - d, span = it->r + kFar;
                if (std::fabs(dx) >= span) continue;
                const float half = std::sqrt(span * span - dx * dx);
                const int j0 = std::max(0, static_cast<int>(std::floor((it->p.y - half - m) / step)) + centre);
                const int j1 = std::min(count - 1, static_cast<int>(std::ceil((it->p.y + half - m) / step)) + centre);
                for (int j = j0; j <= j1; ++j) {
                    const float dy = it->p.y - (m + static_cast<float>(j - centre) * step);
                    float& r = isFirm ? out[static_cast<size_t>(j)].firm : out[static_cast<size_t>(j)].loose;
                    r = std::min(r, std::sqrt(dx * dx + dy * dy) - it->r);
                }
            }
        };
        mark(firm, true);
        mark(loose, false);
    };
    std::vector<Room> rowRoom, midRoom;   // (the nodes of a row; half way from the row before, every half column)
    // The least costly way through the lattice, row after row (it never
    // turns back towards the board): a node and the move that led to it
    // (sideways by k columns), so that a sharp turn costs more.
    constexpr int kReach = 3;   // k = -kReach..kReach
    constexpr int kMoves = 2 * kReach + 1;
    using State = std::array<float, kMoves>;
    State none;
    none.fill(1e30f);
    std::vector<State> cost(static_cast<size_t>(kWidth), none), row(static_cast<size_t>(kWidth));
    std::vector<std::array<int8_t, kMoves>> from(static_cast<size_t>(rows * kWidth));
    cost[kCols][kReach] = 0.0f;
    for (int i = 1; i < rows; ++i) {
        const float d = static_cast<float>(i) * kRow;
        const float m = meander(d), m0 = meander(d - kRow);
        float step[kMoves];
        for (int k = -kReach; k <= kReach; ++k) {
            const float aside = m - m0 + static_cast<float>(k) * kCol;
            step[k + kReach] = std::sqrt(kRow * kRow + aside * aside) + 0.1f * static_cast<float>(k * k);
        }
        measureRow(d, m, kCol, kWidth, kCols, rowRoom);
        measureRow(d - 0.5f * kRow, 0.5f * (m + m0), 0.5f * kCol, 2 * kWidth - 1, 2 * kCols, midRoom);
        std::fill(row.begin(), row.end(), none);
        for (int j = 0; j < kWidth; ++j) {
            if (i <= fixed && j != kCols) continue;
            const float lateral = static_cast<float>(j - kCols) * kCol;
            const float here = 0.5f * kRow * nodeCost(rowRoom[static_cast<size_t>(j)], lateral);
            for (int k = -kReach; k <= kReach; ++k) {
                const int jp = j - k;
                if (jp < 0 || jp >= kWidth) continue;
                const State& before = cost[static_cast<size_t>(jp)];
                float best = 1e30f;
                int arg = 0;
                for (int kp = 0; kp < kMoves; ++kp) {
                    const float bend = static_cast<float>(k + kReach - kp);
                    const float c = before[static_cast<size_t>(kp)] + 0.5f * bend * bend;
                    if (c < best) {
                        best = c;
                        arg = kp;
                    }
                }
                if (best >= 1e29f) continue;
                const float between = 0.5f * kRow * nodeCost(midRoom[static_cast<size_t>(j + jp)], lateral);
                row[static_cast<size_t>(j)][static_cast<size_t>(k + kReach)] = best + step[k + kReach] + here + between;
                from[static_cast<size_t>(i * kWidth + j)][static_cast<size_t>(k + kReach)] = static_cast<int8_t>(arg);
            }
        }
        cost.swap(row);
    }
    std::vector<float> aside(static_cast<size_t>(rows), 0.0f);
    {
        int j = 0, k = 0;
        float best = 1e30f;
        for (int jj = 0; jj < kWidth; ++jj)
            for (int kk = 0; kk < kMoves; ++kk)
                if (cost[static_cast<size_t>(jj)][static_cast<size_t>(kk)] < best) {
                    best = cost[static_cast<size_t>(jj)][static_cast<size_t>(kk)];
                    j = jj;
                    k = kk;
                }
        for (int i = rows - 1; i >= 0; --i) {
            aside[static_cast<size_t>(i)] = static_cast<float>(j - kCols) * kCol;
            if (i == 0) break;
            const int kp = from[static_cast<size_t>(i * kWidth + j)][static_cast<size_t>(k)];
            j -= k - kReach;
            k = kp;
        }
    }
    // Smoothed (a smoothing spline through the lattice way: no sharp turn).
    // Where that takes it closer to something than it may go (or than the
    // lattice way went), it is held there, between the two, and smoothed
    // again.
    auto local = [&](float i, float lateral) {
        const float d = i * kRow;
        return glm::vec2(d, meander(d) + lateral);
    };
    // (what it must keep: kKeep, or as much as the lattice way kept there,
    // or next to there where it had to squeeze through and zigzagged)
    std::vector<Room> kept(static_cast<size_t>(rows)), keep(static_cast<size_t>(rows));
    constexpr float kKeep = 0.1f;
    for (int i = 0; i < rows; ++i) kept[static_cast<size_t>(i)] = roomAt(local(static_cast<float>(i), aside[static_cast<size_t>(i)]));
    for (int i = 0; i < rows; ++i) {
        Room& k = keep[static_cast<size_t>(i)];
        k = Room{ kKeep, kKeep, kKeep };
        for (int j = std::max(0, i - 2); j <= std::min(rows - 1, i + 2); ++j) {
            const Room& r = kept[static_cast<size_t>(j)];
            k = Room{ std::min(k.scenery, r.scenery), std::min(k.firm, r.firm), std::min(k.loose, r.loose) };
        }
    }
    std::vector<double> weight(static_cast<size_t>(rows), 1.0), target(aside.begin(), aside.end());
    for (int i = 0; i <= fixed; ++i) weight[static_cast<size_t>(i)] = 1e6;
    std::vector<float> smoothed = aside;
    bool clear = false;
    for (int round = 0; round < 10 && !clear; ++round) {
        const std::vector<double> sol = splineThrough(target, weight, 1500.0);
        clear = true;
        for (int i = fixed + 1; i < rows; ++i) {
            const size_t u = static_cast<size_t>(i);
            smoothed[u] = static_cast<float>(sol[u]);
            if (!roomAt(local(static_cast<float>(i), smoothed[u])).atLeast(keep[u], body)) {
                // (held there: as near the smooth way as it may go, between
                // it and the lattice way)
                float t = 0.5f;
                for (; t > 0.01f; t *= 0.5f)
                    if (roomAt(local(static_cast<float>(i), glm::mix(aside[u], smoothed[u], t))).atLeast(keep[u], body)) break;
                target[u] = glm::mix(aside[u], smoothed[u], t > 0.01f ? t : 0.0f);
                weight[u] *= 12.0;
                clear = false;
            }
        }
    }
    if (!clear) {
        // (still too close here and there: held there between the two)
        for (int i = fixed + 1; i < rows; ++i) {
            const size_t u = static_cast<size_t>(i);
            float t = 1.0f;
            for (; t > 0.01f; t *= 0.5f) {
                if (roomAt(local(static_cast<float>(i), glm::mix(aside[u], smoothed[u], t))).atLeast(keep[u], body)) break;
            }
            smoothed[u] = glm::mix(aside[u], smoothed[u], t > 0.01f ? t : 0.0f);
        }
    }
    aside = smoothed;
    shift_ = 0.0f;
    for (float a : aside) shift_ = std::max(shift_, std::fabs(a));
    // Between the rows: a smooth curve through them (Catmull-Rom).
    auto track = [&](float d) {
        if (d <= kStraight) return glm::vec2(d, 0.0f);
        const float t = std::min(d, kLength) / kRow;
        const int i = std::min(static_cast<int>(t), rows - 2);
        const float f = t - static_cast<float>(i);
        auto at = [&](int k) { return aside[static_cast<size_t>(std::clamp(k, 0, rows - 1))]; };
        const float p0 = at(i - 1), p1 = at(i), p2 = at(i + 1), p3 = at(i + 2);
        const float lateral = p1 + 0.5f * f * (p2 - p0 + f * (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3 + f * (3.0f * (p1 - p2) + p3 - p0)));
        return glm::vec2(d, meander(d) + lateral);
    };
    // At an even pace: the track measured, and points taken every kStep
    // along it; how much room it keeps, measured on the way.
    margin_ = 1e9f;
    firmRoom_ = 1e9f;
    looseRoom_ = 1e9f;
    auto measure = [&](const glm::vec2& q) {
        margin_ = std::min(margin_, scenery(world(q.x, q.y)));
        firmRoom_ = std::min(firmRoom_, nearest(firm, q) + body);
        looseRoom_ = std::min(looseRoom_, nearest(loose, q) + body);
    };
    points_.clear();
    points_.push_back(start);
    glm::vec2 prev(0.0f);
    measure(prev);
    float walked = 0.0f, next = kStep;
    for (float d = 0.02f; d <= kLength + 1e-3f; d += 0.02f) {
        const glm::vec2 q = track(d);
        const float len = glm::length(q - prev);
        while (walked + len >= next && len > 0.0f) {
            const glm::vec2 at = glm::mix(prev, q, (next - walked) / len);
            measure(at);
            points_.push_back(world(at.x, at.y));
            next += kStep;
        }
        walked += len;
        prev = q;
    }
}

glm::vec2 MeadowWay::at(float s) const
{
    if (points_.size() < 2) return points_.empty() ? glm::vec2(0.0f) : points_.front();
    s = std::max(s, 0.0f) / kStep;
    const size_t last = points_.size() - 1;
    if (s >= static_cast<float>(last)) {
        // Beyond: straight on.
        const glm::vec2 dir = points_[last] - points_[last - 1];
        return points_[last] + dir * (s - static_cast<float>(last));
    }
    const size_t i = static_cast<size_t>(s);
    return glm::mix(points_[i], points_[i + 1], s - static_cast<float>(i));
}

CottageMeshes buildCottage()
{
    CottageMeshes c;
    const float W = kCottageHalfWidth, D = kCottageHalfDepth, H = kCottageWallHeight, R = kCottageRidge;
    const float foot = 0.28f;
    // Stone foundation, plastered walls, the gables.
    addBlock(c.stone, glm::vec3(-W - 0.06f, -D - 0.06f, 0.0f), glm::vec3(W + 0.06f, D + 0.06f, foot));
    addBlock(c.walls, glm::vec3(-W, -D, foot - 0.01f), glm::vec3(W, D, H));
    for (float s : { -1.0f, 1.0f })
        addFace(c.walls, { { s * W, -D, H }, { s * W, D, H }, { s * W, 0.0f, R } }, glm::vec3(0.0f, 0.0f, H));
    // Timber: corner posts and the wall plates.
    const float post = 0.08f;
    for (float sx : { -1.0f, 1.0f })
        for (float sy : { -1.0f, 1.0f })
            addBlock(c.timber, glm::vec3(sx * W - post, sy * D - post, foot), glm::vec3(sx * W + post, sy * D + post, H));
    for (float sy : { -1.0f, 1.0f })
        addBlock(c.timber, glm::vec3(-W - post, sy * D - post, H - 0.14f), glm::vec3(W + post, sy * D + post, H + 0.02f));
    // The roof: two slabs from the ridge over the eaves, a beam on the ridge.
    const float slope = (R - H) / D;
    const float eave = 0.32f, gable = 0.22f;
    const float thick = 0.13f;
    for (float sy : { -1.0f, 1.0f }) {
        const float ye = sy * (D + eave);
        const float ze = H - slope * eave;
        const glm::vec3 k[8] = { { -W - gable, 0.0f, R }, { W + gable, 0.0f, R }, { W + gable, ye, ze }, { -W - gable, ye, ze },
                                 { -W - gable, 0.0f, R + thick }, { W + gable, 0.0f, R + thick }, { W + gable, ye, ze + thick },
                                 { -W - gable, ye, ze + thick } };
        addHexa(c.roof, k);
    }
    addBlock(c.timber, glm::vec3(-W - gable - 0.04f, -0.09f, R + thick - 0.05f), glm::vec3(W + gable + 0.04f, 0.09f, R + thick + 0.07f));
    // The chimney, through the back of the roof, with a cap.
    addBlock(c.stone, glm::vec3(0.72f, 0.22f, 1.5f), glm::vec3(1.18f, 0.66f, 3.62f));
    addBlock(c.stone, glm::vec3(0.67f, 0.17f, 3.62f), glm::vec3(1.23f, 0.71f, 3.72f));
    c.chimneyTop = glm::vec3(0.95f, 0.44f, 3.78f);
    // The door, with its frame and a step.
    addBlock(c.wood, glm::vec3(-0.3f, -D - 0.04f, foot), glm::vec3(0.3f, -D + 0.01f, 1.48f));
    addBlock(c.timber, glm::vec3(-0.38f, -D - 0.06f, foot), glm::vec3(-0.3f, -D + 0.01f, 1.56f));
    addBlock(c.timber, glm::vec3(0.3f, -D - 0.06f, foot), glm::vec3(0.38f, -D + 0.01f, 1.56f));
    addBlock(c.timber, glm::vec3(-0.38f, -D - 0.06f, 1.48f), glm::vec3(0.38f, -D + 0.01f, 1.56f));
    addBlock(c.stone, glm::vec3(-0.45f, -D - 0.38f, 0.0f), glm::vec3(0.45f, -D, 0.16f));
    // The windows: two at the front, one on the side; panes, frames, shutters.
    struct Win { glm::vec3 centre; glm::vec3 out; };
    const float wz = 1.08f, hs = 0.25f;
    const Win wins[3] = { { { -1.05f, -D, wz }, { 0, -1, 0 } }, { { 1.05f, -D, wz }, { 0, -1, 0 } }, { { -W, 0.0f, wz }, { -1, 0, 0 } } };
    for (const Win& w : wins) {
        c.windows.push_back(w.centre);
        c.windowNormals.push_back(w.out);
        const glm::vec3 out = w.out;
        const glm::vec3 side = glm::cross(glm::vec3(0, 0, 1), out);   // along the wall
        auto box = [&](MeshData& m, float a0, float a1, float z0, float z1, float o0, float o1) {
            // a: along the wall, z: height, o: out of the wall.
            const glm::vec3 p0 = w.centre + side * a0 + out * o0 + glm::vec3(0, 0, z0);
            const glm::vec3 p1 = w.centre + side * a1 + out * o1 + glm::vec3(0, 0, z1);
            addBlock(m, glm::min(p0, p1), glm::max(p0, p1));
        };
        box(c.glass, -hs, hs, -hs, hs, -0.01f, 0.012f);
        const float f = 0.055f;
        box(c.timber, -hs - f, hs + f, hs, hs + f, -0.01f, 0.05f);           // lintel
        box(c.timber, -hs - f - 0.03f, hs + f + 0.03f, -hs - f, -hs, -0.01f, 0.08f);   // sill
        box(c.timber, -hs - f, -hs, -hs, hs, -0.01f, 0.05f);
        box(c.timber, hs, hs + f, -hs, hs, -0.01f, 0.05f);
        box(c.timber, -0.018f, 0.018f, -hs, hs, -0.01f, 0.035f);            // the cross
        box(c.timber, -hs, hs, -0.018f, 0.018f, -0.01f, 0.035f);
        box(c.wood, -hs - f - 0.3f, -hs - f - 0.02f, -hs - 0.02f, hs + 0.02f, 0.0f, 0.035f);   // shutters
        box(c.wood, hs + f + 0.02f, hs + f + 0.3f, -hs - 0.02f, hs + 0.02f, 0.0f, 0.035f);
    }
    return c;
}

MeshData vaneFixed()
{
    MeshData m;
    const float arms = 0.55f;
    addRod(m, glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 1.18f), 0.02f);
    addBall(m, glm::vec3(0.0f, 0.0f, 1.2f), glm::vec3(0.04f));
    addBall(m, glm::vec3(0.0f, 0.0f, arms), glm::vec3(0.035f));
    addRod(m, glm::vec3(-0.36f, 0.0f, arms), glm::vec3(0.36f, 0.0f, arms), 0.012f);
    addRod(m, glm::vec3(0.0f, -0.36f, arms), glm::vec3(0.0f, 0.36f, arms), 0.012f);
    // The letters at the ends, read from outside: N (+y), E (+x), S, W.
    struct L { char c; glm::vec3 at; glm::vec3 right; };
    const L letters[4] = { { 'N', { 0.0f, 0.45f, arms }, { -1, 0, 0 } }, { 'E', { 0.45f, 0.0f, arms }, { 0, 1, 0 } },
                           { 'S', { 0.0f, -0.45f, arms }, { 1, 0, 0 } }, { 'W', { -0.45f, 0.0f, arms }, { 0, -1, 0 } } };
    const float size = 0.14f;
    for (const L& l : letters)
        for (const Stroke& s : letter(l.c)) {
            const glm::vec3 a = l.at + (l.right * s.a.x + glm::vec3(0, 0, s.a.y)) * size;
            const glm::vec3 b = l.at + (l.right * s.b.x + glm::vec3(0, 0, s.b.y)) * size;
            addRod(m, a, b, 0.011f);
            addBall(m, a, glm::vec3(0.011f));
        }
    return m;
}

MeshData vaneArrow()
{
    MeshData m;
    addRod(m, glm::vec3(-0.44f, 0.0f, 0.0f), glm::vec3(0.38f, 0.0f, 0.0f), 0.015f);
    addBall(m, glm::vec3(0.0f), glm::vec3(0.035f, 0.035f, 0.05f));
    // The head, and the tail that catches the wind.
    addPlate(m, { { 0.58f, 0.0f }, { 0.34f, 0.11f }, { 0.38f, 0.0f }, { 0.34f, -0.11f } }, 0.012f);
    addPlate(m, { { -0.28f, -0.03f }, { -0.28f, 0.03f }, { -0.56f, 0.17f }, { -0.66f, 0.17f }, { -0.66f, -0.17f }, { -0.56f, -0.17f } }, 0.01f);
    return m;
}

PondPlants buildPondPlants(const Layout& l)
{
    PondPlants p;
    std::mt19937 rng(l.seed * 747796405u + 2891336453u);
    auto rnd = [&rng](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); };
    // Reeds and cattails in clumps, in the shallow water along the shore.
    for (int g = 0; g < 4; ++g) {
        const int clumps = 2 + static_cast<int>(rng() % 3u);
        for (int k = 0; k < clumps; ++k) {
            const float a = (static_cast<float>(g) + rnd(0.05f, 0.95f)) * 0.5f * kPi;
            const glm::vec2 dir(std::cos(a), std::sin(a));
            const glm::vec2 at = dir * pondRadiusAt(l, a) * rnd(0.80f, 0.97f);
            const int blades = 7 + static_cast<int>(rng() % 6u);
            for (int b = 0; b < blades; ++b) {
                const glm::vec2 q = at + glm::vec2(rnd(-0.22f, 0.22f), rnd(-0.22f, 0.22f));
                const glm::vec2 lean = glm::vec2(rnd(-0.15f, 0.15f), rnd(-0.15f, 0.15f)) + dir * rnd(0.0f, 0.12f);
                addBlade(p.reeds[g], glm::vec3(q, -0.02f), lean, rnd(0.65f, 1.2f), rnd(0.035f, 0.05f));
            }
            const int tails = 1 + static_cast<int>(rng() % 3u);
            for (int t = 0; t < tails; ++t) {
                const glm::vec2 q = at + glm::vec2(rnd(-0.15f, 0.15f), rnd(-0.15f, 0.15f));
                const float h = rnd(1.0f, kReedHeight);
                const glm::vec2 lean = glm::vec2(rnd(-0.04f, 0.04f), rnd(-0.04f, 0.04f));
                addBlade(p.reeds[g], glm::vec3(q, -0.02f), lean, h + 0.08f, 0.02f);
                // The head sits where the stem is at 75-93 % of its height.
                const glm::vec3 lo(q + lean * 0.56f, h * 0.75f);
                const glm::vec3 hi(q + lean * 0.86f, h * 0.93f);
                addRod(p.cattails[g], lo, hi, 0.032f);
                addBall(p.cattails[g], lo, glm::vec3(0.032f, 0.032f, 0.02f));
                addBall(p.cattails[g], hi, glm::vec3(0.032f, 0.032f, 0.02f));
            }
        }
    }
    // Lily pads, in one or two groups out in the water, some with a flower.
    const int groups = 1 + static_cast<int>(rng() % 2u);
    int flowers = 0;
    for (int g = 0; g < groups; ++g) {
        const float a = rnd(0.0f, 2.0f * kPi);
        const glm::vec2 centre = glm::vec2(std::cos(a), std::sin(a)) * pondRadiusAt(l, a) * rnd(0.3f, 0.55f);
        const int n = 4 + static_cast<int>(rng() % 4u);
        for (int i = 0; i < n; ++i) {
            const glm::vec2 c = centre + glm::vec2(rnd(-0.55f, 0.55f), rnd(-0.55f, 0.55f));
            if (pondDepth(l, c + l.pond) < 0.35f) continue;
            const float r = rnd(0.10f, 0.2f);
            const float turn = rnd(0.0f, 2.0f * kPi);
            const float notch = 0.32f;
            const uint32_t base = static_cast<uint32_t>(p.pads.vertices.size());
            Vertex v;
            v.position = glm::vec3(c, 0.012f);
            p.pads.vertices.push_back(v);
            const int ring = 14;
            for (int j = 0; j <= ring; ++j) {
                const float b = turn + notch + (2.0f * kPi - 2.0f * notch) * static_cast<float>(j) / static_cast<float>(ring);
                v.position = glm::vec3(c + glm::vec2(std::cos(b), std::sin(b)) * r, 0.012f);
                v.uv = glm::vec2(std::cos(b), std::sin(b)) * 0.5f + 0.5f;
                p.pads.vertices.push_back(v);
            }
            for (uint32_t j = 0; j < static_cast<uint32_t>(ring); ++j) p.pads.indices.insert(p.pads.indices.end(), { base, base + 1 + j, base + 2 + j });
            if (r > 0.14f && (flowers < 1 || rnd(0.0f, 1.0f) < 0.4f)) {
                ++flowers;
                const glm::vec2 f = c + glm::vec2(rnd(-0.03f, 0.03f), rnd(-0.03f, 0.03f));
                for (int k = 0; k < 8; ++k) {
                    const float b = static_cast<float>(k) * 2.0f * kPi / 8.0f + turn;
                    const glm::vec2 d(std::cos(b), std::sin(b));
                    glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(f + d * 0.045f, 0.035f));
                    m = glm::rotate(m, b, glm::vec3(0, 0, 1));
                    m = glm::rotate(m, -0.45f, glm::vec3(0, 1, 0));   // petals turned up
                    m = glm::scale(m, glm::vec3(0.055f, 0.022f, 0.012f));
                    p.petals.append(geometry::sphere(1.0f, 8, 5), m);
                }
                addBall(p.hearts, glm::vec3(f, 0.05f), glm::vec3(0.022f, 0.022f, 0.016f));
            }
        }
    }
    // Stones along the shore.
    const int stones = 9 + static_cast<int>(rng() % 6u);
    for (int i = 0; i < stones; ++i) {
        const float a = rnd(0.0f, 2.0f * kPi);
        const glm::vec2 at = glm::vec2(std::cos(a), std::sin(a)) * pondRadiusAt(l, a) * rnd(1.0f, 1.16f);
        p.stones.emplace_back(at, rnd(0.08f, 0.24f));
    }
    return p;
}

float angleDelta(float a, float b)
{
    float d = std::fmod(a - b, 2.0f * kPi);
    if (d > kPi) d -= 2.0f * kPi;
    if (d < -kPi) d += 2.0f * kPi;
    return d;
}

float vaneTarget(const glm::vec2& windDir)
{
    // The arrow points to where the wind comes from.
    return std::atan2(-windDir.y, -windDir.x);
}

void Vane::update(float dt, const glm::vec2& windDir, float strength)
{
    if (!(dt > 0.0f)) return;
    dt = std::min(dt, 0.5f);
    const float target = vaneTarget(windDir);
    const float s = glm::clamp(strength, 0.0f, 1.0f);
    // A spring towards the wind, a little under damped: it overshoots and
    // swings back; the gusts make it hunt about.
    const float k = 3.0f + 14.0f * s;
    const float c = 1.6f + 2.0f * s;
    while (dt > 0.0f) {
        const float h = std::min(dt, 1.0f / 60.0f);
        dt -= h;
        time += h;
        const float gust = s * s * 7.0f * std::sin(time * 2.3f) * std::sin(time * 0.83f + 1.3f)
                         + s * 1.2f * std::sin(time * 7.1f + 0.5f);
        const float acc = k * angleDelta(target, angle) - c * velocity + gust;
        velocity += acc * h;
        angle += velocity * h;
    }
    angle = angleDelta(angle, 0.0f);
}

float smokeRate(const glm::vec4& season, float hour, float rain)
{
    const float cold = 0.25f * season.x + 0.65f * season.z + 1.0f * season.w;
    // A fire for supper (and a smaller one for breakfast).
    const float evening = smooth(16.0f, 18.5f, hour) * (1.0f - smooth(22.5f, 24.0f, hour));
    const float morning = smooth(5.5f, 7.0f, hour) * (1.0f - smooth(8.5f, 10.0f, hour));
    const float rate = 0.8f + 2.6f * cold + (1.4f * evening + 0.7f * morning) * (0.4f + cold);
    return rate * (1.0f - 0.35f * glm::clamp(rain, 0.0f, 1.0f));
}

float windowLight(float night, float clouds, float rain)
{
    const float dark = smooth(0.3f, 0.7f, night);
    const float storm = smooth(0.8f, 0.95f, clouds) * smooth(0.3f, 0.6f, rain);
    return std::max(dark, 0.85f * storm);
}

float townGlow(float night, float clouds, float rain)
{
    return glm::clamp(smooth(0.45f, 0.9f, night) * (0.45f + 0.75f * glm::clamp(clouds, 0.0f, 1.0f)) * (1.0f - 0.3f * rain), 0.0f, 1.0f);
}

float pondFreeze(const glm::vec4& season, float snowCover)
{
    return std::max(smooth(0.45f, 0.8f, season.w), season.w > 0.25f ? smooth(0.5f, 0.9f, snowCover) : 0.0f);
}

float pondDrop(const glm::vec4& season)
{
    return glm::clamp(0.35f * season.y + 1.0f * season.z, 0.0f, 1.0f);
}

} // namespace render::scenery
