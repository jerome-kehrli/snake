// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#include "game/game.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace snake {

namespace {
// The animals of the forest and the birds come from far beyond the board and
// go back there: out of sight, past the haze, not to pop up or vanish in view
// (cells from the edge of the board).
constexpr float kOffstage = 60.0f;
// Within kNear of the board they go at their own pace; farther out they
// hurry, more and more, up to kOffstageHurry times beyond kFar (in the haze):
// they do not take longer to come than when they came from nearer.
constexpr float kNear = 10.0f;
constexpr float kFar = 24.0f;
constexpr float kOffstageHurry = 8.0f;
// How much quicker, `out` cells away from the board.
float hurry(float out)
{
    const float t = std::clamp((out - kNear) / (kFar - kNear), 0.0f, 1.0f);
    return 1.0f + (kOffstageHurry - 1.0f) * t * t * (3.0f - 2.0f * t);
}
} // namespace

int Visitor::frontIndex() const
{
    const int i = static_cast<int>(std::floor(pos + 0.5f));
    return i >= 0 && i <= last() ? i : -1;
}

bool Visitor::covers(Cell c) const
{
    const int f = static_cast<int>(std::floor(pos + 0.5f));
    for (int k = 0; k < length; ++k) {
        const int i = f - k;
        if (i >= 0 && i <= last() && path[static_cast<size_t>(i)] == c) return true;
    }
    return false;
}

Game::Game(const GameConfig& config, uint32_t randomSeed)
    : config_(config)
    , rng_(randomSeed != 0 ? randomSeed : std::random_device{}())
{
    reset();
}

void Game::reset()
{
    // The players keep their controls (auto-pilot or not) from game to game.
    const int n = std::clamp(config_.players, 1, 2);
    std::vector<bool> pilots;
    for (const SnakeState& sn : snakes_) pilots.push_back(sn.autopilot);
    snakes_.assign(static_cast<size_t>(n), SnakeState());
    for (size_t k = 0; k < snakes_.size() && k < pilots.size(); ++k) snakes_[k].autopilot = pilots[k];
    cur_ = 0;
    loser_ = -1;

    if (config_.terrain) board_.makeTerraced(config_.width, config_.height, rng_, config_.ladders);
    else board_.makeFlat(config_.width, config_.height, config_.wrap);
    occupied_.assign(static_cast<size_t>(board_.nodeCount()), 0);
    golden_ = Bonus();
    mouse_ = Bonus();
    frog_ = Bonus();
    visitor_ = Visitor();
    fox_ = Visitor();
    windfall_ = Bonus();
    hedgehog_ = Bonus();
    crow_ = Crow();
    crowTimer_ = 15.0f;
    appleBite_ = 0.0f;
    eagle_ = Eagle();
    eagleTimer_ = 8.0f;
    wild_ = Visitor();
    flood_ = 0.0f;
    downpourTime_ = 0.0f;
    fish_.clear();
    fishTimer_ = 2.0f;
    // Hollows on the ground level, where the rain gathers.
    {
        std::uniform_real_distribution<float> u(0.0f, 1.0f);
        basin_.assign(static_cast<size_t>(config_.width * config_.height), 9.0f);
        struct Hollow { float x, y, r; };
        std::vector<Hollow> hollows;
        const int count = 3 + static_cast<int>(u(rng_) * 3.0f);
        for (int tries = 0; tries < 200 && static_cast<int>(hollows.size()) < count; ++tries) {
            const int x = static_cast<int>(u(rng_) * static_cast<float>(config_.width));
            const int y = static_cast<int>(u(rng_) * static_cast<float>(config_.height));
            if (x >= config_.width || y >= config_.height || board_.level(x, y) != 0) continue;
            hollows.push_back({ static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f, 1.3f + 1.4f * u(rng_) });
        }
        for (int y = 0; y < config_.height; ++y)
            for (int x = 0; x < config_.width; ++x) {
                if (board_.level(x, y) != 0) continue;
                float b = 9.0f;
                for (const Hollow& h : hollows)
                    b = std::min(b, std::hypot(static_cast<float>(x) + 0.5f - h.x, static_cast<float>(y) + 0.5f - h.y) / h.r);
                basin_[static_cast<size_t>(y * config_.width + x)] = b;
            }
    }
    visitorTimer_ = std::uniform_real_distribution<float>(config_.visitorDelayMin * 0.5f, config_.visitorDelayMax * 0.6f)(rng_);
    scorched_.clear();
    eaten_ = 0;

    const int len = std::max(1, std::min(config_.initialLength, config_.height / 2));
    for (int k = 0; k < n; ++k) {
        SnakeState& sn = snakes_[static_cast<size_t>(k)];
        const Pose start = board_.startPose(len, k, n);
        const int dy = start.heading == Dir::Up ? 1 : -1;
        for (int i = 0; i < len; ++i) {
            Segment s;
            s.cell = Cell{ start.cell.x, start.cell.y - dy * i, start.cell.z };
            s.down = Dir::Sink;
            s.in = start.heading;
            s.out = start.heading;
            sn.trail.push_back(s);
            occ(s.cell) = static_cast<uint8_t>(k + 1);
        }
        sn.length = len;
        sn.visualLength = static_cast<float>(len - 1);
    }
    bestAtStart_ = best_;
    state_ = GameState::Playing;
    stateTime_ = 0.0f;
    sinceReset_ = 0.0f;

    placeObstacles();
    spawnApple();
    if (n > 1) {
        // A fair start: the first apple is as far from one head as from the
        // other (counting the moves, ladders and walls included).
        auto distances = [&](Cell from) {
            std::vector<int> d(occupied_.size(), -1);
            std::vector<Cell> queue{ from }, nbs;
            d[static_cast<size_t>(index(from))] = 0;
            for (size_t q = 0; q < queue.size(); ++q) {
                board_.neighbours(queue[q], nbs);
                for (const Cell& c : nbs) {
                    int& dc = d[static_cast<size_t>(index(c))];
                    if (dc >= 0 || blk(c)) continue;
                    dc = d[static_cast<size_t>(index(queue[q]))] + 1;
                    queue.push_back(c);
                }
            }
            return d;
        };
        const std::vector<int> d0 = distances(snakes_[0].trail.front().cell);
        const std::vector<int> d1 = distances(snakes_[1].trail.front().cell);
        std::vector<Cell> fair;
        for (const Cell& c : board_.nodes()) {
            const int a = d0[static_cast<size_t>(index(c))];
            const int b = d1[static_cast<size_t>(index(c))];
            if (a >= 4 && b >= 4 && std::abs(a - b) <= 1 && freeForItem(c)) fair.push_back(c);
        }
        if (!fair.empty()) apple_ = fair[std::uniform_int_distribution<size_t>(0, fair.size() - 1)(rng_)];
    }
    for (int k = 0; k < n; ++k) {
        cur_ = k;
        S().trail.front().out = decideDirection();
    }
    cur_ = 0;
    events_.reset = true;
}

float Game::speed(int k) const
{
    // Linear with the length: the base speed at the start, the top speed at
    // lengthForMaxSpeed.
    const int grown = snake(k).length - config_.initialLength;
    const int span = std::max(1, config_.lengthForMaxSpeed - config_.initialLength);
    const float t = std::clamp(static_cast<float>(grown) / static_cast<float>(span), 0.0f, 1.0f);
    return config_.baseSpeed * (1.0f + (config_.maxSpeedFactor - 1.0f) * t) * speedFactor_
         * (1.0f - 0.08f * cold_) * (1.0f + 0.10f * heat_) * (hungry(k) ? 1.06f : 1.0f);
}

bool Game::aheadOfAHead(Cell c) const
{
    for (const SnakeState& sn : snakes_) {
        if (sn.trail.empty()) continue;
        const StepResult r = board_.step(poseOf(sn.trail.front()), sn.trail.front().out);
        if (r.kind != StepKind::Out && r.to.cell == c) return true;
    }
    return false;
}

void Game::setAutopilot(int k, bool on)
{
    if (k < 0 || k >= players()) return;
    SnakeState& sn = snakes_[static_cast<size_t>(k)];
    sn.autopilot = on;
    sn.inputQueue.clear();
    sn.turnQueue.clear();
    if (!on) sn.plannedPath.clear();
}

void Game::requestDirection(int k, Dir key)
{
    if (state_ != GameState::Playing || k < 0 || k >= players()) return;
    SnakeState& sn = snakes_[static_cast<size_t>(k)];
    sn.turnQueue.clear();

    Segment& head = sn.trail.front();
    const bool canReverse = sn.length <= 1;
    // Keys are directions on the map: on a wall they climb or go down.
    const Dir d = Board::mapInput(key, head.down);

    // While the head is still close to the entry edge of its cell, the way out
    // of the current cell can still be changed: this makes the controls
    // responsive without visible jumps.
    if (sn.inputQueue.empty() && sn.progress < 0.3f && d != head.out && !onIce(head.cell)
        && (canReverse || !isOpposite(d, head.in))) {
        head.out = d;
        return;
    }

    if (sn.inputQueue.empty()) {
        if (d == head.out || (!canReverse && isOpposite(d, head.out))) return;
    } else {
        const Dir last = sn.inputQueue.back();
        if (key == last || (!canReverse && isOpposite(key, last))) return;
    }
    if (sn.inputQueue.size() < 3) sn.inputQueue.push_back(key);
}

