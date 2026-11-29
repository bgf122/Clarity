#pragma once

// The missing-buff alert ([Buffs] Alert*, on the Buffs page): nano lines you pick in the /auras window are watched on
// you and on your selected target; while one isn't running there, its icon and name show near the middle of the
// screen. A line is the game's nano line (nano stats 75, 546-550: what the info window lists as "Nanoline:"), so any
// nano of the line counts - Composite Attribute Boost counts for all six General ... Buff lines. The picker lists the
// lines of the nanos you have learned (N3Msg_GetNanoSpellList), by school; everything is read from the running game.
namespace prk::auras {

bool Install();

} // namespace prk::auras
