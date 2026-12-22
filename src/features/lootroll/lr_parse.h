#pragma once

// PRK's team loot messages ("Team Loot Messages" chat group), read without the game so they can be tested alone.
//
// A roll or a choice comes as one line with a [Choose] link: a text:// link whose page lists the items, each with
// its choices as chatcmd links that say a server command:
//
//   Goldbeam opened Remains of Administrator DeValos. Rolling 2 items for the team (180s). [Choose]
//     -> Team loot: Remains of Administrator DeValos / QL 1 Nanobot Infusion Device [Need] [Greed] [Pass] / ... /
//        Choose within 180 seconds. No choice counts as Pass.
//   QL 1 Nanobot Infusion Device is NODROP, so it is yours to take, release or forfeit (60s). [Choose]
//     -> You won a NODROP item / QL 1 Nanobot Infusion Device / [Take] It goes into your inventory. / [Release] ... /
//        [Forfeit] ... / Choose within 60 seconds, or you take it.
//
// The choices are taken from the links as they are (label, command), so the popup needs to know no command. An item
// starts at a link whose last word (the item's slot) differs from the item before it, or whose label the item already
// has; its text is the last line before its first link.
//
// The result: "<who> won <item> with a Need roll of 73. Need: You 73, Sarky 1. Greed: Virtuelle 81."
#include <cstdint>
#include <string>
#include <vector>

namespace prk::lootroll {

struct Choice {
    std::string label;   // "Need" (the link's text without its brackets)
    std::string command; // what to say: ".need 3"
    std::string hint;    // the text after the link on its line ("It goes into your inventory."), if any
};

struct Item {
    std::string text;  // the line before its choices: "QL 1 Nanobot Infusion Device"
    std::string name;  // "Nanobot Infusion Device"
    int ql = 0;
    uint32_t lowId = 0, highId = 0; // from an itemref:// link in its line, else 0
    uint32_t rgb = 0;               // a <font color> on its line, else 0 (none)
    std::string slot;               // the commands' last word ("3"), the same for all its choices
    std::vector<Choice> choices;
};

struct Offer {
    std::string title;  // the page's first line: "Team loot: Remains of ...", "You won a NODROP item"
    int seconds = 0;    // "(180s)" / "within 180 seconds"; 0 = not said
    bool nodrop = false;
    std::vector<Item> items;
};

// A chat line's HTML (as the game prints it) -> the offer in it. False if it has no item with a choice.
bool ParseOffer(const std::string& html, Offer* out);

// A result line: "<who> won <item> with a Need roll of 73. Need: You 73, Sarky 1. Greed: Virtuelle 81." ("You" for
// you; a "Pass:" list is read too, should the server send one).
enum RollKind { kNeed, kGreed, kPass, kOther };
struct RollEntry {
    std::string who;
    RollKind kind = kOther;
    int value = 0; // 0 for a pass
};
struct Result {
    std::string winner, item;
    RollKind kind = kOther; // the winning roll's (kOther: not said)
    int value = 0;
    std::vector<RollEntry> rolls; // the winner's first, then Need, Greed and Pass, each highest first
};
// The line as plain text. False if it isn't a result.
bool ParseResult(const std::string& text, Result* out);

// A choice's kind by its label ("Need" -> kNeed; "Take" -> kOther).
RollKind KindOf(const std::string& label);

// An item's rarity: its stat 688, 1-5 (grey, white, green, blue, purple as PRK's ".team loot roll blue" names them; the
// client's N3Msg_GetRarityColor: CCItemTrash, Normal, Exotic, Quest, Social). Anything else - no such stat, or the
// 0x80 flag quest and social items have - is no rarity to go by.
constexpr int kRarities = 5;
// The choice that passes on the item by itself: the index of its Pass choice, or -1 to leave it to the player (its
// rarity is above `upTo` (0 = none pass) or isn't known, or it's no roll: a NODROP choice has no Pass).
int AutoPassChoice(const Item& item, int rarity, int upTo);

// HTML -> plain text: tags out (<br> and </p> -> new lines), entities back.
std::string PlainText(const std::string& html);

} // namespace prk::lootroll
