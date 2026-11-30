#pragma once

// The missing-buff alert's painted parts (no game calls, so the preview tool paints them the same): the /auras
// picker (school tabs, the nano lines with "Me" / "Target" / "Combat" boxes) and the alert (a card per missing line). Every pixel
// opaque or clear (see the GUI depth notes in CLAUDE.md); clear boxes where the game's icons go.
#include "../../core/canvas.h"

#include <windows.h>

#include <string>
#include <vector>

namespace prk::auras::paint {

bool EnsureFonts();

// --- the picker ---
constexpr int kSchools = 5; // 1 Combat, 2 Medical, 3 Protection, 4 Psi, 5 Space (nano stat 405)
constexpr int kTabH = 24, kHeadH = 20, kRowH = 28, kRowIcon = 24;
constexpr int kPickW = 420, kVisibleRows = 12;     // the size it opens at
constexpr int kMinPickW = 390, kMinRows = 4;       // the least it can be resized to
constexpr int kMaxPickW = 1000, kMaxRows = 30;     // the most
int PickerHeight(int rows = kVisibleRows);         // the height that shows that many rows
// The window's size (pixels) the picker is laid out for: the width (kMinPickW..kMaxPickW) and as many whole rows as
// the height holds (kMinRows..kMaxRows). Everything below uses it.
void SetPickerSize(int w, int h);
int PickerWidth();
int VisibleRows();
struct PickRow {
    std::wstring name;
    bool me = false, target = false;
    bool combat = false; // its alert only in combat
};
RECT TabRect(int school); // school 1..5
RECT PickIconRect(int visibleIndex);
RECT MeBox(int visibleIndex);
RECT TargetBox(int visibleIndex);
RECT CombatBox(int visibleIndex);
int RowAt(int y, int first, int count); // the row (index) at y, or -1
void PaintPicker(gfx::Canvas& c, const std::wstring (&schools)[kSchools], int school, const std::vector<PickRow>& rows, int first,
                 const std::wstring& empty);

// --- the alert: a box per watched line ---
// A card: a dark panel with a 2 px edge in the label's colour (dashed while it's placed), the icon at its own size
// times the scale, "You" / "Target" / "Both" under it.
struct AlertMetrics {
    int cellW, cellH, icon, iconW, gap; // icon: its height
    int iconX, iconY;                   // the icon in its card
    int labelY, labelH;
    float scale;
};
AlertMetrics AlertMetricsFor(float scale, int iconW = 48, int iconH = 48);
RECT AlertIconRect(const AlertMetrics& m);
// dashed: unlocked and not missing (shown to be placed).
void PaintCard(gfx::Canvas& c, const AlertMetrics& m, const std::wstring& label, uint32_t rgb, bool dashed);

} // namespace prk::auras::paint
