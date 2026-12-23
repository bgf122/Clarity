#pragma once

#include "game.h"

#include <string>
#include <vector>

// The current dungeon as N3.dll has it (all exports, nothing hooked): its rooms' doors, and what stands in it.
// Game thread only.
namespace prk::dungeon {

bool Init();

struct Door {
    game::Vec3 at;
    int room = 0, to = 0; // the rooms' indices
    int floor = 0;
};

// Every door that leads to another room (n3Room_t::GetDoorConnectZone; a doorway of a room that isn't used has
// none). Empty outdoors, or when it can't be read.
std::vector<Door> Doors();

struct Thing {
    game::Identity id{};
    game::Vec3 at{};
};

// Everything in the playfield but characters, as far as the client has been told of it.
std::vector<Thing> Things();

// A room's name in the library it's from ("" if it has none).
std::string RoomName(int room);

// How many rooms the dungeon has (0: not in one).
int RoomCount();

// The corners of a room's floor tiles, world coordinates, with the floor's height there.
std::vector<game::Vec3> FloorCorners(int room);

// The collision mesh of the room in the library it's from: three points a triangle, in the library's own coordinates
// (ToMesh turns a world position into them). It has the room's walls, pillars, stairs and furniture, not its flat floor.
// Reads it from the game's database unless the game has it loaded: up to ~20 ms. Empty: it has none.
std::vector<game::Vec3> Mesh(int room);
bool ToMesh(int room, const game::Vec3& world, game::Vec3* out);

// The rooms and their doors into Clarity.log (to see how a dungeon is put together).
void LogRooms();

} // namespace prk::dungeon
