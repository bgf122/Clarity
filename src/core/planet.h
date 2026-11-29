#pragma once

// The game's planet maps (cd_image/textures/PlanetMap), read as the planet map window reads them: an index
// file (GUI 0x1004CB0C) names a coordinates file and the zoom levels (TextureSize, Size, Tiles, MapRect, a
// FilePos per tile, column by column, into a File of PNG images); the coordinates file places each playfield
// (<Playfield id name x xscale z zscale>). Where a place is on a level, as the planet map window (GUI
// 0x1004B81A): pixel x = (zone x + x - 31022) * (MapRect width / 18751) * xscale + MapRect left, pixel y =
// MapRect height - ((zone z + z - 24880) * (MapRect height / 24115) * zscale + MapRect top).
// No game calls: used by the minimap (which draws them, also for the mission map).
#include <windows.h>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace prk::planet {

struct Level {
    int texture = 128, cols = 0, rows = 0;
    int left = 0, top = 0, right = 0, bottom = 0; // MapRect
    std::vector<uint32_t> pos;                    // FilePos, column by column
    int file = 0;                                 // its File (each level names one; maps differ in sharing)
};
struct TileFile {
    std::string name;                // as in the index
    std::wstring path;
    std::vector<uint32_t> sortedPos; // every FilePos into it, for the tiles' lengths
    uint64_t size = 0;
};
struct Zone {
    float x = 0, z = 0, xscale = 1, zscale = 1;
    std::string name;
};
struct Map {
    bool loaded = false, ok = false;
    std::vector<TileFile> files;
    std::vector<Level> levels; // as in the index, the overview first
    std::map<uint32_t, Zone> zones;
};

// Reads a map: `dir` is the PlanetMap folder (ending in a backslash), `indexFile` as the DValues name it
// ("Normal/PlanetMapIndexNormal.txt"). `who` prefixes the log lines. map.ok if it can be drawn.
void Load(Map& map, const std::wstring& dir, const std::string& indexFile, const char* who);

// Where a place (x, z in a zone, metres) is on a level (pixels).
void Pixel(const Zone& z, const Level& l, float x, float zz, float* px, float* py);
// Pixels a metre on a level, east and south.
void PixelsPerMetre(const Zone& z, const Level& l, float* ppmX, float* ppmZ);

// A PNG to ARGB with Windows' decoder (WIC; COM is started on the calling thread if it has none).
bool DecodePng(const uint8_t* data, size_t n, std::vector<uint32_t>* out, int* w, int* h);

// Tile (col, row) of a level as ARGB pixels, read from its file and decoded. False if it can't be.
bool ReadTile(const Map& map, int level, int col, int row, std::vector<uint32_t>* argb, int* w, int* h);

} // namespace prk::planet
