#pragma once

// Which of a dungeon room's tiles can be walked on, worked out from the room's collision mesh (no game calls, so it can
// be tested without the game). The game's map has a floor texture on tiles inside rock, pillars and thick walls too.
#include <cstdint>
#include <vector>

namespace prk::minimap::solid {

struct Point {
    float x = 0.0f, y = 0.0f, z = 0.0f;
};

struct Shape {
    int w = 0, h = 0;            // tiles
    Point origin;                // tile (0, 0)'s middle; everything here is in the mesh's coordinates
    Point stepI, stepJ;          // to the next tile across / down
    std::vector<uint8_t> floor;  // w x h, 1 = has a floor
    std::vector<float> height;   // (w + 1) x (h + 1), the floor's height at the tiles' corners
    std::vector<Point> mesh;     // three a triangle
    std::vector<int> doors;      // the tiles (j * w + i) the ways in lead to (none: a room only a lift goes to)
};

enum : uint8_t {
    kWalk = 1,  // can be reached from a door, at whatever height
    kShutI = 2, // a wall between it and the next tile across, both walkable
    kShutJ = 4, // ... down
};

// w x h of the flags above. A room without doors, or with next to nothing within their reach: its largest open floor.
// Where nothing sensible comes out, every tile with a floor is walkable.
std::vector<uint8_t> Walk(const Shape& shape);

} // namespace prk::minimap::solid
