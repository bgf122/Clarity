#include "dungeon.h"

#include "log.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <string>

namespace prk::dungeon {

namespace {

constexpr uint32_t kTypeCharacter = 50000;
constexpr size_t kMaxRooms = 4096, kMaxThings = 50000;
constexpr int kDynelIdentity = 0x14; // n3Dynel_t (the game filters its lists by the type there)

struct Quat {
    float x, y, z, w;
};
struct List { // VS2010 std::vector
    void** first;
    void** last;
    void** end;
};

using ChildrenFn = const List*(__thiscall*)(void* playfield); // std::vector<n3Dynel_t*>&: all it holds
using GetTilemapFn = const void*(__thiscall*)(const void* playfield);
using RoomsFn = const List*(__thiscall*)(const void* playfield); // std::vector<n3Room_t*>&, inside GetRoom
using RoomIntFn = int(__thiscall*)(const void* room);
using RoomDoorIntFn = int(__thiscall*)(const void* room, int door);
using DoorPosFn = void(__thiscall*)(void* room, int door, const void* tilemap, game::Vec3* at, Quat* rot);
using RoomNameFn = const char*(__thiscall*)(const void* room);
using RoomPosFn = const game::Vec3*(__thiscall*)(const void* room);
using DynelPosFn = const game::Vec3*(__thiscall*)(const void* dynel);
using TilePosFn = game::Vec3*(__thiscall*)(const void* room, game::Vec3* out, int x, int z, const void* tilemap);
using ToMeshFn = void(__thiscall*)(const void* room, const game::Vec3* world, game::Vec3* out, const void* tilemap);
using RoomIdFn = uint32_t(__thiscall*)(const void* room);
using AcquireFn = const void*(__cdecl*)(const game::Identity* id);
using ReleaseFn = void(__cdecl*)(const void* object);
using TrianglesFn = void(__thiscall*)(const void* surface, void* list); // std::vector<Vector3_t>&
using DeleteFn = void(__cdecl*)(void* memory);

constexpr int kRoomRect = 0x48;               // n3Room_t: its tiles in the tilemap, uint16 x0, z0, x1, z1 (the last not in it)
constexpr uint32_t kTypeRoomSurface = 1000013; // the collision meshes' type in the game's database
constexpr size_t kMaxPoints = 3 * 400000;

ChildrenFn g_children;
GetTilemapFn g_tilemap;
RoomsFn g_rooms;
RoomIntFn g_isDungeon, g_numDoors, g_floor;
RoomDoorIntFn g_connectZone;
DoorPosFn g_doorPos;
RoomNameFn g_roomName;
RoomPosFn g_roomPos;
DynelPosFn g_dynelPos;
TilePosFn g_tilePos;
ToMeshFn g_toMesh;
RoomIdFn g_surfaceId;
AcquireFn g_acquire;
ReleaseFn g_release;
TrianglesFn g_triangles;
DeleteFn g_delete;
const void* g_surfaceVtable;
bool g_roomsOk = false, g_thingsOk = false, g_meshOk = false;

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

// The room, and the tilemap it's part of; null if there's no such room.
void* RoomOf(int room, const void** tilemap)
{
    const void* playfield = game::CurrentPlayfield();
    const List* rooms = RoomList(playfield);
    if (!g_meshOk || !rooms || room < 0 || room >= rooms->last - rooms->first)
        return nullptr;
    *tilemap = g_tilemap(playfield);
    return *tilemap ? rooms->first[room] : nullptr;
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
    g_thingsOk = Resolve(g_children, n3,
                         "?GetDynelChildren@n3Playfield_t@@QAEAAV?$vector@PAVn3Dynel_t@@V?$allocator@PAVn3Dynel_t@@@std@@@std@@XZ");
    g_thingsOk &= Resolve(g_dynelPos, n3, "?GetGlobalPos@n3Dynel_t@@QBEABVVector3_t@@XZ");
    g_meshOk = Resolve(g_tilePos, n3, "?GetTileCenterGlobalPos@n3Room_t@@QBE?AVVector3_t@@HHPBVn3Tilemap_t@@@Z");
    g_meshOk &= Resolve(g_toMesh, n3, "?CalcTemplatePosFromGlobalPos@n3Room_t@@QBEXABVVector3_t@@AAV2@PBVn3Tilemap_t@@@Z");
    g_meshOk &= Resolve(g_surfaceId, n3, "?GetSurfaceInstanceID@n3Zone_t@@QBEIXZ"); // (a room is a zone)
    g_meshOk &= Resolve(g_acquire, n3, "?AquireFromRDB@DBCacheManager_t@@SAPBVDbObject_t@@ABVIdentity_t@@@Z");
    g_meshOk &= Resolve(g_release, n3, "?ReleaseObject@DBCacheManager_t@@SAXPBVDbObject_t@@@Z");
    g_meshOk &= Resolve(g_triangles, n3,
                        "?GetAllTriangles@n3SurfaceResource_t@@QAEXAAV?$vector@VVector3_t@@V?$allocator@VVector3_t@@@std@@@std@@@Z");
    g_meshOk &= Resolve(g_surfaceVtable, n3, "??_7n3SurfaceResource_t@@6BDbObject_t@@@");
    g_meshOk &= Resolve(g_delete, "msvcr100.dll", "??3@YAXPAX@Z");
    return g_roomsOk;
}

int RoomCount()
{
    const List* rooms = RoomList(game::CurrentPlayfield());
    return rooms ? static_cast<int>(rooms->last - rooms->first) : 0;
}

std::vector<game::Vec3> FloorCorners(int room)
{
    std::vector<game::Vec3> out;
    const void* tilemap = nullptr;
    const void* r = RoomOf(room, &tilemap);
    if (!r)
        return out;
    uint16_t rect[4];
    memcpy(rect, static_cast<const uint8_t*>(r) + kRoomRect, sizeof rect);
    if (rect[2] <= rect[0] || rect[3] <= rect[1] || rect[2] - rect[0] > 512 || rect[3] - rect[1] > 512)
        return out;
    if (rect[2] - rect[0] < 2 || rect[3] - rect[1] < 2)
        return out;
    // A tile's height is its far corner's, though the position the game gives with it is its middle's: half a tile on. The
    // near corners of the first row and column belong to the tiles before them.
    game::Vec3 first{}, across{}, down{};
    g_tilePos(r, &first, rect[0], rect[1], tilemap);
    g_tilePos(r, &across, rect[0] + 1, rect[1], tilemap);
    g_tilePos(r, &down, rect[0], rect[1] + 1, tilemap);
    const float hx = (across.x + down.x) * 0.5f - first.x, hz = (across.z + down.z) * 0.5f - first.z;
    for (int z = rect[1] ? rect[1] - 1 : 0; z < rect[3]; ++z)
        for (int x = rect[0] ? rect[0] - 1 : 0; x < rect[2]; ++x) {
            game::Vec3 at{};
            g_tilePos(r, &at, x, z, tilemap);
            at.x += hx;
            at.z += hz;
            out.push_back(at);
        }
    return out;
}

std::vector<game::Vec3> Mesh(int room)
{
    std::vector<game::Vec3> out;
    const void* tilemap = nullptr;
    const void* r = RoomOf(room, &tilemap);
    const game::Identity id{kTypeRoomSurface, r ? g_surfaceId(r) : 0};
    const void* surface = r && id.instance ? g_acquire(&id) : nullptr;
    if (!surface)
        return out;
    if (*static_cast<const void* const*>(surface) == g_surfaceVtable) {
        struct { game::Vec3* first; game::Vec3* last; game::Vec3* end; } list{}; // VS2010 std::vector (msvcr100's memory)
        g_triangles(surface, &list);
        if (list.first && list.last > list.first && static_cast<size_t>(list.last - list.first) <= kMaxPoints)
            out.assign(list.first, list.last);
        if (list.first)
            g_delete(list.first);
    }
    g_release(surface);
    return out;
}

bool ToMesh(int room, const game::Vec3& world, game::Vec3* out)
{
    const void* tilemap = nullptr;
    const void* r = RoomOf(room, &tilemap);
    if (!r)
        return false;
    g_toMesh(r, &world, out, tilemap);
    return true;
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
    void* playfield = const_cast<void*>(game::CurrentPlayfield());
    const List* list = g_thingsOk && playfield ? g_children(playfield) : nullptr;
    if (!list || !list->first || list->last < list->first || static_cast<size_t>(list->last - list->first) > kMaxThings)
        return out;
    for (void** p = list->first; p != list->last; ++p) {
        if (!*p)
            continue;
        Thing t;
        t.id = *reinterpret_cast<const game::Identity*>(static_cast<const uint8_t*>(*p) + kDynelIdentity);
        if (t.id.type == kTypeCharacter)
            continue;
        if (const game::Vec3* at = g_dynelPos(*p))
            t.at = *at;
        out.push_back(t);
    }
    return out;
}

std::string RoomName(int room)
{
    const List* rooms = RoomList(game::CurrentPlayfield());
    if (!rooms || room < 0 || room >= rooms->last - rooms->first || !rooms->first[room])
        return {};
    const char* name = g_roomName(rooms->first[room]);
    return name ? std::string(name, strnlen(name, 40)) : std::string();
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
