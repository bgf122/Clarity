#include "dungeon.h"

#include "log.h"
#include "n3.h"

#include <windows.h>

#include <algorithm>
#include <cstring>

namespace prk::dungeon {

namespace {

constexpr uint32_t kTypeCharacter = 50000;
constexpr float kWholePlayfield = 5000.0f; // metres
constexpr size_t kMaxRooms = 4096;
constexpr int kDynelIdentity = 0x14; // n3Dynel_t (the vicinity list filters by the type there)

struct Quat {
    float x, y, z, w;
};
struct List { // VS2010 std::vector
    void** first;
    void** last;
    void** end;
};

using VicinityFn = void(__thiscall*)(const void* playfield, List* out, const game::Vec3* at, float range, uint32_t type);
using GetTilemapFn = const void*(__thiscall*)(const void* playfield);
using RoomsFn = const List*(__thiscall*)(const void* playfield); // std::vector<n3Room_t*>&, inside GetRoom
using RoomIntFn = int(__thiscall*)(const void* room);
using RoomDoorIntFn = int(__thiscall*)(const void* room, int door);
using DoorPosFn = void(__thiscall*)(void* room, int door, const void* tilemap, game::Vec3* at, Quat* rot);
using RoomNameFn = const char*(__thiscall*)(const void* room);
using RoomPosFn = const game::Vec3*(__thiscall*)(const void* room);
using DynelPosFn = const game::Vec3*(__thiscall*)(const void* dynel);
using CrtDeleteFn = void(__cdecl*)(void*);

VicinityFn g_vicinity;
GetTilemapFn g_tilemap;
RoomsFn g_rooms;
RoomIntFn g_isDungeon, g_numDoors, g_floor;
RoomDoorIntFn g_connectZone;
DoorPosFn g_doorPos;
RoomNameFn g_roomName;
RoomPosFn g_roomPos;
DynelPosFn g_dynelPos;
CrtDeleteFn g_crtDelete;
bool g_roomsOk = false, g_thingsOk = false;

template <typename T>
bool Resolve(T& fn, const char* module, const char* name)
{
    HMODULE m = GetModuleHandleA(module);
    fn = m ? reinterpret_cast<T>(GetProcAddress(m, name)) : nullptr;
    if (!fn)
        Log("[dungeon] missing export %s!%s", module, name);
    return fn != nullptr;
}

const List* RoomList(const void* playfield)
{
    if (!g_roomsOk || !playfield || !(g_isDungeon(playfield) & 0xFF)) // (a bool: only al counts)
        return nullptr;
    const List* rooms = g_rooms(playfield);
    if (!rooms || !rooms->first || rooms->last < rooms->first || static_cast<size_t>(rooms->last - rooms->first) > kMaxRooms)
        return nullptr;
    return rooms;
}

} // namespace

bool Init()
{
    const char* n3 = "N3.dll";
    g_roomsOk = true;
    g_roomsOk &= Resolve(g_isDungeon, n3, "?IsDungeon@n3Playfield_t@@QBE_NXZ");
    g_roomsOk &= Resolve(g_tilemap, n3, "?GetTilemap@n3Playfield_t@@QBEPBVn3Tilemap_t@@XZ");
    g_roomsOk &= Resolve(g_numDoors, n3, "?GetNumDoors@n3Room_t@@QBEHXZ");
    g_roomsOk &= Resolve(g_connectZone, n3, "?GetDoorConnectZone@n3Room_t@@QBEHH@Z");
    g_roomsOk &= Resolve(g_doorPos, n3, "?GetDoorPosRot@n3Room_t@@QAEXHABVn3Tilemap_t@@AAVVector3_t@@AAVQuaternion_t@@@Z");
    g_roomsOk &= Resolve(g_floor, n3, "?GetFloor@n3Room_t@@QBEHXZ");
    g_roomsOk &= Resolve(g_roomName, n3, "?GetName@n3Room_t@@QBEPBDXZ");
    g_roomsOk &= Resolve(g_roomPos, n3, "?GetPos@n3Room_t@@QBEABVVector3_t@@XZ");
    // GetRoom(index) doesn't check the index; it starts by asking for the playfield's room list (push ebp; mov ebp, esp;
    // call): that function gives how many there are.
    const uint8_t* getRoom = nullptr;
    g_roomsOk &= Resolve(getRoom, n3, "?GetRoom@n3Playfield_t@@QBEPBVn3Room_t@@H@Z");
    if (getRoom) {
        static constexpr uint8_t kStart[] = {0x55, 0x8B, 0xEC, 0xE8};
        if (memcmp(getRoom, kStart, sizeof kStart) == 0) {
            int32_t rel;
            memcpy(&rel, getRoom + 4, 4);
            g_rooms = reinterpret_cast<RoomsFn>(reinterpret_cast<uintptr_t>(getRoom) + 8 + rel);
        } else {
            Log("[dungeon] GetRoom isn't as expected - no doors on the minimap");
            g_roomsOk = false;
        }
    }
    g_thingsOk = Resolve(g_vicinity, n3,
                         "?GetVicinityDynelList@n3Playfield_t@@QBEXAAV?$vector@PAVn3Dynel_t@@V?$allocator@PAVn3Dynel_t@@@std@@@std@@ABVVector3_t@@MW4TypeID_e@@@Z");
    g_thingsOk &= Resolve(g_dynelPos, n3, "?GetGlobalPos@n3Dynel_t@@QBEABVVector3_t@@XZ");
    g_thingsOk &= Resolve(g_crtDelete, "msvcr100.dll", "??3@YAXPAX@Z");
    return g_roomsOk;
}

std::vector<Door> Doors()
{
    std::vector<Door> out;
    const void* playfield = game::CurrentPlayfield();
    const List* rooms = RoomList(playfield);
    const void* tilemap = rooms ? g_tilemap(playfield) : nullptr;
    if (!tilemap)
        return out;
    const int count = static_cast<int>(rooms->last - rooms->first);
    for (int r = 0; r < count; ++r) {
        void* room = rooms->first[r];
        if (!room)
            continue;
        const int doors = g_numDoors(room);
        for (int d = 0; d < doors; ++d) {
            const int to = g_connectZone(room, d);
            if (to < 0 || to >= count || to == r)
                continue;
            Door door;
            Quat rot{};
            g_doorPos(room, d, tilemap, &door.at, &rot);
            door.room = r;
            door.to = to;
            door.floor = g_floor(room);
            out.push_back(door);
        }
    }
    return out;
}

std::vector<Thing> Things()
{
    std::vector<Thing> out;
    const void* playfield = game::CurrentPlayfield();
    game::Vec3 me{};
    if (!g_thingsOk || !playfield || !n3::Position(game::Identity{kTypeCharacter, game::ClientInstance()}, &me))
        return out;
    List list{}; // (msvcr100's memory)
    g_vicinity(playfield, &list, &me, kWholePlayfield, 0); // type 0: any
    for (void** p = list.first; p && p != list.last; ++p) {
        Thing t;
        if (!*p)
            continue;
        t.id = *reinterpret_cast<const game::Identity*>(static_cast<const uint8_t*>(*p) + kDynelIdentity);
        if (t.id.type == kTypeCharacter)
            continue;
        if (const game::Vec3* at = g_dynelPos(*p))
            t.at = *at;
        t.name = n3::Name(t.id);
        out.push_back(std::move(t));
    }
    if (list.first)
        g_crtDelete(list.first);
    return out;
}

void LogRooms()
{
    const void* playfield = game::CurrentPlayfield();
    const List* rooms = RoomList(playfield);
    const void* tilemap = rooms ? g_tilemap(playfield) : nullptr;
    if (!tilemap)
        return;
    const int count = static_cast<int>(rooms->last - rooms->first);
    Log("[dungeon] %d rooms", count);
    for (int r = 0; r < count; ++r) {
        void* room = rooms->first[r];
        if (!room)
            continue;
        const char* name = g_roomName(room);
        const game::Vec3* at = g_roomPos(room);
        std::string doors;
        for (int d = 0, n = g_numDoors(room); d < n; ++d) {
            const int to = g_connectZone(room, d);
            if (to < 0)
                continue;
            game::Vec3 p{};
            Quat rot{};
            g_doorPos(room, d, tilemap, &p, &rot);
            char b[64];
            snprintf(b, sizeof b, " ->%d (%.1f %.1f %.1f)", to, p.x, p.y, p.z);
            doors += b;
        }
        Log("[dungeon] room %d \"%.40s\" floor %d at %.1f %.1f %.1f, doors:%s", r, name ? name : "", g_floor(room), at ? at->x : 0.0f,
            at ? at->y : 0.0f, at ? at->z : 0.0f, doors.empty() ? " none" : doors.c_str());
    }
}

} // namespace prk::dungeon
