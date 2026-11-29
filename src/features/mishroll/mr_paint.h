#pragma once

// The chosen mission reward's painted parts (no game calls, so the preview tool paints them the same): the row
// in the mission window, and the reward window's text lines and background. Every pixel opaque or clear (see the
// GUI depth notes in CLAUDE.md): dark panels, clear boxes where the game's icons and buttons go.
#include "../../core/canvas.h"

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace prk::mishroll::paint {

bool EnsureFonts();

// --- the row in the mission window ---
struct RowState {
    enum Kind { kChecking, kNone, kChosen } kind = kChecking;
    std::wstring name;
    int ql = 0, lo = 0, hi = 0; // chosen QL, the QL range it could be chosen at
    int cost = 0;               // credits a roll (0: not known)
};
// Two lines: the chosen item and its QL across the whole width, then a short note left of the buttons.
constexpr int kRowH = 46, kRowIcon = 24;
constexpr int kRowButtonW = 60, kRowButtonH = 20, kRowButtonGap = 4, kRowButtonInset = 6;
RECT RowIconRect(int w, int h);
RECT RowButtonRect(int i, int w, int h); // 0 = "Choose...", 1 = "Clear" (right / bottom exclusive)
void PaintRow(gfx::Canvas& c, const RowState& s);

// --- a line of text on a dark panel (the reward window's labels, the item, the server's answer) ---
constexpr uint32_t kTextRgb = 0xE6E9EC, kDimRgb = 0x8A96A2, kGoodRgb = 0x7ED67E, kBadRgb = 0xFF7A6B, kGoldRgb = 0xE8C547;
void PaintLine(gfx::Canvas& c, const std::wstring& text, uint32_t rgb);
// The window's content background (the game's framed window has none: the world showed in the gaps).
void PaintBackground(gfx::Canvas& c);

std::wstring Grouped(int v); // 56000 -> "56,000"

} // namespace prk::mishroll::paint
