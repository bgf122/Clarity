#pragma once

#include <cstdint>

// The damage meter: `/dd` opens and closes its window, `/dd reset` empties it. It counts all the time, open or not.
//
// The numbers come from the game's combat-message function (fct hooks it and hands every event on), not from the chat,
// so they don't depend on what the chat windows show. Counted: damage by you and, in a team or raid, its members
// (n3::InMyTeam, asked at each hit) on anyone but you - regular hits, special attacks, nanos, damage and reflect shields.
// A pet's is its owner's (n3::PetOwner). Damage without a dealer isn't counted, nor a pet's whose owner isn't given: some
// of other players' hits show only as a change of the target's health (event 0x1B from the stat handler, 0x100A1AAF; in
// two characters' chat logs of one team, 115 of the 120 such lines were one attack of a team mate's, shown no other way).
namespace prk::meter {

bool Install();

// Opens / closes the window (its command, its key); kept per character ([DamageMeter] Shown). Game thread.
void Toggle();

// A combat event, as the combat-message function got it (game thread; target / attacker: n3Dynel_t*, may be null;
// special: the special attack's name in the events that have one).
void OnCombat(int event, uint8_t* target, int amount, uint8_t* attacker, const char* special, int hitType);

} // namespace prk::meter
