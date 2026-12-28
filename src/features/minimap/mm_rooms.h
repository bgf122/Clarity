#pragma once

// A dungeon's plan from its rooms' floor tiles and its doors (no game calls, so it can be tested and previewed on
// its own): the walls round each room, open at the doors, and the shortest way on foot to a place - straight lines from
// corner to corner, as a string pulled tight.
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace prk::minimap::rooms {

struct Pos {
    float x = 0.0f, z = 0.0f; // world metres; north is +z
};

struct Room {
    uint32_t id = 0;
    int floor = 0;
    float y = 0.0f;       // its height
    int w = 0, h = 0;     // tiles
    float size = 0.0f;    // a tile's side, metres
    Pos origin;           // tile (0, 0)'s middle
    Pos stepI, stepJ;     // to the next tile across / down (quarter turns only)
    std::vector<uint8_t> tiles; // w x h, 1 = floor
};

struct Door {
    Pos at;
    int floor = 0;
};

struct Wall {
    Pos a, b;
};

// The ways to some places on one floor, from everywhere on it (Plan::Reach).
struct Ways {
    struct Goal {
        Pos at, stand; // the place, and the floor next to it if it has none itself
        int room = -1;
    };
    int floor = 0;
    std::vector<Goal> goals;
    std::vector<int> next;     // each corner's next one on the way, -1 at the last
    std::vector<int> goal;     // the goal its way goes to, -1 = no way
    std::vector<float> length;
};

class Plan {
public:
    void Build(std::vector<Room> rooms, const std::vector<Door>& doors);

    const std::vector<Room>& Rooms() const { return rooms_; }
    // The walls of the index-th room given to Build.
    const std::vector<Wall>& Walls(size_t index) const { return walls_[index]; }

    // The floor of the room a place is in (or right next to; the one nearest in height, if several are over each other).
    // False: in none.
    bool FloorOf(Pos at, float y, int* floor) const;

    // The room a place is in, or the one with floor nearest within two tiles (a lift may stand in a niche without floor of
    // its own); `stand`: the place itself, or that floor tile's middle. -1: none.
    int RoomAt(Pos at, int floor, Pos* stand) const;

    // The ways to the nearest of these places, on this floor.
    Ways Reach(int floor, const std::vector<Pos>& goals);
    // The shortest way from a place to the nearest goal, moved a little off the walls where there's room: its corners, `from` first, the goal last. False: no way.
    bool Route(const Ways& ways, Pos from, std::vector<Pos>* out) const;

private:
    struct Link {
        int to;
        float metres;
    };
    // A wall's end ways go round: how far they should keep from it, and the places to turn at then (the first instead of
    // `close`, where the shortest way turns).
    struct End {
        Pos at, close;
        float clear;
        std::vector<Pos> places;
    };
    // The corners a way can turn at on one floor, and which of them see each other.
    struct Graph {
        std::vector<Pos> at;
        std::vector<End> ends; // the wall's end each is at
        std::vector<std::vector<Link>> links;
        std::vector<std::vector<int>> inRoom; // by room
    };
    bool Tile(const Room& r, int i, int j) const { return i >= 0 && j >= 0 && i < r.w && j < r.h && r.tiles[static_cast<size_t>(j) * r.w + i]; }
    bool Free(Pos a, Pos b, const std::vector<int>& rooms) const;
    float Metres(const Graph& g, Pos a, Pos b, std::vector<size_t>* close = nullptr) const;
    End EndOf(Pos p, Pos off, Pos close, bool door, const std::vector<int>& rooms) const;
    void Pad(const Graph& g, const std::vector<int>& rooms, std::vector<Pos>* line) const;
    const Graph& Corners(int floor);
    const Graph* Made(int floor) const;

    std::vector<Room> rooms_;
    std::vector<std::vector<Wall>> walls_;
    std::vector<Pos> low_, high_;          // each room's walls' extent
    std::vector<Door> doors_;
    std::vector<std::vector<int>> near_;   // each room and those a door joins to it
    std::vector<std::pair<int, Graph>> graphs_; // by floor, made when first asked for
};

// A way as it's drawn: its turns rounded (kBendPx: how far from a corner the bend starts), in dashes with round ends, each a
// picture (PaintDash) laid along the line in as many pieces as it bends. `line` in pixels; the dashes are counted from its
// end (so they stay where they are as you walk along it).
constexpr float kDashOnPx = 5.0f, kDashOffPx = 5.5f; // between the middles of a dash's round ends / of one and the next's
constexpr float kDashWidthPx = 1.75f, kDashEdgePx = 1.0f, kBendPx = 6.0f;

struct DashPiece {
    struct Corner {
        Pos at;
        float u, v; // in PaintDash's picture
    } corner[4];
};
std::vector<DashPiece> Dashes(const std::vector<Pos>& line);

// A dash in `rgb` with its dark edge, along x in the middle: straight ARGB, kDashArt x kDashArt, kDashTexels to a pixel
// (drawn filtered: clear pixels have the edge's colour).
constexpr int kDashArt = 32;
constexpr float kDashTexels = 2.0f;
std::vector<uint32_t> PaintDash(uint32_t rgb);

// A lift button: the way it takes you.
enum class LiftKind { Up, Down, Boss, Other, Exit }; // (Exit: not a lift, the place you came in at)

// Generated dungeons' lift buttons: told by the item they're made from (0: not known), their model, or their name,
// "Button (up)", "(down)", "(boss)" and "(miniboss)"; anything else called a lift or an elevator is Other. False: not a
// lift.
bool LiftOf(const std::string& name, int item, int mesh, LiftKind* kind);

struct LiftAt {
    LiftKind kind = LiftKind::Other;
    Pos at;
    int floor = 0;
};

// Your way through a generated dungeon: where you came in, and which way its lifts go on - the kind of lift on the
// floor you came in on (Other: not known yet).
struct Trip {
    bool entered = false;
    int entryFloor = 0;
    Pos entrance;
    LiftKind onward = LiftKind::Other;
};

// Fills in `onward` once a lift on the entry floor says it. True if it did.
bool Learn(Trip* trip, const std::vector<LiftAt>& lifts);
// Where the two ways on a floor go. Onward: the lift that goes on, else the boss's, else one that doesn't say. Back:
// the lift the other way; on the entry floor the way out. Nothing in a place without lifts (a shop, a flat).
void GoalsOn(const Trip& trip, const std::vector<LiftAt>& lifts, int floor, std::vector<Pos>* onward, std::vector<Pos>* back);

constexpr uint32_t kOnwardRgb = 0x40E0D0, kBackRgb = 0xFFA63C, kBossRgb = 0xF0584C; // the ways, a boss's lift

// A lift's mark on the map: a small dark box with a rim in its way's colour (a boss's red) and a white arrow up / down, a
// circle with a cross for a boss's (as on its button), both arrows for one that doesn't say, a door for the way out.
// Straight ARGB, kLiftArt x kLiftArt, (kLiftMid, kLiftMid) on the place.
constexpr int kLiftArt = 16;
constexpr float kLiftMid = 7.5f, kLiftScale = 9.0f / 11.0f; // (the box's rim 9 px across)
std::vector<uint32_t> PaintLift(LiftKind kind, bool back);

} // namespace prk::minimap::rooms
