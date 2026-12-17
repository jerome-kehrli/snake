// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#include "render/grass.h"

#include <algorithm>
#include <cmath>
#include <random>

#include "render/mesh.h"

namespace render {

namespace {

// The same noise as in the shaders (see kCommon), to know where the meadow
// turns into dirt.
float fract(float x) { return x - std::floor(x); }

float hash12(glm::vec2 p)
{
    glm::vec3 p3(fract(p.x * 0.1031f), fract(p.y * 0.1031f), fract(p.x * 0.1031f));
    const float d = glm::dot(p3, glm::vec3(p3.y, p3.z, p3.x) + 33.33f);
    p3 += d;
    return fract((p3.x + p3.y) * p3.z);
}

float noise(glm::vec2 p)
{
    const glm::vec2 i(std::floor(p.x), std::floor(p.y));
    const glm::vec2 f = p - i;
    const glm::vec2 u = f * f * (3.0f - 2.0f * f);
    const float a = hash12(i);
    const float b = hash12(i + glm::vec2(1.0f, 0.0f));
    const float c = hash12(i + glm::vec2(0.0f, 1.0f));
    const float d = hash12(i + glm::vec2(1.0f, 1.0f));
    return glm::mix(glm::mix(a, b, u.x), glm::mix(c, d, u.x), u.y);
}

float fbm(glm::vec2 p)
{
    float v = 0.0f;
    float a = 0.5f;
    for (int i = 0; i < 5; ++i) {
        v += a * noise(p);
        p = glm::vec2(1.6f * p.x - 1.2f * p.y, 1.2f * p.x + 1.6f * p.y);
        a *= 0.5f;
    }
    return v;
}

float smoothstep(float e0, float e1, float x)
{
    const float t = glm::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

struct Blade
{
    glm::vec4 a;  // x, y, facing, height
    glm::vec4 b;  // width, lean, seed, on the board
};

} // namespace

Grass::~Grass()
{
    if (vbo_) glDeleteBuffers(1, &vbo_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
}

void Grass::build(const snake::Board& board, float density, const std::vector<glm::vec3>& rocks)
{
    std::mt19937 rng(77u);
    auto rnd = [&rng](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); };
    std::vector<Blade> blades;

    const float hw = 0.5f * static_cast<float>(board.width());
    const float hh = 0.5f * static_cast<float>(board.height());

    // Short grass on the board, so that the snake and the cells stay visible.
    const int perCell = static_cast<int>(40.0f * density);
    for (int y = 0; y < board.height(); ++y)
        for (int x = 0; x < board.width(); ++x)
            for (int i = 0; i < perCell; ++i) {
                Blade bl;
                const float px = static_cast<float>(x) - hw + rnd(0.02f, 0.98f);
                const float py = static_cast<float>(y) - hh + rnd(0.02f, 0.98f);
                // (a little longer here and there on the board too)
                const float tuft = 0.8f + 0.5f * fbm(glm::vec2(px, py) * 0.9f + glm::vec2(3.0f));
                bl.a = glm::vec4(px, py, rnd(0.0f, 6.2832f), rnd(0.045f, 0.10f) * tuft);
                bl.b = glm::vec4(rnd(0.022f, 0.036f), rnd(0.05f, 0.35f), rnd(0.0f, 1.0f),
                                 1.0f + static_cast<float>(board.level(x, y)));   // on the board, at its level
                blades.push_back(bl);
            }

    // The meadow, beyond the walls.
    const float radius = std::max(hw, hh) + 30.0f;
    const float wall = 0.45f;
    const int meadow = static_cast<int>(3.14159f * radius * radius * 24.0f * density);
    for (int i = 0; i < meadow; ++i) {
        const float r = radius * std::sqrt(rnd(0.0f, 1.0f));
        const float ang = rnd(0.0f, 6.2832f);
        const glm::vec2 p(r * std::cos(ang), r * std::sin(ang));
        if (std::fabs(p.x) < hw + wall && std::fabs(p.y) < hh + wall) continue;
        // Fewer, dry blades on the dirt patches.
        const float dirt = smoothstep(0.35f, 0.75f, fbm(p * 0.3f + glm::vec2(3.0f)));
        if (rnd(0.0f, 1.0f) < dirt * 0.75f) continue;
        bool underRock = false;
        for (const glm::vec3& rock : rocks)
            if (glm::length(p - glm::vec2(rock)) < rock.z * 0.85f) {
                underRock = true;
                break;
            }
        if (underRock) continue;
        const float dist = std::max(std::fabs(p.x) - hw, std::fabs(p.y) - hh);
        // Far out, sparser (it is far from every camera).
        if (dist > 20.0f && rnd(0.0f, 1.0f) < 0.45f) continue;
        // Clumps: the grass grows in tufts, thinner and shorter between them,
        // and taller along the outside of the walls.
        const float clump = fbm(p * 0.7f + glm::vec2(11.0f, 4.0f));
        if (rnd(0.0f, 1.0f) > 0.35f + 1.1f * clump) continue;
        const float wallTuft = 1.0f + 0.6f * (1.0f - smoothstep(0.4f, 1.6f, dist));
        const float grow = (1.0f + 0.025f * dist) * (0.65f + 0.9f * clump) * wallTuft;
        Blade bl;
        bl.a = glm::vec4(p, rnd(0.0f, 6.2832f), rnd(0.14f, 0.38f) * grow * (1.0f - 0.4f * dirt));
        bl.b = glm::vec4(rnd(0.03f, 0.055f) * (1.0f + 0.05f * dist), rnd(0.1f, 0.45f), rnd(0.0f, 1.0f), 0.0f);
        blades.push_back(bl);
    }

    // Group the blades by tiles of ground (the order inside a tile is kept),
    // with the box each tile can reach (blades bend, in the wind too).
    constexpr float kTile = 4.0f;
    auto tileOf = [](const Blade& b) {
        const int tx = static_cast<int>(std::floor(b.a.x / kTile)) + 64;
        const int ty = static_cast<int>(std::floor(b.a.y / kTile)) + 64;
        return ty * 128 + tx;
    };
    std::stable_sort(blades.begin(), blades.end(), [&](const Blade& x, const Blade& y) { return tileOf(x) < tileOf(y); });
    tiles_.clear();
    for (size_t i = 0; i < blades.size(); ++i) {
        const Blade& b = blades[i];
        const float z = b.b.w > 0.5f ? b.b.w - 1.0f : 0.0f;
        const glm::vec3 p(b.a.x, b.a.y, z);
        const float reach = b.a.w * 1.6f + 0.1f;
        if (tiles_.empty() || tileOf(blades[static_cast<size_t>(tiles_.back().first)]) != tileOf(b)) {
            Tile t;
            t.first = static_cast<int>(i);
            t.lo = p - glm::vec3(reach, reach, 0.1f);
            t.hi = p + glm::vec3(reach, reach, reach);
            tiles_.push_back(t);
        }
        Tile& t = tiles_.back();
        ++t.count;
        t.lo = glm::min(t.lo, p - glm::vec3(reach, reach, 0.1f));
        t.hi = glm::max(t.hi, p + glm::vec3(reach, reach, reach));
    }

    count_ = static_cast<int>(blades.size());
    if (!vao_) glGenVertexArrays(1, &vao_);
    if (!vbo_) glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(blades.size() * sizeof(Blade)), blades.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(kAttribBlade);
    glVertexAttribPointer(kAttribBlade, 4, GL_FLOAT, GL_FALSE, sizeof(Blade), reinterpret_cast<const void*>(0));
    glVertexAttribDivisor(kAttribBlade, 1);
    glEnableVertexAttribArray(kAttribBlade2);
    glVertexAttribPointer(kAttribBlade2, 4, GL_FLOAT, GL_FALSE, sizeof(Blade), reinterpret_cast<const void*>(sizeof(glm::vec4)));
    glVertexAttribDivisor(kAttribBlade2, 1);
    glBindVertexArray(0);
}

void Grass::bindFrom(int first) const
{
    const size_t base = static_cast<size_t>(first) * sizeof(Blade);
    glVertexAttribPointer(kAttribBlade, 4, GL_FLOAT, GL_FALSE, sizeof(Blade), reinterpret_cast<const void*>(base));
    glVertexAttribPointer(kAttribBlade2, 4, GL_FLOAT, GL_FALSE, sizeof(Blade), reinterpret_cast<const void*>(base + sizeof(glm::vec4)));
}

void Grass::draw(const glm::mat4& viewProj) const
{
    if (count_ == 0) return;
    // A tile is skipped only when its whole box is beyond one side of the view.
    auto visible = [&](const Tile& t) {
        int outside[6] = { 0, 0, 0, 0, 0, 0 };
        for (int c = 0; c < 8; ++c) {
            const glm::vec4 p = viewProj * glm::vec4((c & 1) ? t.hi.x : t.lo.x, (c & 2) ? t.hi.y : t.lo.y, (c & 4) ? t.hi.z : t.lo.z, 1.0f);
            if (p.x < -p.w) ++outside[0];
            if (p.x > p.w) ++outside[1];
            if (p.y < -p.w) ++outside[2];
            if (p.y > p.w) ++outside[3];
            if (p.z < -p.w) ++outside[4];
            if (p.z > p.w) ++outside[5];
        }
        for (int k : outside)
            if (k == 8) return false;
        return true;
    };
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    // Consecutive visible tiles are drawn at once.
    size_t i = 0;
    while (i < tiles_.size()) {
        if (!visible(tiles_[i])) {
            ++i;
            continue;
        }
        const int first = tiles_[i].first;
        int count = 0;
        while (i < tiles_.size() && visible(tiles_[i])) count += tiles_[i++].count;
        bindFrom(first);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 7, count);
    }
    bindFrom(0);
    glBindVertexArray(0);
}

Trail::~Trail()
{
    if (texture_) glDeleteTextures(1, &texture_);
}

void Trail::init(const snake::GameConfig& config)
{
    config_ = config;
    width_ = config.width * kTexelsPerCell;
    height_ = config.height * kTexelsPerCell;
    values_.assign(static_cast<size_t>(width_ * height_), 0.0f);
    bytes_.assign(values_.size(), 0);
    if (!texture_) glGenTextures(1, &texture_);
    glBindTexture(GL_TEXTURE_2D, texture_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, width_, height_, 0, GL_RED, GL_UNSIGNED_BYTE, bytes_.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

void Trail::clear()
{
    std::fill(values_.begin(), values_.end(), 0.0f);
}

void Trail::update(float dt, const SnakePath& path, const BodyStyle& style)
{
    if (!texture_) return;
    // The grass stands up again in a few seconds.
    const float keep = std::exp(-dt / 6.0f);
    for (float& v : values_) v *= keep;

    const float hw = 0.5f * static_cast<float>(config_.width);
    const float hh = 0.5f * static_cast<float>(config_.height);
    const float k = static_cast<float>(kTexelsPerCell);
    const float len = path.length();
    for (float s = 0.0f; s <= len; s += 0.12f) {
        glm::vec3 up;
        const glm::vec3 p3 = path.point(s, nullptr, &up);
        if (up.z < 0.9f) continue;   // on a wall: no grass there
        glm::vec2 p(p3);
        if (config_.wrap) {
            p.x = std::fmod(p.x + hw, 2.0f * hw);
            if (p.x < 0.0f) p.x += 2.0f * hw;
            p.x -= hw;
            p.y = std::fmod(p.y + hh, 2.0f * hh);
            if (p.y < 0.0f) p.y += 2.0f * hh;
            p.y -= hh;
        }
        const float r = (bodyRadius(path, style, s) + 0.07f) * k;
        if (r < 0.5f) continue;
        const float cx = (p.x + hw) * k;
        const float cy = (p.y + hh) * k;
        const int x0 = std::max(0, static_cast<int>(cx - r));
        const int x1 = std::min(width_ - 1, static_cast<int>(cx + r));
        const int y0 = std::max(0, static_cast<int>(cy - r));
        const int y1 = std::min(height_ - 1, static_cast<int>(cy + r));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const float dx = static_cast<float>(x) + 0.5f - cx;
                const float dy = static_cast<float>(y) + 0.5f - cy;
                const float d2 = dx * dx + dy * dy;
                if (d2 >= r * r * 1.0001f) continue;   // (outside: no square root)
                const float d = std::sqrt(d2) / r;
                if (d >= 1.0f) continue;
                float& v = values_[static_cast<size_t>(y * width_ + x)];
                v = std::max(v, 1.0f - smoothstep(0.6f, 1.0f, d));
            }
    }

    for (size_t i = 0; i < values_.size(); ++i)
        bytes_[i] = static_cast<unsigned char>(glm::clamp(values_[i], 0.0f, 1.0f) * 255.0f + 0.5f);
    glBindTexture(GL_TEXTURE_2D, texture_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width_, height_, GL_RED, GL_UNSIGNED_BYTE, bytes_.data());
}

void Trail::bind(int unit) const
{
    glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + unit));
    glBindTexture(GL_TEXTURE_2D, texture_);
}

} // namespace render
