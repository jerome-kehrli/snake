// Ropes on the walls of the 3D map.
//
// Going down a wall the snake abseils, on a rope tied to a piton at the top.
// Going up, it throws a grapnel over the rim and hauls itself up. Going
// along a wall, it swings from rope to rope: it throws a grapnel to the rim
// ahead, passes under it, lets go and throws the next one, and the old rope
// swings on behind it before it is pulled up.
//
// The ropes are chains of points (Verlet): they sag, swing and hang under
// their own weight, and they stay off the face of the wall.

#include "render/renderer.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

#include "render/shaders.h"
#include "render/renderer_internal.h"

namespace render {

namespace {

constexpr float kThrowTime = 0.4f;     // the grapnel's flight to the rim
constexpr float kHangTime = 2.5f;      // a rope let go swings this long ...
constexpr float kReelSpeed = 3.0f;     // ... then it is pulled up (cells a second)
constexpr float kGravity = 7.0f;
const glm::vec3 kHemp(0.62f, 0.45f, 0.24f);
const glm::vec3 kIron(0.55f, 0.56f, 0.6f);

} // namespace

glm::vec3 Renderer::ropeEnd() const
{
    // On a loop around the neck: on its outer side, or its upper side
    // when the snake goes along a wall (the rope then clears the head).
    glm::vec3 T, up;
    const glm::vec3 neckLine = L().path.point(0.32f, &T, &up);
    const float R = L().style.radius * 0.95f + 0.03f;
    const glm::vec3 neck = neckLine + up * (R * 0.85f - SnakePath::kLift + L().style.headLift * 0.7f);
    glm::vec3 side = glm::cross(T, up);
    side = glm::length(side) > 1e-4f ? glm::normalize(side) : up;
    if (side.z < 0.0f) side = -side;
    const glm::vec3 out = glm::normalize(glm::mix(up, side, std::fabs(side.z)));
    return neck + out * R;
}

void Renderer::startRope(const glm::vec3& anchor, const glm::vec3& wallOut, float face, bool thrown)
{
    // A free place, or else the rope closest to being gone.
    Rope* r = &L().ropes[0];
    for (Rope& o : L().ropes) {
        if (!o.active) { r = &o; break; }
        if (!o.attached && o.life < r->life) r = &o;
    }
    const glm::vec3 end = ropeEnd();
    *r = Rope{};
    r->active = true;
    r->attached = true;
    r->hook = thrown;
    r->anchor = anchor;
    r->wallOut = wallOut;
    r->face = face;
    r->top = anchor.z;
    r->throwT = thrown ? 0.0f : 1.0f;
    r->throwFrom = end;
    const glm::vec3 start = thrown ? end : anchor;
    r->length = std::max(0.3f, glm::length(anchor - end));
    for (int i = 0; i < Rope::kPoints; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(Rope::kPoints - 1);
        r->p[i] = r->prev[i] = glm::mix(start, end, t);
    }
    L().ropeCurrent = static_cast<int>(r - L().ropes.data());
}

void Renderer::letGoRope()
{
    if (L().ropeCurrent >= 0) {
        Rope& r = L().ropes[static_cast<size_t>(L().ropeCurrent)];
        r.attached = false;
        r.life = kHangTime;
    }
    L().ropeCurrent = -1;
    L().ropeKey = -1;
}

void Renderer::updateRopes(float dt, const snake::Game& game)
{
    const snake::Segment* h = L().path.head();
    const bool playing = game.state() == snake::GameState::Playing;
    const glm::vec3 f = headForward();
    // What the snake does: 0 nothing with a rope, 1 down, 2 up, 3 along.
    int mode = 0;
    if (h && playing && board_.terraced() && !board_.hasLadders() && !snake::isVertical(h->down))
        mode = f.z < -0.5f ? 1 : f.z > 0.5f ? 2 : 3;

    if (mode == 0) {
        if (L().ropeCurrent >= 0) letGoRope();
    } else {
        // The column of the wall the rope goes to: straight above the head,
        // or along the wall, at the next of every other column ahead.
        const snake::Dir down = h->down;
        snake::Cell col = h->cell;
        float swing = 0.0f;
        if (mode == 3) {
            const snake::Dir way = h->out;
            const int dx = snake::dirX(way), dy = snake::dirY(way);
            if (dx != 0 || dy != 0) {
                const int along = h->cell.x * dx + h->cell.y * dy;
                const int target = (static_cast<int>(std::floor(static_cast<float>(along) / 2.0f)) + 1) * 2;
                col.x += dx * (target - along);
                col.y += dy * (target - along);
                // From one rope to the next: 0 .. 1.
                swing = (static_cast<float>(along - (target - 2)) + L().path.progress()) / 2.0f;
            }
        }
        const int key = ((col.x * 1024 + col.y) * 8 + static_cast<int>(down)) * 4 + mode;
        if (key != L().ropeKey) {
            letGoRope();
            const snake::Cell wallCell = snake::step(snake::Cell{ col.x, col.y, h->cell.z }, down);
            const glm::vec3 c = voxelCenter(board_, col);
            const glm::vec3 d = dirVec3(down);
            const float top = board_.insideXY(wallCell) ? static_cast<float>(board_.level(wallCell.x, wallCell.y)) : c.z + 0.5f;
            // Just over the edge, on top of the wall.
            const glm::vec3 anchor = glm::vec3(c.x, c.y, top) + d * 0.62f + glm::vec3(0.0f, 0.0f, 0.05f);
            // The face of the wall: the snake's side of it.
            const float face = glm::dot(glm::vec3(c.x, c.y, 0.0f) + d * 0.5f, -d);
            startRope(anchor, -d, face, mode != 1);
            L().ropeKey = key;
        }
        // Swinging out from the wall under the rope, back in at the ends.
        L().style.headLift += 0.10f * L().traverse * std::sin(glm::clamp(swing, 0.0f, 1.0f) * kPi);
    }

    // The ropes themselves (still while the game is paused).
    if (dt <= 0.0f) {
        buildRopeMesh();
        return;
    }
    const glm::vec3 end = ropeEnd();
    const int steps = std::max(1, std::min(8, static_cast<int>(std::ceil(dt * 120.0f))));
    const float hdt = dt / static_cast<float>(steps);
    for (Rope& r : L().ropes) {
        if (!r.active) continue;
        // Where the far end is: flying to the rim, or hooked there.
        glm::vec3 start = r.anchor;
        if (r.throwT < 1.0f) {
            r.throwT = std::min(1.0f, r.throwT + dt / kThrowTime);
            const float e = r.throwT;
            const float arc = std::sin(e * kPi);
            start = glm::mix(r.throwFrom, r.anchor, e * e * (3.0f - 2.0f * e)) + glm::vec3(0.0f, 0.0f, 0.7f * arc) + r.wallOut * (0.35f * arc);
            if (r.throwT >= 1.0f) {
                // It catches: a clink and a few sparks.
                particles_.sparkle(r.anchor, glm::vec3(1.0f, 0.85f, 0.55f), 6, 0.08f);
                particles_.crumble(r.anchor, 0.05f);
                clinkEvent_ = true;
                clinkPan_ = screenPan(r.anchor);
            }
        }
        r.tip = start;
        // How long it is: paid out or hauled in to stay nearly taut while
        // tied to the snake (along a wall it keeps some slack, for the
        // swing); let go, it hangs a while and is then pulled up.
        if (r.attached) {
            const float dist = glm::length(start - end);
            r.length = r.hook && r.throwT >= 1.0f && mode == 3
                ? glm::clamp(r.length, dist * 1.01f, dist * 1.3f)
                : dist * 1.03f;
        } else {
            r.life -= dt;
            if (r.life <= 0.0f) r.length -= kReelSpeed * dt;
            if (r.length < 0.08f) {
                r.active = false;
                continue;
            }
        }
        const float seg = r.length / static_cast<float>(Rope::kPoints - 1);
        for (int s = 0; s < steps; ++s) {
            for (int i = 1; i < Rope::kPoints; ++i) {
                const glm::vec3 v = (r.p[i] - r.prev[i]) * 0.985f;
                r.prev[i] = r.p[i];
                r.p[i] += v + glm::vec3(0.0f, 0.0f, -kGravity * hdt * hdt);
            }
            for (int it = 0; it < 14; ++it) {
                r.p[0] = start;
                if (r.attached) r.p[Rope::kPoints - 1] = end;
                for (int i = 0; i + 1 < Rope::kPoints; ++i) {
                    const glm::vec3 d = r.p[i + 1] - r.p[i];
                    const float len = glm::length(d);
                    if (len < 1e-5f) continue;
                    const float diff = (len - seg) / len;
                    const bool pinA = i == 0, pinB = r.attached && i + 1 == Rope::kPoints - 1;
                    if (pinA && pinB) continue;
                    const float wa = pinA ? 0.0f : pinB ? 1.0f : 0.5f;
                    r.p[i] += d * (diff * wa);
                    r.p[i + 1] -= d * (diff * (1.0f - wa));
                }
                // Off the face of the wall, under its top.
                for (int i = 1; i < Rope::kPoints; ++i) {
                    if (r.p[i].z > r.top - 0.05f) continue;
                    const float out = glm::dot(r.p[i], r.wallOut) - r.face;
                    if (out < 0.03f) r.p[i] += r.wallOut * (0.03f - out);
                }
            }
        }
    }
    buildRopeMesh();
}

void Renderer::buildRopeMesh()
{
    // Each rope as a tube along a smooth curve through its points
    // (Catmull-Rom), all of them in one mesh: one draw.
    MeshData& m = L().ropeData;
    m.clear();
    constexpr int kSub = 3, kSides = 6;
    constexpr float kRadius = 0.022f;
    for (const Rope& r : L().ropes) {
        if (!r.active) continue;
        std::vector<glm::vec3> c;
        c.reserve(static_cast<size_t>((Rope::kPoints - 1) * kSub + 1));
        for (int i = 0; i + 1 < Rope::kPoints; ++i) {
            const glm::vec3 p0 = r.p[std::max(0, i - 1)], p1 = r.p[i], p2 = r.p[i + 1], p3 = r.p[std::min(Rope::kPoints - 1, i + 2)];
            for (int k = 0; k < kSub; ++k) {
                const float t = static_cast<float>(k) / static_cast<float>(kSub);
                const float t2 = t * t, t3 = t2 * t;
                c.push_back(0.5f * (2.0f * p1 + (p2 - p0) * t + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2
                                    + (3.0f * p1 - p0 - 3.0f * p2 + p3) * t3));
            }
        }
        c.push_back(r.p[Rope::kPoints - 1]);
        const uint32_t base = static_cast<uint32_t>(m.vertices.size());
        glm::vec3 normal(0.0f);
        float along = 0.0f;
        for (size_t i = 0; i < c.size(); ++i) {
            glm::vec3 t = c[std::min(i + 1, c.size() - 1)] - c[i > 0 ? i - 1 : 0];
            t = glm::length(t) > 1e-6f ? glm::normalize(t) : glm::vec3(0, 0, 1);
            // A frame carried along the rope: no twist.
            if (i == 0) normal = glm::normalize(glm::cross(t, std::fabs(t.z) < 0.9f ? glm::vec3(0, 0, 1) : glm::vec3(1, 0, 0)));
            normal = glm::normalize(normal - t * glm::dot(normal, t));
            const glm::vec3 binormal = glm::cross(t, normal);
            if (i > 0) along += glm::length(c[i] - c[i - 1]);
            for (int k = 0; k <= kSides; ++k) {
                const float a = 6.2831853f * static_cast<float>(k) / static_cast<float>(kSides);
                const glm::vec3 n = normal * std::cos(a) + binormal * std::sin(a);
                Vertex v;
                v.position = c[i] + n * kRadius;
                v.normal = n;
                v.uv = glm::vec2(static_cast<float>(k) / static_cast<float>(kSides), along * 8.0f);
                v.tangent = t;
                m.vertices.push_back(v);
            }
        }
        for (size_t i = 0; i + 1 < c.size(); ++i) {
            for (int k = 0; k < kSides; ++k) {
                const uint32_t a = base + static_cast<uint32_t>(i * (kSides + 1) + static_cast<size_t>(k));
                const uint32_t b = a + kSides + 1;
                m.indices.insert(m.indices.end(), { a, b, a + 1, a + 1, b, b + 1 });
            }
        }
    }
    L().ropeMesh.upload(m, true);
}

int Renderer::ropeCount(int snake) const
{
    if (snake < 0 || snake >= lookCount_) return 0;
    int n = 0;
    for (const Rope& r : looks_[static_cast<size_t>(snake)].ropes) n += r.active ? 1 : 0;
    return n;
}

int Renderer::ropesTied(int snake) const
{
    if (snake < 0 || snake >= lookCount_) return 0;
    int n = 0;
    for (const Rope& r : looks_[static_cast<size_t>(snake)].ropes) n += r.active && r.attached ? 1 : 0;
    return n;
}

void Renderer::clearRopes()
{
    for (Look& l : looks_) {
        for (Rope& r : l.ropes) r.active = false;
        l.ropeCurrent = -1;
        l.ropeKey = -1;
    }
}

void Renderer::drawRopes(const DrawFn& drawFn, float headScale)
{
    auto draw = [&](const Mesh& mesh, const glm::mat4& model, int material, const glm::vec3& color) {
        drawFn(mesh, model, material, color, 0.0f, true);
    };
    auto stick = [&](const glm::vec3& a, const glm::vec3& b, float radius, const glm::vec3& color) {
        const glm::vec3 d = b - a;
        const float len = glm::length(d);
        if (len < 1e-4f) return;
        const glm::vec3 z = d / len;
        const glm::vec3 x = glm::normalize(glm::cross(std::fabs(z.z) < 0.9f ? glm::vec3(0, 0, 1) : glm::vec3(1, 0, 0), z));
        const glm::vec3 y = glm::cross(z, x);
        glm::mat4 m(1.0f);
        m[0] = glm::vec4(x * radius, 0.0f);
        m[1] = glm::vec4(y * radius, 0.0f);
        m[2] = glm::vec4(z * len, 0.0f);
        m[3] = glm::vec4(a, 1.0f);
        draw(rope_, m, shaders::kMatPlain, color);
    };
    const glm::mat4 I(1.0f);
    if (!L().ropeMesh.empty()) draw(L().ropeMesh, I, shaders::kMatPlain, kHemp);
    for (const Rope& r : L().ropes) {
        if (!r.active) continue;
        if (r.hook) {
            // The grapnel: a shank and three prongs, hooked over the rim
            // (pointing down the far side once it caught).
            const glm::vec3 at = r.tip;
            const glm::vec3 back = -r.wallOut;
            const float caught = r.throwT >= 1.0f ? 1.0f : 0.0f;
            const glm::vec3 shankDir = glm::normalize(glm::mix(glm::vec3(0, 0, 1), back + glm::vec3(0, 0, 0.3f), caught));
            const glm::vec3 crown = at + shankDir * 0.12f;
            stick(at, crown, 0.016f, kIron);
            const glm::vec3 side = glm::normalize(glm::cross(shankDir, std::fabs(shankDir.z) < 0.9f ? glm::vec3(0, 0, 1) : glm::vec3(1, 0, 0)));
            const glm::vec3 side2 = glm::cross(shankDir, side);
            for (int k = 0; k < 3; ++k) {
                const float a = 2.094f * static_cast<float>(k) + time_ * 6.0f * (1.0f - caught);
                const glm::vec3 out = side * std::cos(a) + side2 * std::sin(a);
                const glm::vec3 tipP = crown + out * 0.08f - shankDir * 0.05f;
                stick(crown, tipP, 0.011f, kIron);
            }
            draw(bead_, glm::scale(glm::translate(I, crown), glm::vec3(0.022f)), shaders::kMatPlain, kIron);
        } else {
            // The piton.
            draw(bead_, glm::scale(glm::translate(I, r.anchor), glm::vec3(0.06f)), shaders::kMatPlain, kIron);
        }
        // Tied to the snake: a loop around the neck.
        if (r.attached && headScale > 0.01f) {
            glm::vec3 T, up;
            const glm::vec3 neckLine = L().path.point(0.32f, &T, &up);
            const float R = L().style.radius * 0.95f + 0.03f;
            const glm::vec3 neck = neckLine + up * (R * 0.85f - SnakePath::kLift + L().style.headLift * 0.7f);
            const glm::vec3 a = glm::normalize(glm::cross(T, up));
            glm::mat4 loop(1.0f);
            loop[0] = glm::vec4(a * R, 0.0f);
            loop[1] = glm::vec4(up * R * 0.88f, 0.0f);
            loop[2] = glm::vec4(T * R, 0.0f);
            loop[3] = glm::vec4(neck, 1.0f);
            draw(ring_, loop, shaders::kMatPlain, kHemp);
        }
    }
}

} // namespace render
