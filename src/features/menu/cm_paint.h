#pragma once

// The /clarity window's painted content (no game calls, so the preview tool paints it the same): "CLARITY" and the
// version, every feature with an on / off switch and a line saying what it is, Clarity's chat commands and its keys.
// It sits in a real game window (core/dock), whose frame and close button are the game's. Every pixel opaque.
#include "../../core/canvas.h"

#include <windows.h>

#include <string>
#include <vector>

namespace prk::menu::paint {

bool EnsureFonts();

struct Feature {
    std::wstring name, what;
    bool on = false;
};

constexpr int kW = 500;
int Height(int features);
RECT FeatureRect(int i); // the row (a click anywhere on it switches it)
void Paint(gfx::Canvas& c, const std::wstring& version, const std::vector<Feature>& features, int hover);
// One feature's row again (over what Paint painted): a switch or the mouse moving onto / off it.
void PaintFeature(gfx::Canvas& c, int i, const Feature& f, bool hover);

} // namespace prk::menu::paint
