// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#include "game/memory.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace snake {

namespace {
constexpr float kGrowSeconds = 40.0f * 60.0f;   // playing time for a seedling to bear apples
constexpr float kMossSeconds = 15.0f * 60.0f;   // untouched walls are mossy after that long
constexpr size_t kMaxTrees = 8;
}

WorldMemory::Marks& WorldMemory::marksFor(int w, int h)
{
    for (Marks& m : boards_)
        if (m.w == w && m.h == h) return m;
    Marks m;
    m.w = w;
    m.h = h;
    m.wear.assign(static_cast<size_t>(w * h), 0.0f);
    m.flowers.assign(static_cast<size_t>(w * h), 0.0f);
    m.moss.assign(static_cast<size_t>((w + 2) * (h + 2)), 0.0f);
    boards_.push_back(m);
    return boards_.back();
}

const WorldMemory::Marks* WorldMemory::marks(int w, int h) const
{
    for (const Marks& m : boards_)
        if (m.w == w && m.h == h) return &m;
    return nullptr;
}

int WorldMemory::matureTrees() const
{
    return static_cast<int>(std::count_if(trees_.begin(), trees_.end(), [](const Tree& t) { return t.growth >= 0.8f; }));
}

void WorldMemory::observe(const Game& game, const GameEvents& e, float dt)
{
    const GameConfig& cfg = game.config();
    Marks& m = marksFor(cfg.width, cfg.height);
    const int W = m.w, H = m.h;
    if (game.state() == GameState::Playing && !game.paused()) {
        // Moss slowly covers the walls; the orchard grows.
        for (float& v : m.moss) v = std::min(1.0f, v + dt / kMossSeconds);
        for (Tree& t : trees_) t.growth = std::min(1.0f, t.growth + dt / kGrowSeconds);
        lastHead_.resize(static_cast<size_t>(game.players()), Cell{ -1, -1, -1 });
        for (int k = 0; k < game.players(); ++k) {
            const Cell c = game.trail(k).front().cell;
            if (c == lastHead_[static_cast<size_t>(k)]) continue;
            lastHead_[static_cast<size_t>(k)] = c;
            if (c.x < 0 || c.y < 0 || c.x >= W || c.y >= H) continue;
            m.wear[static_cast<size_t>(c.y * W + c.x)] += 1.0f;
            // Along the wall: it rubs the moss off.
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const int rx = c.x + dx + 1, ry = c.y + dy + 1;
                    const bool ring = rx == 0 || ry == 0 || rx == W + 1 || ry == H + 1;
                    if (ring && rx >= 0 && ry >= 0 && rx <= W + 1 && ry <= H + 1) m.moss[static_cast<size_t>(ry * (W + 2) + rx)] *= 0.5f;
                }
            ++version_;
        }
    }
    if (e.ate && (e.ateKind == FoodKind::Apple || e.ateKind == FoodKind::Golden || e.ateKind == FoodKind::Windfall)) {
        const Cell c = e.ateAt;
        if (c.x >= 0 && c.y >= 0 && c.x < W && c.y < H && game.board().level(c.x, c.y) == c.z) {
            m.flowers[static_cast<size_t>(c.y * W + c.x)] += 1.0f;
            ++version_;
        }
    }
    // An apple never eaten: its seeds may grow.
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    if (e.bonusGone && e.bonusGoneKind == FoodKind::Windfall && u(rng_) < 0.35f) sprout(game, e.bonusGoneAt);
    if (e.died || e.won) {
        if (u(rng_) < 0.2f) sprout(game, game.apple());
        gameOver();
    }
}

void WorldMemory::sprout(const Game& game, Cell where)
{
    if (trees_.size() >= kMaxTrees) return;
    const float W = static_cast<float>(game.config().width);
    const float H = static_cast<float>(game.config().height);
    // On the side of the board nearest to the apple.
    const float fx = (static_cast<float>(where.x) + 0.5f) / W * 2.0f - 1.0f;
    const float fy = (static_cast<float>(where.y) + 0.5f) / H * 2.0f - 1.0f;
    Tree t;
    if (std::fabs(fx) > std::fabs(fy)) {
        t.side = fx > 0.0f ? 1 : 3;
        t.along = fy;
    } else {
        t.side = fy > 0.0f ? 2 : 0;
        t.along = fx;
    }
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    t.along = std::clamp(t.along + (u(rng_) - 0.5f) * 0.3f, -0.8f, 0.8f);
    t.out = 1.6f + 1.4f * u(rng_);
    t.seed = static_cast<uint32_t>(rng_());
    for (const Tree& o : trees_)
        if (o.side == t.side && std::fabs(o.along - t.along) < 0.22f) return;   // too close to another one
    trees_.push_back(t);
    ++version_;
}

void WorldMemory::gameOver()
{
    // The marks fade a little after every game: the place keeps changing.
    for (Marks& m : boards_) {
        for (float& v : m.wear) v *= 0.985f;
        for (float& v : m.flowers) v *= 0.97f;
    }
    ++version_;
}

bool WorldMemory::save(const std::string& path) const
{
    std::ofstream out(path);
    if (!out) return false;
    out << "snake-world 1\n";
    for (const Marks& m : boards_) {
        out << "board " << m.w << " " << m.h << "\n";
        auto row = [&](const char* name, const std::vector<float>& v) {
            out << name;
            for (float x : v) out << " " << std::round(x * 100.0f) / 100.0f;
            out << "\n";
        };
        row("wear", m.wear);
        row("flowers", m.flowers);
        row("moss", m.moss);
    }
    for (const Tree& t : trees_) out << "tree " << t.side << " " << t.along << " " << t.out << " " << t.growth << " " << t.seed << "\n";
    return static_cast<bool>(out);
}

bool WorldMemory::load(const std::string& path)
{
    std::ifstream in(path);
    if (!in) return false;
    std::string line;
    Marks* cur = nullptr;
    boards_.clear();
    trees_.clear();
    boards_.reserve(8);
    while (std::getline(in, line)) {
        std::istringstream ss(line);
        std::string key;
        ss >> key;
        if (key == "board") {
            int w = 0, h = 0;
            ss >> w >> h;
            if (w < 4 || h < 4 || w > 64 || h > 64) { cur = nullptr; continue; }
            cur = &marksFor(w, h);
        } else if (cur && (key == "wear" || key == "flowers" || key == "moss")) {
            std::vector<float>& v = key == "wear" ? cur->wear : key == "flowers" ? cur->flowers : cur->moss;
            for (float& x : v) {
                float f = 0.0f;
                if (!(ss >> f)) break;
                x = std::max(0.0f, f);
            }
        } else if (key == "tree" && trees_.size() < kMaxTrees) {
            Tree t;
            ss >> t.side >> t.along >> t.out >> t.growth >> t.seed;
            if (ss && t.side >= 0 && t.side < 4) {
                t.along = std::clamp(t.along, -1.0f, 1.0f);
                t.out = std::clamp(t.out, 1.0f, 4.0f);
                t.growth = std::clamp(t.growth, 0.0f, 1.0f);
                trees_.push_back(t);
            }
        }
    }
    ++version_;
    return true;
}

} // namespace snake