void Game::requestTurn(int k, int side)
{
    if (state_ != GameState::Playing || k < 0 || k >= players() || side == 0) return;
    SnakeState& sn = snakes_[static_cast<size_t>(k)];
    Segment& head = sn.trail.front();
    // Early in the cell and not turned yet: turn out of this cell.
    if (sn.turnQueue.empty() && sn.inputQueue.empty() && sn.progress < 0.3f && head.out == head.in
        && !onIce(head.cell)) {
        head.out = turned(head.in, head.down, side);
        return;
    }
    // Otherwise in the next cells, one turn each, worked out when the snake
    // gets there (after an edge, "left" is left of where it then heads).
    sn.inputQueue.clear();
    if (sn.turnQueue.size() < 3) sn.turnQueue.push_back(side);
}

bool Game::isOccupied(Cell c) const
{
    return inside(c) && occ(c) != 0;
}

void Game::placeObstacles()
{
    obstacles_.clear();
    mushrooms_.clear();
    blocked_.assign(occupied_.size(), 0);
    const int w = config_.width;
    const int h = config_.height;
    const int rocks = std::max(0, std::min(config_.obstacles, w * h / 6));
    const int mushrooms = config_.maxMushrooms > 0 ? std::uniform_int_distribution<int>(0, config_.maxMushrooms)(rng_) : 0;
    if (rocks + mushrooms == 0) return;

    const Cell start = S().trail.front().cell;
    auto forbidden = [&](Cell c) {
        // Keep the way ahead of the snakes and around their bodies clear.
        for (const SnakeState& sn : snakes_) {
            const Cell h = sn.trail.front().cell;
            const int dy = sn.trail.front().in == Dir::Down ? -1 : 1;
            const int a = h.y - dy * (sn.length + 1);
            const int b = h.y + dy * 5;
            if (std::abs(c.x - h.x) <= 1 && c.y >= std::min(a, b) && c.y <= std::max(a, b)) return true;
        }
        return false;
    };
    std::vector<Cell> nbs;
    auto freeNeighbours = [&](Cell c) {
        board_.neighbours(c, nbs);
        int n = 0;
        for (const Cell& nb : nbs)
            if (!blk(nb)) ++n;
        return n;
    };
    // Every free cell must keep two free neighbours (a dead end could never
    // be left again), and all free cells must stay connected.
    auto acceptable = [&]() {
        std::vector<uint8_t> seen(blocked_.size(), 0);
        std::vector<Cell> stack{ start };
        seen[static_cast<size_t>(index(start))] = 1;
        int reached = 0;
        std::vector<Cell> around;
        while (!stack.empty()) {
            const Cell c = stack.back();
            stack.pop_back();
            ++reached;
            if (freeNeighbours(c) < 2) return false;
            board_.neighbours(c, around);
            for (const Cell& nb : around) {
                if (blk(nb) || seen[static_cast<size_t>(index(nb))]) continue;
                seen[static_cast<size_t>(index(nb))] = 1;
                stack.push_back(nb);
            }
        }
        return reached == board_.nodeCount() - static_cast<int>(obstacles_.size() + mushrooms_.size());
    };

    const std::vector<Cell>& nodes = board_.nodes();
    std::uniform_int_distribution<size_t> pick(0, nodes.size() - 1);
    // Rocks first, then mushrooms, with the same rules.
    for (int attempt = 0; attempt < 6000 && static_cast<int>(obstacles_.size() + mushrooms_.size()) < rocks + mushrooms; ++attempt) {
        std::vector<Cell>& list = static_cast<int>(obstacles_.size()) < rocks ? obstacles_ : mushrooms_;
        const Cell c = nodes[pick(rng_)];
        if (!board_.openTop(c) || blk(c) || occ(c) || forbidden(c)) continue;
        // No two rocks side by side, not even diagonally.
        bool crowded = false;
        for (int dy = -1; dy <= 1 && !crowded; ++dy)
            for (int dx = -1; dx <= 1 && !crowded; ++dx) {
                Cell n{ c.x + dx, c.y + dy, c.z };
                if (config_.wrap) n = wrapCell(n, w, h);
                crowded = inside(n) && blk(n);
            }
        if (crowded) continue;
        blk(c) = 1;
        list.push_back(c);
        if (!acceptable()) {
            blk(c) = 0;
            list.pop_back();
        }
    }
}

bool Game::strikeBoard(Cell* where)
{
    if (state_ != GameState::Playing) return false;
    std::vector<Cell> cells;
    for (const Cell& c : board_.nodes()) {
        if (!board_.openTop(c) || !freeForItem(c)) continue;
        // Never right in front of a snake.
        bool near = false;
        for (const SnakeState& sn : snakes_) {
            const Cell head = sn.trail.front().cell;
            if (std::abs(c.x - head.x) + std::abs(c.y - head.y) + std::abs(c.z - head.z) < 4) near = true;
        }
        if (!near) cells.push_back(c);
    }
    if (cells.empty()) return false;
    const Cell c = cells[std::uniform_int_distribution<size_t>(0, cells.size() - 1)(rng_)];
    blk(c) = 1;
    scorched_.push_back(Scorch{ c, config_.scorchTime });
    if (where) *where = c;
    return true;
}

bool Game::freeForItem(Cell c) const
{
    if (!inside(c) || occ(c) || blk(c)) return false;
    if (c == apple_) return false;
    if (golden_.active && c == golden_.cell) return false;
    if (mouse_.active && (c == mouse_.cell || c == mouse_.from)) return false;
    if (frog_.active && (c == frog_.cell || c == frog_.from)) return false;
    if (windfall_.active && c == windfall_.cell) return false;
    if (fishAt(c)) return false;
    if (onIce(c)) return false;   // nothing on the ice
    if (hedgehog_.active && (c == hedgehog_.cell || c == hedgehog_.from)) return false;
    if (visitorAt(c)) return false;
    return true;
}

bool Game::sendVisitor(VisitorKind kind)
{
    if (state_ != GameState::Playing || visitor_.active) return false;
    if (kind == VisitorKind::Bear && winter_) kind = VisitorKind::Deer;   // bears sleep in winter
    const int W = config_.width;
    const int H = config_.height;

    // The ground level: the whole flat board, or the rectangle of the 3D
    // map that stays on the ground.
    int x0 = 0, x1 = W, y0 = 0, y1 = H;
    if (board_.terraced()) {
        for (int q = 0; q < 4; ++q) {
            const int qx0 = (q & 1) ? board_.cutX() : 0;
            const int qx1 = (q & 1) ? W : board_.cutX();
            const int qy0 = (q & 2) ? board_.cutY() : 0;
            const int qy1 = (q & 2) ? H : board_.cutY();
            if (board_.level(qx0, qy0) == 0) {
                x0 = qx0; x1 = qx1; y0 = qy0; y1 = qy1;
            }
        }
    }
    // It comes from the forest, through a side of that rectangle that is an
    // edge of the board, and leaves through another one if it can.
    std::vector<Dir> sides;
    if (x0 == 0) sides.push_back(Dir::Left);
    if (x1 == W) sides.push_back(Dir::Right);
    if (y0 == 0) sides.push_back(Dir::Down);
    if (y1 == H) sides.push_back(Dir::Up);
    if (sides.empty()) return false;
    std::shuffle(sides.begin(), sides.end(), rng_);
    const Dir in = sides[0];
    Dir out = sides.size() > 1 ? sides[1] : sides[0];
    for (Dir d : sides)
        if (d == opposite(in) && std::uniform_int_distribution<int>(0, 1)(rng_)) out = d;

    auto pointOn = [&](Dir side) {
        const bool alongX = side == Dir::Up || side == Dir::Down;
        const int lo = alongX ? x0 : y0;
        const int hi = alongX ? x1 - 1 : y1 - 1;
        const int k = std::uniform_int_distribution<int>(lo, hi)(rng_);
        if (side == Dir::Left) return Cell{ x0, k, 0 };
        if (side == Dir::Right) return Cell{ x1 - 1, k, 0 };
        if (side == Dir::Down) return Cell{ k, y0, 0 };
        return Cell{ k, y1 - 1, 0 };
    };
    const Cell from = pointOn(in);
    Cell to = pointOn(out);
    for (int tries = 0; tries < 8 && out == in && std::abs(to.x - from.x) + std::abs(to.y - from.y) < 4; ++tries) to = pointOn(out);

    // A random shortest way across, around the rocks.
    auto inRect = [&](Cell c) { return c.x >= x0 && c.x < x1 && c.y >= y0 && c.y < y1; };
    const size_t n = static_cast<size_t>(W * H);
    std::vector<int> parent(n, -2);
    std::vector<Cell> queue{ from };
    parent[static_cast<size_t>(from.y * W + from.x)] = -1;
    for (size_t qi = 0; qi < queue.size(); ++qi) {
        const Cell c = queue[qi];
        if (c == to) break;
        Dir order[4] = { Dir::Up, Dir::Left, Dir::Down, Dir::Right };
        std::shuffle(std::begin(order), std::end(order), rng_);
        for (Dir d : order) {
            const Cell nb = step(c, d);
            if (!inRect(nb) || !board_.walkable(nb) || blk(nb)) continue;
            int& p = parent[static_cast<size_t>(nb.y * W + nb.x)];
            if (p != -2) continue;
            p = c.y * W + c.x;
            queue.push_back(nb);
        }
    }
    if (parent[static_cast<size_t>(to.y * W + to.x)] == -2 || blk(from)) return false;
    Visitor v;
    for (int i = to.y * W + to.x; i != -1; i = parent[static_cast<size_t>(i)]) v.path.push_back(Cell{ i % W, i / W, 0 });
    std::reverse(v.path.begin(), v.path.end());

    v.active = true;
    v.kind = kind;
    v.enterFrom = in;
    v.leaveTo = out;
    v.approach = kOffstage;
    v.pos = -v.approach;
    v.speed = kind == VisitorKind::Rabbit ? 2.6f : (kind == VisitorKind::Deer ? 1.8f : 1.1f);
    v.length = kind == VisitorKind::Rabbit ? 1 : 2;
    visitor_ = v;
    events_.visitorComing = true;
    events_.visitorKind = kind;
    if (kind == VisitorKind::Rabbit && night_ && !fox_.active) {
        // At night a fox follows the rabbit, a little behind.
        Visitor f = v;
        f.kind = VisitorKind::Fox;
        f.pos = v.pos - 5.0f;
        f.speed = v.speed * 0.92f;
        f.length = 1;
        fox_ = f;
        events_.foxComing = true;
    }
    return true;
}

