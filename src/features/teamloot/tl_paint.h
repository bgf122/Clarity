#pragma once

// The loot options in the team window, painted (no game calls, so the preview tool paints them the same): the team's
// loot rule (FFA / Leader / Alpha / Roll) and, while it's Roll, two drop-downs: the rarity it rolls from and the rarities you
// pass on by yourself; and the list a drop-down opens. As wide
// as the team window lets it (the roll-up column is only some 190 px). Every pixel opaque.
#include "../../core/canvas.h"

#include <windows.h>

#include <string>

namespace prk::teamloot::paint {

constexpr int kFullH = 96, kRuleOnlyH = 48; // with the roll rows, and without
constexpr int kMinW = 170, kMaxW = 420;
constexpr int kLevels = 5; // the roll levels: all, white, green, blue, purple (and better)
constexpr int kPasses = 6; // what you pass on: nothing, grey, white, green, blue, purple (and everything below)
constexpr int kDefaultLevel = 2; // green: what the server makes of ".team loot roll"

enum Rule { kRuleUnknown = -1, kRuleFfa, kRuleLeader, kRuleAlpha, kRuleRoll, kRuleCount };

// What the mouse can be on: a rule, or one of the drop-downs.
constexpr int kFirstRule = 0, kLevelField = kRuleCount, kPassField = kLevelField + 1, kHits = kPassField + 1;

struct State {
    int rule = kRuleUnknown; // the rule in use, as far as it's known; the roll rows show only with kRuleRoll
    int level = kDefaultLevel; // the level it rolls from
    bool canSet = false;     // you lead the team: the rule and the level can be set
    std::wstring note;       // on the heading's right
    int pass = 0;            // 0..kPasses - 1
    bool passOn = true;      // the passes work (they need the loot popup)
    int hover = -1;
    int open = -1; // the drop-down whose list is open (kLevelField / kPassField)
};

bool EnsureFonts();
RECT HitRect(int hit, int w);
int Height(int rule); // the two rows under the rule are only there while it's Roll
int HitAt(int x, int y, int w, int rule); // -1: none
void Paint(gfx::Canvas& c, const State& s); // the whole canvas (c.h = Height(s.rule))

// The open drop-down's list, in a window of its own: a line a choice, the one in use lit.
constexpr int kListW = 118, kItemH = 21;
int ListH(int open);
int ItemAt(int x, int y, int open); // -1: none
void PaintList(gfx::Canvas& c, const State& s, int hover); // for s.open

} // namespace prk::teamloot::paint
