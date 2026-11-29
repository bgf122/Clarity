#pragma once

// What part of a planet map the mission map shows (no game calls): a level of the map (the - / + buttons step
// through them), that level scaled (the mouse wheel: kScales), and the level's pixel at the middle of the map's
// area.
#include "../../core/planet.h"

#include <cstdint>
#include <vector>

namespace prk::missionmap::view {

// A place on the planet: a playfield and a spot in it (metres).
struct Place {
    uint32_t zone = 0;
    float x = 0.0f, z = 0.0f;
};

// The wheel's steps: GUI units a texel of the level shown (kUnscaled = 1:1).
constexpr float kScales[] = {0.1f, 0.14f, 0.2f, 0.25f, 0.35f, 0.5f, 0.7f, 1.0f, 1.4f, 2.0f, 2.8f};
constexpr int kScaleCount = static_cast<int>(sizeof(kScales) / sizeof(kScales[0]));
constexpr int kUnscaled = 7;

struct View {
    int level = 0;
    int scale = kUnscaled; // index into kScales
    float cx = 0.0f, cy = 0.0f;
    float Scale() const { return kScales[scale]; }
};

// The smallest zoom a fit may use: below it a detailed layer is too busy to read.
constexpr int kFitMinScale = 5; // kScales[5] = 0.5

// On `level`, the largest scale step from 1:1 down to kFitMinScale at which every place fits in an area w x h
// (with room for a marker at the edges), centred on them; if they don't fit even at kFitMinScale, that step
// and *fits = false. False (and *out untouched) if none of them is on the map.
bool FitOnLevel(const planet::Map& map, const std::vector<Place>& places, int level, float w, float h, View* out, bool* fits);
// The same spot of the map on another level, 1:1.
View ToLevel(const planet::Map& map, const View& v, int level);
// Keeps the map's picture over as much of the area as it can (no panning off into nothing).
void Clamp(const planet::Map& map, View* v, float w, float h);
// Where a place is on a level (pixels). False if its zone isn't on the map.
bool LevelPixel(const planet::Map& map, int level, const Place& p, float* x, float* y);

} // namespace prk::missionmap::view
