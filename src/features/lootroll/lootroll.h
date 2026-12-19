#pragma once

// The team loot popup ([Effects] LootPopup, Misc page "Team Loot Popup"; on by default). PRK's team loot (".team loot
// roll", the default) announces a roll in the "Team Loot Messages" chat group with a [Choose] link whose page lists
// the items and their choices; a NODROP item you won comes the same way (Take / Release / Forfeit). The old client
// has no window for them: Clarity shows a row per item, WoW-style - the item, a timer bar, the choices as buttons -
// and a button says the link's own command in vicinity (".need 3"), as clicking the link would. A row goes when it's
// chosen, when its time is up, or when the server says who won the item. The rows stack, newest last; drag one by its
// frame to move them all ([Effects] LootX / LootY). "/lootroll test" shows sample rows (their buttons say nothing).
namespace prk::lootroll {

bool Install();

} // namespace prk::lootroll
