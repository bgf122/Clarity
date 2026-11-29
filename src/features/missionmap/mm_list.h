#pragma once

// The mission list in the mission terminal's window (no game calls, so the preview tool paints it the same):
// a card per offered mission - the mission type's icon on its left, its title, its rewards (a line each: the
// item's icon and name), the cash and XP. The icons are the game's own, put over the card's clear boxes by
// the caller. Every pixel opaque or clear (see the GUI depth notes in CLAUDE.md): opaque dark cards, clear
// gaps and icon boxes. The selected one edged in gold.
#include "../../core/canvas.h"

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace prk::missionmap::list {

struct Metrics {
    int pad = 3, gap = 3;
    int icon = 48;      // the mission type's icon (the game's, at its own size)
    int textX = 57;     // the text's left edge
    int titleH = 17;    // the title's line
    int rewardH = 26;   // a reward's line
    int rewardIcon = 24; // a reward's icon (the game's, at half size)
    int moneyH = 17;    // the cash and XP line
};
Metrics MetricsFor(float scale = 1.0f);

struct Row {
    std::wstring title;               // the mission's (as the game has it, cut short)
    std::vector<std::wstring> rewards; // the reward items' names
    int cash = 0, xp = 0;
    bool selected = false;
};

int CardHeight(const Metrics& m, const Row& r);
int Height(const Metrics& m, const std::vector<Row>& rows);
// Card i's rectangle (pixels) in a list w wide.
RECT CardRect(const Metrics& m, const std::vector<Row>& rows, int i, int w);
// Where card i's mission type icon goes, and its reward j's icon (pixels).
RECT IconRect(const Metrics& m, const std::vector<Row>& rows, int i);
RECT RewardIconRect(const Metrics& m, const std::vector<Row>& rows, int i, int j);
// The card at (x, y) (pixels), or -1.
int CardAt(const Metrics& m, const std::vector<Row>& rows, int x, int y, int w);
// In card i, the reward line at (x, y) (its icon or name; pixels), or -1.
int RewardAt(const Metrics& m, const std::vector<Row>& rows, int i, int x, int y);

bool EnsureFonts(float scale);
void Paint(gfx::Canvas& c, const Metrics& m, const std::vector<Row>& rows);

} // namespace prk::missionmap::list
