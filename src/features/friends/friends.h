#pragma once

// One friends list for all your characters: /friends opens a window with everybody on any of their lists - level,
// profession, and the zone of those online. Somebody missing on the character you're playing has an Add button there
// (the game's own "Befriend"): nothing is ever sent but by a click on it, one friend a click.
//
// The lists are caught as the chat server sends them.
// Each character's list is kept in ClarityFriends.ini in the client folder, a section per character (its instance):
// Character=<name>, then <friend's instance>=<name>,<level>,<profession>,<playfield>,<when that was heard, Unix time>
// (zeros: never heard). Character instances are the server's, the same for every
// character and account, so lists of different characters can be put together.
namespace prk::friends {

bool Install();

// Opens / closes the window (its command, its key); kept per character ([Friends] Shown). Game thread.
void Toggle();

} // namespace prk::friends
