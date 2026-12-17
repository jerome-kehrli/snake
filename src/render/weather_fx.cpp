// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#include "render/weather_fx.h"

#include <algorithm>
#include <cmath>

#include "render/mesh.h"
#include "render/shader.h"
#include "render/snake_path.h"
#include "render/terrain.h"

namespace render {

namespace {

constexpr int kFloats = 9;   // position, colour, uv: the particles' layout
constexpr size_t kMaxPellets = 2600;
constexpr size_t kMaxMotes = 2600;
constexpr size_t kMaxSpray = 500;
constexpr float kGravity = 9.8f;

float smooth(float e0, float e1, float x)
{
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

} // namespace

WeatherFx::~WeatherFx()
{
    if (vbo_) glDeleteBuffers(1, &vbo_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
}

void WeatherFx::init()
{
    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    const GLsizei stride = kFloats * sizeof(float);
    glEnableVertexAttribArray(kAttribPosition);
    glVertexAttribPointer(kAttribPosition, 3, GL_FLOAT, GL_FALSE, stride, nullptr);
    glEnableVertexAttribArray(kAttribColor);
    glVertexAttribPointer(kAttribColor, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(3 * sizeof(float)));
    glEnableVertexAttribArray(kAttribUV);
    glVertexAttribPointer(kAttribUV, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(7 * sizeof(float)));
    glBindVertexArray(0);
}

void WeatherFx::setBoard(const snake::Board& board, float wallThickness, float wallHeight)
{
    width_ = board.width();
    height_ = board.height();
    terraced_ = board.terraced();
    wallThickness_ = wallThickness;
    wallHeight_ = board.wrap() ? 0.07f : wallHeight;
    radius_ = 0.5f * static_cast<float>(std::max(width_, height_));
    levels_.assign(static_cast<size_t>(width_ * height_), 0);
    for (int y = 0; y < height_; ++y)
        for (int x = 0; x < width_; ++x) levels_[static_cast<size_t>(y * width_ + x)] = board.level(x, y);
    falls_.clear();
    streams_.clear();
    wallTops_.clear();
    pellets_.clear();
    motes_.clear();
    spray_.clear();

    const float hw = 0.5f * static_cast<float>(width_);
    const float hh = 0.5f * static_cast<float>(height_);
    std::mt19937 g(911u + board.revision() * 7919u + static_cast<unsigned>(width_));
    auto u = [&g](float a, float b) { return std::uniform_real_distribution<float>(a, b)(g); };

    // The low wall around the board: its top, every half cell.
    {
        auto top = [&](int x, int y) { return (terraced_ ? static_cast<float>(rimBase(board, x, y)) : 0.0f) + wallHeight_; };
        const float off = 0.5f * wallThickness_;
        for (int x = 0; x < width_; ++x)
            for (float f : { 0.25f, 0.75f }) {
                const float px = static_cast<float>(x) + f - hw;
                wallTops_.push_back(glm::vec4(px, -hh - off, top(x, 0), -0.5f * 3.14159265f));
                wallTops_.push_back(glm::vec4(px, hh + off, top(x, height_ - 1), 0.5f * 3.14159265f));
            }
        for (int y = 0; y < height_; ++y)
            for (float f : { 0.25f, 0.75f }) {
                const float py = static_cast<float>(y) + f - hh;
                wallTops_.push_back(glm::vec4(-hw - off, py, top(0, y), 3.14159265f));
                wallTops_.push_back(glm::vec4(hw + off, py, top(width_ - 1, y), 0.0f));
            }
    }
    if (!terraced_) return;

    // The edges of the levels: a higher cell next to a lower one.
    struct Edge { glm::vec3 lip; glm::vec2 out; float drop; };
    std::vector<Edge> edges;
    const int dx[4] = { 1, -1, 0, 0 };
    const int dy[4] = { 0, 0, 1, -1 };
    auto ladderNear = [&](int lx, int ly, int ox, int oy) {
        // A ladder stands on the lower cell, against that wall (or next to it).
        for (const snake::Board::Ladder& l : board.ladders()) {
            const glm::vec3 in = dirVec3(l.toward);
            if (static_cast<int>(std::lround(in.x)) != -ox || static_cast<int>(std::lround(in.y)) != -oy) continue;
            if (std::abs(l.x - lx) + std::abs(l.y - ly) <= 1) return true;
        }
        return false;
    };
    for (int y = 0; y < height_; ++y)
        for (int x = 0; x < width_; ++x) {
            const int lv = board.level(x, y);
            for (int k = 0; k < 4; ++k) {
                const int nx = x + dx[k];
                const int ny = y + dy[k];
                if (nx < 0 || ny < 0 || nx >= width_ || ny >= height_) continue;
                const int below = board.level(nx, ny);
                if (below >= lv) continue;
                const glm::vec2 c(static_cast<float>(x) + 0.5f - hw, static_cast<float>(y) + 0.5f - hh);
                const glm::vec2 out(static_cast<float>(dx[k]), static_cast<float>(dy[k]));
                Edge e{ glm::vec3(c + out * 0.5f, static_cast<float>(lv)), out, static_cast<float>(lv - below) };
                // Spindrift blows off the plateau edges too.
                const float ang = std::atan2(out.y, out.x);
                const glm::vec2 along(-out.y, out.x);
                wallTops_.push_back(glm::vec4(glm::vec2(e.lip) + along * 0.25f, e.lip.z, ang));
                wallTops_.push_back(glm::vec4(glm::vec2(e.lip) - along * 0.25f, e.lip.z, ang));
                if (!ladderNear(nx, ny, dx[k], dy[k])) edges.push_back(e);
            }
        }

    // A few waterfalls, at random places along the edges, apart from each other.
    if (!edges.empty()) {
        const int want = 3 + static_cast<int>(g() % 4u);
        for (int attempt = 0; attempt < 200 && static_cast<int>(falls_.size()) < want; ++attempt) {
            const Edge& e = edges[g() % edges.size()];
            const glm::vec2 along(-e.out.y, e.out.x);
            const glm::vec3 lip = e.lip + glm::vec3(along * u(-0.32f, 0.32f), 0.0f);
            bool apart = true;
            for (const Fall& f : falls_)
                if (glm::length(glm::vec2(f.top) - glm::vec2(lip)) < 3.0f) apart = false;
            if (!apart) continue;
            Fall f;
            f.top = lip;
            f.out = e.out;
            f.drop = e.drop;
            f.width = u(0.10f, 0.28f);
            f.threshold = u(0.05f, 0.65f);
            f.dryTime = u(12.0f, 40.0f);
            f.phase = u(0.0f, 100.0f);
            falls_.push_back(f);
        }
    }
    // Water down the rails of every ladder.
    for (const snake::Board::Ladder& l : board.ladders()) {
        const glm::vec3 in = dirVec3(l.toward);
        const glm::vec2 inw(in.x, in.y);
        const glm::vec2 across(-inw.y, inw.x);
        const glm::vec2 c(static_cast<float>(l.x) + 0.5f - hw, static_cast<float>(l.y) + 0.5f - hh);
        const glm::vec2 foot = c + inw * 0.5f;
        // Down the rock behind the rungs (splashing on each one), and down
        // one rail or both.
        {
            Stream s;
            s.bottom = glm::vec3(foot + across * u(-0.14f, 0.14f) - inw * 0.03f, static_cast<float>(l.bottom));
            s.top = static_cast<float>(l.top);
            s.in = inw;
            s.width = u(0.12f, 0.24f);
            s.phase = u(0.0f, 1.0f);
            streams_.push_back(s);
        }
        for (float side : { -0.33f, 0.33f }) {
            if (u(0.0f, 1.0f) < 0.4f) continue;   // (not every rail)
            Stream s;
            s.bottom = glm::vec3(foot + across * side - inw * 0.10f, static_cast<float>(l.bottom));
            s.top = static_cast<float>(l.top) + 0.2f;
            s.in = inw;
            s.width = 0.05f;
            s.rail = true;
            s.phase = u(0.0f, 1.0f);
            streams_.push_back(s);
        }
    }
}

float WeatherFx::flow() const
{
    float f = 0.0f;
    for (const Fall& x : falls_) f = std::max(f, x.flow);
    for (const Stream& s : streams_) f = std::max(f, s.flow);
    return f;
}

float WeatherFx::surfaceZ(const glm::vec2& p) const
{
    const float hw = 0.5f * static_cast<float>(width_);
    const float hh = 0.5f * static_cast<float>(height_);
    if (width_ <= 0) return 0.0f;
    const float out = std::max(std::fabs(p.x) - hw, std::fabs(p.y) - hh);
    if (out <= 0.0f) {
        const int x = std::clamp(static_cast<int>(std::floor(p.x + hw)), 0, width_ - 1);
        const int y = std::clamp(static_cast<int>(std::floor(p.y + hh)), 0, height_ - 1);
        return static_cast<float>(levels_[static_cast<size_t>(y * width_ + x)]);
    }
    if (out < wallThickness_) {
        // On the low wall: the highest level next to it, and the wall.
        const int x = std::clamp(static_cast<int>(std::floor(p.x + hw)), 0, width_ - 1);
        const int y = std::clamp(static_cast<int>(std::floor(p.y + hh)), 0, height_ - 1);
        int l = levels_[static_cast<size_t>(y * width_ + x)];
        if (terraced_)
            for (int k = -1; k <= 1; ++k) {
                const int ax = std::clamp(x + k, 0, width_ - 1);
                const int ay = std::clamp(y + k, 0, height_ - 1);
                l = std::max({ l, levels_[static_cast<size_t>(y * width_ + ax)], levels_[static_cast<size_t>(ay * width_ + x)] });
            }
        return static_cast<float>(l) + wallHeight_;
    }
    return 0.0f;
}

void WeatherFx::update(float dt, const Conditions& c)
{
    time_ += dt;
    updateWater(dt, c);
    updateHail(dt, c);
    updateSpindrift(dt, c);
    // A new night, a new morning: frost or not, fog or not.
    if (lastHour_ < 0.0f) {
        decideNight(c);
        decideMorning(c);
    } else {
        if (lastHour_ < 12.0f && c.hour >= 12.0f) decideNight(c);
        if (lastHour_ < 18.0f && c.hour >= 18.0f) decideMorning(c);
    }
    lastHour_ = c.hour;
    updateFrost(dt, c);
    updateFog(dt, c);
}

void WeatherFx::updateWater(float dt, const Conditions& c)
{
    for (Fall& f : falls_) {
        // They start one after the other as the rain gets heavier, and dry
        // up slowly after it, each at its own pace.
        const float want = smooth(f.threshold, f.threshold + 0.2f, c.heavy);
        if (want > f.flow) f.flow = std::min(want, f.flow + dt / 5.0f);
        else f.flow = std::max(want, f.flow - dt / f.dryTime);
    }
    for (Stream& s : streams_) {
        const float th = 0.05f + 0.35f * s.phase;
        const float want = smooth(th, th + 0.2f, c.heavy);
        if (want > s.flow) s.flow = std::min(want, s.flow + dt / 4.0f);
        else s.flow = std::max(want, s.flow - dt / (15.0f + 20.0f * s.phase));
    }
    // Spray at the foot of the waterfalls.
    for (const Fall& f : falls_) {
        if (f.flow < 0.03f) continue;
        const float t = std::sqrt(2.0f * f.drop / kGravity);
        const glm::vec2 foot = glm::vec2(f.top) + f.out * (0.03f + (0.10f + 0.12f * f.flow) * t);
        float n = f.flow * 45.0f * dt;
        while (n > 0.0f && spray_.size() < kMaxSpray) {
            if (n < 1.0f && rnd(0.0f, 1.0f) > n) break;
            n -= 1.0f;
            const glm::vec2 along(-f.out.y, f.out.x);
            Mote m;
            m.pos = glm::vec3(foot + along * rnd(-0.5f, 0.5f) * f.width, f.top.z - f.drop + 0.02f);
            const float a = rnd(0.0f, 6.2831f);
            m.vel = glm::vec3(f.out * rnd(0.2f, 0.9f) + glm::vec2(std::cos(a), std::sin(a)) * rnd(0.1f, 0.5f), rnd(0.6f, 1.6f));
            m.life = m.maxLife = rnd(0.25f, 0.5f);
            m.size = rnd(0.018f, 0.032f);
            spray_.push_back(m);
        }
    }
    for (const Stream& s : streams_) {
        if (s.flow < 0.05f || spray_.size() >= kMaxSpray) continue;
        // Splashes at the foot, and on the rungs the water runs over.
        float n = s.flow * (s.rail ? 10.0f : 40.0f) * dt;
        while (n > 0.0f && spray_.size() < kMaxSpray) {
            if (n < 1.0f && rnd(0.0f, 1.0f) > n) break;
            n -= 1.0f;
            Mote m;
            const int rungs = std::max(1, static_cast<int>((s.top - s.bottom.z) / 0.27f));
            const int k = s.rail ? -1 : static_cast<int>(rng_() % static_cast<unsigned>(rungs + 2)) - 1;
            const float z = k < 0 ? s.bottom.z + 0.02f : s.bottom.z + 0.24f + 0.27f * static_cast<float>(k);
            m.pos = glm::vec3(glm::vec2(s.bottom) - s.in * (k < 0 ? 0.03f : 0.09f) + glm::vec2(-s.in.y, s.in.x) * rnd(-0.5f, 0.5f) * s.width, z);
            const float a = rnd(0.0f, 6.2831f);
            m.vel = glm::vec3(glm::vec2(std::cos(a), std::sin(a)) * rnd(0.1f, 0.4f) - s.in * rnd(0.1f, 0.5f), rnd(0.3f, 1.0f));
            m.life = m.maxLife = rnd(0.2f, 0.4f);
            m.size = rnd(0.015f, 0.028f);
            spray_.push_back(m);
        }
    }
    for (Mote& m : spray_) {
        m.vel.z -= 7.0f * dt;
        m.pos += m.vel * dt;
        m.life -= dt;
    }
    spray_.erase(std::remove_if(spray_.begin(), spray_.end(), [](const Mote& m) { return m.life <= 0.0f; }), spray_.end());
}

void WeatherFx::updateHail(float dt, const Conditions& c)
{
    // New pellets, high above, upwind so that the wind brings them over.
    if (c.hail > 0.01f) {
        hailSpawn_ += c.hail * 900.0f * dt;
        const glm::vec2 drift = c.windDir * c.wind * 3.0f;
        while (hailSpawn_ >= 1.0f) {
            hailSpawn_ -= 1.0f;
            if (pellets_.size() >= kMaxPellets) continue;
            Pellet p;
            const float r = (radius_ + 5.0f) * std::sqrt(rnd(0.0f, 1.0f));
            const float a = rnd(0.0f, 6.2831f);
            const float z = rnd(8.0f, 12.0f);
            p.vel = glm::vec3(drift, -rnd(14.0f, 17.0f));
            p.pos = glm::vec3(r * std::cos(a), r * std::sin(a), z) - glm::vec3(drift * (z / 15.0f), 0.0f);
            p.size = rnd(0.05f, 0.10f);
            p.life = 0.0f;
            pellets_.push_back(p);
        }
    } else {
        hailSpawn_ = 0.0f;
    }

    float obstacleTop = -1e9f;
    for (const Obstacle& o : obstacles_) obstacleTop = std::max(obstacleTop, o.centre.z + o.radius);
    for (Pellet& p : pellets_) {
        if (p.lying) {
            // Melting: faster in the rain, and when the hail is over.
            p.life -= dt * (1.0f + 0.5f * c.rain);
            continue;
        }
        const glm::vec3 prev = p.pos;
        p.vel.z -= kGravity * dt;
        p.pos += p.vel * dt;
        // On the snake: it bounces off the body.
        if (p.pos.z < obstacleTop) {
            for (const Obstacle& o : obstacles_) {
                const glm::vec3 d = p.pos - o.centre;
                const float d2 = glm::dot(d, d);
                if (d2 >= o.radius * o.radius || d2 < 1e-8f) continue;
                const glm::vec3 n = d / std::sqrt(d2);
                p.pos = o.centre + n * o.radius;
                const float vn = glm::dot(p.vel, n);
                if (vn < 0.0f) p.vel = (p.vel - 2.0f * vn * n) * rnd(0.3f, 0.45f) + n * 0.4f;
                ++p.bounces;
                break;
            }
        }
        const float ground = surfaceZ(glm::vec2(p.pos));
        if (p.pos.z > ground) continue;
        if (prev.z < ground - 0.05f) {
            // Against the side of a wall: it bounces back from it.
            p.pos = glm::vec3(glm::vec2(prev), p.pos.z);
            p.vel = glm::vec3(-glm::vec2(p.vel) * rnd(0.3f, 0.5f) + glm::vec2(rnd(-0.3f, 0.3f), rnd(-0.3f, 0.3f)), p.vel.z);
            if (p.pos.z <= surfaceZ(glm::vec2(p.pos))) p.pos.z = surfaceZ(glm::vec2(p.pos)) + 0.001f;
            continue;
        }
        p.pos.z = ground + 0.001f;
        if (-p.vel.z > 1.6f && p.bounces < 3) {
            // A bounce: lower every time, a little to the side.
            const float a = rnd(0.0f, 6.2831f);
            const float up = -p.vel.z * rnd(0.22f, 0.40f);
            p.vel = glm::vec3(glm::vec2(p.vel) * 0.35f + glm::vec2(std::cos(a), std::sin(a)) * up * rnd(0.15f, 0.5f), up);
            ++p.bounces;
        } else {
            p.lying = true;
            p.vel = glm::vec3(0.0f);
            p.life = rnd(1.5f, 4.5f);
        }
    }
    const float far = radius_ + 14.0f;
    pellets_.erase(std::remove_if(pellets_.begin(), pellets_.end(),
                                  [far](const Pellet& p) {
                                      return (p.lying && p.life <= 0.0f) || p.pos.z < -1.0f
                                             || std::fabs(p.pos.x) > far || std::fabs(p.pos.y) > far;
                                  }),
                   pellets_.end());
}

void WeatherFx::updateSpindrift(float dt, const Conditions& c)
{
    // Winter, snow on the walls, and the gusts blow it off their tops.
    const float winter = smooth(0.3f, 0.7f, c.season.w);
    spindrift_ = winter * smooth(0.2f, 0.55f, c.snowCover) * smooth(0.38f, 0.7f, c.wind) * (1.0f - c.rain);
    // The gusts blow the snow off a few stretches of the wall tops at a
    // time: dense plumes here, then there.
    for (Plume& p : plumes_) p.left -= dt;
    plumes_.erase(std::remove_if(plumes_.begin(), plumes_.end(), [](const Plume& p) { return p.left <= 0.0f; }), plumes_.end());
    if (spindrift_ > 0.01f && !wallTops_.empty()) {
        const size_t want = static_cast<size_t>(3.0f + 9.0f * spindrift_);
        while (plumes_.size() < want)
            plumes_.push_back(Plume{ static_cast<int>(rng_() % wallTops_.size()), rnd(0.8f, 2.8f), rnd(0.5f, 1.0f) });
        for (const Plume& p : plumes_) {
            const glm::vec4& w = wallTops_[static_cast<size_t>(p.source)];
            const glm::vec2 along(-std::sin(w.w), std::cos(w.w));
            float n = p.strength * spindrift_ * 160.0f * dt;
            while (n > 0.0f && motes_.size() < kMaxMotes) {
                if (n < 1.0f && rnd(0.0f, 1.0f) > n) break;
                n -= 1.0f;
                Mote m;
                m.pos = glm::vec3(glm::vec2(w) + along * rnd(-0.3f, 0.3f), w.z + rnd(0.0f, 0.05f));
                m.vel = glm::vec3(c.windDir * (1.2f + 3.0f * c.wind) * rnd(0.4f, 1.1f), rnd(0.3f, 1.1f));
                m.life = m.maxLife = rnd(1.0f, 2.2f);
                m.size = rnd(0.06f, 0.11f);
                motes_.push_back(m);
            }
        }
    } else {
        plumes_.clear();
    }
    const glm::vec2 carry = c.windDir * (1.5f + 3.0f * c.wind);
    for (Mote& m : motes_) {
        const glm::vec2 v(m.vel);
        const glm::vec2 swirl(std::sin(time_ * 3.1f + m.pos.y * 2.3f), std::cos(time_ * 2.7f + m.pos.x * 2.1f));
        const glm::vec2 nv = v + (carry - v) * std::min(1.0f, dt * 1.5f) + swirl * 0.8f * dt;
        m.vel = glm::vec3(nv, m.vel.z - 0.45f * dt);
        m.pos += m.vel * dt;
        m.size += dt * 0.28f;
        m.life -= dt;
    }
    motes_.erase(std::remove_if(motes_.begin(), motes_.end(), [](const Mote& m) { return m.life <= 0.0f || m.pos.z < -0.2f; }),
                 motes_.end());
}

void WeatherFx::decideNight(const Conditions& c)
{
    // Winter nights freeze; in spring and autumn some do.
    const float roll = rnd(0.0f, 1.0f);
    const float chance = c.season.w + 0.5f * (c.season.x + c.season.z);
    frostyNight_ = frostForced_ || roll < chance;
}

void WeatherFx::decideMorning(const Conditions& c)
{
    // Foggy mornings: often in autumn, sometimes in spring and winter, rarely in summer.
    const float roll = rnd(0.0f, 1.0f);
    const float chance = 0.4f * c.season.x + 0.15f * c.season.y + 0.65f * c.season.z + 0.3f * c.season.w;
    fogMorning_ = fogForced_ || roll < chance;
}

void WeatherFx::updateFrost(float dt, const Conditions& c)
{
    const bool freezing = frostyNight_ && c.daylight < 0.3f && c.clouds < 0.6f && c.rain < 0.05f;
    if (freezing) {
        // It spreads over a few minutes.
        frost_ = std::min(1.0f, frost_ + dt / 150.0f * (1.0f - 0.6f * c.clouds));
    } else if (c.sunElevation > 0.03f) {
        // After sunrise, it melts (faster when the sun is high and the sky clear).
        const float melt = (0.5f + 5.0f * c.sunElevation) * (1.0f - 0.6f * c.clouds) / 60.0f;
        frost_ = std::max(0.0f, frost_ - dt * melt);
    }
    frost_ = std::max(0.0f, frost_ - dt * c.rain / 8.0f);
}

void WeatherFx::updateFog(float dt, const Conditions& c)
{
    // From dawn to the middle of the morning.
    const float h = c.hour - c.sunrise;
    const float window = smooth(-1.5f, -0.5f, h) * (1.0f - smooth(2.0f, 4.0f, h));
    float want = fogMorning_ ? window * (1.0f - smooth(0.2f, 0.5f, c.rain)) * (1.0f - smooth(0.45f, 0.75f, c.wind)) : 0.0f;
    if (fogForced_) want = 1.0f;
    fog_ += (want - fog_) * std::min(1.0f, dt / 10.0f);
    if (fog_ < 1e-3f && want <= 0.0f) {
        fog_ = 0.0f;
        fogTravel_ = 0.0f;
    }
    // The banks roll in from the forest, with the wind, and drift on.
    const glm::vec2 d = glm::length(c.windDir) > 1e-3f ? glm::normalize(c.windDir) : glm::vec2(1.0f, 0.0f);
    fogDir_ = glm::normalize(fogDir_ + (d - fogDir_) * std::min(1.0f, dt * 0.05f) + glm::vec2(1e-5f));
    if (fog_ > 0.0f) {
        const float speed = 0.35f + 0.9f * c.wind;
        fogTravel_ += speed * dt;
        fogDrift_ += fogDir_ * speed * dt;
    }
    // They lift and thin out as the sun climbs.
    fogLift_ = smooth(0.5f, 4.0f, h);
}

std::vector<unsigned char> WeatherFx::fogBankPattern(int size)
{
    // Value noise on lattices that wrap around the tile, three octaves.
    auto hash = [](int x, int y, int seed) {
        uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u + static_cast<uint32_t>(seed) * 2246822519u;
        h = (h ^ (h >> 13)) * 1274126177u;
        return static_cast<float>((h ^ (h >> 16)) & 0xffffu) / 65535.0f;
    };
    auto octave = [&](float u, float v, int period, int seed) {
        const float x = u * static_cast<float>(period);
        const float y = v * static_cast<float>(period);
        const int x0 = static_cast<int>(std::floor(x));
        const int y0 = static_cast<int>(std::floor(y));
        const float fx = x - static_cast<float>(x0);
        const float fy = y - static_cast<float>(y0);
        const float sx = fx * fx * (3.0f - 2.0f * fx);
        const float sy = fy * fy * (3.0f - 2.0f * fy);
        auto at = [&](int i, int j) { return hash(((i % period) + period) % period, ((j % period) + period) % period, seed); };
        const float a = at(x0, y0) + (at(x0 + 1, y0) - at(x0, y0)) * sx;
        const float b = at(x0, y0 + 1) + (at(x0 + 1, y0 + 1) - at(x0, y0 + 1)) * sx;
        return a + (b - a) * sy;
    };
    std::vector<unsigned char> out(static_cast<size_t>(size * size));
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(size);
            const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(size);
            const float n = 0.6f * octave(u, v, 7, 1) + 0.3f * octave(u, v, 17, 2) + 0.1f * octave(u, v, 45, 3);
            out[static_cast<size_t>(y * size + x)] = static_cast<unsigned char>(std::clamp(n, 0.0f, 1.0f) * 255.0f + 0.5f);
        }
    return out;
}

std::vector<unsigned char> WeatherFx::frostPattern(int size)
{
    auto hash = [](int x, int y, int k) {
        uint32_t h = static_cast<uint32_t>(x) * 73856093u ^ static_cast<uint32_t>(y) * 19349663u ^ static_cast<uint32_t>(k) * 83492791u;
        h ^= h >> 15;
        h *= 2246822519u;
        h ^= h >> 13;
        h *= 3266489917u;
        h ^= h >> 16;
        return static_cast<float>(h & 0xffffu) / 65535.0f;
    };
    auto sstep = [](float e0, float e1, float x) { return smooth(e0, e1, x); };
    const int period = 4;
    const float w = 0.012f;
    std::vector<unsigned char> out(static_cast<size_t>(size * size * 4), 0);
    for (int py = 0; py < size; ++py)
        for (int px = 0; px < size; ++px) {
            const glm::vec2 q((static_cast<float>(px) + 0.5f) / static_cast<float>(size) * period,
                              (static_cast<float>(py) + 0.5f) / static_cast<float>(size) * period);
            const glm::vec2 id = glm::floor(q);
            const glm::vec2 f = q - id;
            float best = 0.0f;
            float when = 1.0f;
            for (int j = -1; j <= 1; ++j)
                for (int i = -1; i <= 1; ++i) {
                    const int cx = ((static_cast<int>(id.x) + i) % period + period) % period;
                    const int cy = ((static_cast<int>(id.y) + j) % period + period) % period;
                    const float h = hash(cx, cy, 0);
                    const float reachMax = 0.45f + 0.45f * hash(cx, cy, 1);
                    const glm::vec2 c = glm::vec2(static_cast<float>(i), static_cast<float>(j)) + 0.2f
                                      + 0.6f * glm::vec2(hash(cx, cy, 2), hash(cx, cy, 3));
                    const glm::vec2 d = f - c;
                    const float r = glm::length(d);
                    if (r > reachMax) continue;
                    const float a = std::atan2(d.y, d.x) + h * 6.2831f;
                    const float sector = std::floor((a + 0.5236f) / 1.0472f);
                    const float aa = a - sector * 1.0472f;
                    // Some branches are missing, the others of their own length, bending.
                    const int sec = ((static_cast<int>(sector) % 6) + 6) % 6;
                    const float hb = hash(cx, cy, 10 + sec);
                    if (hb < 0.3f) continue;
                    const float reach = reachMax * (0.35f + 0.65f * hb);
                    if (r > reach) continue;
                    glm::vec2 l = glm::vec2(std::cos(aa), std::sin(aa)) * r;
                    l.y -= (hb - 0.65f) * 1.6f * l.x * l.x;
                    const float tip = 1.0f - sstep(reach * 0.7f, reach, l.x);
                    const float stem = (1.0f - sstep(w * 0.5f, w * 1.3f, std::fabs(l.y))) * tip;
                    const float slant = l.x - std::fabs(l.y) * 0.8f;
                    const float barbLen = (reach - l.x) * 0.5f;
                    const float onBarb = 1.0f - sstep(barbLen * 0.6f, barbLen, std::fabs(l.y));
                    const float fb = slant / 0.09f - std::floor(slant / 0.09f);
                    const float barb = (1.0f - sstep(w * 0.4f, w * 1.1f, std::fabs(fb - 0.5f) * 0.09f)) * onBarb;
                    const float t2 = (l.x + std::fabs(l.y) * 0.6f) / 0.03f;
                    const float ff = t2 - std::floor(t2);
                    const float fine = (1.0f - sstep(w * 0.3f, w * 0.9f, std::fabs(ff - 0.5f) * 0.03f)) * onBarb
                                     * sstep(0.006f, 0.03f, std::fabs(l.y)) * 0.5f;
                    float v = std::max(stem, std::max(barb * 0.85f, fine));
                    v = std::max(v, (1.0f - sstep(0.0f, reach * 0.25f, r)) * 0.4f);
                    if (v <= 0.01f) continue;
                    // How grown the frost is when this branch reaches r: the
                    // seeds start one after the other (h), and spread.
                    const float g = std::clamp((std::min(1.0f, r / (0.85f * reach)) + 0.7f * h) / 1.7f, 0.0f, 1.0f);
                    if (v > best + 0.05f || (v > best - 0.05f && g < when)) {
                        best = std::max(best, v);
                        when = g;
                    }
                }
            unsigned char* o = &out[static_cast<size_t>((py * size + px) * 4)];
            o[0] = static_cast<unsigned char>(when * 255.0f + 0.5f);
            o[1] = static_cast<unsigned char>(std::clamp(best, 0.0f, 1.0f) * 255.0f + 0.5f);
            o[2] = 0;
            o[3] = 255;
        }
    return out;
}

float WeatherFx::fogFront() const { return -(radius_ + 22.0f) + fogTravel_; }

glm::vec2 WeatherFx::fogLayer() const
{
    const float base = 2.6f * fogLift_ * fogLift_;
    return glm::vec2(base, base + 2.4f - 0.9f * fogLift_);
}

void WeatherFx::draw(Shader& water, Shader& points, const glm::mat4& viewProj, float pointScale, const glm::vec3& cameraPos,
                     const glm::vec3& light, float time)
{
    const bool anyWater = flow() > 0.01f;
    if (!anyWater && pellets_.empty() && motes_.empty() && spray_.empty()) return;
    buffer_.clear();
    auto push = [this](const glm::vec3& p, const glm::vec4& c, const glm::vec2& uv) {
        buffer_.insert(buffer_.end(), { p.x, p.y, p.z, c.r, c.g, c.b, c.a, uv.x, uv.y });
    };
    auto quad = [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& cc, const glm::vec3& d, const glm::vec4& col,
                    const glm::vec2& ua, const glm::vec2& ub, const glm::vec2& uc, const glm::vec2& ud) {
        push(a, col, ua);
        push(b, col, ub);
        push(cc, col, uc);
        push(a, col, ua);
        push(cc, col, uc);
        push(d, col, ud);
    };
    const glm::vec3 waterTint = light * glm::vec3(0.86f, 0.92f, 1.0f);

    // Waterfalls: a sheet leaving the lip, falling close along the wall.
    int sheetVerts = 0;
    for (const Fall& f : falls_) {
        if (f.flow < 0.01f) continue;
        const float t = std::sqrt(2.0f * f.drop / kGravity);
        const float v0 = 0.10f + 0.12f * f.flow;
        const glm::vec2 along(-f.out.y, f.out.x);
        const float w = f.width * (0.45f + 0.55f * f.flow);
        const int segs = 10;
        const glm::vec4 col(waterTint, 0.85f * std::min(1.0f, f.flow * 1.6f));
        for (int i = 0; i < segs; ++i) {
            auto at = [&](int k, float side) {
                const float s = static_cast<float>(k) / static_cast<float>(segs);
                // (it spreads a little as it falls)
                const float spread = 1.0f + 0.5f * s;
                return glm::vec3(glm::vec2(f.top) + f.out * (0.03f + v0 * t * s) + along * side * w * spread,
                                 f.top.z - f.drop * s * s + 0.02f);
            };
            const float v0s = f.drop * static_cast<float>(i) / static_cast<float>(segs);
            const float v1s = f.drop * static_cast<float>(i + 1) / static_cast<float>(segs);
            quad(at(i, -0.5f), at(i, 0.5f), at(i + 1, 0.5f), at(i + 1, -0.5f), col,
                 glm::vec2(-1.0f, v0s + f.phase), glm::vec2(1.0f, v0s + f.phase), glm::vec2(1.0f, v1s + f.phase),
                 glm::vec2(-1.0f, v1s + f.phase));
            sheetVerts += 6;
        }
    }
    // Streams down the ladder rails: thin ribbons facing the camera.
    for (const Stream& s : streams_) {
        if (s.flow < 0.01f) continue;
        const glm::vec3 base = s.bottom;
        const glm::vec3 toCam = cameraPos - base;
        glm::vec3 side = glm::cross(glm::vec3(0.0f, 0.0f, 1.0f), toCam);
        side = glm::length(side) > 1e-4f ? glm::normalize(side) : glm::vec3(1.0f, 0.0f, 0.0f);
        const float w = s.width * (0.5f + 0.5f * s.flow);
        const glm::vec4 col(waterTint, 0.8f * std::min(1.0f, s.flow * 1.5f));
        const glm::vec3 out(-s.in * (s.rail ? 0.04f : 0.0f), 0.0f);
        if (!s.rail) side = glm::vec3(-s.in.y, s.in.x, 0.0f);   // flat against the rock
        const float len = s.top - base.z;
        const glm::vec3 a = base + out - side * w;
        const glm::vec3 b = base + out + side * w;
        const glm::vec3 c = glm::vec3(glm::vec2(base), s.top) + out + side * w;
        const glm::vec3 d = glm::vec3(glm::vec2(base), s.top) + out - side * w;
        quad(a, b, c, d, col, glm::vec2(-1.0f, len + s.phase * 50.0f), glm::vec2(1.0f, len + s.phase * 50.0f),
             glm::vec2(1.0f, s.phase * 50.0f), glm::vec2(-1.0f, s.phase * 50.0f));
        sheetVerts += 6;
    }
    // Foam where they land: a flat churning patch.
    const int foamStart = sheetVerts;
    int foamVerts = 0;
    for (const Fall& f : falls_) {
        if (f.flow < 0.01f) continue;
        const float t = std::sqrt(2.0f * f.drop / kGravity);
        const glm::vec2 foot = glm::vec2(f.top) + f.out * (0.03f + (0.10f + 0.12f * f.flow) * t);
        const float r = (0.16f + 0.9f * f.width) * (0.5f + 0.5f * f.flow);
        const float z = f.top.z - f.drop + 0.025f;
        const glm::vec2 along(-f.out.y, f.out.x);
        const glm::vec2 o = f.out * r * 0.8f;
        const glm::vec2 a2 = along * r;
        const glm::vec4 col(light, std::min(1.0f, f.flow * 1.5f));
        quad(glm::vec3(foot - a2 - o * 0.4f, z), glm::vec3(foot + a2 - o * 0.4f, z), glm::vec3(foot + a2 + o, z),
             glm::vec3(foot - a2 + o, z), col, glm::vec2(-1.0f, -1.0f), glm::vec2(1.0f, -1.0f), glm::vec2(1.0f, 1.0f),
             glm::vec2(-1.0f, 1.0f));
        foamVerts += 6;
    }
    // Hail: crisp balls, and a short streak behind the falling ones.
    const int pelletStart = sheetVerts + foamVerts;
    const glm::vec3 ice = light * glm::vec3(0.95f, 0.97f, 1.0f);
    for (const Pellet& p : pellets_) {
        const float melt = p.lying ? std::min(1.0f, p.life / 1.2f) : 1.0f;
        push(p.pos + glm::vec3(0.0f, 0.0f, p.lying ? p.size * 0.3f : 0.0f), glm::vec4(ice, 1.0f) * (0.4f + 0.6f * melt),
             glm::vec2(p.size * (0.5f + 0.5f * melt), 0.0f));
    }
    for (const Mote& m : spray_) {
        const float t = m.life / m.maxLife;
        push(m.pos, glm::vec4(waterTint, 1.0f) * std::min(1.0f, t * 2.5f) * 0.8f, glm::vec2(m.size, 0.0f));
    }
    const int pelletCount = static_cast<int>(buffer_.size() / kFloats) - pelletStart;
    const int streakStart = pelletStart + pelletCount;
    for (const Pellet& p : pellets_) {
        if (p.lying || p.vel.z > -6.0f) continue;
        push(p.pos, glm::vec4(ice, 1.0f) * 0.55f, glm::vec2(0.0f));
        push(p.pos - p.vel * 0.03f, glm::vec4(0.0f), glm::vec2(0.0f));
    }
    const int streakCount = static_cast<int>(buffer_.size() / kFloats) - streakStart;
    // Spindrift: soft puffs.
    const int pointStart = streakStart + streakCount;
    for (const Mote& m : motes_) {
        const float t = m.life / m.maxLife;
        const float a = 0.45f * std::min(1.0f, std::min((1.0f - t) * 6.0f, t * 1.6f));
        push(m.pos, glm::vec4(light * glm::vec3(0.97f, 0.98f, 1.0f), 1.0f) * a, glm::vec2(m.size, 0.0f));
    }
    const int pointCount = static_cast<int>(buffer_.size() / kFloats) - pointStart;
    if (buffer_.empty()) return;

    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(buffer_.size() * sizeof(float)), buffer_.data(), GL_STREAM_DRAW);
    if (sheetVerts + foamVerts + pelletCount + streakCount > 0) {
        water.use();
        water.set("uViewProj", viewProj);
        water.set("uPointScale", pointScale);
        water.set("uTime", time);
        if (sheetVerts > 0) {
            water.set("uMode", 0);
            glDrawArrays(GL_TRIANGLES, 0, sheetVerts);
        }
        if (foamVerts > 0) {
            water.set("uMode", 1);
            glDrawArrays(GL_TRIANGLES, foamStart, foamVerts);
        }
        if (pelletCount > 0) {
            water.set("uMode", 2);
            glDrawArrays(GL_POINTS, pelletStart, pelletCount);
        }
        if (streakCount > 0) {
            water.set("uMode", 3);
            glDrawArrays(GL_LINES, streakStart, streakCount);
        }
    }
    if (pointCount > 0) {
        points.use();
        points.set("uViewProj", viewProj);
        points.set("uPointScale", pointScale);
        glDrawArrays(GL_POINTS, pointStart, pointCount);
    }
    glBindVertexArray(0);
}

} // namespace render
