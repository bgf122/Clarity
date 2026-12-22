#pragma once

// The loot options in the game's team window ([Effects] TeamLoot, Misc page "Loot Options in Team Window"; on by
// default), under the members: the team's loot rule as PRK's ".team loot all|leader|alpha|roll [level]" (only its
// leader can set it: greyed out for the others), and the rarity up to which you pass by
// yourself ([Effects] LootPassUpTo, only set here). What shows is what the server last announced ("X set team loot to ...") or what was last
// set from here; its default, rolling for green and better, until then.
namespace prk::teamloot {

bool Install();

} // namespace prk::teamloot
