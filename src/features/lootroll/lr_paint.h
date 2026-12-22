#pragma once

// The team loot popup's painted parts (no game calls, so the preview tool paints them the same): a row per item in
// Clarity's frame - a clear box where the game's icon of the item goes, its name, a timer bar in a silver bezel, and
// the choices - and the results list ("Loot Rolls", as WoW's). Need / Greed / Pass are bare icons, as WoW's (two dice,
// a stack of credits in Clarity's teal, a red "no" sign); any other choice (Take / Release / Forfeit) a word in a
// button. Every pixel opaque or clear (see the GUI depth notes in CLAUDE.md).
#include "../../core/canvas.h"

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace prk::lootroll::paint {

bool EnsureFonts();

// --- a roll's row ---

constexpr int kW = 420, kH = 78, kIcon = 48, kMaxButtons = 4;

struct RowView {
    std::wstring name;   // "Nanobot Infusion Device"
    int ql = 0;
    uint32_t nameRgb = 0; // the item's rarity colour, as the game's windows show it (0: none)
    std::wstring tag;    // a word on the right of the name line ("NODROP"), may be empty
    std::vector<std::wstring> buttons;
    int hover = -1, pressed = -1;
    bool hasIcon = true; // false: a stand-in box where the icon would be
};

RECT IconRect();
RECT SlotRect(const RECT& icon); // the game's item slot round an icon (54 x 54)
// The choices' places (right / bottom exclusive): an icon's is its hit area.
RECT ButtonRect(int i, const std::vector<std::wstring>& buttons);
RECT BarRect(const std::vector<std::wstring>& buttons);  // the bar's inside (the bezel round it)
RECT TickRect(const std::vector<std::wstring>& buttons); // what PaintBar changes: the bar's inside
RECT ChoicesRect(const std::vector<std::wstring>& buttons); // what PaintChoices changes
int ButtonAt(int x, int y, const std::vector<std::wstring>& buttons); // -1: none

// The row without its choices or its bar's inside (kept: a hover paints the choices over a copy of its ChoicesRect).
void PaintRowBase(gfx::Canvas& c, const RowView& v);
// The choices (hovered / pressed as v says), over what PaintRowBase painted there.
void PaintChoices(gfx::Canvas& c, const RowView& v);
void PaintRow(gfx::Canvas& c, const RowView& v); // both
// Draws every choice icon in every state once (kept), so the first hover doesn't wait for it (~10 ms each).
void WarmUp();
// The bar's inside: the part of the time left (0..1); all of BarRect, opaque, whatever was there.
void PaintBar(gfx::Canvas& c, const std::vector<std::wstring>& buttons, float fraction);

// --- the results list ---

enum Kind { kNeed, kGreed, kPass, kOther }; // (as lr_parse's RollKind)

struct ResultLine {
    std::wstring who;
    Kind kind = kOther;
    int value = 0;
    bool won = false, you = false;
};
struct ResultView {
    std::wstring name;
    int ql = 0;
    uint32_t nameRgb = 0;
    bool hasIcon = true;
    std::vector<ResultLine> lines;
};

constexpr int kResW = 300, kResMaxLines = 8, kResHead = 36;
constexpr int kResMaxH = 240; // the list's most height: what doesn't fit is hidden and scrolled to
int ResultsHeight(const std::vector<ResultView>& v); // all of them (of none: the heading and the margin)
int ResultItemHeight(const ResultView& r);           // one result's part of it
RECT ResultsBody(int h);                             // where the results show in a list h high (overflow hidden)
RECT ResultIconRect(int y);                          // the icon of the result whose top is at y (list pixels)
RECT ResultsCloseRect();
// The list (the canvas' height), its results `offset` pixels scrolled; a scrollbar on the right when they don't fit.
void PaintResults(gfx::Canvas& c, const std::vector<ResultView>& v, bool closeHover, int offset = 0);
// The X alone (ResultsCloseRect), over what PaintResults painted there with it not hovered.
void PaintClose(gfx::Canvas& c, bool hover);

// The icons on their own (for the preview): centred on (cx, cy), `size` pixels.
void PaintChoiceIcon(gfx::Canvas& c, Kind kind, float cx, float cy, float size, bool hot);

} // namespace prk::lootroll::paint
