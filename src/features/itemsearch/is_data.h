#pragma once

// Every item of the game's resource database (cd_image/rdb.db, SQLite: table rdb_1000020), its names searched, and the
// records that are the same item at different quality levels put together (no game calls: testable without the game).
//
// The game has no list of what belongs together: an item at QL 1-200 is two records (its lowest and highest QL) the
// server and links name together ("itemref://<low>/<high>/<ql>"), and one that changes its name on the way ("32 - 63 NCU
// Memory", "64 NCU Memory") a chain of them. So the families are worked out from the records themselves: the same kind of
// item (kSame's stats) with the same name; the same name but for a word of grade ("Basic" / "Augmented"); or next to
// each other by id with one's QLs going on where the other's end. Checked against a public item list's 6,967 groups
// (2026-12-28): 98 % the same, 93 % of those with several names.
#include <cstdint>
#include <string>
#include <vector>

namespace prk::itemsearch {

struct Item {
    uint32_t id = 0;
    int ql = 0, icon = 0, rarity = 0; // stats 54, 79, 688
    int family = 0;
    std::string name;  // as the game's (code page 1252)
    std::string lower; // in small letters, to search
};

// What the item window is asked for: the two records a quality level lies between.
struct Step {
    uint32_t low = 0, high = 0;
    int ql = 0;
};

struct Hit {
    int item = 0; // the record whose name fits best (Index::items)
};

struct Index {
    std::vector<Item> items;                // by id
    std::vector<std::vector<int>> families; // each one's records by QL (every QL once); by name

    // Reads the file (about a second; on a thread of its own). Empty, or why it couldn't.
    std::string Load(const std::wstring& rdb);
    int Find(uint32_t id) const; // the record's place in items, -1: none

    // The families with a name holding every word of `text` (an item id finds that item), the closest first.
    std::vector<Hit> Search(const std::string& text) const;

    int Lowest(int family) const;
    int Highest(int family) const;
    // The quality level nearest to ql the item is made at (some come only at certain ones), going `towards` up (1) or
    // down (-1) when it's between two; 0: the nearest.
    int Snap(int family, int ql, int towards = 0) const;
    Step At(int family, int ql) const;
};

constexpr int kMinQuery = 2; // letters

std::string Lower(std::string s); // small letters (code page 1252's too)

} // namespace prk::itemsearch
