#pragma once

// The mission map's markers (no game calls, so the preview tool paints them the same): the minimap's + / -
// badge (a dark edge, the gunmetal ring lit from the top, a dark inside) with the mission's number (as in the
// list) in the badges' teal over a dark outline; on the selected one the badge's ring is gold (one outline,
// the same size).
#include <cstdint>
#include <vector>

namespace prk::missionmap::marker {

constexpr float kBadgeR = 11.0f; // as the minimap's badge
constexpr int kCanvas = 32;      // the painting, its centre on the place

// The marker as straight ARGB, kCanvas x kCanvas at the top-left of a texW x texH image.
std::vector<uint32_t> Paint(int number, bool selected, int texW, int texH);

// How far from its centre a click still hits it.
inline float HitRadius(bool /*selected*/)
{
    return kBadgeR + 1.5f;
}

} // namespace prk::missionmap::marker
