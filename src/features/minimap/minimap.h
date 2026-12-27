#pragma once

#include <cstdint>

// The minimap ([Minimap]), shown only while you're indoors: the rooms' walls, lifts and ways as lines over the world - no
// floor, no background, no frame: a Clarity GUI window whose view draws
// itself with the game's renderer (render_t::RenderTriangleFan, as the game's local map does), so it
// works with any renderer. The game's own local map and compass are left alone. It also reads and draws the planet
// maps for the mission map (it no longer shows them itself).
namespace prk::planet {
struct Map;
}

namespace prk::minimap {

bool Install();

// Turns it on / off (its key), as its option does: saved with the character. Game thread.
void Toggle();

// The planet maps the player picked in the game's planet map window (0 = Rubi-Ka, 1 = Shadowlands; DValues
// PlanetMapIndexFile / ShadowlandMapIndexFile), read again when the choice changes. Null if it isn't loaded.
// Game thread; also for other features (the mission map).
const planet::Map* PlanetMap(int which);
// The map a playfield is on (-1: neither).
int PlanetMapOf(uint32_t zone);
// Where you are on the planet maps: your playfield and place, or inside (a dungeon, a mission) the last
// place you were outdoors. False if neither is known.
bool PlanetSpot(int* map, uint32_t* zone, float* x, float* z);

// A planet map in a screen rectangle (GUI units, l..r, t..b), drawn with the game's renderer from a view's
// Render: level `level` of map `map`, a texel a GUI unit, its pixel (originX, originY) at the top-left; then
// the marks in the planet map window's own images (a mission: GFX_GUI_PLANETMAP_MISSION_MARKER2, you:
// GFX_GUI_PLANETMAP_PLAYER_MARKER), in order, all cut to the rectangle; then the GUI's depth over it, so the
// window it's in doesn't draw over it. The tiles are kept as textures (a few new ones read a frame).
struct AreaMark {
    float x = 0.0f, y = 0.0f; // the level's pixels
    bool you = false;
    float alpha = 1.0f;
    // Instead of the game's image: a texture of the caller's, w x h of it (u1, v1 its share of the texture)
    // drawn 1:1 with its point (hotX, hotY) on the place.
    void* tex = nullptr;
    float w = 0.0f, h = 0.0f, u1 = 1.0f, v1 = 1.0f, hotX = 0.0f, hotY = 0.0f;
};
// Parts of the rectangle left out of the depth written over it (GUI units): where the game's own views over the
// map (buttons) are drawn - each its own, so the map shows between them.
struct AreaHole {
    float l = 0.0f, t = 0.0f, r = 0.0f, b = 0.0f;
};
constexpr int kMaxAreaHoles = 4;
// scale: GUI units a texel (the tiles scaled, filtered; the marks still 1:1, at their scaled places).
void DrawPlanetArea(void* viewport, int map, int level, float originX, float originY, float l, float t, float r, float b,
                    const AreaMark* marks, int count, const AreaHole* holes = nullptr, int holeCount = 0, float scale = 1.0f);

} // namespace prk::minimap