float Game::puddle(int x, int y) const
{
    if (basin_.empty() || x < 0 || y < 0 || x >= config_.width || y >= config_.height) return 0.0f;
    const float b = basin_[static_cast<size_t>(y * config_.width + x)];
    return std::clamp((water_ - b) / 0.35f, 0.0f, 1.0f);
}

bool Game::hedgehogCurled() const
{
    if (!hedgehog_.active) return false;
    for (const SnakeState& sn : snakes_) {
        const Cell h = sn.trail.front().cell;
        if (std::abs(h.x - hedgehog_.cell.x) + std::abs(h.y - hedgehog_.cell.y) + std::abs(h.z - hedgehog_.cell.z) <= 2) return true;
    }
    return false;
}

float Game::appleRot() const
{
    if (!summer_) return 0.0f;
    return std::clamp((appleAge_ - 28.0f) / 10.0f, 0.0f, 1.0f);
}

bool Game::sendCrow()
{
    if (crow_.active || state_ != GameState::Playing) return false;
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    Crow c;
    c.active = true;
    c.apple = apple_;
    c.cx = static_cast<float>(config_.width) * 0.5f;
    c.cy = static_cast<float>(config_.height) * 0.5f;
    c.range = std::max(c.cx, c.cy) + kOffstage;
    const float a = u(rng_) * 6.2831853f;
    c.x = static_cast<float>(apple_.x) + 0.5f + std::cos(a) * (c.range - 2.0f);
    c.y = static_cast<float>(apple_.y) + 0.5f + std::sin(a) * (c.range - 2.0f);
    c.z = static_cast<float>(board_.maxLevel()) + 6.0f;
    crow_ = c;
    events_.crowComing = true;
    return true;
}

float Game::groundTop(float x, float y, float dx, float dy, float reach) const
{
    const float h = std::hypot(dx, dy);
    const float ux = h > 1e-6f ? dx / h : 0.0f;
    const float uy = h > 1e-6f ? dy / h : 0.0f;
    int top = 0;
    for (float s : { 0.0f, 0.5f * reach, reach })
        for (float side : { -0.35f, 0.0f, 0.35f }) {   // (its wings)
            const int cx = static_cast<int>(std::floor(x + ux * s - uy * side));
            const int cy = static_cast<int>(std::floor(y + uy * s + ux * side));
            if (cx >= 0 && cy >= 0 && cx < board_.width() && cy < board_.height()) top = std::max(top, board_.level(cx, cy));
        }
    return static_cast<float>(top);
}

void Game::clearGround(float px, float py, float pz, float& x, float& y, float& z, float dt, float reach) const
{
    const float dx = x - px, dy = y - py;
    const float top = groundTop(x, y, dx, dy, reach) + 0.7f;
    if (z >= top) return;
    z = std::min(top, std::max(z, pz) + 5.0f * dt);
    if (z < top) {
        x = px + dx * 0.2f;
        y = py + dy * 0.2f;
    }
}

void Game::updateCrow(float dt)
{
    Crow& c = crow_;
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    if (!c.active) {
        // An apple left alone for a while, by day: a crow may come for it.
        if (daylight_ && appleAge_ > 10.0f && config_.bonuses) {
            crowTimer_ -= dt;
            if (crowTimer_ <= 0.0f) {
                crowTimer_ = 12.0f + 20.0f * u(rng_);
                if (u(rng_) < 0.6f) sendCrow();
            }
        }
        return;
    }
    // Far out of sight, it hurries.
    dt *= hurry(std::hypot(c.x - c.cx, c.y - c.cy) - std::max(c.cx, c.cy));
    c.time += dt;
    const float ax = static_cast<float>(c.apple.x) + 0.5f;
    const float ay = static_cast<float>(c.apple.y) + 0.5f;
    const float az = static_cast<float>(c.apple.z) + 0.42f;
    if (c.state != Crow::State::Leaving) {
        bool scared = c.apple != apple_;   // the apple is gone
        for (const SnakeState& sn : snakes_) {
            const Cell h = sn.trail.front().cell;
            if (std::abs(h.x - c.apple.x) + std::abs(h.y - c.apple.y) + std::abs(h.z - c.apple.z) <= 3) scared = true;
        }
        if (scared) {
            c.state = Crow::State::Leaving;
            if (c.apple == apple_) events_.crowScared = true;
            const float h = std::max(1e-3f, std::hypot(c.x - c.cx, c.y - c.cy));
            c.vx = (c.x - c.cx) / h * 7.0f;
            c.vy = (c.y - c.cy) / h * 7.0f;
            if (h < 0.5f) c.vx = 7.0f;
        }
    }
    if (c.state == Crow::State::Arriving) {
        const float dx = ax - c.x, dy = ay - c.y, dz = az - c.z;
        const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
        const float speed = 6.0f;
        if (d < speed * dt || d < 0.05f) {
            c.x = ax;
            c.y = ay;
            c.z = az;
            c.vx = dx;
            c.vy = dy;
            c.vz = 0.0f;
            c.state = Crow::State::Pecking;
        } else {
            c.vx = dx / d * speed;
            c.vy = dy / d * speed;
            c.vz = dz / d * speed;
            const float px = c.x, py = c.y, pz = c.z;
            c.x += c.vx * dt;
            c.y += c.vy * dt;
            c.z += c.vz * dt;
            // Over a raised level on its way down to the apple (not over the apple).
            const float hd = std::hypot(dx, dy);
            if (hd > 0.6f) clearGround(px, py, pz, c.x, c.y, c.z, dt, std::min(1.2f, hd - 0.6f));
        }
    } else if (c.state == Crow::State::Pecking) {
        appleBite_ += dt / 9.0f;
        if (appleBite_ >= 1.0f) {
            // Nothing left of the apple.
            events_.crowAte = true;
            events_.crowAteAt = apple_;
            spawnApple();
            c.state = Crow::State::Leaving;
            c.vx = 7.0f * std::cos(c.time);
            c.vy = 7.0f * std::sin(c.time);
        }
    } else {
        const float h = std::max(1e-3f, std::hypot(c.vx, c.vy));
        c.vx = c.vx / h * 7.0f;
        c.vy = c.vy / h * 7.0f;
        c.vz = 3.0f;
        const float px = c.x, py = c.y, pz = c.z;
        c.x += c.vx * dt;
        c.y += c.vy * dt;
        c.z += c.vz * dt;
        clearGround(px, py, pz, c.x, c.y, c.z, dt, 1.5f);
        if (std::hypot(c.x - c.cx, c.y - c.cy) > c.range + 2.0f) c.active = false;
    }
}

bool Game::sendEagle(const Bonus* target)
{
    if (!mouse_.active && !frog_.active) return false;
    if (eagle_.active) return false;
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    const float W = static_cast<float>(config_.width);
    const float H = static_cast<float>(config_.height);
    // Across the board, from far away, hunting over the part of the board
    // where something moves: it may or may not pass close enough. Sent for a
    // given one, it flies straight at it.
    const Bonus& prey = target ? *target : (mouse_.active ? mouse_ : frog_);
    const float spread = target ? 0.0f : 10.0f;
    const float tx = std::clamp(static_cast<float>(prey.cell.x) + 0.5f + (u(rng_) - 0.5f) * spread, 1.0f, W - 1.0f);
    const float ty = std::clamp(static_cast<float>(prey.cell.y) + 0.5f + (u(rng_) - 0.5f) * spread, 1.0f, H - 1.0f);
    const float a = u(rng_) * 6.2831853f;
    const float dx = std::cos(a);
    const float dy = std::sin(a);
    Eagle e;
    e.active = true;
    e.cx = W * 0.5f;
    e.cy = H * 0.5f;
    e.range = std::max(W, H) * 0.5f + kOffstage;
    // It starts on the edge of its range, on the line through its target (a
    // fixed distance back from the target could be out of range already:
    // it would vanish at once).
    const float qx = tx - e.cx, qy = ty - e.cy;
    const float qd = qx * dx + qy * dy;
    const float R = e.range - 1.0f;
    const float back = qd + std::sqrt(std::max(0.0f, qd * qd - (qx * qx + qy * qy) + R * R));
    e.x = tx - dx * back;
    e.y = ty - dy * back;
    e.z = static_cast<float>(board_.maxLevel()) + 4.0f;
    const float speed = 5.5f;
    e.vx = dx * speed;
    e.vy = dy * speed;
    e.hunting = target != nullptr;
    e.target = prey.kind;
    e.owl = night_;   // at night: an owl, lower and slower
    if (e.owl) {
        e.z -= 1.0f;
        e.vx *= 0.8f;
        e.vy *= 0.8f;
        // It takes off from its branch, straight towards the prey.
        if (perch_ && std::hypot(perchX_ - e.cx, perchY_ - e.cy) < e.range - 2.0f) {
            const float px = tx - perchX_, py = ty - perchY_;
            const float pl = std::max(1e-3f, std::hypot(px, py));
            e.x = perchX_;
            e.y = perchY_;
            e.z = perchZ_;
            e.vx = px / pl * speed * 0.8f;
            e.vy = py / pl * speed * 0.8f;
            e.fromPerch = true;
        }
    }
    eagle_ = e;
    events_.eagleComing = true;
    return true;
}

