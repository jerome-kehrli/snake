// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================
#include "game/autopilot.h"

#include <algorithm>
#include <deque>

namespace snake {

namespace {

constexpr int kUnreached = -1;

// After how many steps each cell becomes free: 0 means free now, body cells
// become free when the tail leaves them.
constexpr int kNever = 1 << 28;

// The surfaces a snake can lie against, as a small index.
int downIndex(Dir d)
{
    switch (d) {
    case Dir::Up: return 1;
    case Dir::Left: return 2;
    case Dir::Down: return 3;
    case Dir::Right: return 4;
    default: return 0;
    }
}
constexpr int kDowns = 5;

struct TimedGrid
{
    const Board* board;
    std::vector<int> freeAt;

    explicit TimedGrid(const WorldView& w)
        : board(w.board), freeAt(static_cast<size_t>(w.board->nodeCount()), 0)
    {
        if (!w.blocked.empty())
            for (size_t i = 0; i < freeAt.size(); ++i)
                if (w.blocked[i]) freeAt[i] = kNever;
        if (!w.freeAfter.empty())
            for (size_t i = 0; i < freeAt.size(); ++i) freeAt[i] = std::max(freeAt[i], w.freeAfter[i]);
        const int len = static_cast<int>(w.body.size());
        for (int i = 0; i < len; ++i) {
            // Segment i is left after (len - i) moves, delayed while growing.
            const int id = board->id(w.body[static_cast<size_t>(i)]);
            if (id >= 0) freeAt[static_cast<size_t>(id)] = len - i + w.growPending;
        }
    }

