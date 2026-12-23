#include "mm_solid.h"

#include <algorithm>
#include <cmath>

namespace prk::minimap::solid {

namespace {

constexpr int kSub = 4;            // cells a tile's side (0.5 m)
constexpr float kLevel = 0.2f;     // metres
constexpr int kHead = 8;           // levels of room above the floor to stand (1.6 m)
constexpr int kStep = 4;           // levels from a tile's floor that still are on it (0.8 m)
constexpr int kMaxWords = 10;      // 64 levels each (128 m)
constexpr int kCellsToWalk = 5;    // of a tile's 16, for it to be room
constexpr float kLeastShare = 0.2f; // less of the floor than this within reach: not believed

struct Clip {
    Point p[12];
    int n = 0;
};

// The part of a polygon with coordinate `axis` (0 = x, 2 = z) on the side `sign` of `at`.
void Cut(const Clip& in, Clip* out, int axis, float at, float sign)
{
    out->n = 0;
    for (int k = 0; k < in.n; ++k) {
        const Point &a = in.p[k], &b = in.p[(k + 1) % in.n];
        const float da = ((axis ? a.z : a.x) - at) * sign, db = ((axis ? b.z : b.x) - at) * sign;
        if (da >= 0.0f && out->n < 12)
            out->p[out->n++] = a;
        if ((da >= 0.0f) != (db >= 0.0f) && out->n < 12) {
            const float t = da / (da - db);
            out->p[out->n++] = Point{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
        }
    }
}

class Cells {
public:
    Cells(int w, int h, float base, int words) : w_(w), h_(h), words_(words), base_(base), bits_(static_cast<size_t>(w) * h * words, 0) {}

    int Levels() const { return words_ * 64; }
    int LevelOf(float y) const { return static_cast<int>(std::floor((y - base_) / kLevel)); }
    bool Solid(int cell, int level) const
    {
        return level >= 0 && level < Levels() && (bits_[static_cast<size_t>(cell) * words_ + level / 64] >> (level % 64) & 1);
    }
    void Fill(int cell, int from, int to)
    {
        for (int l = std::max(from, 0); l <= std::min(to, Levels() - 1); ++l)
            bits_[static_cast<size_t>(cell) * words_ + l / 64] |= 1ull << (l % 64);
    }
    // A triangle in cells (x, z) and metres (y): every cell it touches, from its lowest to its highest point there.
    void Add(const Point (&t)[3])
    {
        constexpr float kEdge = 0.02f; // (a wall right between two cells is in both)
        const auto [y0, y1] = std::minmax({t[0].y, t[1].y, t[2].y});
        if (y1 < base_ || y0 > base_ + Levels() * kLevel)
            return;
        const auto [x0, x1] = std::minmax({t[0].x, t[1].x, t[2].x});
        const auto [z0, z1] = std::minmax({t[0].z, t[1].z, t[2].z});
        const int i0 = std::max(0, static_cast<int>(std::floor(x0 - kEdge))), i1 = std::min(w_ - 1, static_cast<int>(std::floor(x1 + kEdge)));
        const int j0 = std::max(0, static_cast<int>(std::floor(z0 - kEdge))), j1 = std::min(h_ - 1, static_cast<int>(std::floor(z1 + kEdge)));
        Clip all, half, row, part, cell;
        all.p[0] = t[0], all.p[1] = t[1], all.p[2] = t[2];
        all.n = 3;
        for (int j = j0; j <= j1; ++j) {
            Cut(all, &half, 2, j - kEdge, 1.0f);
            Cut(half, &row, 2, j + 1 + kEdge, -1.0f);
            if (!row.n)
                continue;
            for (int i = i0; i <= i1; ++i) {
                Cut(row, &part, 0, i - kEdge, 1.0f);
                Cut(part, &cell, 0, i + 1 + kEdge, -1.0f);
                if (!cell.n)
                    continue;
                float lo = cell.p[0].y, hi = lo;
                for (int k = 1; k < cell.n; ++k) {
                    lo = std::min(lo, cell.p[k].y);
                    hi = std::max(hi, cell.p[k].y);
                }
                Fill(j * w_ + i, LevelOf(lo), LevelOf(hi));
            }
        }
    }
    // The places to stand in a cell: solid, with room above. `level` the solid's, `top` the next solid's above it.
    struct Place {
        int level, top;
    };
    void Stands(int cell, std::vector<Place>* out) const
    {
        out->clear();
        int free = Levels(); // (open above the top)
        for (int l = Levels() - 1; l >= 0; --l) {
            if (!Solid(cell, l)) {
                ++free;
                continue;
            }
            if (free >= kHead)
                out->push_back(Place{l, l + free + 1});
            free = 0;
        }
    }

private:
    int w_, h_, words_;
    float base_;
    std::vector<uint64_t> bits_;
};

} // namespace

std::vector<uint8_t> Walk(const Shape& s)
{
    std::vector<uint8_t> out(s.floor.size());
    for (size_t t = 0; t < out.size(); ++t)
        out[t] = s.floor[t] ? kWalk : 0;
    const float len2 = s.stepI.x * s.stepI.x + s.stepI.z * s.stepI.z;
    if (s.w <= 0 || s.h <= 0 || s.floor.size() != static_cast<size_t>(s.w) * s.h || s.height.size() != (static_cast<size_t>(s.w) + 1) * (s.h + 1) || len2 <= 0.0f)
        return out;
    auto corner = [&](int i, int j) { return s.height[static_cast<size_t>(j) * (s.w + 1) + i]; };
    float low = 1e9f, high = -1e9f;
    int floors = 0;
    for (size_t t = 0; t < s.floor.size(); ++t)
        if (s.floor[t]) {
            const float y = corner(static_cast<int>(t % s.w), static_cast<int>(t / s.w));
            low = std::min(low, y);
            high = std::max(high, y);
            ++floors;
        }
    if (!floors)
        return out;
    for (const Point& p : s.mesh) // (all the way up to the roof)
        high = std::max(high, p.y);
    const int w = s.w * kSub, h = s.h * kSub;
    const float base = low - 4.0f; // (stairs and pits of the mesh's own go below the floor)
    Cells cells(w, h, base, std::clamp(static_cast<int>((high + 1.0f - base) / kLevel / 64.0f) + 1, 1, kMaxWords));
    for (size_t k = 0; k + 2 < s.mesh.size(); k += 3) {
        Point t[3];
        for (int c = 0; c < 3; ++c) {
            const float dx = s.mesh[k + c].x - s.origin.x, dz = s.mesh[k + c].z - s.origin.z;
            t[c] = Point{((dx * s.stepI.x + dz * s.stepI.z) / len2 + 0.5f) * kSub, s.mesh[k + c].y,
                         ((dx * s.stepJ.x + dz * s.stepJ.z) / len2 + 0.5f) * kSub};
        }
        cells.Add(t);
    }
    // The floor itself isn't in the mesh: each tile between the heights at its corners.
    std::vector<int> ground(static_cast<size_t>(w) * h, -1);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int i = x / kSub, j = y / kSub;
            if (!s.floor[static_cast<size_t>(j) * s.w + i])
                continue;
            const float fx = (x % kSub + 0.5f) / kSub, fy = (y % kSub + 0.5f) / kSub;
            const float a = corner(i, j) * (1 - fx) + corner(i + 1, j) * fx, b = corner(i, j + 1) * (1 - fx) + corner(i + 1, j + 1) * fx;
            const int level = cells.LevelOf(a * (1 - fy) + b * fy);
            cells.Fill(y * w + x, level, level);
            ground[static_cast<size_t>(y) * w + x] = level;
        }

