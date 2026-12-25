#pragma once

// The friends window's lines and its painted content (no game calls, so the preview tool makes and paints it the same).
// It sits in a real game window (core/dock) the player can resize. Every pixel opaque.
#include "../../core/canvas.h"

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace prk::friends::paint {

bool EnsureFonts();

struct Person {
    uint32_t id = 0;
    std::wstring name;
    uint32_t level = 0, profession = 0; // 0: not known
    bool mine = false;                  // on the list of the character you're playing
    bool online = false;                // (known for those only)
    std::wstring zone;                  // where they are, while online
    std::wstring on;                    // not on this character's list: whose they are on
    bool adding = false;                // Add was clicked, the server hasn't answered yet
};

// The people under their headings: online, offline, and those only your other characters have; by name in each.
struct Row {
    std::wstring heading; // empty: a person's row
    Person person;
};
std::vector<Row> Rows(std::vector<Person> people, const std::wstring& character);

const wchar_t* ProfessionName(uint32_t profession); // empty if there's none by that number
// What's shown for a zone: the game's name for it, else what it is.
std::wstring ZoneName(uint32_t playfield, const std::wstring& gameName);

constexpr int kMinW = 410, kMaxW = 700, kMinRows = 8, kMaxRows = 40;
int Height(int rows);
int RowsIn(int h);

constexpr int kNone = -1; // (0 and up: the row whose Add button is there)
int HitAt(int x, int y, int w, int h, const std::vector<Row>& rows, int first);

struct View {
    int first = 0; // the first row shown
    int hover = kNone;
    bool canAdd = true; // there's a chat connection to add with
};
void Paint(gfx::Canvas& c, const std::vector<Row>& rows, const View& v);

} // namespace prk::friends::paint