void Game::updateEagle(float dt)
{
    Eagle& e = eagle_;
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    if (!e.active) {
        // A mouse or a frog out for a while: the hunter comes for it.
        for (Bonus* b : { &mouse_, &frog_ }) {
            if (b->active && !b->hunted && b->huntAt >= 0.0f && b->age >= b->huntAt && sendEagle(b)) {
                b->hunted = true;
                b->life = std::max(b->life, b->age + 30.0f);   // it does not go back in before
                return;
            }
        }
        if (mouse_.active || frog_.active) {
            eagleTimer_ -= dt;
            if (eagleTimer_ <= 0.0f) {
                eagleTimer_ = 6.0f + 10.0f * u(rng_);
                if (u(rng_) < 0.7f) sendEagle();
            }
        }
        return;
    }
    // Far out of sight, it hurries.
    dt *= hurry(std::hypot(e.x - e.cx, e.y - e.cy) - std::max(e.cx, e.cy));
    e.time += dt;
    // Where a mouse or a frog stands (between two cells when it moves).
    auto preyAt = [](const Bonus& b, float* px, float* py, float* pz) {
        const float t = std::min(1.0f, b.moveT);
        *px = static_cast<float>(b.from.x) + (static_cast<float>(b.cell.x - b.from.x)) * t + 0.5f;
        *py = static_cast<float>(b.from.y) + (static_cast<float>(b.cell.y - b.from.y)) * t + 0.5f;
        *pz = static_cast<float>(b.cell.z);
    };
    auto catchable = [](const Bonus& b) { return b.active && b.age > kBurrowTime && b.timeLeft() > kBurrowTime + 0.3f; };

    if (e.state == Eagle::State::Cruising) {
        // Hunting a given one: it turns towards it as it comes.
        Bonus& tb = e.target == FoodKind::Frog ? frog_ : mouse_;
        if (e.hunting && catchable(tb)) {
            float px, py, pz;
            preyAt(tb, &px, &py, &pz);
            const float sp = std::hypot(e.vx, e.vy);
            const float dx = px - e.x, dy = py - e.y;
            const float dl = std::max(1e-3f, std::hypot(dx, dy));
            const float k = std::min(1.0f, dt * 2.0f);
            float vx = e.vx + (dx / dl * sp - e.vx) * k;
            float vy = e.vy + (dy / dl * sp - e.vy) * k;
            const float vl = std::max(1e-3f, std::hypot(vx, vy));
            e.vx = vx / vl * sp;
            e.vy = vy / vl * sp;
        } else if (e.hunting) {
            e.hunting = false;   // eaten by a snake, or gone: it just flies on
        }
        const float px = e.x, py = e.y, pz = e.z;
        e.x += e.vx * dt;
        e.y += e.vy * dt;
        // Off its branch: it climbs to its hunting height.
        if (e.fromPerch) {
            const float cruise = static_cast<float>(board_.maxLevel()) + 3.0f;
            e.vz = e.z < cruise ? std::min(1.8f, 0.3f + 1.5f * (cruise - e.z)) : 0.0f;
            e.z = std::min(cruise, e.z + e.vz * dt);
        }
        clearGround(px, py, pz, e.x, e.y, e.z, dt, 1.5f);
        // Close enough to a mouse or a frog: it has seen it.
        for (Bonus* b : { &mouse_, &frog_ }) {
            if (!catchable(*b)) continue;
            float px, py, pz;
            preyAt(*b, &px, &py, &pz);
            if (std::hypot(px - e.x, py - e.y) < 3.6f) {
                e.state = Eagle::State::Diving;
                e.prey = b->kind;
                events_.eagleDives = true;
                break;
            }
        }
    } else if (e.state == Eagle::State::Diving) {
        Bonus& b = e.prey == FoodKind::Mouse ? mouse_ : frog_;
        if (!catchable(b)) {
            e.state = Eagle::State::Leaving;   // too late: eaten, or gone
        } else {
            float px, py, pz;
            preyAt(b, &px, &py, &pz);
            const float tz = pz + 0.25f;
            const float dx = px - e.x, dy = py - e.y, dz = tz - e.z;
            const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
            const float speed = 9.0f;
            if (d < 0.3f || d < speed * dt) {
                // Seized.
                b.active = false;
                e.carrying = true;
                e.state = Eagle::State::Leaving;
                events_.eagleCaught = true;
                events_.eagleCaughtAt = b.cell;
                const float h = std::hypot(e.vx, e.vy);
                if (h < 1e-3f) { e.vx = 1.0f; e.vy = 0.0f; }
            } else {
                e.vx = dx / d * speed;
                e.vy = dy / d * speed;
                e.vz = dz / d * speed;
                const float qx = e.x, qy = e.y, qz = e.z;
                e.x += e.vx * dt;
                e.y += e.vy * dt;
                e.z += e.vz * dt;
                // Over a raised level between it and its prey (not over the prey).
                const float hd = std::hypot(dx, dy);
                if (hd > 0.6f) clearGround(qx, qy, qz, e.x, e.y, e.z, dt, std::min(1.2f, hd - 0.6f));
            }
        }
    } else {
        // Away, climbing, along its way.
        const float h = std::max(1e-3f, std::hypot(e.vx, e.vy));
        const float speed = 6.5f;
        e.vx = e.vx / h * speed;
        e.vy = e.vy / h * speed;
        e.vz = 2.2f;
        const float px = e.x, py = e.y, pz = e.z;
        e.x += e.vx * dt;
        e.y += e.vy * dt;
        e.z += e.vz * dt;
        clearGround(px, py, pz, e.x, e.y, e.z, dt, 1.5f);
    }
    if (std::hypot(e.x - e.cx, e.y - e.cy) > e.range + 1.0f) e.active = false;
}

void Game::updateVisitor(Visitor& v, float dt)
{
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    if (!v.active) {
        if (&v == &wild_) {
            // Rare: only by day, not in winter (snakes sleep), every ten
            // minutes or so, and not always then.
            if (!config_.visitors || winter_ || !daylight_) return;
            wildTimer_ -= dt;
            if (wildTimer_ <= 0.0f) {
                wildTimer_ = 420.0f + u(rng_) * 480.0f;
                if (u(rng_) < 0.6f) sendWildSnake();
            }
            return;
        }
        if (!config_.visitors || &v != &visitor_) return;
        visitorTimer_ -= dt;
        if (visitorTimer_ <= 0.0f) {
            visitorTimer_ = config_.visitorDelayMin + u(rng_) * (config_.visitorDelayMax - config_.visitorDelayMin);
            const float r = u(rng_);
            sendVisitor(r < 0.45f ? VisitorKind::Rabbit : (r < 0.78f ? VisitorKind::Deer : VisitorKind::Bear));
        }
        return;
    }
    if (v.onBoard()) v.timeOnBoard += dt;
    if (v.pause > 0.0f) {
        v.pause -= dt;
        return;
    }

    float spd = v.speed;
    // Far out in the forest: it hurries (all of it, the tail too, is that far).
    spd *= hurry(std::max(-v.pos, v.pos - static_cast<float>(v.length - 1) - static_cast<float>(v.last())));
    const int f = v.frontIndex();
    if (v.kind == VisitorKind::Rabbit && f >= 0) {
        // The rabbit runs when a snake comes close.
        const Cell c = v.path[static_cast<size_t>(f)];
        for (const SnakeState& sn : snakes_) {
            const Cell h = sn.trail.front().cell;
            if (std::abs(c.x - h.x) + std::abs(c.y - h.y) + h.z <= 3) {
                spd *= 1.8f;
                break;
            }
        }
    }
    const float next = v.pos + spd * dt;
    const int cur = static_cast<int>(std::floor(v.pos + 0.5f));
    const int nxt = static_cast<int>(std::floor(next + 0.5f));
    if (nxt > cur && nxt >= 0 && nxt <= v.last()) {
        // Animals never walk onto the snake, nor where its head goes. They
        // only come out of the forest when their way across is clear, and
        // go back if the snake is in their way for too long.
        const Cell c = v.path[static_cast<size_t>(nxt)];
        bool clear = !occ(c) && !aheadOfAHead(c);
        if (clear && nxt == 0)
            for (size_t i = 0; i < v.path.size() && (v.kind != VisitorKind::WildSnake || i < 5); ++i)
                if (occ(v.path[i])) clear = false;
        if (!clear) {
            v.pos = static_cast<float>(nxt) - 0.5f - 1e-3f;
            v.blockedFor += dt;
            // The wild snake does not turn round: it waits, its head up,
            // until the way is clear (never vanishing in view).
            if (v.kind == VisitorKind::WildSnake) return;
            if (v.blockedFor > (nxt == 0 ? 4.0f : 1.5f) && v.turns < 3) {
                // Turn back: the same way, the other way round.
                std::reverse(v.path.begin(), v.path.end());
                v.pos = static_cast<float>(v.last()) - v.pos + static_cast<float>(v.length - 1);
                std::swap(v.enterFrom, v.leaveTo);
                v.blockedFor = 0.0f;
                ++v.turns;
            }
            return;
        }
        v.blockedFor = 0.0f;
        // Stepping onto the board: its call.
        if (nxt == 0) {
            events_.visitorEnters = true;
            events_.visitorKind = v.kind;
        }
        // Stopping now and then: sniffing, looking around.
        const float chance = v.kind == VisitorKind::Rabbit ? 0.22f : (v.kind == VisitorKind::Deer ? 0.12f : (v.kind == VisitorKind::WildSnake ? 0.06f : 0.08f));
        if (u(rng_) < chance) v.pause = v.kind == VisitorKind::Rabbit ? 0.4f + u(rng_) * 0.8f : 1.0f + u(rng_) * 1.5f;
        // The wild snake takes the apple on its way.
        if (v.kind == VisitorKind::WildSnake && c == apple_ && state_ == GameState::Playing) {
            events_.wildSnakeAte = true;
            events_.wildSnakeAteAt = apple_;
            spawnApple();
        }
    }
    v.pos = next;
    // A bear passing by the apple eats it.
    if (v.kind == VisitorKind::Bear && state_ == GameState::Playing) {
        const int f = v.frontIndex();
        if (f >= 0) {
            const Cell c = v.path[static_cast<size_t>(f)];
            if (c.z == apple_.z && std::abs(c.x - apple_.x) + std::abs(c.y - apple_.y) <= 1) {
                events_.bearAteApple = true;
                events_.bearAteAt = apple_;
                spawnApple();
            }
        }
    }
    if (v.pos > static_cast<float>(v.last()) + v.approach) v.active = false;   // back in the forest
}