    // Where one can stand, and what's within reach of the doors.
    struct Stand {
        int cell, level, top;
    };
    std::vector<Stand> stands;
    std::vector<int> first(static_cast<size_t>(w) * h + 1, 0);
    std::vector<Cells::Place> places;
    for (int c = 0; c < w * h; ++c) {
        first[c] = static_cast<int>(stands.size());
        cells.Stands(c, &places);
        for (const Cells::Place& p : places)
            stands.push_back(Stand{c, p.level, p.top});
    }
    first[static_cast<size_t>(w) * h] = static_cast<int>(stands.size());
    std::vector<uint8_t> reached(stands.size(), 0);
    std::vector<int> open;
    auto onGround = [&](int k) {
        const int g = ground[stands[k].cell];
        return g >= 0 && std::abs(stands[k].level - g) <= kStep;
    };
    // The sky over a room's roof isn't the room's (one would get up there from a door's end, where the roof stops): with a
    // roof over most of it, where there's nothing above one gets as high as the roof is over most of the room.
    int roofed = 0;
    std::vector<int> tops; // (each cell's highest solid; its place comes first)
    for (int c = 0; c < w * h; ++c)
        if (ground[c] >= 0 && first[c] < first[c + 1]) {
            tops.push_back(stands[first[c]].level);
            roofed += tops.back() > ground[c] + kStep;
        }
    if (roofed * 2 > static_cast<int>(tops.size())) {
        std::nth_element(tops.begin(), tops.begin() + tops.size() / 2, tops.end());
        const int roof = tops[tops.size() / 2];
        for (size_t k = 0; k < stands.size(); ++k)
            if (stands[k].top > cells.Levels())
                stands[k].top = std::max(roof, onGround(static_cast<int>(k)) ? stands[k].level + 2 * kHead : 0);
    }
    // Whether one gets from one place to the next cell's: any opening between them one fits through, at whatever height (one
    // can jump over things, and fly). What's left out has no way in at all.
    auto passes = [&](const Stand& from, const Stand& to) {
        return std::min(from.top, to.top) - std::max(from.level, to.level) > kHead;
    };
    static constexpr int kDx[4] = {-1, 1, 0, 0}, kDy[4] = {0, 0, -1, 1};
    // Marks all that can be walked to from the places in `open`, themselves included. How many.
    auto spread = [&](std::vector<uint8_t>* mark) {
        int n = 0;
        for (int k : open)
            (*mark)[k] = 1;
        while (!open.empty()) {
            const Stand at = stands[open.back()];
            open.pop_back();
            ++n;
            for (int side = 0; side < 4; ++side) {
                const int x = at.cell % w + kDx[side], y = at.cell / w + kDy[side];
                if (x < 0 || y < 0 || x >= w || y >= h)
                    continue;
                for (int k = first[y * w + x]; k < first[y * w + x + 1]; ++k)
                    if (!(*mark)[k] && passes(at, stands[k])) {
                        (*mark)[k] = 1;
                        open.push_back(k);
                    }
            }
        }
        return n;
    };
    for (int d : s.doors) {
        if (d < 0 || d >= s.w * s.h)
            continue;
        for (int y = d / s.w * kSub; y < (d / s.w + 1) * kSub; ++y)
            for (int x = d % s.w * kSub; x < (d % s.w + 1) * kSub; ++x)
                for (int k = first[y * w + x]; k < first[y * w + x + 1]; ++k)
                    if (onGround(k))
                        open.push_back(k);
    }
    if (spread(&reached) < floors * kSub * kSub * kLeastShare) {
        // No doors (a boss's room: a lift goes there), or nothing much behind them: the largest open floor.
        std::vector<uint8_t> seen(stands.size(), 0), now;
        int most = 0;
        for (size_t k = 0; k < stands.size(); ++k) {
            if (seen[k] || !onGround(static_cast<int>(k)))
                continue;
            now.assign(stands.size(), 0);
            open.assign(1, static_cast<int>(k));
            const int n = spread(&now);
            for (size_t o = 0; o < now.size(); ++o)
                seen[o] |= now[o];
            if (n > most) {
                most = n;
                reached.swap(now);
            }
        }
    }

