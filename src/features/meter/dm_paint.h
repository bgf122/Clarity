#pragma once

// The damage meter's painted content (no game calls, so the preview tool paints it the same). It sits in a real game
// window (core/dock) the player can resize. Every pixel opaque.
#include "../../core/canvas.h"
#include "dm_data.h"

#include <windows.h>

#include <string>
#include <vector>

namespace prk::meter::paint {

bool EnsureFonts();

constexpr int kMinW = 270, kMaxW = 700, kMinRows = 5, kMaxRows = 30;
int Height(int rows);  // the height that shows that many rows
int RowsIn(int h);     // whole rows a height shows

enum class Tab { Fight, Session, History };

struct View {
    Tab tab = Tab::Fight;
    unsigned fight = 0;  // History: the fight opened from the list (its id); 0: the list
    bool detail = false; // one dealer's sources
    uint64_t key = 0;    // whose
    int first = 0;       // the first row shown
    bool post = false;   // the Post button's list is open
    unsigned channels = 0; // the channels there are to post in: bit 0 vicinity, 1 team, 2 raid
};

enum { kNone = -1, kTabFight = -2, kTabSession = -3, kReset = -4, kBack = -5, kPost = -6, kPostIn = -9, kTabHistory = -10 };
constexpr int kChannels = 3; // kPostIn + 0..2: post in vicinity, the team, the raid
// (0 and up: a row's index, from the top of the list)
// What's at a point of a w x h content showing `count` rows. While the Post list is open: only it and its button.
int HitAt(int x, int y, int w, int h, const View& v, int count);
int Count(const Data& d, const View& v); // the list's rows
const Segment* Shown(const Data& d, const View& v); // whose numbers they are; null: the list of fights

void Paint(gfx::Canvas& c, const Data& d, const View& v, int hover);

} // namespace prk::meter::paint
