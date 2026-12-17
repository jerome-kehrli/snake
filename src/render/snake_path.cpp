// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#include "render/snake_path.h"

#include <algorithm>
#include <cmath>

namespace render {

namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kFlatten = 0.85f;  // cross-section height / width

float smoothstep(float e0, float e1, float x)
{
    float t = glm::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

} // namespace

glm::vec2 cellCenter(const snake::GameConfig& cfg, snake::Cell c)
{
    return glm::vec2(static_cast<float>(c.x) - static_cast<float>(cfg.width) * 0.5f + 0.5f,
                     static_cast<float>(c.y) - static_cast<float>(cfg.height) * 0.5f + 0.5f);
}

glm::vec3 dirVec3(snake::Dir d)
{
    return glm::vec3(static_cast<float>(snake::dirX(d)), static_cast<float>(snake::dirY(d)),
                     static_cast<float>(snake::dirZ(d)));
}

glm::vec3 voxelCenter(const snake::Board& b, snake::Cell c)
{
    return glm::vec3(static_cast<float>(c.x) - static_cast<float>(b.width()) * 0.5f + 0.5f,
                     static_cast<float>(c.y) - static_cast<float>(b.height()) * 0.5f + 0.5f,
                     static_cast<float>(c.z) + 0.5f);
}

glm::vec3 cellBase(const snake::Board& b, snake::Cell c)
{
    return voxelCenter(b, c) + dirVec3(b.primaryDown(c)) * 0.5f;
}

glm::vec3 cellUp(const snake::Board& b, snake::Cell c)
{
    return -dirVec3(b.primaryDown(c));
}

glm::mat4 cellFrame(const snake::Board& b, snake::Cell c)
{
    const glm::vec3 z = cellUp(b, c);
    glm::mat4 m(1.0f);
    if (z.z < 0.5f) {
        // On a wall: x goes up the wall, y along it.
        const glm::vec3 x(0.0f, 0.0f, 1.0f);
        m[0] = glm::vec4(x, 0.0f);
        m[1] = glm::vec4(glm::cross(z, x), 0.0f);
        m[2] = glm::vec4(z, 0.0f);
    }
    m[3] = glm::vec4(cellBase(b, c), 1.0f);
    return m;
}

void SnakePath::buildCell(size_t k, const glm::vec3& C, snake::StepKind kind)
{
    const snake::Segment& seg = trail_[k];
    const glm::vec3 g = dirVec3(seg.down);
    const glm::vec3 n = -g;
    const glm::vec3 in = dirVec3(seg.in);
    const glm::vec3 out = dirVec3(seg.out);
    const float L = kLift;
    std::vector<Sample>& v = cells_[k];
    v.clear();
    auto add = [&v](const glm::vec3& p, const glm::vec3& up) {
        const float d = v.empty() ? 0.0f : v.back().d + glm::length(p - v.back().p);
        v.push_back(Sample{ p, glm::normalize(up), d });
    };

    const glm::vec3 E = C - in * 0.5f + g * (0.5f - L);
    const bool concave = kind == snake::StepKind::Concave || kind == snake::StepKind::ConcaveConvex;
    if (!concave) {
        const glm::vec3 X = C + out * 0.5f + g * (0.5f - L);
        if (seg.in == seg.out || snake::isOpposite(seg.in, seg.out)) {
            add(E, n);
            add(X, n);
        } else {
            const glm::vec3 corner = C - in * 0.5f + out * 0.5f + g * (0.5f - L);
            const glm::vec3 a = -0.5f * out;
            const glm::vec3 b = 0.5f * in;
            for (int i = 0; i <= 8; ++i) {
                const float ang = static_cast<float>(i) / 8.0f * 0.5f * kPi;
                add(corner + std::cos(ang) * a + std::sin(ang) * b, n);
            }
        }
        if (kind == snake::StepKind::Convex) {
            // Over the edge, around it.
            const glm::vec3 edge = C + out * 0.5f + g * 0.5f;
            for (int i = 1; i <= 6; ++i) {
                const float ang = static_cast<float>(i) / 6.0f * 0.5f * kPi;
                const glm::vec3 r = std::cos(ang) * n + std::sin(ang) * out;
                add(edge + r * L, r);
            }
        }
        return;
    }

    // A wall ahead: the snake bends up against it, leaving the cell through
    // its far side (towards n), now lying on the wall.
    const glm::vec3 X = C + n * 0.5f + out * (0.5f - L);
    const float h = 0.42f;
    const glm::vec3 p1 = E + in * h;
    const glm::vec3 p2 = X - n * h;
    for (int i = 0; i <= 10; ++i) {
        const float t = static_cast<float>(i) / 10.0f;
        const float u = 1.0f - t;
        const glm::vec3 p = u * u * u * E + 3.0f * u * u * t * p1 + 3.0f * u * t * t * p2 + t * t * t * X;
        add(p, glm::mix(n, -out, smoothstep(0.15f, 0.85f, t)));
    }
    if (kind == snake::StepKind::ConcaveConvex) {
        // The wall was only one cell high: over its top.
        const glm::vec3 edge = C + n * 0.5f + out * 0.5f;
        for (int i = 1; i <= 6; ++i) {
            const float ang = static_cast<float>(i) / 6.0f * 0.5f * kPi;
            const glm::vec3 r = std::cos(ang) * -out + std::sin(ang) * n;
            add(edge + r * L, r);
        }
    }
}

void SnakePath::update(const snake::Game& game, int snake)
{
    const snake::Board& board = game.board();
    trail_ = game.trail(snake);
    cells_.resize(trail_.size());
    glm::vec3 prev(0.0f);
    for (size_t i = 0; i < trail_.size(); ++i) {
        const snake::Segment& seg = trail_[i];
        glm::vec3 c = voxelCenter(board, seg.cell);
        // With connected edges the cells are "unwrapped": the cells behind a
        // crossing are placed outside of the board, next to the one before
        // them, so that the body stays continuous (the renderer clips it).
        if (board.wrap() && i > 0) c = prev - dirVec3(seg.out);
        prev = c;
        snake::StepKind kind = board.step(snake::Pose{ seg.cell, seg.down, seg.out }, seg.out).kind;
        if (kind == snake::StepKind::Out) kind = snake::StepKind::Flat;
        buildCell(i, c, kind);
    }
    progress_ = game.progress(snake);
    length_ = game.visualLength(snake);
    travelled_ = game.distanceTravelled(snake);
}

void SnakePath::setCells(const snake::Board& board, const std::vector<snake::Cell>& cells, float progress, float length,
                         double travelled, float wallLift, const std::vector<std::vector<glm::vec2>>* ground)
{
    auto dirBetween = [](snake::Cell from, snake::Cell to) {
        const int dx = to.x - from.x, dy = to.y - from.y;
        if (dx > 0) return snake::Dir::Right;
        if (dx < 0) return snake::Dir::Left;
        if (dy > 0) return snake::Dir::Up;
        return snake::Dir::Down;
    };
    trail_.clear();
    const size_t n = cells.size();
    for (size_t i = 0; i < n; ++i) {
        snake::Segment seg;
        seg.cell = cells[i];
        seg.down = snake::Dir::Sink;
        seg.out = i > 0 ? dirBetween(cells[i], cells[i - 1]) : (n > 1 ? dirBetween(cells[1], cells[0]) : snake::Dir::Up);
        seg.in = i + 1 < n ? dirBetween(cells[i + 1], cells[i]) : seg.out;
        trail_.push_back(seg);
    }
    cells_.resize(n);
    for (size_t i = 0; i < n; ++i) {
        if (ground && i < ground->size() && (*ground)[i].size() >= 2) {
            std::vector<Sample>& v = cells_[i];
            v.clear();
            for (const glm::vec2& p : (*ground)[i]) {
                const glm::vec3 q(p, kLift);
                v.push_back(Sample{ q, glm::vec3(0.0f, 0.0f, 1.0f), v.empty() ? 0.0f : v.back().d + glm::length(q - v.back().p) });
            }
            continue;
        }
        buildCell(i, voxelCenter(board, cells[i]), snake::StepKind::Flat);
    }
    // Over the low wall around the board.
    const float hw = 0.5f * static_cast<float>(board.width()), hh = 0.5f * static_cast<float>(board.height());
    for (std::vector<Sample>& cell : cells_)
        for (Sample& smp : cell) {
            const float d = std::max(std::fabs(smp.p.x) - hw, std::fabs(smp.p.y) - hh) - 0.17f;
            smp.p.z += wallLift * std::exp(-(d * d) / 0.12f);
        }
    progress_ = progress;
    length_ = length;
    travelled_ = travelled;
}

glm::vec3 SnakePath::point(float s, glm::vec3* direction, glm::vec3* up) const
{
    if (trail_.empty()) {
        if (direction) *direction = glm::vec3(0, 1, 0);
        if (up) *up = glm::vec3(0, 0, 1);
        return glm::vec3(0.0f);
    }

    // Find the cell and the position inside that cell.
    float t = progress_ - s;
    size_t k = 0;
    if (t < 0.0f) {
        k = static_cast<size_t>(std::ceil(-t));
        t += static_cast<float>(k);
        if (k >= trail_.size()) {
            k = trail_.size() - 1;
            t = 0.0f;
        }
    }
    t = glm::clamp(t, 0.0f, 1.0f);

    const std::vector<Sample>& v = cells_[k];
    const float d = t * v.back().d;
    size_t i = 1;
    while (i + 1 < v.size() && v[i].d < d) ++i;
    const Sample& a = v[i - 1];
    const Sample& b = v[i];
    const float f = b.d > a.d ? glm::clamp((d - a.d) / (b.d - a.d), 0.0f, 1.0f) : 0.0f;
    if (direction) {
        const glm::vec3 dv = b.p - a.p;
        *direction = glm::length(dv) > 1e-6f ? glm::normalize(dv) : dirVec3(trail_[k].in);
    }
    if (up) *up = glm::normalize(glm::mix(a.up, b.up, f));
    return glm::mix(a.p, b.p, f);
}

float bodyRadius(const SnakePath& path, const BodyStyle& style, float s)
{
    const float len = path.length();
    // Slim neck right behind the head.
    const float neck = 0.86f + 0.14f * smoothstep(0.0f, 0.8f, s);
    // Long tapering tail.
    const float tailLen = std::min(3.2f, 0.55f * len + 0.25f);
    const float q = glm::clamp((len - s) / std::max(tailLen, 1e-3f), 0.0f, 1.0f);
    const float taper = 0.07f + 0.93f * (1.0f - (1.0f - q) * (1.0f - q));
    float r = style.radius * neck * taper;

    // Death: the body vanishes from the tail to the head.
    if (style.crumble > 0.0f) {
        const float front = style.crumble * (len + 0.6f);
        r *= smoothstep(0.0f, 0.6f, (len - s) - front + 0.6f);
    }
    return r;
}

void buildBody(const SnakePath& path, const BodyStyle& style, MeshData& out)
{
    out.clear();
    const float len = path.length();
    if (len < 0.05f) return;

    const int around = 28;
    const float ds = 0.08f;
    const int samples = static_cast<int>(std::ceil(len / ds)) + 1;

    auto radiusAt = [&](float s) {
        float r = bodyRadius(path, style, s);
        for (size_t k = 0; k < style.bulges.size(); ++k) {
            const float d = s - style.bulges[k];
            const float size = k < style.bulgeSizes.size() ? style.bulgeSizes[k] : 1.0f;
            r += 0.11f * size * std::exp(-(d * d) / (0.07f * (0.6f + 0.4f * size))) * smoothstep(0.0f, 0.3f, len - s);
        }
        return r;
    };

    for (int i = 0; i < samples; ++i) {
        const float s = std::min(static_cast<float>(i) * ds, len);
        glm::vec3 T, up;
        const glm::vec3 p = path.point(s, &T, &up);
        glm::vec3 side = glm::cross(T, up);
        side = glm::length(side) > 1e-4f ? glm::normalize(side) : glm::vec3(1, 0, 0);
        up = glm::normalize(glm::cross(side, T));

        const float r = radiusAt(s);
        const float drds = (radiusAt(std::min(s + 0.02f, len)) - radiusAt(std::max(s - 0.02f, 0.0f))) / 0.04f;

        // Serpentine undulation, fixed in the world: the body slides through it.
        const double m = path.travelled() - static_cast<double>(s);
        const float phase = static_cast<float>(std::fmod(m / 1.7, 1.0)) * 2.0f * kPi;
        const float env = smoothstep(0.4f, 1.6f, s);
        float lateral = style.wiggle * std::sin(phase) * env;
        // Climbing: a stronger S near the head, which pushes the body up.
        if (style.climbWave > 0.0f)
            lateral += style.climbWave * std::sin(phase * 2.0f) * smoothstep(0.2f, 0.8f, s) * (1.0f - smoothstep(1.5f, 3.0f, s));
        // Shivering in the cold.
        lateral += style.shiver * 0.018f * std::sin(static_cast<float>(s) * 13.0f + style.time * 45.0f) * env;
        // How much the body bends here (> 0: turning left).
        glm::vec3 before, after;
        path.point(std::max(0.0f, s - 0.35f), &before);
        path.point(std::min(len, s + 0.35f), &after);
        const float turn = glm::dot(glm::cross(before, after), up);
        // On a wet board the body swings a little wide in the turns.
        if (style.skid > 0.01f) lateral += style.skid * 0.10f * turn * env;

        // Muscles: a bulge travelling down the body as it pushes, and the
        // body tightening (narrower, a little taller) in the curves.
        const float muscle = 0.035f * std::sin(s * 7.0f - style.time * 7.0f) * env;
        const float rw = r * (1.0f + muscle - 0.07f * std::fabs(turn));
        const float rh = r * kFlatten * (1.0f + 0.6f * muscle + 0.04f * std::fabs(turn));
        glm::vec3 center = p + side * lateral + up * (rh + 0.005f - SnakePath::kLift);
        // Pushing off the wall (going down it), from the head.
        if (style.headLift > 0.0f) center += up * style.headLift * (1.0f - smoothstep(0.0f, 1.1f, s));
        // Along a wall, the body hangs a little between its holds.
        if (style.sag > 0.0f) {
            const float onWall = (1.0f - std::fabs(up.z)) * (1.0f - std::fabs(T.z));
            const float hang = std::fabs(std::sin(static_cast<float>(std::fmod(m, 1.0)) * kPi));
            center.z -= style.sag * onWall * hang * env;
        }

        for (int j = 0; j <= around; ++j) {
            const float th = 2.0f * kPi * static_cast<float>(j) / static_cast<float>(around);
            const float c = std::cos(th);
            const float sn = std::sin(th);
            Vertex v;
            v.position = center + side * (c * rw) + up * (sn * rh);
            // Ellipse normal, tilted by the radius change along the body
            // (s grows towards the tail, i.e. against T).
            glm::vec3 nrm = side * (c / std::max(rw, 1e-4f)) + up * (sn / std::max(rh, 1e-4f));
            nrm = glm::normalize(nrm);
            nrm = glm::normalize(nrm + T * drds);
            v.normal = nrm;
            // Skin coordinate is fixed to the body (distance from the head),
            // so scales and pattern travel with the snake.
            v.uv = glm::vec2(-s, static_cast<float>(j) / static_cast<float>(around));
            v.tangent = T;
            out.vertices.push_back(v);
        }
    }

    const uint32_t row = static_cast<uint32_t>(around + 1);
    for (uint32_t i = 0; i + 1 < static_cast<uint32_t>(samples); ++i) {
        for (uint32_t j = 0; j < static_cast<uint32_t>(around); ++j) {
            const uint32_t a = i * row + j;
            const uint32_t b = a + row;
            out.indices.insert(out.indices.end(), { a, b, a + 1, a + 1, b, b + 1 });
        }
    }

    // Close the tail with a small cap.
    {
        glm::vec3 T, up;
        const glm::vec3 p = path.point(len, &T, &up);
        const float r = radiusAt(len);
        Vertex tip;
        tip.position = p - T * (r * 0.8f) + up * (r * kFlatten + 0.005f - SnakePath::kLift);
        tip.normal = -T;
        tip.uv = glm::vec2(-len, 0.25f);
        tip.tangent = T;
        const uint32_t tipIndex = static_cast<uint32_t>(out.vertices.size());
        out.vertices.push_back(tip);
        const uint32_t last = static_cast<uint32_t>(samples - 1) * row;
        for (uint32_t j = 0; j < static_cast<uint32_t>(around); ++j)
            out.indices.insert(out.indices.end(), { last + j, tipIndex, last + j + 1 });
    }
}

} // namespace render