    auto stood = [&](int c, bool low) {
        for (int k = first[c]; k < first[c + 1]; ++k)
            if (reached[k] && (!low || onGround(k)))
                return true;
        return false;
    };
    std::vector<uint8_t> walk(out.size(), 0), onFloor(out.size(), 0); // (onFloor: on its floor, not on top of something)
    int walkable = 0;
    for (int j = 0; j < s.h; ++j)
        for (int i = 0; i < s.w; ++i) {
            const size_t t = static_cast<size_t>(j) * s.w + i;
            if (!s.floor[t])
                continue;
            int n = 0, m = 0;
            for (int y = 0; y < kSub; ++y)
                for (int x = 0; x < kSub; ++x) {
                    n += stood((j * kSub + y) * w + i * kSub + x, false);
                    m += stood((j * kSub + y) * w + i * kSub + x, true);
                }
            onFloor[t] = m >= kCellsToWalk;
            walk[t] = n >= kCellsToWalk ? kWalk : 0;
            walkable += walk[t];
        }
    if (walkable < floors * kLeastShare)
        return out;
    // A door's own tile is always room (the way through it opens there), and so is a tile on its own with room all round:
    // a pillar's foot, not worth an outline.
    for (int d : s.doors)
        if (d >= 0 && d < s.w * s.h && s.floor[d])
            walk[d] = kWalk;
    const std::vector<uint8_t> before = walk;
    for (int j = 0; j < s.h; ++j)
        for (int i = 0; i < s.w; ++i) {
            bool alone = s.floor[static_cast<size_t>(j) * s.w + i] != 0;
            for (int k = 0; k < 4 && alone; ++k) {
                const int x = i + kDx[k], y = j + kDy[k];
                const size_t o = static_cast<size_t>(y) * s.w + x;
                alone = x < 0 || y < 0 || x >= s.w || y >= s.h || !s.floor[o] || before[o];
            }
            if (alone)
                walk[static_cast<size_t>(j) * s.w + i] = kWalk;
        }
    // Walls thinner than a tile, between two one can walk on.
    auto joined = [&](int c, int d) {
        for (int k = first[c]; k < first[c + 1]; ++k)
            for (int o = first[d]; o < first[d + 1]; ++o)
                if (reached[k] && reached[o] && passes(stands[k], stands[o]))
                    return true;
        return false;
    };
    for (int j = 0; j < s.h; ++j)
        for (int i = 0; i < s.w; ++i) {
            const size_t t = static_cast<size_t>(j) * s.w + i;
            if (!walk[t])
                continue;
            for (int down = 0; down < 2; ++down) {
                if ((down ? j + 1 >= s.h : i + 1 >= s.w) || !(walk[down ? t + s.w : t + 1] & kWalk))
                    continue;
                bool open1 = false;
                for (int k = 0; k < kSub && !open1; ++k) {
                    const int c = down ? ((j + 1) * kSub - 1) * w + i * kSub + k : (j * kSub + k) * w + (i + 1) * kSub - 1;
                    open1 = joined(c, down ? c + w : c + 1);
                }
                // (a tile filled in, or one on top of something: no wall there)
                if (!open1 && onFloor[t] && onFloor[down ? t + s.w : t + 1])
                    walk[t] |= down ? kShutJ : kShutI;
            }
        }
    // A wall one tile long with a free end is a pilaster's or a table's: left out.
    auto room = [&](int i, int j) { return i >= 0 && j >= 0 && i < s.w && j < s.h && (walk[static_cast<size_t>(j) * s.w + i] & kWalk); };
    // Whether there's a wall from corner (x, y) - tile (x, y)'s upper left - along (dx, dy).
    auto wall = [&](int x, int y, int k) {
        const int i = k == 0 ? x - 1 : x, j = k == 2 ? y - 1 : y; // kDx / kDy's directions: the tile below / right of the side
        const bool across = k < 2;                                // the side lies along x: between (i, j - 1) and (i, j)
        const int i0 = across ? i : i - 1, j0 = across ? j - 1 : j;
        if (room(i0, j0) != room(i, j))
            return true;
        return room(i0, j0) && (walk[static_cast<size_t>(j0) * s.w + i0] & (across ? kShutJ : kShutI)) != 0;
    };
    const std::vector<uint8_t> shut = walk;
    std::vector<uint8_t> kept = walk;
    for (int j = 0; j < s.h; ++j)
        for (int i = 0; i < s.w; ++i)
            for (int down = 0; down < 2; ++down) {
                const uint8_t flag = down ? kShutJ : kShutI;
                if (!(shut[static_cast<size_t>(j) * s.w + i] & flag))
                    continue;
                // Its ends, and the way back along it from each.
                const int ax = down ? i : i + 1, ay = down ? j + 1 : j, bx = i + 1, by = j + 1;
                bool free = false;
                for (int end = 0; end < 2 && !free; ++end) {
                    const int back = down ? (end ? 0 : 1) : (end ? 2 : 3);
                    bool held = false;
                    for (int k = 0; k < 4; ++k)
                        held = held || (k != back && wall(end ? bx : ax, end ? by : ay, k));
                    free = !held;
                }
                if (free) {
                    // (longer than a tile: it goes on in line from one of its ends)
                    const bool on = down ? wall(ax, ay, 0) || wall(bx, by, 1) : wall(ax, ay, 2) || wall(bx, by, 3);
                    if (!on)
                        kept[static_cast<size_t>(j) * s.w + i] &= static_cast<uint8_t>(~flag);
                }
            }
    return kept;
}

} // namespace prk::minimap::solid
