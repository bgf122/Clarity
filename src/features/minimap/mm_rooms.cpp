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
constexpr float kHug = 0.7f;        // metres: how close to a corner a way turns (nearer, its line is on the wall's)

Pos At(const Room& r, float i, float j)
{
    return Pos{r.origin.x + r.stepI.x * i + r.stepJ.x * j, r.origin.z + r.stepI.z * i + r.stepJ.z * j};
}

float Dist(Pos a, Pos b)
{
    return std::hypot(a.x - b.x, a.z - b.z);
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
                    edge[(static_cast<size_t>(j) * r.w + i) * 4 + s] = Tile(r, i, j) && !Tile(r, i + kDi[s], j + kDj[s]);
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
        if (Tile(r, static_cast<int>(std::lround(i)), static_cast<int>(std::lround(j))) && std::fabs(r.y - y) < best) {
            best = std::fabs(r.y - y);
            *floor = r.floor;
        }
    }
    return best < kFar;
}

// The room a place is in, or the one with floor nearest within two tiles (a lift may stand in a niche without floor of
// its own); `stand`: the place itself, or that floor tile's middle. -1: none.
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
                Pos at{p.x + (p.x - q.x) / len * kHug, p.z + (p.z - q.z) / len * kHug};
                bool ok = false, corner = false;
                for (const Wall& o : walls_[n]) // at a corner: off both its walls
                    for (int e = 0; e < 2 && !corner; ++e) {
                        const Pos p2 = e ? o.b : o.a, q2 = e ? o.a : o.b;
                        if (&o == &w || Dist(p, p2) > 0.01f)
                            continue;
                        const float len2 = Dist(p2, q2);
                        corner = true;
                        at.x += (p2.x - q2.x) / len2 * kHug;
                        at.z += (p2.z - q2.z) / len2 * kHug;
                    }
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
    out->front() = from;
    out->back() = ways.goals[static_cast<size_t>(goal)].at;
    return true;
}

std::vector<Wall> Dashes(const std::vector<Pos>& line, float on, float off)
{
    std::vector<Wall> out;
    float at = 0.0f; // how far into a stroke and its gap the stretch begins
    for (size_t i = line.size(); i-- > 1;) {
        const Pos a = line[i], b = line[i - 1];
        const float len = Dist(a, b);
        if (len < 0.0001f)
            continue;
        auto point = [&](float t) { return Pos{a.x + (b.x - a.x) * t / len, a.z + (b.z - a.z) * t / len}; };
        for (float t = -at; t < len; t += on + off)
            if (const float t0 = std::max(t, 0.0f), t1 = std::min(t + on, len); t1 > t0)
                out.push_back(Wall{point(t0), point(t1)});
        at = std::fmod(at + len, on + off);
    }
    return out;
}

bool LiftOf(const std::string& name, LiftKind* kind)
{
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
    constexpr float m = kLiftArt * 0.5f;
    const uint32_t rim = kind == LiftKind::Boss ? kBossRgb : back ? kBackRgb : kOnwardRgb;
    c.RoundRect(m - 8.0f, m - 8.0f, m + 8.0f, m + 8.0f, 4.0f, 0x0B0C0E, 0x0B0C0E, 1.0f);
    c.RoundRect(m - 7.0f, m - 7.0f, m + 7.0f, m + 7.0f, 3.0f, rim, (rim >> 2 & 0x3F3F3F) * 3, 1.0f);
    c.RoundRect(m - 5.5f, m - 5.5f, m + 5.5f, m + 5.5f, 2.0f, 0x15181B, 0x15181B, 1.0f);
    switch (kind) {
    case LiftKind::Up:
    case LiftKind::Down: {
        const float d = kind == LiftKind::Up ? 1.0f : -1.0f; // the arrow: a head and a stem
        c.Polygon({{m, m - 4.5f * d}, {m + 4.2f, m + 0.2f * d}, {m - 4.2f, m + 0.2f * d}}, 0xFFFFFF, 1.0f);
        c.RoundRect(m - 1.5f, std::min(m, m + 4.0f * d), m + 1.5f, std::max(m, m + 4.0f * d), 0.0f, 0xFFFFFF, 0xFFFFFF, 1.0f);
        break;
    }
    case LiftKind::Boss: // a crown
        c.Polygon({{m - 4.5f, m - 3.0f}, {m - 0.5f, m + 2.5f}, {m - 4.0f, m + 2.5f}}, 0xFFFFFF, 1.0f);
        c.Polygon({{m, m - 4.2f}, {m + 2.8f, m + 2.5f}, {m - 2.8f, m + 2.5f}}, 0xFFFFFF, 1.0f);
        c.Polygon({{m + 4.5f, m - 3.0f}, {m + 4.0f, m + 2.5f}, {m + 0.5f, m + 2.5f}}, 0xFFFFFF, 1.0f);
        c.RoundRect(m - 4.0f, m + 2.0f, m + 4.0f, m + 4.0f, 0.0f, 0xFFFFFF, 0xFFFFFF, 1.0f);
        break;
    case LiftKind::Exit: // a doorway, an arrow out of it
        c.RoundRect(m - 4.5f, m - 4.5f, m + 0.5f, m + 4.5f, 0.0f, 0xFFFFFF, 0xFFFFFF, 1.0f);
        c.RoundRect(m - 3.0f, m - 3.0f, m + 0.5f, m + 3.0f, 0.0f, 0x15181B, 0x15181B, 1.0f);
        c.RoundRect(m - 1.5f, m - 1.0f, m + 2.0f, m + 1.0f, 0.0f, 0xFFFFFF, 0xFFFFFF, 1.0f);
        c.Polygon({{m + 1.5f, m - 3.0f}, {m + 4.8f, m}, {m + 1.5f, m + 3.0f}}, 0xFFFFFF, 1.0f);
        break;
    case LiftKind::Other:
        c.Polygon({{m, m - 4.5f}, {m + 3.8f, m - 0.8f}, {m - 3.8f, m - 0.8f}}, 0xFFFFFF, 1.0f);
        c.Polygon({{m, m + 4.5f}, {m - 3.8f, m + 0.8f}, {m + 3.8f, m + 0.8f}}, 0xFFFFFF, 1.0f);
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