bool Game::groundRect(int* x0, int* x1, int* y0, int* y1) const
{
    const int W = config_.width;
    const int H = config_.height;
    *x0 = 0; *x1 = W; *y0 = 0; *y1 = H;
    if (!board_.terraced()) return true;
    for (int q = 0; q < 4; ++q) {
        const int qx0 = (q & 1) ? board_.cutX() : 0;
        const int qx1 = (q & 1) ? W : board_.cutX();
        const int qy0 = (q & 2) ? board_.cutY() : 0;
        const int qy1 = (q & 2) ? H : board_.cutY();
        if (board_.level(qx0, qy0) == 0) {
            *x0 = qx0; *x1 = qx1; *y0 = qy0; *y1 = qy1;
            return true;
        }
    }
    return false;
}

bool Game::pathAcross(Cell from, Cell to, int x0, int x1, int y0, int y1, const std::vector<uint8_t>* avoid, std::vector<Cell>* out)
{
    const int W = config_.width;
    auto ok = [&](Cell c) {
        if (c.x < x0 || c.x >= x1 || c.y < y0 || c.y >= y1) return false;
        if (!board_.walkable(c) || blk(c)) return false;
        if (avoid && (*avoid)[static_cast<size_t>(c.y * W + c.x)] && !(c == to)) return false;
        return true;
    };
    if (!ok(from) && !(from == to)) return false;
    std::vector<int> parent(static_cast<size_t>(W * config_.height), -2);
    std::vector<Cell> queue{ from };
    parent[static_cast<size_t>(from.y * W + from.x)] = -1;
    for (size_t qi = 0; qi < queue.size(); ++qi) {
        const Cell c = queue[qi];
        if (c == to) break;
        Dir order[4] = { Dir::Up, Dir::Left, Dir::Down, Dir::Right };
        std::shuffle(std::begin(order), std::end(order), rng_);
        for (Dir d : order) {
            const Cell nb = step(c, d);
            if (!ok(nb)) continue;
            int& p = parent[static_cast<size_t>(nb.y * W + nb.x)];
            if (p != -2) continue;
            p = c.y * W + c.x;
            queue.push_back(nb);
        }
    }
    if (parent[static_cast<size_t>(to.y * W + to.x)] == -2) return false;
    std::vector<Cell> path;
    for (int i = to.y * W + to.x; i != -1; i = parent[static_cast<size_t>(i)]) path.push_back(Cell{ i % W, i / W, 0 });
    std::reverse(path.begin(), path.end());
    *out = std::move(path);
    return true;
}

bool Game::sendWildSnake()
{
    if (state_ != GameState::Playing || wild_.active) return false;
    int x0, x1, y0, y1;
    if (!groundRect(&x0, &x1, &y0, &y1)) return false;
    const int W = config_.width;
    const int H = config_.height;
    std::vector<Dir> sides;
    if (x0 == 0) sides.push_back(Dir::Left);
    if (x1 == W) sides.push_back(Dir::Right);
    if (y0 == 0) sides.push_back(Dir::Down);
    if (y1 == H) sides.push_back(Dir::Up);
    if (sides.empty()) return false;
    std::shuffle(sides.begin(), sides.end(), rng_);
    const Dir in = sides[0];
    const Dir out = sides.size() > 1 ? sides[1] : sides[0];
    auto pointOn = [&](Dir side) {
        const bool alongX = side == Dir::Up || side == Dir::Down;
        const int lo = alongX ? x0 + 1 : y0 + 1;
        const int hi = std::max(lo, alongX ? x1 - 2 : y1 - 2);
        const int k = std::uniform_int_distribution<int>(lo, hi)(rng_);
        if (side == Dir::Left) return Cell{ x0, k, 0 };
        if (side == Dir::Right) return Cell{ x1 - 1, k, 0 };
        if (side == Dir::Down) return Cell{ k, y0, 0 };
        return Cell{ k, y1 - 1, 0 };
    };
    const Cell from = pointOn(in);
    const Cell to = pointOn(out);
    // It makes for the apple when the apple is on its level, then leaves
    // by another side, not over its own track.
    std::vector<Cell> path;
    const bool appleHere = apple_.z == 0 && apple_.x >= x0 && apple_.x < x1 && apple_.y >= y0 && apple_.y < y1;
    std::vector<Cell> first, second;
    if (appleHere && pathAcross(from, apple_, x0, x1, y0, y1, nullptr, &first)) {
        std::vector<uint8_t> used(static_cast<size_t>(W * H), 0);
        for (const Cell& c : first) used[static_cast<size_t>(c.y * W + c.x)] = 1;
        used[static_cast<size_t>(apple_.y * W + apple_.x)] = 0;
        if (pathAcross(apple_, to, x0, x1, y0, y1, &used, &second)) {
            path = first;
            path.insert(path.end(), second.begin() + 1, second.end());
        }
    }
    if (path.empty() && !pathAcross(from, to, x0, x1, y0, y1, nullptr, &path)) return false;
    if (path.size() < 4) return false;
    Visitor v;
    v.path = std::move(path);
    v.active = true;
    v.kind = VisitorKind::WildSnake;
    v.enterFrom = in;
    v.leaveTo = out;
    v.length = 9;
    v.approach = kOffstage + static_cast<float>(v.length);
    v.pos = -v.approach + static_cast<float>(v.length);
    v.speed = 1.9f;
    wild_ = v;
    events_.wildSnakeComing = true;
    return true;
}

void Game::updateFlood(float dt)
{
    if (!board_.terraced()) {
        flood_ = 0.0f;
        return;
    }
    // (once the downpour stops, the water goes down at once)
    downpourTime_ = downpour_ ? downpourTime_ + dt : std::max(0.0f, std::min(downpourTime_, 19.0f) - dt);
    const float before = flood_;
    // After 20 s of downpour the water rises (in about 25 s); when it stops,
    // it drains through the hollows (which stay full a while).
    if (downpourTime_ > 20.0f) flood_ = std::min(1.0f, flood_ + dt / 25.0f);
    else flood_ = std::max(0.0f, flood_ - dt / 40.0f);
    if (flood_ > 0.05f && !downpour_) water_ = std::max(water_, 1.0f);
    if (before <= 0.35f && flood_ > 0.35f) events_.floodRising = true;
    if (before > 0.35f && flood_ <= 0.35f) events_.floodGone = true;
    // The apple floats, and drifts from cell to cell.
    if (flood_ > 0.5f && flooded(apple_)) {
        driftTimer_ -= dt;
        if (driftTimer_ <= 0.0f) {
            std::uniform_real_distribution<float> u(0.0f, 1.0f);
            driftTimer_ = 2.5f + 2.0f * u(rng_);
            Dir order[4] = { Dir::Up, Dir::Left, Dir::Down, Dir::Right };
            std::shuffle(std::begin(order), std::end(order), rng_);
            for (Dir d : order) {
                const Cell n = step(apple_, d);
                if (flooded(n) && freeForItem(n) && !aheadOfAHead(n)) {
                    apple_ = n;
                    break;
                }
            }
        }
    }
}

bool Game::fishAt(Cell c) const
{
    for (const Bonus& f : fish_)
        if (f.active && f.cell == c) return true;
    return false;
}

int Game::headDistance(Cell c) const
{
    int best = 1 << 20;
    for (const SnakeState& sn : snakes_) {
        if (sn.trail.empty()) continue;
        const Cell h = sn.trail.front().cell;
        best = std::min(best, std::abs(c.x - h.x) + std::abs(c.y - h.y) + std::abs(c.z - h.z));
    }
    return best;
}

bool Game::spawnFish()
{
    // In the open water, away from the heads.
    std::vector<Cell> cells;
    for (const Cell& c : board_.nodes())
        if (flooded(c) && freeForItem(c) && headDistance(c) >= 4) cells.push_back(c);
    if (cells.empty()) return false;
    Bonus f;
    f.active = true;
    f.kind = FoodKind::Fish;
    f.cell = cells[std::uniform_int_distribution<size_t>(0, cells.size() - 1)(rng_)];
    f.from = f.cell;
    f.life = 1e9f;   // as long as the flood
    f.moveTimer = config_.fishStepTime * std::uniform_real_distribution<float>(0.3f, 1.0f)(rng_);
    f.facing = kAllDirs[std::uniform_int_distribution<int>(0, 3)(rng_)];
    fish_.push_back(f);
    return true;
}

