#pragma once

// The server's announcement of the team's loot rule, in "Team Loot Messages" (no game calls: tested without the game):
// "Goalkeeper set team loot to Need/Greed/Pass for Enhanced (green) items and better."
#include <string>

namespace prk::teamloot {

// True if the line is one: *rule = paint::Rule, *level = the roll level (0 all, 1 white .. 4 purple; -1 if not Roll).
// Only the roll's wording with a colour is known; the other rules are told by the words they can't do without. *rule is
// paint::kRuleUnknown when none of them is there.
bool ParseRule(const std::string& line, int* rule, int* level);

} // namespace prk::teamloot
