#pragma once

// The mission map ([Effects] MissionMap): the mission terminal's window gets a planet map on its right, the
// offered missions on it as the minimap's badges numbered as in the list (the selected one's ring gold).
// The game's own - / + buttons step through the map's levels, the mouse wheel scales the level shown, a drag pans, a click on a marker selects that
// mission in the list.
namespace prk::missionmap {

bool Install();

} // namespace prk::missionmap
