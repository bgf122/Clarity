#pragma once

// The raid frames ([RaidFrames]): while you're in a raid, everyone in it - a column a team, each member's profession, name,
// health and nano (rf_paint). A click targets a member; unlocked, a drag moves the box. The leader drags a member to
// another team, and a right click has the game's raid window's entries (Make X leader, Kick X). On by default; Alt+R (hotkeys) and the
// option turn them on / off, saved with the character. The game's own raid window is left alone.
//
// The members as the game's raid window has them (n3::Raid): health and nano are only known of characters the client has
// (N3Msg_isDynelInTree), the others are grey, as there. `/raidframes test` shows a made-up raid, to place them.
namespace prk::raidframes {

bool Install();

// Turns them on / off (its key), as the option does. Game thread.
void Toggle();

} // namespace prk::raidframes
