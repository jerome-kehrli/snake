// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================
#include "game/board.h"

#include <algorithm>

namespace snake {

namespace {

unsigned g_revision = 0;

} // namespace

void Board::makeFlat(int width, int height, bool wrap)
{
    width_ = width;
    height_ = height;
    wrap_ = wrap;
    terraced_ = false;
    ladderMode_ = false;
    ladders_.clear();
    cutX_ = width / 2;
    cutY_ = height / 2;
    levels_.assign(static_cast<size_t>(width * height), 0);
    buildNodes();
}

void Board::makeTerraced(int width, int height, std::mt19937& rng, bool ladders)
{
    width_ = width;
    height_ = height;
    wrap_ = false;
    terraced_ = true;
    ladderMode_ = ladders;
    ladders_.clear();

    auto cut = [&rng](int n) {
        const int lo = std::max(3, (n * 3 + 5) / 10);
        const int hi = std::min(n - 3, (n * 7 + 5) / 10);
        return std::uniform_int_distribution<int>(lo, std::max(lo, hi))(rng);
    };
    cutX_ = cut(width);
    cutY_ = cut(height);

    // One rectangle stays on the ground, the three others are raised, each
    // to its own level, in steps of about 2 cells on the usual board (a
    // cell of randomness on top).
    const float gap = static_cast<float>(width) / 8.0f;
    int quad[4] = { 0, 0, 0, 0 };
    for (int i = 1; i < 4; ++i)
        quad[i] = static_cast<int>(static_cast<float>(i) * gap) + std::uniform_int_distribution<int>(0, 1)(rng);
    std::shuffle(std::begin(quad), std::end(quad), rng);

    levels_.assign(static_cast<size_t>(width * height), 0);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            levels_[static_cast<size_t>(y * width + x)] = quad[(x >= cutX_ ? 1 : 0) + (y >= cutY_ ? 2 : 0)];

    if (ladders) {
        // Two ladders on each wall, at random places, not at its very ends.
        auto wall = [&](bool alongY, int from, int to) {
            // The wall runs along y (on the x cut) or along x (on the y cut).
            const int a0 = alongY ? cutX_ - 1 : from;
            const int b0 = alongY ? from : cutY_ - 1;
            const int la = level(a0, b0);
            const int lb = alongY ? level(cutX_, from) : level(from, cutY_);
            if (la == lb) return;
            const int n = to - from;
            const int lo = n >= 4 ? from + 1 : from;
            const int hi = n >= 4 ? to - 2 : to - 1;
            std::vector<int> spots;
            for (int i = lo; i <= hi; ++i) spots.push_back(i);
            std::shuffle(spots.begin(), spots.end(), rng);
            std::vector<int> chosen;
            for (int s : spots) {
                bool apart = true;
                for (int c : chosen)
                    if (std::abs(c - s) < 2) apart = false;
                if (apart) chosen.push_back(s);
                if (chosen.size() == 2) break;
            }
            for (int s : chosen) {
                Ladder l;
                if (alongY) {
                    l.x = la < lb ? cutX_ - 1 : cutX_;
                    l.y = s;
                    l.toward = la < lb ? Dir::Right : Dir::Left;
                } else {
                    l.x = s;
                    l.y = la < lb ? cutY_ - 1 : cutY_;
                    l.toward = la < lb ? Dir::Up : Dir::Down;
                }
                l.bottom = std::min(la, lb);
                l.top = std::max(la, lb);
                ladders_.push_back(l);
            }
        };
        wall(true, 0, cutY_);
        wall(true, cutY_, height);
        wall(false, 0, cutX_);
        wall(false, cutX_, width);
    }
    buildNodes();
}

bool Board::ladderAt(int x, int y, Dir toward) const
{
    for (const Ladder& l : ladders_)
        if (l.x == x && l.y == y && l.toward == toward) return true;
    return false;
}

void Board::buildNodes()
{
    revision_ = ++g_revision;
    maxLevel_ = 0;
    for (int l : levels_) maxLevel_ = std::max(maxLevel_, l);
    index_.assign(static_cast<size_t>(width_ * height_ * (maxLevel_ + 1)), -1);
    nodes_.clear();
    for (int z = 0; z <= maxLevel_; ++z)
        for (int y = 0; y < height_; ++y)
            for (int x = 0; x < width_; ++x) {
                const Cell c{ x, y, z };
                if (z < level(x, y)) continue;   // inside the ground
                if (z != level(x, y) && !againstWall(c)) continue;  // in the air
                if (ladderMode_ && z != level(x, y)) {
                    // Half 3D: only the cells of a ladder, on the walls.
                    bool onLadder = false;
                    for (Dir d : kAllDirs)
                        if (solid(snake::step(c, d)) && ladderAt(x, y, d)) onLadder = true;
                    if (!onLadder) continue;
                }
                index_[static_cast<size_t>((z * height_ + y) * width_ + x)] = static_cast<int>(nodes_.size());
                nodes_.push_back(c);
            }
}

bool Board::againstWall(Cell c) const
{
    for (Dir d : kAllDirs)
        if (solid(snake::step(c, d))) return true;
    return false;
}

Dir Board::primaryDown(Cell c) const
{
    if (solid(snake::step(c, Dir::Sink)) || c.z == 0) return Dir::Sink;
    for (Dir d : kAllDirs)
        if (solid(snake::step(c, d))) return d;
    return Dir::Sink;
}

StepResult Board::step(const Pose& p, Dir d) const
{
    StepResult r;
    const Cell v = p.cell;
    const Cell a = forward(v, d);
    if (!insideXY(a)) return r;   // the outer wall
    // Half 3D: on a ladder the snake only goes up and down.
    if (ladderMode_ && p.down != Dir::Sink && (!isVertical(d) || !ladderAt(v.x, v.y, p.down))) return r;

    if (solid(a)) {
        // A wall ahead: the snake now lies against it and goes on away from
        // the surface it was on (up the wall, or along the floor).
        const Dir down = d;
        const Dir heading = opposite(p.down);
        const Cell b = forward(v, heading);
        if (!insideXY(b) || solid(b)) return r;
        // Half 3D: climbing only where there is a ladder.
        if (ladderMode_ && p.down == Dir::Sink && !ladderAt(v.x, v.y, d)) return r;
        const Cell beyond = snake::step(b, down);
        if (solid(beyond)) {
            r.to = Pose{ b, down, heading };
            r.kind = StepKind::Concave;
        } else {
            // The wall was only one cell high: over its top at once.
            r.to = Pose{ beyond, p.down, d };
            r.kind = StepKind::ConcaveConvex;
        }
    } else {
        const Cell below = snake::step(a, p.down);
        if (solid(below) || (p.down == Dir::Sink && below.z < 0)) {
            r.to = Pose{ a, p.down, d };
            r.kind = StepKind::Flat;
        } else {
            // Nothing under the snake any more: around the edge. In half 3D
            // the snake falls (crashes) where there is no ladder down.
            if (ladderMode_ && p.down == Dir::Sink && !ladderAt(below.x, below.y, opposite(d))) return r;
            r.to = Pose{ below, opposite(d), p.down };
            r.kind = StepKind::Convex;
        }
    }
    if (!walkable(r.to.cell)) {
        r.kind = StepKind::Out;
        return r;
    }
    return r;
}

Dir Board::mapInput(Dir key, Dir down)
{
    if (down == Dir::Sink || down == Dir::Rise || isVertical(key)) return key;
    if (key == down) return Dir::Rise;
    if (key == opposite(down)) return Dir::Sink;
    return key;
}

void Board::neighbours(Cell c, std::vector<Cell>& out) const
{
    out.clear();
    for (Dir down : kAllDirs3) {
        if (down == Dir::Rise) continue;
        const Cell s = snake::step(c, down);
        if (!(solid(s) || (down == Dir::Sink && s.z < 0 && insideXY(c)))) continue;
        for (Dir d : kAllDirs3) {
            if (d == down || isOpposite(d, down)) continue;
            const StepResult r = step(Pose{ c, down, d }, d);
            if (r.kind == StepKind::Out) continue;
            if (std::find(out.begin(), out.end(), r.to.cell) == out.end()) out.push_back(r.to.cell);
        }
    }
}

Pose Board::startPose(int length, int slot, int snakes) const
{
    if (!terraced_) {
        if (snakes < 2) return Pose{ Cell{ width_ / 2, height_ / 2, 0 }, Dir::Sink, Dir::Up };
        if (slot == 0) return Pose{ Cell{ width_ / 3, height_ / 2, 0 }, Dir::Sink, Dir::Up };
        return Pose{ Cell{ width_ - 1 - width_ / 3, height_ / 2 - 1, 0 }, Dir::Sink, Dir::Down };
    }
    // The largest of the four rectangles (the second largest for the second snake).
    struct Rect { int x0, x1, y0, y1, area; };
    std::vector<Rect> rects;
    for (int q = 0; q < 4; ++q) {
        Rect r;
        r.x0 = (q & 1) ? cutX_ : 0;
        r.x1 = (q & 1) ? width_ : cutX_;
        r.y0 = (q & 2) ? cutY_ : 0;
        r.y1 = (q & 2) ? height_ : cutY_;
        r.area = (r.x1 - r.x0) * (r.y1 - r.y0);
        rects.push_back(r);
    }
    std::stable_sort(rects.begin(), rects.end(), [](const Rect& a, const Rect& b) { return a.area > b.area; });
    const Rect& r = rects[0];
    if (snakes < 2) {
        const int x = (r.x0 + r.x1) / 2;
        const int y = std::min(r.y1 - 1, r.y0 + std::max(length - 1, (r.y1 - r.y0) / 2));
        return Pose{ Cell{ x, y, level(x, y) }, Dir::Sink, Dir::Up };
    }
    // Two snakes: on the same level, in the largest rectangle, placed the
    // same way (each one is the other turned half round its centre).
    const int xa = r.x0 + (r.x1 - r.x0) / 3;
    const int ya = std::min(r.y1 - 1, r.y0 + std::max(length - 1, (r.y1 - r.y0) / 2 - 1));
    if (slot == 0) return Pose{ Cell{ xa, ya, level(xa, ya) }, Dir::Sink, Dir::Up };
    const int xb = r.x0 + r.x1 - 1 - xa;
    const int yb = r.y0 + r.y1 - 1 - ya;
    return Pose{ Cell{ xb, yb, level(xb, yb) }, Dir::Sink, Dir::Down };
}

} // namespace snake
