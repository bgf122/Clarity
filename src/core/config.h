#pragma once

#include <cstdint>
#include <string>

namespace prk {

constexpr int kGameColorCount = 0x53; // entries in Gamecode's floating-text colour table
constexpr int kColorIndexHeal = 28;   // the game's colour index for heals (events 0x22/0x23)

// The game's combat-log categories (chat groups 0x42000001..0x42000018) the combat function
// files each floating number under. Index = group - 0x42000001; 0x0D-0x10 aren't combat groups.
constexpr uint32_t kCombatGroupBase = 0x42000001;
constexpr int kCombatGroupCount = 0x18;
struct CombatGroupInfo {
    const wchar_t* key; // INI key (Show<key>), empty = not a combat group
    const char* label;  // the game's name for it
    bool show;          // default
};
inline constexpr CombatGroupInfo kCombatGroups[kCombatGroupCount] = {
    {L"MeHitByEnvironment", "Me hit by environment", true},
    {L"MeHitByNano", "Me hit by nano", true},
    {L"YourPetHitByNano", "Your pet hit by nano", true},
    // Nano damage the server sends without an attacker: anyone's, so it floods in raids. Off by default.
    {L"OtherHitByNano", "Other hit by nano", false},
    {L"YouHitOtherWithNano", "You hit other with nano", true},
    {L"MeHitByMonster", "Me hit by monster", true},
    {L"MeHitByPlayer", "Me hit by player", true},
    {L"YouHitOther", "You hit other", true},
    {L"YourPetHitByOther", "Your pet hit by other", true},
    {L"OtherHitByOther", "Other hit by other", false},
    {L"MeGotXP", "Me got XP", true},
    {L"MeGotSK", "Me got SK", true},
    {L"", "", true}, {L"", "", true}, {L"", "", true}, {L"", "", true},
    {L"YourPetHitByMonster", "Your pet hit by monster", true},
    {L"YourMisses", "Your misses", true},
    {L"OtherMisses", "Other misses", true},
    {L"YouGaveHealth", "You gave health", true},
    {L"MeGotHealth", "Me got health", true},
    {L"MeGotNano", "Me got nano", true},
    {L"YouGaveNano", "You gave nano", true},
    {L"MeCastNano", "Me cast nano", true},
};

struct FctConfig {
    bool enable = true;
    float sizePx = 22.0f;        // glyph height on screen; original atlas glyphs are 12 px
    float lifetimeSec = 1.6f;
    float risePx = 50.0f;        // total rise over the lifetime, eased out
    float popScale = 1.5f;       // start scale of the pop-in
    float popSec = 0.15f;
    float fadeStart = 0.6f;      // fraction of lifetime where fade-out begins
    bool outline = true;
    float outlinePx = 1.5f;
    uint32_t outlineRgb = 0x000000;
    float outlineAlpha = 0.85f;
    float shadowPx = 2.0f;       // 0 = no drop shadow
    float critScale = 1.6f;
    float critPop = 2.0f;        // crit pop-in start scale (springs back with an overshoot)
    float critFlashSec = 0.2f;   // crits flash white for this long, 0 = off
    float critShakePx = 4.0f;    // crit sideways shake amplitude, 0 = off
    float glanceScale = 0.85f;   // glancing hits (the server's hit type 2) are drawn this much smaller
    float actionScale = 0.55f;   // special attack, perk and taunt names ("Fling Shot!", "Thunder"): ~ the game's own size
    bool drainHeals = true;      // show health drains as heals on yourself
    uint32_t missRgb = 0xC0C0C0;  // "Miss" over the target when your attack misses ([CombatLog] ShowYourMisses)
    uint32_t evadeRgb = 0x9FD4FF; // "Evade" over you when an attack on you misses ([CombatLog] ShowOtherMisses)
    uint32_t resistRgb = 0xC8A8FF; // "Resisted" / "Countered" over the target of your nano ([CombatLog] ShowMeCastNano)
    uint32_t nanoRgb = 0x4FA8FF;  // nano points you gain or drain ([CombatLog] ShowMeGotNano)
    float stackWindowSec = 0.6f; // texts on the same target within this window stack upwards
    float jitterPx = 6.0f;
    float spreadPx = 36.0f;      // minimum horizontal step between the start points of texts on one target
    float driftPx = 0.0f;        // sideways drift over the lifetime, away from the centre (0 = straight up)
    bool showGroup[kCombatGroupCount]; // per combat-log category (kCombatGroups)
    bool othersSpecials = false; // special attack / perk / taunt names over other players
    bool onTop = true;           // draw over geometry (no depth test)
    float headOffset = -0.3f;    // world units relative to the target's name-tag point
    float screenMarginPx = 16.0f; // keep text this far inside the window edges
    float anchorTop = 0.3f;      // texts never start above this fraction of the screen height
    float selfScreenY = 0.6f;    // first person: own texts start here (fraction of screen height)
    bool selfFirstPerson = true; // route damage on yourself in first person to floating text
    bool selfSigns = true;       // "-" before damage you take, "+" before what you gain (on your own character)
    bool followTarget = false;   // texts move with their target; off = they stay where they appeared
    wchar_t fontName[64] = L"Segoe UI"; // glyph atlas font (read once, at the first text)
    int fontWeight = 800;
    bool debug = false;
    int32_t colors[kGameColorCount]; // RRGGBB override per game colour index, -1 = keep game colour

