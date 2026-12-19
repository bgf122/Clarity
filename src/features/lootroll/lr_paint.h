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
    uint32_t nameRgb = 0; // the item's colour from the server's page (0: none)
    std::wstring tag;    // a word on the right of the name line ("NODROP"), may be empty
    std::vector<std::wstring> buttons;
    int hover = -1, pressed = -1;
    bool hasIcon = true; // false: a stand-in box where the icon would be
};

RECT IconRect();
// The choices' places (right / bottom exclusive): an icon's is its hit area.
RECT ButtonRect(int i, const std::vector<std::wstring>& buttons);
RECT BarRect(const std::vector<std::wstring>& buttons);  // the bar's inside (the bezel round it)
RECT TickRect(const std::vector<std::wstring>& buttons); // what PaintBar changes: the bar's inside and the time right of it
int ButtonAt(int x, int y, const std::vector<std::wstring>& buttons); // -1: none

// The row without its bar's inside (kept; each tick pastes the bar over a copy).
void PaintRow(gfx::Canvas& c, const RowView& v);
// The bar's inside: the part of the time left (0..1), and the time ("2:45") beside it.
void PaintBar(gfx::Canvas& c, const std::vector<std::wstring>& buttons, float fraction, int secondsLeft);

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

constexpr int kResW = 300, kResMaxLines = 8;
int ResultsHeight(const std::vector<ResultView>& v);
RECT ResultIconRect(const std::vector<ResultView>& v, size_t i);
RECT ResultsCloseRect();
void PaintResults(gfx::Canvas& c, const std::vector<ResultView>& v, bool closeHover);

// The icons on their own (for the preview): centred on (cx, cy), `size` pixels.
void PaintChoiceIcon(gfx::Canvas& c, Kind kind, float cx, float cy, float size, bool hot);

} // namespace prk::lootroll::paint
