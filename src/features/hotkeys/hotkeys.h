#pragma once

#include "../../core/config.h"

#include <windows.h>

// Clarity's keys ([Interface] in Clarity.ini): Alt+M the minimap, Alt+R the raid frames (on / off, as their option), Alt+D
// the damage meter, Alt+F the friends list (opened / closed). What they set is saved with the character. The game and the
// text being typed don't get them.
namespace prk::hotkeys {

bool Install();

// Whether a key message is `k` with exactly its modifiers (AltGr is Ctrl+Alt, so it isn't Alt). Repeats of a held key too.
bool Matches(const Hotkey& k, UINT msg, WPARAM wp);

} // namespace prk::hotkeys