    int index(Cell c) const { return board->id(c); }
    // Can the head enter cell c during move number t (t >= 1)?
    bool enterable(Cell c, int t) const
    {
        const int id = board->id(c);
        return id >= 0 && freeAt[static_cast<size_t>(id)] <= t;
    }
};

// Breadth first search over the poses of the head (a cell, and what the head
// lies against there), honouring the time at which body cells become free.
// Going straight on is tried first, which makes paths keep straight.
struct BfsResult
{
    std::vector<int> dist;       // per state
    std::vector<int> parent;     // per state
    std::vector<Pose> pose;      // per state
    std::vector<int> best;       // per cell: the state reached first
    int reachedCount = 0;        // cells
};

BfsResult bfs(const TimedGrid& grid, const Pose& start)
{
    const Board& b = *grid.board;
    BfsResult r;
    const size_t cells = static_cast<size_t>(b.nodeCount());
    r.dist.assign(cells * kDowns, kUnreached);
    r.parent.assign(cells * kDowns, -1);
    r.pose.assign(cells * kDowns, Pose());
    r.best.assign(cells, -1);

    auto stateOf = [&](const Pose& p) { return b.id(p.cell) * kDowns + downIndex(p.down); };
    const int s0 = stateOf(start);
    if (s0 < 0) return r;
    r.dist[static_cast<size_t>(s0)] = 0;
    r.pose[static_cast<size_t>(s0)] = start;
    r.best[static_cast<size_t>(b.id(start.cell))] = s0;
    std::deque<int> queue{ s0 };

    while (!queue.empty()) {
        const int s = queue.front();
        queue.pop_front();
        const Pose p = r.pose[static_cast<size_t>(s)];
        const int t = r.dist[static_cast<size_t>(s)];
        Dir order[4];
        int n = 0;
        order[n++] = p.heading;
        for (Dir d : kAllDirs3)
            if (n < 4 && isPerpendicular(d, p.down) && d != p.heading && d != opposite(p.heading)) order[n++] = d;
        if (n < 4) order[n++] = opposite(p.heading);
        for (int i = 0; i < n; ++i) {
            const StepResult step = b.step(p, order[i]);
            if (step.kind == StepKind::Out) continue;
            if (!grid.enterable(step.to.cell, t + 1)) continue;
            const int ns = stateOf(step.to);
            if (r.dist[static_cast<size_t>(ns)] != kUnreached) continue;
            r.dist[static_cast<size_t>(ns)] = t + 1;
            r.parent[static_cast<size_t>(ns)] = s;
            r.pose[static_cast<size_t>(ns)] = step.to;
            int& best = r.best[static_cast<size_t>(b.id(step.to.cell))];
            if (best < 0) {
                best = ns;
                ++r.reachedCount;
            }
            queue.push_back(ns);
        }
    }
    return r;
}

int distTo(const TimedGrid& grid, const BfsResult& r, Cell c)
{
    const int id = grid.index(c);
    if (id < 0) return kUnreached;
    const int s = r.best[static_cast<size_t>(id)];
    return s < 0 ? kUnreached : r.dist[static_cast<size_t>(s)];
}

// The poses from the head (excluded) to the target (included).
std::vector<Pose> buildPath(const TimedGrid& grid, const BfsResult& r, Cell target)
{
    std::vector<Pose> path;
    const int id = grid.index(target);
    if (id < 0) return path;
    int s = r.best[static_cast<size_t>(id)];
    if (s < 0) return path;
    while (r.parent[static_cast<size_t>(s)] != -1) {
        path.push_back(r.pose[static_cast<size_t>(s)]);
        s = r.parent[static_cast<size_t>(s)];
    }
    std::reverse(path.begin(), path.end());
    return path;
}

std::vector<Cell> cellsOf(const std::vector<Pose>& path)
{
    std::vector<Cell> cells;
    cells.reserve(path.size());
    for (const Pose& p : path) cells.push_back(p.cell);
    return cells;
}

// The world after the snake followed `path`, growing by `growAtEnd` cells
// because of what it eats at the end.
WorldView simulate(const WorldView& w, const std::vector<Pose>& path, int growAtEnd)
{
    WorldView out = w;
    const int k = static_cast<int>(path.size());
    const int grown = std::min(w.growPending, k);
    const size_t newLen = w.body.size() + static_cast<size_t>(grown);

    std::vector<Cell> body;
    body.reserve(newLen);
    for (int i = k - 1; i >= 0 && body.size() < newLen; --i) body.push_back(path[static_cast<size_t>(i)].cell);
    for (size_t i = 0; i < w.body.size() && body.size() < newLen; ++i) body.push_back(w.body[i]);

    out.body = std::move(body);
    out.growPending = std::max(0, w.growPending - k) + growAtEnd;
    if (!path.empty()) out.head = path.back();
    return out;
}

int freeCells(const WorldView& w)
{
    int n = w.board->nodeCount();
    for (uint8_t b : w.blocked) n -= b ? 1 : 0;
    return n;
}

// Can the snake still reach its own tail? Then it can always escape by
// following it, whatever happens.
bool canReachTail(const WorldView& w, int* distance = nullptr)
{
    if (static_cast<int>(w.body.size()) >= freeCells(w)) return true;  // board full: won
    if (w.body.size() < 2) return true;
    TimedGrid grid(w);
    BfsResult r = bfs(grid, w.head);
    const int d = distTo(grid, r, w.body.back());
    if (distance) *distance = d;
    return d != kUnreached;
}

int growOf(const WorldView& w, Cell c)
{
    for (const Food& f : w.foods)
        if (f.cell == c) return f.grow;
    return 0;
}

} // namespace

AutopilotDecision Autopilot::decide(const WorldView& world, int stepsSinceLastApple) const
{
    AutopilotDecision decision;
    decision.dir = world.head.heading;
    const Board& board = *world.board;

    TimedGrid grid(world);

    // 1. Shortest path to some food, if it is safe. Bonus items are worth a
    //    small detour.
    BfsResult fromHead = bfs(grid, world.head);
    struct Candidate { size_t food; int cost; };
    std::vector<Candidate> candidates;
    for (size_t i = 0; i < world.foods.size(); ++i) {
        const int d = distTo(grid, fromHead, world.foods[i].cell);
        if (d == kUnreached) continue;
        candidates.push_back({ i, d - 3 * (world.foods[i].value - 1) });
    }
    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const Candidate& a, const Candidate& b) { return a.cost < b.cost; });
    for (const Candidate& c : candidates) {
        const Food& food = world.foods[c.food];
        std::vector<Pose> path = buildPath(grid, fromHead, food.cell);
        if (path.empty()) continue;
        WorldView after = simulate(world, path, food.grow);
        const bool stuckForAges = c.food == 0 && stepsSinceLastApple > 4 * board.nodeCount();
        if (canReachTail(after) || stuckForAges) {
            // The way out of the head cell that leads to the first pose.
            for (Dir d : kAllDirs3) {
                if (!isPerpendicular(d, world.head.down)) continue;
                const StepResult s = board.step(world.head, d);
                if (s.kind != StepKind::Out && s.to.cell == path.front().cell && s.to.down == path.front().down) {
                    decision.dir = d;
                    break;
                }
            }
            decision.path = cellsOf(path);
            decision.kind = AutopilotDecision::Kind::Apple;
            return decision;
        }
    }

    // The moves possible right now.
    struct Move { Dir dir; Pose to; };
    std::vector<Move> moves;
    for (Dir d : kAllDirs3) {
        if (!isPerpendicular(d, world.head.down)) continue;
        if (world.body.size() > 1 && isOpposite(d, world.head.heading)) continue;
        const StepResult s = board.step(world.head, d);
        if (s.kind == StepKind::Out || !grid.enterable(s.to.cell, 1)) continue;
        moves.push_back({ d, s.to });
    }

    // 2. No safe path to any food: take the safe move that keeps the snake
    //    as far as possible from its tail, to stall while the body moves.
    int bestScore = -1;
    for (const Move& m : moves) {
        WorldView after = simulate(world, { m.to }, growOf(world, m.to.cell));
        int dist = 0;
        if (!canReachTail(after, &dist)) continue;
        const int score = dist * 4 + (m.dir == world.head.heading ? 1 : 0);
        if (score > bestScore) {
            bestScore = score;
            decision.dir = m.dir;
            decision.kind = AutopilotDecision::Kind::FollowTail;
            TimedGrid g2(after);
            BfsResult r2 = bfs(g2, after.head);
            decision.path = cellsOf(buildPath(g2, r2, after.body.back()));
            decision.path.insert(decision.path.begin(), m.to.cell);
        }
    }
    if (bestScore >= 0) return decision;

    // 3. Trapped: go where there is the most room.
    int bestRoom = -1;
    for (const Move& m : moves) {
        WorldView after = simulate(world, { m.to }, growOf(world, m.to.cell));
        TimedGrid g2(after);
        const int room = bfs(g2, m.to).reachedCount * 2 + (m.dir == world.head.heading ? 1 : 0);
        if (room > bestRoom) {
            bestRoom = room;
            decision.dir = m.dir;
            decision.kind = AutopilotDecision::Kind::Survive;
            decision.path = { m.to.cell };
        }
    }
    if (bestRoom >= 0) return decision;

    // 4. Nothing works: the end is near. Keep going straight.
    decision.kind = AutopilotDecision::Kind::Desperate;
    decision.path.clear();
    return decision;
}

} // namespace snake
