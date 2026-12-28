#pragma once

// Item search: Alt+S (or /items) opens a window that finds any item of the game's resource database by its name; a click
// shows it in the game's own item window. That window, whatever it was opened from (a search, a bag, a link in chat),
// gets a quality level slider under its text for an item there is at more than one quality level, going through the
// records with other names on the way ("32 - 63 NCU Memory", "64 NCU Memory").
namespace prk::itemsearch {

bool Install();

// Opens / closes the window (its key, its command); kept per character ([ItemSearch] Shown). Game thread.
void Toggle();

} // namespace prk::itemsearch
