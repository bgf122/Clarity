#pragma once

// The item search window's list and the quality level slider under the game's item text (no game calls, so the preview
// tool paints them the same). Every pixel opaque.
#include "../../core/canvas.h"

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace prk::itemsearch::paint {

bool EnsureFonts();

// --- the list ---

struct Row {
    std::wstring name;
    uint32_t rgb = 0xFFFFFF;
    int lo = 0, hi = 0;  // the quality levels there are
    bool shown = false; // the item window shows it
};

constexpr int kMinW = 330, kMaxW = 640, kMinRows = 6, kMaxRows = 30;
constexpr int kNone = -1;
int Height(int rows);
int RowsIn(int h);
int RowAt(int x, int y, int w, int h, int count, int first); // which one (from 0), or kNone
RECT IconRect(int place);                                    // where the row's icon goes (its place in the window, from 0)

struct List {
    std::vector<Row> rows; // those in the window
    int count = 0;         // all that were found
    int first = 0;
    int hover = kNone;
    std::wstring note;     // instead of rows
};
void PaintList(gfx::Canvas& c, const List& l);

constexpr int kLabelW = 52, kLabelH = 22;
void PaintLabel(gfx::Canvas& c); // "Search", left of the text field

// --- the slider ---

constexpr int kSliderH = 40, kSliderMinW = 200, kSliderMaxW = 1024;
enum Part { kNothing, kLess, kMore, kTrack };
Part SliderAt(int x, int y, int w);
int QlAt(int x, int w, int lo, int hi); // the quality level at that place of the track

struct Slider {
    int lo = 1, hi = 1, ql = 1;
    std::vector<int> marks; // where the item's name changes
    int hover = kNothing;
    bool dragging = false;
};
void PaintSlider(gfx::Canvas& c, const Slider& s);

} // namespace prk::itemsearch::paint
