#pragma once

// The raid frames' look, painted in software (no game calls: tools/preview draws it too): a column a team, a cell a
// member - the profession's icon, the name (the leader's in gold) and the health left in % when it isn't full, over a
// health bar that fills the cell, a thin nano bar along its bottom. Whom you have targeted has a gold edge. Someone too
// far away for the client to know their health has a grey cell without bars. Every pixel is opaque or clear.
//
// They sit in a box as wide as the player made it: as many teams side by side as fit, their cells widened to fill it, the
// others in further rows below; its height follows. Unlocked, the box shows, with a grip in its corner.
#include "../../core/canvas.h"

#include <windows.h>

#include <string>
#include <vector>

namespace prk::raidframes::paint {

constexpr int kTeams = 6, kPerTeam = 6;

struct Icon { // straight ARGB
    int w = 0, h = 0;
    std::vector<uint32_t> argb;
};

struct Member {
    std::wstring name;
    const Icon* icon = nullptr; // the profession's
    float health = 0.0f, nano = 0.0f; // 0..1
    bool leader = false, inRange = false, dead = false, target = false;
    bool lifted = false; // being dragged to another team: greyed where it was
};

// Team number (0-5) and its members, for the teams that have any: each a column.
struct Team {
    int number = 0;
    std::vector<Member> members;
};

bool EnsureFonts(float scale); // (made again for another scale)

int DefaultWidth(float scale); // six teams side by side
int MinWidth(float scale);     // one

struct Layout {
    int w = 0, h = 0; // the box
    int columns = 0, cellW = 0;
    std::vector<POINT> teams; // each team's top-left
    std::vector<int> bottoms; // where its row of teams ends
};
// The teams (how many members each has) in a box `width` px wide. Wider than that only when they'd be higher than maxH.
// tight: no wider than the teams there are (locked: nothing shows the rest).
Layout Fit(const std::vector<int>& teams, int width, int maxW, int maxH, float scale, bool tight);
RECT CellRect(const Layout& l, int team, int row, float scale);
int TeamAt(const Layout& l, POINT p); // the team whose column that is; -1: none
RECT GripRect(const Layout& l, float scale);
void PaintBox(gfx::Canvas& c, const Layout& l, float scale); // (unlocked)

// What a cell shows, as text: the same = painting it again gives the same.
std::string State(const Member& m, int cellW);
void PaintCell(gfx::Canvas& c, const RECT& at, const Member& m, float scale);
// Someone's being dragged: a free place in a team, lit under the mouse; a full team's heading is red there.
void PaintSlot(gfx::Canvas& c, const RECT& at, bool lit, float scale);
enum class Heading { Normal, Lit, Full };
void PaintHeading(gfx::Canvas& c, POINT at, int team, float scale, Heading look = Heading::Normal); // "Team 1" over its column

// The right-click menu: a line an entry, the one under the mouse lit.
int MenuWidth(const std::vector<std::wstring>& items, float scale);
int MenuHeight(int items, float scale);
int MenuItemAt(int y, int items, float scale); // -1: none
void PaintMenu(gfx::Canvas& c, const std::vector<std::wstring>& items, int hover, float scale);

} // namespace prk::raidframes::paint