int Game::sendFish()
{
    if (!board_.terraced() || flood_ <= 0.35f || state_ != GameState::Playing) return 0;
    while (static_cast<int>(fish_.size()) < config_.maxFish && spawnFish()) {}
    return static_cast<int>(fish_.size());
}

void Game::moveFish(Bonus& f)
{
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    const int near = headDistance(f.cell);
    const bool fleeing = near <= 3;
    if (!fleeing && u(rng_) < 0.35f) return;   // hanging in the water
    struct Option { Cell cell; Dir dir; int score; };
    std::vector<Option> options;
    for (Dir d : kAllDirs) {
        const Cell n{ f.cell.x + dirX(d), f.cell.y + dirY(d), f.cell.z };
        if (!flooded(n) || !inside(n) || occ(n) || blk(n) || n == apple_ || visitorAt(n) || aheadOfAHead(n)) continue;
        if (golden_.active && n == golden_.cell) continue;
        bool taken = false;
        for (const Bonus& o : fish_)
            if (&o != &f && o.active && (o.cell == n || o.from == n)) taken = true;
        if (taken) continue;
        options.push_back({ n, d, headDistance(n) * 4 + (d == f.facing ? 1 : 0) });
    }
    if (options.empty()) return;
    Option best = options[std::uniform_int_distribution<size_t>(0, options.size() - 1)(rng_)];
    // Fleeing: away from the head (most of the time: they panic too).
    if (fleeing && u(rng_) < 0.6f)
        for (const Option& o : options)
            if (o.score > best.score) best = o;
    f.from = f.cell;
    f.cell = best.cell;
    f.facing = best.dir;
    f.moveT = 0.0f;
}

void Game::updateFish(float dt)
{
    // The fish only live in the flood: when the water goes down, they go.
    if (!board_.terraced() || flood_ <= 0.35f || state_ != GameState::Playing) {
        fish_.clear();
        return;
    }
    fish_.erase(std::remove_if(fish_.begin(), fish_.end(), [](const Bonus& f) { return !f.active; }), fish_.end());
    // They come with the deep water, one now and then.
    if (config_.bonuses && flood_ > 0.5f && static_cast<int>(fish_.size()) < config_.maxFish) {
        fishTimer_ -= dt;
        if (fishTimer_ <= 0.0f) {
            fishTimer_ = 3.0f + 5.0f * std::uniform_real_distribution<float>(0.0f, 1.0f)(rng_);
            spawnFish();
        }
    }
    for (Bonus& f : fish_) {
        f.age += dt;
        f.moveT = std::min(1.0f, f.moveT + dt / 0.18f);   // a quick dart
        f.moveTimer -= dt;
        if (f.moveTimer <= 0.0f) {
            const bool fleeing = headDistance(f.cell) <= 3;
            f.moveTimer += config_.fishStepTime * (fleeing ? config_.fishFleeFactor : 1.0f) * std::uniform_real_distribution<float>(0.7f, 1.3f)(rng_);
            moveFish(f);
        }
        // A fish stranded on a cell no longer flooded (it should not happen).
        if (!flooded(f.cell)) f.active = false;
    }
}

bool Game::randomFreeCell(Cell* out, bool openTopOnly)
{
    std::vector<Cell> cells;
    cells.reserve(occupied_.size());
    for (const Cell& c : board_.nodes())
        if (freeForItem(c) && (!openTopOnly || board_.openTop(c))) cells.push_back(c);
    if (cells.empty()) return false;
    std::uniform_int_distribution<size_t> pick(0, cells.size() - 1);
    *out = cells[pick(rng_)];
    return true;
}

void Game::maybeSpawnBonus()
{
    if (!config_.bonuses || S().score < 3) return;
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    const float r = u(rng_);
    Bonus* b = nullptr;
    FoodKind kind = FoodKind::Golden;
    if (raining_ && !frog_.active && u(rng_) < config_.frogChance) {
        b = &frog_;
        kind = FoodKind::Frog;
    } else if (r < config_.goldenChance && !golden_.active) {
        b = &golden_;
    } else if (r >= config_.goldenChance && r < config_.goldenChance + config_.mouseChance && !mouse_.active
               && S().score >= 6) {
        b = &mouse_;
        kind = FoodKind::Mouse;
    }
    if (!b) return;
    sendBonus(kind);
}

bool Game::sendBonus(FoodKind kind)
{
    Bonus* b = kind == FoodKind::Golden ? &golden_ : kind == FoodKind::Frog ? &frog_ : kind == FoodKind::Mouse ? &mouse_
             : kind == FoodKind::Windfall ? &windfall_ : kind == FoodKind::Hedgehog ? &hedgehog_ : nullptr;
    if (!b || state_ != GameState::Playing) return false;
    // Mice and frogs stay on the ground; the golden apple may hang on a wall.
    Cell c;
    if (kind == FoodKind::Windfall) {
        // Near the edge of the board, under the trees.
        std::vector<Cell> cells;
        for (const Cell& n : board_.nodes()) {
            const int edge = std::min({ n.x, n.y, config_.width - 1 - n.x, config_.height - 1 - n.y });
            if (edge <= 1 && board_.openTop(n) && freeForItem(n)) cells.push_back(n);
        }
        if (cells.empty()) return false;
        c = cells[std::uniform_int_distribution<size_t>(0, cells.size() - 1)(rng_)];
    } else if (!randomFreeCell(&c, kind != FoodKind::Golden)) {
        return false;
    }
    *b = Bonus();
    b->active = true;
    b->kind = kind;
    b->cell = c;
    b->from = c;
    b->life = kind == FoodKind::Golden ? config_.goldenLife : kind == FoodKind::Frog ? config_.frogLife
            : kind == FoodKind::Windfall ? 25.0f : kind == FoodKind::Hedgehog ? 25.0f : config_.mouseLife;
    // Mice and frogs do not stay long: an eagle (an owl at night) comes for
    // them after a while. (They only go back into the ground if no bird
    // could come at all.)
    if (kind == FoodKind::Mouse || kind == FoodKind::Frog) {
        b->huntAt = 8.0f + 7.0f * std::uniform_real_distribution<float>(0.0f, 1.0f)(rng_);
        b->life = 60.0f;
    }
    // Out of its hole first, then a moment of surprise.
    b->moveTimer = kBurrowTime + (kind == FoodKind::Frog ? config_.frogStepTime : config_.mouseStepTime) * 1.5f;
    b->facing = kAllDirs[std::uniform_int_distribution<int>(0, 3)(rng_)];
    events_.bonusSpawned = true;
    events_.bonusKind = kind;
    events_.bonusAt = c;
    return true;
}

void Game::moveCritter(Bonus& m)
{
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    const bool frog = m.kind == FoodKind::Frog || m.kind == FoodKind::Hedgehog;   // they wander, they do not flee
    if (u(rng_) < (frog ? 0.35f : 0.2f)) return;  // sniffing around, or sitting in the rain

    // Mice run away from the head, with a bit of panic.
    const Cell head = S().trail.front().cell;
    auto distance = [&](Cell c) {
        int dx = std::abs(c.x - head.x);
        int dy = std::abs(c.y - head.y);
        if (config_.wrap) {
            dx = std::min(dx, config_.width - dx);
            dy = std::min(dy, config_.height - dy);
        }
        return dx + dy + std::abs(c.z - head.z);
    };
    struct Option { Cell cell; Dir dir; };
    Option best{ m.cell, m.facing };
    int bestScore = -1;
    std::vector<Option> options;
    std::vector<Cell> nbs;
    board_.neighbours(m.cell, nbs);
    for (const Cell& n : nbs) {
        const int dx = n.x - m.cell.x;
        const int dy = n.y - m.cell.y;
        if (std::abs(dx) + std::abs(dy) != 1) continue;   // not through the edges, not up the walls
        if (!board_.openTop(n)) continue;
        if (occ(n) || blk(n) || n == apple_ || (golden_.active && n == golden_.cell) || visitorAt(n)) continue;
        bool taken = false;
        for (const Bonus* other : { &mouse_, &frog_, &hedgehog_, &windfall_ })
            if (other != &m && other->active && (n == other->cell || n == other->from)) taken = true;
        if (taken) continue;
        if (m.kind == FoodKind::Hedgehog && aheadOfAHead(n)) continue;   // never under a head
        const Dir d = dx > 0 ? Dir::Right : dx < 0 ? Dir::Left : dy > 0 ? Dir::Up : Dir::Down;
        options.push_back({ n, d });
        const int score = distance(n) * 4 + (d == m.facing ? 1 : 0);
        if (score > bestScore) {
            bestScore = score;
            best = { n, d };
        }
    }
    if (options.empty()) return;
    // Frogs do not flee much: they hop about.
    if (u(rng_) < (frog ? 0.7f : 0.3f)) best = options[std::uniform_int_distribution<size_t>(0, options.size() - 1)(rng_)];
    m.from = m.cell;
    m.cell = best.cell;
    m.facing = best.dir;
    m.moveT = 0.0f;
}

