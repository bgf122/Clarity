#include "mm_rooms.h"

#include "../../core/canvas.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <utility>

namespace prk::minimap::rooms {

namespace {

constexpr float kFar = std::numeric_limits<float>::infinity();
constexpr float kDoorEdge = 0.8f;   // tiles: a wall whose middle is this near a door is its opening
constexpr float kDoorNear = 1.6f;   // ... if there's none, the nearest one this near; and how far a door reaches a room's floor
constexpr float kHug = 0.7f;        // metres: how close to a corner the shortest way turns (nearer, its line is on the wall's)
constexpr float kPad = 2.5f;        // ... and how far off it's then moved where there's room, so that its line is clear of the wall's
constexpr float kCloseCost = 3.0f;  // metres longer it may get for each metre it's too near a corner

Pos At(const Room& r, float i, float j)
{
    return Pos{r.origin.x + r.stepI.x * i + r.stepJ.x * j, r.origin.z + r.stepI.z * i + r.stepJ.z * j};
}

float Dist(Pos a, Pos b)
{
    return std::hypot(a.x - b.x, a.z - b.z);
}

// The place on the line from a to b nearest to p.
Pos Nearest(Pos a, Pos b, Pos p)
{
    const float x = b.x - a.x, z = b.z - a.z, len2 = x * x + z * z;
    const float t = len2 > 0.0f ? std::clamp(((p.x - a.x) * x + (p.z - a.z) * z) / len2, 0.0f, 1.0f) : 0.0f;
    return Pos{a.x + x * t, a.z + z * t};
}

// Where a place is in a room's tiles (whole numbers in the tiles' middles).
void Local(const Room& r, Pos p, float* i, float* j)
{
    const float dx = p.x - r.origin.x, dz = p.z - r.origin.z, s2 = r.size * r.size;
    *i = (dx * r.stepI.x + dz * r.stepI.z) / s2;
    *j = (dx * r.stepJ.x + dz * r.stepJ.z) / s2;
}

// Whether a place is on a room's floor, its edge included (a door's sides are right on it).
bool OnFloor(const Room& r, Pos p)
{
    float i, j;
    Local(r, p, &i, &j);
    for (float di : {-0.02f, 0.02f})
        for (float dj : {-0.02f, 0.02f}) {
            const int ti = static_cast<int>(std::lround(i + di)), tj = static_cast<int>(std::lround(j + dj));
            if (ti >= 0 && tj >= 0 && ti < r.w && tj < r.h && r.tiles[static_cast<size_t>(tj) * r.w + ti])
                return true;
        }
    return false;
}

} // namespace

void Plan::Build(std::vector<Room> rooms, const std::vector<Door>& doors)
{
    rooms_ = std::move(rooms);
    doors_ = doors;
    walls_.assign(rooms_.size(), {});
    graphs_.clear();
    near_.assign(rooms_.size(), {});
    low_.assign(rooms_.size(), Pos{kFar, kFar});
    high_.assign(rooms_.size(), Pos{-kFar, -kFar});

    for (size_t n = 0; n < rooms_.size(); ++n) {
        const Room& r = rooms_[n];
        // The room's doors: those on its floor within its tiles' rectangle, or just outside.
        std::vector<std::pair<float, float>> mine;
        for (const Door& d : doors) {
            float i, j;
            Local(r, d.at, &i, &j);
            if (d.floor == r.floor && i > -1.2f && j > -1.2f && i < r.w + 0.2f && j < r.h + 0.2f)
                mine.emplace_back(i, j);
        }
        // Every tile's side with no floor beyond it. sides: 0 / 1 = the tile before / after it across, 2 / 3 = down.
        static constexpr int kDi[4] = {-1, 1, 0, 0}, kDj[4] = {0, 0, -1, 1};
        std::vector<uint8_t> edge(static_cast<size_t>(r.w) * r.h * 4, 0);
        for (int j = 0; j < r.h; ++j)
            for (int i = 0; i < r.w; ++i)
                for (int s = 0; s < 4; ++s)
                    edge[(static_cast<size_t>(j) * r.w + i) * 4 + s] =
                        Tile(r, i, j) && !Tile(r, i + kDi[s], j + kDj[s]);
        const std::vector<uint8_t> all = edge; // (both rooms list a door: the second time finds the same opening)
        for (const auto& [di, dj] : mine) {
            bool opened = false;
            float best = kDoorNear;
            size_t bestEdge = edge.size();
            for (int j = std::max(0, static_cast<int>(dj) - 3); j < std::min(r.h, static_cast<int>(dj) + 4); ++j)
                for (int i = std::max(0, static_cast<int>(di) - 3); i < std::min(r.w, static_cast<int>(di) + 4); ++i)
                    for (int s = 0; s < 4; ++s) {
                        const size_t e = (static_cast<size_t>(j) * r.w + i) * 4 + s;
                        if (!all[e])
                            continue;
                        const float d = std::hypot(i + kDi[s] * 0.5f - di, j + kDj[s] * 0.5f - dj);
                        // (a corner's other side is as near as 0.7; the opening itself is much nearer)
                        if (d < kDoorEdge * 0.5f) {
                            edge[e] = 0;
                            opened = true;
                        } else if (d < best) {
                            best = d;
                            bestEdge = e;
                        }
                    }
            if (!opened && bestEdge < edge.size())
                edge[bestEdge] = 0;
        }
        // Sides in one line as one wall.
        for (int s = 0; s < 4; ++s) {
            const bool alongJ = s < 2;
            const int lines = alongJ ? r.w : r.h, len = alongJ ? r.h : r.w;
            const float off = s % 2 ? 0.5f : -0.5f;
            for (int line = 0; line < lines; ++line)
                for (int k = 0; k < len; ++k) {
                    auto on = [&](int m) {
                        const int i = alongJ ? line : m, j = alongJ ? m : line;
                        return m < len && edge[(static_cast<size_t>(j) * r.w + i) * 4 + s];
                    };
                    if (!on(k))
                        continue;
                    const int first = k;
                    while (on(k + 1))
                        ++k;
                    const float a = first - 0.5f, b = k + 0.5f, l = line + off;
                    walls_[n].push_back(alongJ ? Wall{At(r, l, a), At(r, l, b)} : Wall{At(r, a, l), At(r, b, l)});
                }
        }
    }

    for (size_t n = 0; n < rooms_.size(); ++n) {
        near_[n].push_back(static_cast<int>(n));
        for (const Wall& w : walls_[n])
            for (Pos p : {w.a, w.b}) {
                low_[n] = Pos{std::min(low_[n].x, p.x), std::min(low_[n].z, p.z)};
                high_[n] = Pos{std::max(high_[n].x, p.x), std::max(high_[n].z, p.z)};
            }
    }
    // Doors join the two rooms with floor nearest to them.
    for (const Door& d : doors_) {
        int side[2] = {-1, -1};
        float dist[2] = {kFar, kFar};
        for (size_t n = 0; n < rooms_.size(); ++n) {
            const Room& r = rooms_[n];
            if (r.floor != d.floor || !r.w || !r.h)
                continue;
            float fi, fj, best = kDoorNear;
            Local(r, d.at, &fi, &fj);
            for (int j = std::max(0, static_cast<int>(fj) - 2); j < std::min(r.h, static_cast<int>(fj) + 4); ++j)
                for (int i = std::max(0, static_cast<int>(fi) - 2); i < std::min(r.w, static_cast<int>(fi) + 4); ++i)
                    if (Tile(r, i, j))
                        best = std::min(best, std::hypot(i - fi, j - fj));
            if (best >= kDoorNear)
                continue;
            if (best < dist[0]) {
                side[1] = side[0], dist[1] = dist[0];
                side[0] = static_cast<int>(n), dist[0] = best;
            } else if (best < dist[1]) {
                side[1] = static_cast<int>(n), dist[1] = best;
            }
        }
        if (side[1] < 0)
            continue;
        for (int k = 0; k < 2; ++k) {
            std::vector<int>& near1 = near_[static_cast<size_t>(side[k])];
            if (std::find(near1.begin(), near1.end(), side[1 - k]) == near1.end())
                near1.push_back(side[1 - k]);
        }
    }
}

bool Plan::FloorOf(Pos at, float y, int* floor) const
{
    float best = kFar;
    for (const Room& r : rooms_) {
        float i, j;
        Local(r, at, &i, &j);
        const int ci = static_cast<int>(std::lround(i)), cj = static_cast<int>(std::lround(j));
        bool beside = false; // (on a crate or a ledge that isn't room)
        for (int dj = -2; dj <= 2; ++dj)
            for (int di = -2; di <= 2; ++di)
                beside = beside || Tile(r, ci + di, cj + dj);
        const float off = std::fabs(r.y - y) + (Tile(r, ci, cj) ? 0.0f : 1000.0f);
        if (beside && off < best) {
            best = off;
            *floor = r.floor;
        }
    }
    return best < kFar;
}

int Plan::RoomAt(Pos at, int floor, Pos* stand) const
{
    int found = -1;
    float best = kFar;
    for (size_t n = 0; n < rooms_.size(); ++n) {
        const Room& r = rooms_[n];
        if (r.floor != floor || !r.w || !r.h)
            continue;
        float fi, fj;
        Local(r, at, &fi, &fj);
        const int ci = static_cast<int>(std::lround(fi)), cj = static_cast<int>(std::lround(fj));
        if (OnFloor(r, at)) {
            *stand = at;
            return static_cast<int>(n);
        }
        for (int j = std::max(0, cj - 2); j < std::min(r.h, cj + 3); ++j)
            for (int i = std::max(0, ci - 2); i < std::min(r.w, ci + 3); ++i)
                if (const float t = std::hypot(i - fi, j - fj); Tile(r, i, j) && t < best) {
                    best = t;
                    found = static_cast<int>(n);
                    *stand = At(r, static_cast<float>(i), static_cast<float>(j));
                }
    }
    return found;
}

// Whether a straight line from a to b crosses none of the rooms' walls.
bool Plan::Free(Pos a, Pos b, const std::vector<int>& rooms) const
{
    const Pos lo{std::min(a.x, b.x), std::min(a.z, b.z)}, hi{std::max(a.x, b.x), std::max(a.z, b.z)};
    for (int n : rooms) {
        const size_t k = static_cast<size_t>(n);
        if (lo.x > high_[k].x || hi.x < low_[k].x || lo.z > high_[k].z || hi.z < low_[k].z)
            continue;
        for (const Wall& w : walls_[k]) {
            if (lo.x > std::max(w.a.x, w.b.x) || hi.x < std::min(w.a.x, w.b.x) || lo.z > std::max(w.a.z, w.b.z) || hi.z < std::min(w.a.z, w.b.z))
                continue;
            const float wx = w.b.x - w.a.x, wz = w.b.z - w.a.z, lx = b.x - a.x, lz = b.z - a.z;
            const float s1 = wx * (a.z - w.a.z) - wz * (a.x - w.a.x), s2 = wx * (b.z - w.a.z) - wz * (b.x - w.a.x);
            if (!((s1 > 0.001f && s2 < -0.001f) || (s1 < -0.001f && s2 > 0.001f)))
                continue; // both on one side of the wall
            const float t1 = lx * (w.a.z - a.z) - lz * (w.a.x - a.x), t2 = lx * (w.b.z - a.z) - lz * (w.b.x - a.x);
            if ((t1 >= -0.001f && t2 <= 0.001f) || (t1 <= 0.001f && t2 >= -0.001f)) // (its ends count: no slipping through a corner)
                return false;
        }
    }
    return true;
}

// How long a straight stretch counts as: more where it passes a wall's end nearer than it should (or than it starts / ends).
// `close`: those ends.
float Plan::Metres(const Graph& g, Pos a, Pos b, std::vector<size_t>* close) const
{
    float sum = Dist(a, b);
    const Pos lo{std::min(a.x, b.x), std::min(a.z, b.z)}, hi{std::max(a.x, b.x), std::max(a.z, b.z)};
    for (size_t k = 0; k < g.ends.size(); ++k) {
        const End& e = g.ends[k];
        if (e.at.x < lo.x - e.clear || e.at.x > hi.x + e.clear || e.at.z < lo.z - e.clear || e.at.z > hi.z + e.clear)
            continue;
        const float want = std::min({e.clear, Dist(a, e.at), Dist(b, e.at)}) - Dist(Nearest(a, b, e.at), e.at);
        if (want <= 0.05f)
            continue;
        sum += want * kCloseCost;
        if (close)
            close->push_back(k);
    }
    return sum;
}

// The places for a way round a wall's end `p`, which goes `off` from it (diagonally at a corner; `door`: along the wall):
// as far off as there's room for, up to kPad - the middle of a door or of a narrow passage - and in front of a door on
// both sides, so that a way along the wall turns into it from there. `close`: kHug off.
Plan::End Plan::EndOf(Pos p, Pos off, Pos close, bool door, const std::vector<int>& rooms) const
{
    std::vector<const Wall*> walls; // those near enough to matter
    for (int k : rooms)
        for (const Wall& o : walls_[static_cast<size_t>(k)])
            if (Dist(p, Nearest(o.a, o.b, p)) < kPad * 3.0f)
                walls.push_back(&o);
    auto fits = [&](Pos from, Pos at, float clear) { // floor there, no wall nearer, none between
        for (const Wall* o : walls)
            if (Dist(at, Nearest(o->a, o->b, at)) <= clear)
                return false;
        for (int k : rooms)
            if (OnFloor(rooms_[static_cast<size_t>(k)], at))
                return Free(from, at, rooms);
        return false;
    };
    End e{p, close, kHug, {close}};
    for (float m = kPad; m > kHug; m -= 0.1f)
        if (const Pos at{p.x + off.x * m, p.z + off.z * m}; fits(close, at, m * 0.97f)) {
            e.clear = m;
            e.places[0] = at;
            break;
        }
    if (door)
        for (float side : {-1.0f, 1.0f})
            for (float m = kPad; m > kHug; m -= 0.1f)
                if (const Pos at{e.places[0].x - off.z * side * m, e.places[0].z + off.x * side * m};
                    fits(e.places[0], at, std::min(m, e.clear) * 0.97f)) {
                    e.places.push_back(at);
                    break;
                }
    return e;
}

// The shortest way moved off the walls it touches, never through one: its turns further out, and a new turn where it
// passes a wall's end too near.
void Plan::Pad(const Graph& g, const std::vector<int>& rooms, std::vector<Pos>* line) const
{
    std::vector<Pos>& l = *line;
    for (size_t i = 1; i + 1 < l.size(); ++i)
        for (const End& e : g.ends) {
            if (Dist(e.close, l[i]) > 0.05f)
                continue;
            const Pos from = l[i], to = e.places[0];
            for (float t : {1.0f, 0.75f, 0.5f, 0.25f})
                if (const Pos at{from.x + (to.x - from.x) * t, from.z + (to.z - from.z) * t}; Free(l[i - 1], at, rooms) && Free(at, l[i + 1], rooms)) {
                    l[i] = at;
                    break;
                }
            break;
        }
    std::vector<size_t> close;
    int left = 100; // (each new turn makes it count as shorter, so it ends anyway)
    for (size_t i = 0; i + 1 < l.size() && left > 0;) {
        close.clear();
        float best = Metres(g, l[i], l[i + 1], &close) - 0.05f;
        const Pos* found = nullptr;
        for (size_t k : close)
            for (const Pos& at : g.ends[k].places)
                if (Dist(l[i], at) > 0.3f && Dist(l[i + 1], at) > 0.3f)
                    if (const float m = Metres(g, l[i], at) + Metres(g, at, l[i + 1]); m < best && Free(l[i], at, rooms) && Free(at, l[i + 1], rooms)) {
                        best = m;
                        found = &at;
                    }
        if (found) {
            l.insert(l.begin() + static_cast<std::ptrdiff_t>(i) + 1, *found);
            --left;
        } else
            ++i;
    }
    for (size_t i = 1; i + 1 < l.size();) // turns it no longer needs
        if (Metres(g, l[i - 1], l[i + 1]) <= Metres(g, l[i - 1], l[i]) + Metres(g, l[i], l[i + 1]) + 0.01f && Free(l[i - 1], l[i + 1], rooms))
            l.erase(l.begin() + static_cast<std::ptrdiff_t>(i));
        else
            ++i;
}

const Plan::Graph* Plan::Made(int floor) const
{
    for (const auto& [f, g] : graphs_)
        if (f == floor)
            return &g;
    return nullptr;
}

// A way turns only where a wall ends with floor beyond: a corner standing out into a room, or a door's side.
const Plan::Graph& Plan::Corners(int floor)
{
    if (const Graph* made = Made(floor))
        return *made;
    Graph g;
    g.inRoom.assign(rooms_.size(), {});
    for (size_t n = 0; n < rooms_.size(); ++n) {
        if (rooms_[n].floor != floor)
            continue;
        for (const Wall& w : walls_[n])
            for (int end = 0; end < 2; ++end) {
                const Pos p = end ? w.b : w.a, q = end ? w.a : w.b;
                const float len = Dist(p, q);
                Pos off{(p.x - q.x) / len, (p.z - q.z) / len};
                bool ok = false, corner = false;
                for (const Wall& o : walls_[n]) // at a corner: off both its walls
                    for (int e = 0; e < 2 && !corner; ++e) {
                        const Pos p2 = e ? o.b : o.a, q2 = e ? o.a : o.b;
                        if (&o == &w || Dist(p, p2) > 0.01f)
                            continue;
                        const float len2 = Dist(p2, q2);
                        corner = true;
                        off.x += (p2.x - q2.x) / len2;
                        off.z += (p2.z - q2.z) / len2;
                    }
                const Pos at{p.x + off.x * kHug, p.z + off.z * kHug};
                if (corner && !OnFloor(rooms_[n], at))
                    continue; // (the room's own corner, not one standing out into it)
                for (int k : near_[n]) // floor there ...
                    ok = ok || OnFloor(rooms_[static_cast<size_t>(k)], at);
                for (int k : near_[n]) // ... and no other wall going on
                    for (const Wall& o : walls_[static_cast<size_t>(k)]) {
                        const float ox = o.b.x - o.a.x, oz = o.b.z - o.a.z;
                        const float t = std::clamp(((at.x - o.a.x) * ox + (at.z - o.a.z) * oz) / (ox * ox + oz * oz), 0.0f, 1.0f);
                        ok = ok && Dist(at, Pos{o.a.x + ox * t, o.a.z + oz * t}) > kHug * 0.7f;
                    }
                if (!ok)
                    continue;
                // (a door's sides come from both its rooms)
                int same = -1;
                for (int k : near_[n])
                    for (int c : g.inRoom[static_cast<size_t>(k)])
                        if (Dist(g.at[static_cast<size_t>(c)], at) < 0.05f)
                            same = c;
                if (same < 0) {
                    same = static_cast<int>(g.at.size());
                    g.at.push_back(at);
                    g.ends.push_back(EndOf(p, off, at, !corner, near_[n]));
                }
                std::vector<int>& mine = g.inRoom[n];
                if (std::find(mine.begin(), mine.end(), same) == mine.end())
                    mine.push_back(same);
            }
    }
    g.links.assign(g.at.size(), {});
    // Those that see each other, within a room or into the next.
    std::vector<int> seen(g.at.size(), -1);
    for (size_t n = 0; n < rooms_.size(); ++n)
        for (int c : g.inRoom[n])
            for (int k : near_[n])
                for (int o : g.inRoom[static_cast<size_t>(k)]) {
                    if (o <= c || seen[static_cast<size_t>(o)] == c)
                        continue;
                    seen[static_cast<size_t>(o)] = c;
                    const Pos a = g.at[static_cast<size_t>(c)], b = g.at[static_cast<size_t>(o)];
                    if (!Free(a, b, near_[n]))
                        continue;
                    g.links[static_cast<size_t>(c)].push_back(Link{o, Dist(a, b)});
                    g.links[static_cast<size_t>(o)].push_back(Link{c, Dist(a, b)});
                }
    graphs_.emplace_back(floor, std::move(g));
    return graphs_.back().second;
}

Ways Plan::Reach(int floor, const std::vector<Pos>& goals)
{
    Ways w;
    w.floor = floor;
    if (goals.empty())
        return w;
    const Graph& g = Corners(floor);
    w.next.assign(g.at.size(), -1);
    w.goal.assign(g.at.size(), -1);
    w.length.assign(g.at.size(), kFar);
    using Entry = std::pair<float, int>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open;
    for (const Pos& p : goals) {
        Ways::Goal goal{p, p, -1};
        goal.room = RoomAt(p, floor, &goal.stand);
        if (goal.room < 0)
            continue;
        const std::vector<int>& rooms = near_[static_cast<size_t>(goal.room)];
        for (int k : rooms)
            for (int c : g.inRoom[static_cast<size_t>(k)]) {
                const size_t n = static_cast<size_t>(c);
                const float d = Dist(g.at[n], goal.stand);
                if (d >= w.length[n] || !Free(g.at[n], goal.stand, rooms))
                    continue;
                w.length[n] = d;
                w.goal[n] = static_cast<int>(w.goals.size());
                open.emplace(d, c);
            }
        w.goals.push_back(goal);
    }
    while (!open.empty()) {
        const auto [d, c] = open.top();
        open.pop();
        if (d > w.length[static_cast<size_t>(c)])
            continue;
        for (const Link& l : g.links[static_cast<size_t>(c)]) {
            const size_t to = static_cast<size_t>(l.to);
            if (const float t = d + l.metres; t < w.length[to]) {
                w.length[to] = t;
                w.next[to] = c;
                w.goal[to] = w.goal[static_cast<size_t>(c)];
                open.emplace(t, l.to);
            }
        }
    }
    return w;
}

bool Plan::Route(const Ways& ways, Pos from, std::vector<Pos>* out) const
{
    out->clear();
    const Graph* g = Made(ways.floor);
    Pos stand;
    if (!g || ways.goals.empty() || ways.next.size() != g->at.size())
        return false;
    const int room = RoomAt(from, ways.floor, &stand);
    if (room < 0)
        return false;
    const std::vector<int>& rooms = near_[static_cast<size_t>(room)];
    std::vector<int> all;
    for (size_t n = 0; n < rooms_.size(); ++n)
        if (rooms_[n].floor == ways.floor)
            all.push_back(static_cast<int>(n));
    float best = kFar;
    int first = -1, goal = -1;
    for (size_t k = 0; k < ways.goals.size(); ++k) // straight there
        if (const float d = Dist(stand, ways.goals[k].stand); d < best && Free(stand, ways.goals[k].stand, all)) {
            best = d;
            goal = static_cast<int>(k);
        }
    for (int k : rooms)
        for (int c : g->inRoom[static_cast<size_t>(k)]) {
            const size_t n = static_cast<size_t>(c);
            if (const float d = Dist(stand, g->at[n]) + ways.length[n]; d < best && Free(stand, g->at[n], rooms)) {
                best = d;
                first = c;
                goal = ways.goal[n];
            }
        }
    if (goal < 0)
        return false;
    out->push_back(stand);
    for (int c = first; c >= 0; c = ways.next[static_cast<size_t>(c)])
        out->push_back(g->at[static_cast<size_t>(c)]);
    out->push_back(ways.goals[static_cast<size_t>(goal)].stand);
    // (a straight line through several rooms isn't among the corners' links)
    for (size_t i = 1; i + 1 < out->size();) {
        if (Free((*out)[i - 1], (*out)[i + 1], all))
            out->erase(out->begin() + static_cast<std::ptrdiff_t>(i));
        else
            ++i;
    }
    Pad(*g, all, out);
    out->front() = from;
    out->back() = ways.goals[static_cast<size_t>(goal)].at;
    return true;
}

namespace {

// The line with a curve in place of each corner, starting kBendPx from it (less where the stretches are short).
std::vector<Pos> Rounded(const std::vector<Pos>& line)
{
    constexpr int kSteps = 6;
    std::vector<Pos> out;
    for (size_t i = 0; i < line.size(); ++i) {
        const Pos p = line[i];
        const float before = i > 0 ? Dist(line[i - 1], p) : 0.0f, after = i + 1 < line.size() ? Dist(p, line[i + 1]) : 0.0f;
        const float in = std::min({kBendPx, before * 0.5f, after * 0.5f});
        if (in < 0.01f) { // an end
            out.push_back(p);
            continue;
        }
        const Pos a = line[i - 1], b = line[i + 1];
        const Pos from{p.x + (a.x - p.x) * in / before, p.z + (a.z - p.z) * in / before};
        const Pos to{p.x + (b.x - p.x) * in / after, p.z + (b.z - p.z) * in / after};
        for (int k = 0; k <= kSteps; ++k) {
            const float t = static_cast<float>(k) / kSteps, s = 1.0f - t;
            out.push_back(Pos{from.x * s * s + p.x * 2.0f * s * t + to.x * t * t, from.z * s * s + p.z * 2.0f * s * t + to.z * t * t});
        }
    }
    return out;
}

constexpr float kDashPad = kDashWidthPx * 0.5f + kDashEdgePx + 0.75f; // from a dash's middle line to its picture's edge

} // namespace

std::vector<DashPiece> Dashes(const std::vector<Pos>& line)
{
    std::vector<Pos> pts; // from the end, no two on the same place
    std::vector<float> at; // how far along each is
    const std::vector<Pos> bent = Rounded(line);
    for (size_t i = bent.size(); i-- > 0;) {
        const float step = pts.empty() ? 0.0f : Dist(pts.back(), bent[i]);
        if (!pts.empty() && step < 0.001f)
            continue;
        at.push_back(at.empty() ? 0.0f : at.back() + step);
        pts.push_back(bent[i]);
    }
    std::vector<DashPiece> out;
    if (pts.size() < 2)
        return out;
    auto dir = [&](size_t s) { // of the stretch from point s to the next
        const float len = at[s + 1] - at[s];
        return Pos{(pts[s + 1].x - pts[s].x) / len, (pts[s + 1].z - pts[s].z) / len};
    };
    struct Cut { // across the line
        Pos at, across;
        float along; // px from the dash's start
    };
    std::vector<Cut> cuts;
    size_t s = 0; // the stretch the dash starts on
    for (float start = 0.0f; start < at.back(); start += kDashOnPx + kDashOffPx) {
        while (s + 2 < pts.size() && at[s + 1] <= start)
            ++s;
        const float end = std::min(start + kDashOnPx, at.back());
        const bool whole = end - start > kDashOnPx - 0.01f;
        const Pos d0 = dir(s);
        const float back = start - at[s] - kDashPad;
        cuts.assign(1, Cut{{pts[s].x + d0.x * back, pts[s].z + d0.z * back}, {-d0.z, d0.x}, -kDashPad});
        size_t e = s;
        for (; e + 2 < pts.size() && at[e + 1] < end; ++e) {
            const Pos a = dir(e), b = dir(e + 1);
            const float dot = a.x * b.x + a.z * b.z;
            if (dot > 0.9999f)
                continue;
            const float k = 1.0f / std::max(1.0f + dot, 0.5f); // mitred, as wide as the straight parts
            cuts.push_back(Cut{pts[e + 1], {-(a.z + b.z) * k, (a.x + b.x) * k}, at[e + 1] - start});
        }
        const Pos d1 = dir(e);
        const float on = end - at[e] + (whole ? kDashPad : 0.0f); // (the last one, at you, is cut off)
        cuts.push_back(Cut{{pts[e].x + d1.x * on, pts[e].z + d1.z * on}, {-d1.z, d1.x}, end - start + (whole ? kDashPad : 0.0f)});
        for (size_t i = 0; i + 1 < cuts.size(); ++i) {
            auto corner = [&](const Cut& c, float side) {
                return DashPiece::Corner{{c.at.x + c.across.x * side * kDashPad, c.at.z + c.across.z * side * kDashPad},
                                         0.5f + (c.along - kDashOnPx * 0.5f) * kDashTexels / kDashArt, 0.5f + side * kDashPad * kDashTexels / kDashArt};
            };
            out.push_back(DashPiece{{corner(cuts[i], -1.0f), corner(cuts[i + 1], -1.0f), corner(cuts[i + 1], 1.0f), corner(cuts[i], 1.0f)}});
        }
    }
    return out;
}

std::vector<uint32_t> PaintDash(uint32_t rgb)
{
    static_assert((kDashOnPx + 2.0f * kDashPad) * kDashTexels <= kDashArt, "the dash fits its picture");
    constexpr uint32_t kEdge = 0x0C0E10;
    std::vector<uint32_t> out(static_cast<size_t>(kDashArt) * kDashArt);
    for (int y = 0; y < kDashArt; ++y)
        for (int x = 0; x < kDashArt; ++x) {
            const float px = std::fabs(x + 0.5f - kDashArt * 0.5f) / kDashTexels, py = (y + 0.5f - kDashArt * 0.5f) / kDashTexels;
            const float d = std::hypot(std::max(px - kDashOnPx * 0.5f, 0.0f), py) - kDashWidthPx * 0.5f; // outside the coloured part
            const float fill = std::clamp(0.5f - d, 0.0f, 1.0f), all = std::clamp(kDashEdgePx + 0.5f - d, 0.0f, 1.0f);
            const uint32_t c = all > 0.0f ? gfx::Canvas::Mix(kEdge, rgb, fill / all) : kEdge;
            out[static_cast<size_t>(y) * kDashArt + x] = (static_cast<uint32_t>(std::lround(all * 255.0f)) << 24) | (c & 0xFFFFFF);
        }
    return out;
}

bool LiftOf(const std::string& name, int item, int mesh, LiftKind* kind)
{
    static constexpr struct {
        int item, mesh; // Rubi-Ka's, then Shadowlands'
        LiftKind kind;
    } kButtons[] = {
        {159869, 159488, LiftKind::Up}, {159863, 159486, LiftKind::Down}, {159864, 159484, LiftKind::Boss}, {234529, 233073, LiftKind::Up},
        {234528, 233076, LiftKind::Down}, {234525, 233079, LiftKind::Boss}, {234527, 233077, LiftKind::Boss},
    };
    for (const auto& b : kButtons)
        if (item == b.item || mesh == b.mesh) {
            *kind = b.kind;
            return true;
        }
    std::string s = " "; // lower case, everything but letters a single space
    for (char c : name) {
        c = (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
        if (c >= 'a' && c <= 'z')
            s += c;
        else if (s.back() != ' ')
            s += ' ';
    }
    if (s.back() != ' ')
        s += ' ';
    if (s == " button up ")
        *kind = LiftKind::Up;
    else if (s == " button down ")
        *kind = LiftKind::Down;
    else if (s == " button boss " || s == " button miniboss ")
        *kind = LiftKind::Boss;
    else if (s.find(" lift ") != std::string::npos || (s.find(" elevator ") != std::string::npos && s != " elevator door "))
        *kind = LiftKind::Other; // ("Elevator Door": the back yards' way out)
    else
        return false;
    return true;
}

bool Learn(Trip* trip, const std::vector<LiftAt>& lifts)
{
    if (!trip->entered || trip->onward != LiftKind::Other)
        return false;
    for (const LiftAt& l : lifts)
        if (l.floor == trip->entryFloor && (l.kind == LiftKind::Up || l.kind == LiftKind::Down)) {
            trip->onward = l.kind;
            return true;
        }
    return false;
}

void GoalsOn(const Trip& trip, const std::vector<LiftAt>& lifts, int floor, std::vector<Pos>* onward, std::vector<Pos>* back)
{
    onward->clear();
    back->clear();
    if (lifts.empty())
        return;
    auto of = [&](LiftKind kind, std::vector<Pos>* out) {
        for (const LiftAt& l : lifts)
            if (l.floor == floor && l.kind == kind)
                out->push_back(l.at);
    };
    if (trip.onward != LiftKind::Other)
        of(trip.onward, onward);
    for (LiftKind kind : {LiftKind::Boss, LiftKind::Other})
        if (onward->empty())
            of(kind, onward);
    if (trip.entered && floor == trip.entryFloor) {
        back->push_back(trip.entrance);
        return;
    }
    if (trip.onward != LiftKind::Down)
        of(LiftKind::Down, back);
    if (trip.onward != LiftKind::Up)
        of(LiftKind::Up, back);
}

std::vector<uint32_t> PaintLift(LiftKind kind, bool back)
{
    gfx::Canvas c;
    c.Reset(kLiftArt, kLiftArt);
    // Drawn as a 13 px mark and scaled down whole, so that only its size changes.
    constexpr float k = kLiftScale;
    auto X = [&](float v) { return kLiftMid + v * k; };
    auto rect = [&](float x0, float y0, float x1, float y1, float round, uint32_t top, uint32_t bottom) {
        c.RoundRect(X(x0), X(y0), X(x1), X(y1), round * k, top, bottom, 1.0f);
    };
    auto box = [&](float half, float round, uint32_t top, uint32_t bottom) { rect(-half, -half, half, half, round, top, bottom); };
    auto bar = [&](float x0, float y0, float x1, float y1) { rect(x0, y0, x1, y1, 0.0f, 0xFFFFFF, 0xFFFFFF); };
    auto head = [&](float x0, float y0, float x1, float y1, float x2, float y2) {
        c.Polygon({{X(x0), X(y0)}, {X(x1), X(y1)}, {X(x2), X(y2)}}, 0xFFFFFF, 1.0f);
    };
    const uint32_t rim = kind == LiftKind::Boss ? kBossRgb : back ? kBackRgb : kOnwardRgb;
    box(6.5f, 3.0f, 0x0B0C0E, 0x0B0C0E);
    box(5.5f, 2.0f, rim, (rim >> 2 & 0x3F3F3F) * 3);
    box(4.5f, 1.0f, 0x15181B, 0x15181B);
    switch (kind) {
    case LiftKind::Up:
    case LiftKind::Down: {
        const float d = kind == LiftKind::Up ? 1.0f : -1.0f; // the arrow: a head and a stem
        head(0.0f, -4.0f * d, 4.0f, 0.5f * d, -4.0f, 0.5f * d);
        bar(-1.5f, std::min(0.0f, 3.5f * d), 1.5f, std::max(0.0f, 3.5f * d));
        break;
    }
    case LiftKind::Boss: // a circle with a cross in it from edge to edge, as on the lift's button
        box(4.5f, 4.5f, 0xFFFFFF, 0xFFFFFF);
        box(3.5f, 3.5f, 0x15181B, 0x15181B);
        bar(-4.0f, -0.5f, 4.0f, 0.5f);
        bar(-0.5f, -4.0f, 0.5f, 4.0f);
        break;
    case LiftKind::Exit: // a doorway, an arrow out of it
        // (its lines on whole pixels once scaled)
        bar(-2.5f / k, -2.5f / k, -1.5f / k, 2.5f / k);
        bar(-2.5f / k, -2.5f / k, 0.5f / k, -1.5f / k);
        bar(-2.5f / k, 1.5f / k, 0.5f / k, 2.5f / k);
        bar(-0.5f / k, -0.5f / k, 1.5f, 0.5f / k);
        head(1.5f, -2.5f, 4.2f, 0.0f, 1.5f, 2.5f);
        break;
    case LiftKind::Other:
        head(0.0f, -3.6f, 3.0f, -0.6f, -3.0f, -0.6f);
        head(0.0f, 3.6f, -3.0f, 0.6f, 3.0f, 0.6f);
        break;
    }
    std::vector<uint32_t> out(static_cast<size_t>(kLiftArt) * kLiftArt);
    for (size_t i = 0; i < out.size(); ++i) {
        const float* p = &c.px[i * 4];
        const float a = p[3];
        auto ch = [&](int k) { return a > 0.0f ? static_cast<uint32_t>(std::lround(std::clamp(p[k] / a, 0.0f, 1.0f) * 255.0f)) : 0u; };
        out[i] = (static_cast<uint32_t>(std::lround(a * 255.0f)) << 24) | (ch(0) << 16) | (ch(1) << 8) | ch(2);
    }
    return out;
}

} // namespace prk::minimap::rooms