    FctConfig()
    {
        for (auto& c : colors)
            c = -1;
        colors[kColorIndexHeal] = 0x4CDF5A; // heals in green
        for (int i = 0; i < kCombatGroupCount; ++i)
            showGroup[i] = kCombatGroups[i].show;
    }
};

struct NameplateConfig {
    bool enable = true;
    int style = 0;             // 0 Classic (the plate in a frame, as the bars), 1 Modern (0.1.14's plates)
    float naturalSize = 0.14f; // world height of the name's capitals before clamping
    float minPx = 11.0f;       // name capitals on screen never smaller than this ...
    float maxPx = 20.0f;       // ... or larger than this
    bool showPlayers = true;
    bool showNpcs = true;
    bool showPets = true;
    bool stack = true;         // move overlapping plates apart
    float otherOpacity = 0.9f; // plates other than the selected / fight target
    float targetScale = 1.1f;  // selected / fight-target plates this much bigger than the others
    // Modern only (back to these when Classic is picked):
    float backgroundOpacity = 0.1f; // dark panel behind level, name and bar (0 = none)
    bool clickToTarget = true;      // left-click a plate to select that character (Classic: always)
    bool showLevel = true;
    bool showOrg = true;            // title and org (Classic: always)
    bool showHealth = true;         // a bar on every plate (Classic: on target plates)
    bool showSelf = false;          // your own character always has a plate (hidden in first person)
    int barColor = 0;               // health bar and level colour: 0 by level (the game's consider colours), 1 by health
    float barBrightness = 0.9f;     // health bar and level colours this bright (1 = the pure colours)
    wchar_t fontName[64] = L"Verdana"; // the GUI's TrueType face; read at game start
    int fontWeight = 400;
    float fadeInSec = 0.25f;
    float fadeStart = 28.0f;   // metres from you; fully faded at the game's 30 m tag range
    // NPCFamily values that are pets: players' pets 95-98 (98: MP pets), 221 the Devileet vanity pet.
    // Built in; PetFamilies in Clarity.ini adds more. (Draculeet / Frankenleet are NPCs, family 36,
    // shared with ordinary NPCs.)
    int petFamilies[16] = {95, 96, 97, 98, 221};
    int petFamilyCount = 5;
};

// Health / nano and target bars: Clarity's own panels in place of the game's bar windows.
struct BarsConfig {
    bool enable = false;           // on = Clarity's bars in place of the game's health, nano and target bars
    bool locked = false;           // panels can't be dragged (a click selects whom one shows)
    float scale = 0.8f;            // panel size (0.6-2)
    // Positions (GUI units, top-left), saved when a panel is dragged; -1 = the default place.
    float selfX = -1.0f, selfY = -1.0f;
    float targetX = -1.0f, targetY = -1.0f; // the fight target (and the nano target when there's none)
    float nanoX = -1.0f, nanoY = -1.0f;     // the nano target while there's a fight target
    float totX = -1.0f, totY = -1.0f;       // the nano target's target
    // The game's timer bars (attack, nano, perk, item...): unlocked, drag one to move them all; where
    // the first is (display pixels, top-left), -1 = the game's place.
    bool timersLocked = true; // off by default: the bars stay where the game puts them
    float timersX = -1.0f, timersY = -1.0f;
};

// A key with modifiers; vk 0 = none.
struct Hotkey {
    unsigned vk = 0;
    bool ctrl = false, shift = false, alt = false;
};

struct InterfaceConfig {
    Hotkey hideUi; // hides the game's interface and shows it again ([Interface] HideUiKey)
    // These turn a feature on / off or open / close its window, and what they set is saved with the character.
    Hotkey minimap, raidFrames, meter, friends, items; // MinimapKey, RaidFramesKey, DamageMeterKey, FriendsKey, ItemSearchKey
};

// Scenery effects left out ([Effects]); ids are Setupf/gfxtweak.bin's.
struct EffectsConfig {
    bool hideShipSmoke = true; // the glowing smoke under the alien ships, in every zone (effect 12530)
    int hide[32] = {};         // more effect ids to leave out
    int hideCount = 0;
    bool alienMap = false;     // alien mission zones' map: rooms in green instead of black on black
    bool alienMapTest = false; // every dungeon map's rooms in that green (to try it outside alien zones)
    bool missionMap = true;    // a planet map in the mission terminal's window (src/features/missionmap)
    bool lootPopup = true;     // team loot rolls and NODROP choices in a popup with buttons (src/features/lootroll)
    // Loot rolls passed by themselves (picked in the team window; only while teamLoot is on): 0 none, else items up to
    // this rarity - 1 grey, then the levels of PRK's ".team loot roll": 2 white, 3 green, 4 blue, 5 purple.
    int lootPassUpTo = 0;
    bool teamLoot = true;      // the team's loot rule and the passes in the team window (src/features/teamloot)
    bool debug = false; // log each scenery effect id once, each map room-tile size, the mission map's missions
};

// The minimap ([Minimap]): only indoors, beside the game's own map and compass.
struct MinimapConfig {
    bool enable = false;
    bool locked = false;     // can't be dragged
    float size = 200.0f;     // the map's side, pixels (80-600)
    float opacity = 1.0f;    // 0.2-1
    float zoom = 1.0f;       // 1 = the game's local map scale (0.75-1.5); the + / - buttons change it
    float x = -1.0f, y = -1.0f; // the window's top-left (GUI units), saved when dragged; -1 = the top-right corner
    bool debug = false;      // log a dungeon's rooms, doors and what stands in it
};

// The raid frames ([RaidFrames]): everyone in your raid, a column a team. Only there while you're in a raid.
struct RaidFramesConfig {
    bool enable = true;
    bool locked = false;        // can't be dragged (a click targets whom one shows either way)
    float scale = 1.0f;         // 0.7-1.5 (six teams still fit the texture)
    float x = -1.0f, y = -1.0f; // top-left (GUI units), saved when dragged; -1 = the left side of the screen
    int width = 0;              // the box's width (pixels), saved when its corner is dragged; 0 = six teams side by side
};

// Action bars ([ActionBars]): the game's shortcut bars restyled. The first ones sit in a Clarity frame
// with the XP bars; the rest float where the game has them. The game's options set how many there are.
struct ActionBarsConfig {
    bool enable = false;
    bool locked = true;      // the dock can't be dragged, and the floating bars' handles are hidden
    int docked = 2;          // the first shortcut bars in the frame (1-4)
    bool hideEmpty = false;  // empty slots show nothing (they still take a drop)
    bool showKeys = true;    // each slot's key, top right
    bool showXp = true;      // the XP bar across the frame's top
    bool showAlienXp = true; // the alien XP bar there (under the XP bar, or alone)
    float x = -1.0f, y = -1.0f; // the frame's top-left (GUI units), saved when dragged; -1 = bottom centre
    bool debug = false;      // log the bars found and their slots' keys
};

// The buff frame ([Buffs]): your running nanos as icons with the time left, in place of the game's NCU window
// (its button and key show and hide this instead).
struct BuffsConfig {
    bool enable = false;
    bool locked = false;     // unlocked: drag to move, the corner to resize
    bool shown = true;       // shown or hidden (the game's NCU button / key switches; per character)
    float opacity = 1.0f;    // 0.2-1
    bool rightToLeft = false; // the icons fill from the top right (as WoW's), else from the top left
    float x = -1.0f, y = -1.0f; // top-left (GUI units), saved when dragged; -1 = the upper middle of the screen
    float w = -1.0f, h = -1.0f; // size (pixels), saved when resized; -1 = 10 icons wide, 3 rows
    bool debug = false;
    // The missing-buff alert (/auras picks the nano lines to watch): watched lines not running on you / your target.
    bool alertEnable = true;
    bool alertLocked = true;      // unlocked: shown with a sample, drag to move it
    float alertSize = 1.0f;       // 0.5-2.5
    float alertX = -1.0f, alertY = -1.0f; // its centre-top (GUI units), saved when dragged; -1 = above the middle
};

struct Config {
    FctConfig fct;
    NameplateConfig np;
    BarsConfig bars;
    InterfaceConfig ui;
    EffectsConfig effects;
    MinimapConfig minimap;
    RaidFramesConfig raidFrames;
    ActionBarsConfig actionBars;
    BuffsConfig buffs;
};

// Current settings. Written only by LoadConfig (init thread); read by the game thread.
const Config& Cfg();

// Settings are per character: the character's own Clarity.ini (Prefs/<account>/Char<id>/Clarity.ini, the file the
// /auras lists are in too) over the client folder's, which gives whatever the character hasn't set - and everything
// before a character is in. Every change is saved to the character's file.

// The file changes are saved to: the character's, or the client folder's before a character is in.
std::wstring ConfigPath();

// The character's file (empty before a character is in).
std::wstring CharacterConfigPath();

// A character came in: its file (any thread; its folder is made if missing). The next ReloadConfigIfChanged loads it.
void SetCharacterConfigPath(const std::wstring& path);

// Counts the characters whose settings have been loaded (a feature that keeps something it read from the files reads
// it again; Cfg() already has the character's).
int CharacterEpoch();

// Counts the loads.
int ConfigGeneration();

// A value as the settings are read: the character's, else the client folder's, else def.
void ConfigReadString(const wchar_t* section, const wchar_t* key, const wchar_t* def, wchar_t* out, unsigned size);
int ConfigReadInt(const wchar_t* section, const wchar_t* key, int def);

// Loads Clarity.ini from the client folder (writing a commented default file if missing) and the character's over it.
void LoadConfig();

// Reloads if either file changed on disk since the last load, or another character came in. Returns true if reloaded.
bool ReloadConfigIfChanged();

} // namespace prk