void Game::updateBonuses(float dt)
{
    // Rocks left by lightning crumble after a while.
    for (Scorch& s : scorched_) {
        s.timeLeft -= dt;
        if (s.timeLeft <= 0.0f) {
            blk(s.cell) = 0;
            events_.scorchGone = true;
            events_.scorchGoneAt = s.cell;
        }
    }
    scorched_.erase(std::remove_if(scorched_.begin(), scorched_.end(), [](const Scorch& s) { return s.timeLeft <= 0.0f; }),
                    scorched_.end());

    updateVisitor(visitor_, dt);
    updateVisitor(fox_, dt);
    updateVisitor(wild_, dt);
    updateFlood(dt);
    updateFish(dt);
    // The fox catches up with the rabbit.
    if (fox_.active && visitor_.active && visitor_.kind == VisitorKind::Rabbit) {
        const int f = fox_.frontIndex();
        const int r = visitor_.frontIndex();
        if (f >= 0 && r >= 0 && fox_.path[static_cast<size_t>(f)] == visitor_.path[static_cast<size_t>(r)]) {
            visitor_.active = false;
            events_.foxCaught = true;
            events_.foxCaughtAt = fox_.path[static_cast<size_t>(f)];
        }
    }
    updateEagle(dt);
    updateCrow(dt);

    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    // Hedgehogs (not in winter, not in the snow), and windfalls in autumn.
    if (config_.bonuses && !hedgehog_.active && !winter_ && !snowing_) {
        hedgehogTimer_ -= dt;
        if (hedgehogTimer_ <= 0.0f) {
            hedgehogTimer_ = 45.0f + 45.0f * u(rng_);
            sendBonus(FoodKind::Hedgehog);
        }
    }
    if (config_.bonuses && !windfall_.active && autumnWind_ > 0.15f && u(rng_) < dt * autumnWind_ * 0.08f)
        if (sendBonus(FoodKind::Windfall)) events_.windfall = true;
    // Grown apple trees of the orchard drop a windfall now and then (not in
    // winter, nor in spring: the apples are not there yet).
    if (config_.bonuses && !windfall_.active && orchard_ > 0 && !winter_ && (summer_ || autumnWind_ > 0.0f)
        && u(rng_) < dt * 0.006f * static_cast<float>(std::min(orchard_, 6)))
        if (sendBonus(FoodKind::Windfall)) events_.windfall = true;

    for (Bonus* b : { &golden_, &mouse_, &frog_, &windfall_, &hedgehog_ }) {
        if (!b->active) continue;
        const bool wasOut = b->timeLeft() > kBurrowTime;
        b->age += dt;
        if (b->kind != FoodKind::Golden && b->kind != FoodKind::Windfall && wasOut && b->timeLeft() <= kBurrowTime) {
            events_.burrow = true;
            events_.burrowAt = b->cell;
        }
        b->moveT = std::min(1.0f, b->moveT + dt / 0.22f);
        if (b->age >= b->life) {
            b->active = false;
            events_.bonusGone = true;
            events_.bonusGoneKind = b->kind;
            events_.bonusGoneAt = b->cell;
            continue;
        }
        const bool critter = b->kind == FoodKind::Mouse || b->kind == FoodKind::Frog || b->kind == FoodKind::Hedgehog;
        if (critter && b->timeLeft() > kBurrowTime + 0.2f && !(b->kind == FoodKind::Hedgehog && hedgehogCurled())) {
            b->moveTimer -= dt;
            if (b->moveTimer <= 0.0f) {
                b->moveTimer += b->kind == FoodKind::Frog ? config_.frogStepTime
                              : b->kind == FoodKind::Hedgehog ? 1.8f : config_.mouseStepTime;
                moveCritter(*b);
            }
        }
    }
}

GameEvents Game::takeEvents()
{
    GameEvents e = events_;
    events_ = GameEvents();
    return e;
}

void Game::update(float dt)
{
    if (paused_) return;
    dt = std::min(dt, 0.1f);
    sinceReset_ += dt;
    stateTime_ += dt;

    if (state_ != GameState::Playing) {
        const float duration = state_ == GameState::Dying ? config_.deathDuration : config_.winDuration;
        if (autoRestart_ && stateTime_ >= duration) reset();
        return;
    }

    appleAge_ += dt;
    // The hollows fill up in the rain, and dry slowly afterwards.
    // (frozen, they stay as they are; snow melting in them fills them too)
    if (raining_ || (snowing_ && !freezing_)) water_ = std::min(1.25f, water_ + dt / 22.0f);
    else if (!freezing_) water_ = std::max(0.0f, water_ - dt / 60.0f);
    else if (water_ < 0.75f) water_ += dt / 40.0f;   // winter: thaw water freezing in the hollows
    cur_ = 0;
    updateBonuses(dt);
    for (int k = 0; k < players() && state_ == GameState::Playing; ++k) {
        cur_ = k;
        // Wading through a puddle is slow.
        // (on the ice, it slides: faster, and it cannot turn)
        const Cell headCell = S().trail.front().cell;
        const float spd = speed(k) * (onIce(headCell) ? 1.35f : inPuddle(headCell) ? 0.6f : 1.0f);
        S().progress += dt * spd;
        S().visualLength = std::min(static_cast<float>(S().length - 1), S().visualLength + dt * spd);
        while (S().progress >= 1.0f && state_ == GameState::Playing) {
            S().progress -= 1.0f;
            advance();
        }
    }
    if (loser_ >= 0) snakes_[static_cast<size_t>(loser_)].progress = 1.0f;  // frozen against the obstacle
    cur_ = 0;
}

void Game::advance()
{
    Segment& head = S().trail.front();
    const StepResult r = board_.step(poseOf(head), head.out);
    const bool grow = S().growPending > 0;
    const Cell tail = S().trail[static_cast<size_t>(S().length - 1)].cell;

    if (r.kind == StepKind::Out || blk(r.to.cell)) {
        die();
        return;
    }
    const Cell to = r.to.cell;
    if (bigAnimalAt(to)) {
        // Straight into a deer, a bear, a fox or the wild snake.
        if (wild_.active && wild_.covers(to)) events_.hitWildSnake = true;
        else events_.hitVisitor = true;
        die();
        return;
    }
    if (hedgehog_.active && to == hedgehog_.cell) {
        // Spines.
        events_.hitHedgehog = true;
        die();
        return;
    }
    // The tail leaves its cell during this very move (unless growing), so the
    // head may follow it closely.
    const bool tailLeaves = !grow && to == tail && occ(to) == cur_ + 1;
    if (occ(to) && !tailLeaves) {
        die();
        return;
    }

    if (grow) {
        ++S().length;
        --S().growPending;
    } else {
        occ(tail) = 0;
    }

    if (head.out != head.in) events_.turned = true;
    Segment s;
    s.cell = to;
    s.down = r.to.down;
    s.in = r.to.heading;
    s.out = r.to.heading;
    S().trail.push_front(s);
    occ(to) = static_cast<uint8_t>(cur_ + 1);
    if (board_.hasLadders() && s.down != Dir::Sink) events_.climbStep = true;
    if (onIce(to) && !onIce(S().trail[1].cell)) events_.slide = true;
    if (!frozen() && inPuddle(to) && !inPuddle(S().trail[1].cell)) {
        events_.splash = true;
        events_.splashAt = to;
    }

    // Keep a little history behind the tail for the rendering.
    while (static_cast<int>(S().trail.size()) > S().length + 3) S().trail.pop_back();

    ++S().steps;
    ++S().stepsSinceApple;

    FoodKind eaten = FoodKind::Apple;
    bool ate = false;
    if (visitor_.active && visitor_.kind == VisitorKind::Rabbit && visitor_.covers(to)) {
        // The rabbit (it may sit on something else to eat as well).
        visitor_.active = false;
        S().score += foodValue(FoodKind::Rabbit);
        S().growPending += foodGrowth(FoodKind::Rabbit);
        events_.ate = true;
        events_.ateAt = to;
        events_.ateKind = FoodKind::Rabbit;
        events_.snake = cur_;
    }
    if (to == apple_) {
        ate = true;
    } else if (golden_.active && to == golden_.cell) {
        ate = true;
        eaten = FoodKind::Golden;
        golden_.active = false;
    } else if (mouse_.active && to == mouse_.cell) {
        ate = true;
        eaten = FoodKind::Mouse;
        mouse_.active = false;
    } else if (frog_.active && to == frog_.cell) {
        ate = true;
        eaten = FoodKind::Frog;
        frog_.active = false;
    } else if (windfall_.active && to == windfall_.cell) {
        ate = true;
        eaten = FoodKind::Windfall;
        windfall_.active = false;
    } else if (fishAt(to)) {
        ate = true;
        eaten = FoodKind::Fish;
        for (Bonus& f : fish_)
            if (f.active && f.cell == to) f.active = false;
    }
    if (ate) {
        const int before = S().score;
        // In summer an apple left too long goes bad: it is worth nothing.
        const bool rotten = eaten == FoodKind::Apple && appleRot() >= 1.0f;
        if (rotten) events_.ateRotten = true;
        S().score += rotten ? 0 : foodValue(eaten);
        S().growPending += foodGrowth(eaten);
        ++eaten_;
        S().stepsSinceApple = 0;
        events_.ate = true;
        events_.ateAt = to;
        events_.ateKind = eaten;
        events_.snake = cur_;
        if (bestAtStart_ > 0 && before <= bestAtStart_ && S().score > bestAtStart_) events_.newBest = true;
        best_ = std::max(best_, S().score);
        if (eaten == FoodKind::Apple) {
            if (!spawnApple()) {
                state_ = GameState::Won;
                stateTime_ = 0.0f;
                events_.won = true;
                golden_.active = false;
                mouse_.active = false;
                frog_.active = false;
                return;
            }
            maybeSpawnBonus();
        }
    }

    S().trail.front().out = decideDirection();
}

