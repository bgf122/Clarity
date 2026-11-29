#pragma once

// The chosen mission reward (PRK's ".mishroll <low id> [QL]"): missions rolled at a terminal become a 3-mission
// chain that ends with that item. The mission window (missionmap) shows a row with the chosen reward and
// "Choose..." / "Clear"; "Choose..." opens the Mission Reward window: search the game's items (core/items) by
// name or id, those you can get at your mission levels, pick one and a QL, "Choose reward" says the command in
// vicinity (core/chat). The server's answers (System messages) say what was chosen, the QL range and the cost a
// roll, or why not; the answers to Clarity's own commands are kept out of the chat.
#include "../../core/gui.h"
#include "mr_paint.h"

#include <cstdint>

namespace prk::mishroll {

bool Install();
bool Available(); // installed: the mission window shows the row only then

// For the mission window's row.
paint::RowState Row();
int RowIcon();          // the chosen item's icon (0: none / unknown)
uint32_t Version();     // changes whenever Row() / RowIcon() may have
void MissionWindowOpened(); // asks the server what's chosen (if not known lately), starts reading the items
void OpenPicker();  // the Mission Reward window (to the front if it's open)
void ClosePicker(); // closes it (the mission window closed)
void ClearReward();

// Your mission levels: the lowest and highest mission QL at your level (as the terminal's difficulty slider's
// two ends; Nadybot's levels table): 70% and 179% of the level, rounded down, at least 1, at most 250.
void MissionLevels(int level, int* minQl, int* maxQl);

} // namespace prk::mishroll