void Game::die()
{
    state_ = GameState::Dying;
    stateTime_ = 0.0f;
    events_.died = true;
    events_.snake = cur_;
    loser_ = cur_;
    S().dead = true;
    S().inputQueue.clear();
    S().turnQueue.clear();
}

bool Game::spawnApple()
{
    // Uniform choice among the free cells (the original game could never put
    // the apple in the last row or column, and looped forever on a full board).
    apple_ = Cell{ -1, -1, 0 };
    if (!randomFreeCell(&apple_)) {
        // Only bonus items left on the free cells: they make room.
        golden_.active = false;
        mouse_.active = false;
        frog_.active = false;
        if (!randomFreeCell(&apple_)) return false;
    }
    appleAge_ = 0.0f;
    appleBite_ = 0.0f;
    return true;
}

Dir Game::decideDirection()
{
    const Segment& head = S().trail.front();
    // On the ice the snake slides straight on, whatever it wants.
    if (onIce(head.cell)) {
        S().plannedPath.clear();
        return head.in;
    }

    if (S().autopilot) {
        WorldView view;
        view.board = &board_;
        if (!obstacles_.empty() || !mushrooms_.empty() || !scorched_.empty()) view.blocked = blocked_;
        // The other snake: its body frees itself as it moves on (at its own
        // speed), and the cell its head goes to is taken. The other cells its
        // head could go to are avoided too, when that leaves a way out.
        std::vector<int> risky;
        for (int k = 0; k < players(); ++k) {
            if (k == cur_) continue;
            const SnakeState& o = snakes_[static_cast<size_t>(k)];
            if (view.freeAfter.empty()) view.freeAfter.assign(occupied_.size(), 0);
            const float ratio = speed(cur_) / std::max(0.1f, speed(k));
            for (int i = 0; i < o.length; ++i) {
                const int moves = static_cast<int>(std::ceil(static_cast<float>(o.length - i + o.growPending) * ratio)) + 1;
                int& f = view.freeAfter[static_cast<size_t>(index(o.trail[static_cast<size_t>(i)].cell))];
                f = std::max(f, moves);
            }
            if (view.blocked.empty()) view.blocked = blocked_;
            const StepResult r = board_.step(poseOf(o.trail.front()), o.trail.front().out);
            if (r.kind != StepKind::Out) view.blocked[static_cast<size_t>(index(r.to.cell))] = 1;
            for (Dir d : kAllDirs3) {
                if (!isPerpendicular(d, o.trail.front().down) || isOpposite(d, o.trail.front().in)) continue;
                const StepResult r2 = board_.step(Pose{ o.trail.front().cell, o.trail.front().down, d }, d);
                if (r2.kind != StepKind::Out) risky.push_back(index(r2.to.cell));
            }
        }
        view.body.reserve(static_cast<size_t>(S().length));
        for (int i = 0; i < S().length; ++i) view.body.push_back(S().trail[static_cast<size_t>(i)].cell);
        view.growPending = S().growPending;
        view.foods.push_back(Food{ apple_, foodGrowth(FoodKind::Apple), foodValue(FoodKind::Apple) });
        for (const Bonus* b : { &golden_, &mouse_, &frog_ })
            if (b->active) view.foods.push_back(Food{ b->cell, foodGrowth(b->kind), foodValue(b->kind) });
        // On the ice it would slide: it keeps off it.
        if (frozen()) {
            if (view.blocked.empty()) view.blocked = blocked_;
            for (const Cell& c : board_.nodes())
                if (onIce(c)) view.blocked[static_cast<size_t>(index(c))] = 1;
        }
        if (hedgehog_.active) {
            if (view.blocked.empty()) view.blocked = blocked_;
            for (const Cell& c : { hedgehog_.cell, hedgehog_.from }) view.blocked[static_cast<size_t>(index(c))] = 1;
        }
        if (windfall_.active) view.foods.push_back(Food{ windfall_.cell, 1, 1 });
        // A fish close by is worth a detour (it flees: not from afar).
        for (const Bonus& f : fish_)
            if (f.active && std::abs(f.cell.x - head.cell.x) + std::abs(f.cell.y - head.cell.y) + std::abs(f.cell.z - head.cell.z)
                                <= config_.fishChaseDistance)
                view.foods.push_back(Food{ f.cell, foodGrowth(FoodKind::Fish), foodValue(FoodKind::Fish) });
        // Animals from the forest: the rabbit is food, the deer, the bear and
        // the fox are kept away from (where they are, and where they go next).
        for (const Visitor* vp : { &visitor_, &fox_, &wild_ }) {
        const Visitor& v = *vp;
        if (v.active && v.pos > -2.0f) {
            const int f = static_cast<int>(std::floor(v.pos + 0.5f));
            if (v.kind == VisitorKind::Rabbit) {
                if (v.frontIndex() >= 0)
                    view.foods.push_back(Food{ v.path[static_cast<size_t>(f)], foodGrowth(FoodKind::Rabbit), foodValue(FoodKind::Rabbit) });
            } else {
                if (view.blocked.empty()) view.blocked = blocked_;
                for (int i = f - v.length + 1; i <= f + 2; ++i)
                    if (i >= 0 && i <= v.last()) view.blocked[static_cast<size_t>(index(v.path[static_cast<size_t>(i)]))] = 1;
            }
        }
        }
        view.head = Pose{ head.cell, head.down, head.in };

        AutopilotDecision decision;
        if (!risky.empty()) {
            WorldView careful = view;
            for (int id : risky) careful.blocked[static_cast<size_t>(id)] = 1;
            decision = pilot_.decide(careful, S().stepsSinceApple);
            if (decision.kind == AutopilotDecision::Kind::Desperate || decision.kind == AutopilotDecision::Kind::Survive)
                decision = pilot_.decide(view, S().stepsSinceApple);
        } else {
            decision = pilot_.decide(view, S().stepsSinceApple);
        }
        S().plannedPath = std::move(decision.path);
        S().plannedKind = decision.kind;
        return decision.dir;
    }

    S().plannedPath.clear();
    if (!S().turnQueue.empty()) {
        const int side = S().turnQueue.front();
        S().turnQueue.pop_front();
        return turned(head.in, head.down, side);
    }
    while (!S().inputQueue.empty()) {
        const Dir d = Board::mapInput(S().inputQueue.front(), head.down);
        S().inputQueue.pop_front();
        if (S().length > 1 && isOpposite(d, head.in)) continue;
        return d;
    }
    return head.in;  // keep going straight
}

bool Game::checkInvariants(std::string* why) const
{
    auto fail = [why](const std::string& msg) {
        if (why) *why = msg;
        return false;
    };

    int total = 0;
    for (int k = 0; k < players(); ++k) {
        const SnakeState& sn = snakes_[static_cast<size_t>(k)];
        total += sn.length;
        if (static_cast<int>(sn.trail.size()) < sn.length) return fail("trail shorter than the snake");
        for (int i = 0; i < sn.length; ++i) {
            const Segment& s = sn.trail[static_cast<size_t>(i)];
            if (!inside(s.cell)) return fail("segment outside of the board");
            if (occ(s.cell) != k + 1) return fail("segment on a free cell (or on the other snake)");
            if (!isPerpendicular(s.in, s.down) || !isPerpendicular(s.out, s.down))
                return fail("segment not moving along its surface");
            const Cell support = step(s.cell, s.down);
            if (!board_.solid(support) && support.z >= 0) return fail("segment lying on nothing");
            for (int j = i + 1; j < sn.length; ++j)
                if (sn.trail[static_cast<size_t>(j)].cell == s.cell) return fail("snake overlaps itself");
            if (state_ == GameState::Playing && visitorAt(s.cell)) return fail("animal on the snake");
            if (state_ == GameState::Playing && hedgehog_.active && hedgehog_.cell == s.cell) return fail("snake on a hedgehog");
            if (blk(s.cell)) return fail("snake on a rock, a mushroom or a scorched cell");
        }
        for (size_t i = 0; i + 1 < sn.trail.size(); ++i) {
            const Segment& a = sn.trail[i];
            const Segment& b = sn.trail[i + 1];
            const StepResult r = board_.step(poseOf(b), b.out);
            if (r.kind == StepKind::Out || r.to.cell != a.cell) return fail("trail is not continuous");
            if (r.to.heading != a.in || r.to.down != a.down) return fail("entry direction differs from previous exit");
        }
        if (sn.length > 1 && isOpposite(sn.trail.front().out, sn.trail.front().in))
            return fail("head is about to reverse");
    }
    int count = 0;
    for (uint8_t o : occupied_) count += o ? 1 : 0;
    if (count != total) return fail("occupancy count differs from the snake lengths");

    if (state_ == GameState::Playing && occ(apple_)) return fail("apple under the snake");
    if (state_ == GameState::Playing && blk(apple_)) return fail("apple on a rock");
    for (const Cell& o : mushrooms_)
        if (!blk(o)) return fail("mushroom not blocking");
    for (const Scorch& sc : scorched_)
        if (!blk(sc.cell)) return fail("scorched cell not blocking");
    for (const Bonus* b : { &golden_, &mouse_, &frog_ }) {
        if (!b->active || state_ != GameState::Playing) continue;
        if (!inside(b->cell) || blk(b->cell)) return fail("bonus on a rock or outside");
        if (occ(b->cell)) return fail("bonus under the snake");
        if (b->cell == apple_) return fail("bonus on the apple");
    }
    return true;
}

} // namespace snake
