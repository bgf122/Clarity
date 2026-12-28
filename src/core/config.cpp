#include "config.h"

#include "log.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cwctype>
#include <mutex>
#include <string>

namespace prk {

namespace {

// Double-buffered: the reload fills the inactive copy, then publishes it.
Config g_bufs[2];
std::atomic<int> g_cur{0};
FILETIME g_lastWrite{}, g_lastWriteChar{};
std::atomic<int> g_generation{0};

// The character's file (SetCharacterConfigPath, any thread) and the one the last load read (init thread).
std::mutex g_charLock;
std::wstring g_charPath;
std::atomic<int> g_charEpoch{0};
std::wstring g_loadedChar;

const char kDefaultIni[] =
    "; Clarity - UI improvements for Anarchy Online. Changes are picked up while the game runs.\n"
    ";\n"
    "; Settings are kept per character: each character has its own Clarity.ini in its prefs folder\n"
    "; (Prefs/<account>/Char<id>/Clarity.ini), which every change in the game is saved to. This file gives the\n"
    "; settings a character hasn't set there (a new character starts with these), and is used before you log in.\n"
    "\n"
    "[FloatingText]\n"
    "; 0 = original floating combat text\n"
    "Enable=1\n"
    "; Text height on screen in pixels, kept constant at any camera distance\n"
    "SizePx=22\n"
    "; Font for the numbers (any installed font) and its weight 100-900. Applied at game start.\n"
    "Font=Segoe UI\n"
    "FontWeight=800\n"
    "LifetimeSec=1.6\n"
    "; Total upward drift in pixels (eased out)\n"
    "RisePx=50\n"
    "; Pop-in: start scale and duration\n"
    "PopScale=1.5\n"
    "PopSec=0.15\n"
    "; Fraction of the lifetime after which the text fades out\n"
    "FadeStart=0.6\n"
    "Outline=1\n"
    "OutlinePx=1.5\n"
    "OutlineColor=000000\n"
    "OutlineAlpha=0.85\n"
    "; Drop shadow offset in pixels, 0 = off\n"
    "ShadowPx=2\n"
    "; Critical hits (as reported by the server) are drawn CritScale x larger, glancing hits\n"
    "; GlanceScale x\n"
    "CritScale=1.6\n"
    "GlanceScale=0.85\n"
    "; Special attack, perk and taunt names (\"Fling Shot!\", \"Thunder\") are drawn ActionScale x\n"
    "; (0.55 is about the game's own size up close)\n"
    "ActionScale=0.55\n"
    "; 1 = show health drains as heals on yourself\n"
    "DrainHeals=1\n"
    "; Colours of \"Miss\" (your attack missed) and \"Evade\" (an attack on you missed); turn them\n"
    "; off with ShowYourMisses / ShowOtherMisses in [CombatLog]\n"
    "MissColor=C0C0C0\n"
    "EvadeColor=9FD4FF\n"
    "; Colour of \"Resisted\" / \"Countered\" over the target of your nano; turn them off with ShowMeCastNano\n"
    "; in [CombatLog] (\"Countered\" over you, when you countered someone's nano, has EvadeColor)\n"
    "ResistColor=C8A8FF\n"
    "; Colour of nano points you gain or drain (ShowMeGotNano in [CombatLog])\n"
    "NanoColor=4FA8FF\n"
    "; Crit effects: pop-in start scale, white flash duration (s), sideways shake (px); 0 = off\n"
    "CritPop=2\n"
    "CritFlashSec=0.2\n"
    "CritShakePx=4\n"
    "; Texts on the same target within this window stack instead of overlapping\n"
    "StackWindowSec=0.6\n"
    "; Random sideways offset in pixels\n"
    "JitterPx=6\n"
    "; Consecutive texts on one target start side by side, alternating sides: at least this many\n"
    "; pixels apart, or their own width if wider. 0 = all start at the same spot\n"
    "SpreadPx=36\n"
    "; Sideways drift outwards while rising, in pixels. 0 = straight up\n"
    "DriftPx=0\n"
    "; 1 = show other players' special attack, perk and taunt names over them\n"
    "OthersSpecials=0\n"
    "; 1 = draw over everything, so large targets can't hide their own numbers\n"
    "OnTop=1\n"
    "; Start this many world units from the target's name-tag point (negative = lower)\n"
    "HeadOffset=-0.3\n"
    "; Keep text at least this many pixels inside the window edges\n"
    "ScreenMarginPx=16\n"
    "; Texts never start higher than this fraction of the screen height (0 = top, 1 = bottom)\n"
    "AnchorTop=0.3\n"
    "; First person: your own texts start at this fraction of the screen height\n"
    "SelfScreenY=0.6\n"
    "; 1 = show damage you take in first person (the game sends it to an off-screen text)\n"
    "SelfFirstPerson=1\n"
    "; 1 = numbers on yourself get a sign: -damage taken, +health, nano, XP and SK gained\n"
    "SelfSigns=1\n"
    "; 1 = texts move with their target; 0 = they rise from where they appeared\n"
    "FollowTarget=0\n"
    "; 1 = log every floating text with its colour index to Clarity.log\n"
    "Debug=0\n"
    "\n"
    "[Colors]\n"
    "; Override the game's floating-text colours by colour index: <index>=RRGGBB\n"
    "; (decimal index, see Debug=1 output). Known: 22 = your nano damage, 23/24 = damage you take,\n"
    "; 25 = your hits, 26/27 = others' damage, 28 = heals (green unless set here).\n"
    "; game = the game's own colour, e.g. 28=game\n"
    ";25=FFE680\n"
    "\n"
    "[CombatLog]\n"
    "; Floating numbers per combat-log category (the game's chat groups); 0 = hide\n"
    "ShowMeHitByEnvironment=1\n"
    "ShowMeHitByNano=1\n"
    "ShowYourPetHitByNano=1\n"
    "ShowYouHitOtherWithNano=1\n"
    "ShowMeHitByMonster=1\n"
    "ShowMeHitByPlayer=1\n"
    "ShowYouHitOther=1\n"
    "ShowYourPetHitByOther=1\n"
    "ShowOtherHitByOther=0\n"
    "; Nano damage the game sends without saying whose (everyone's: floods in raids)\n"
    "ShowOtherHitByNano=0\n"
    "ShowMeGotXP=1\n"
    "ShowMeGotSK=1\n"
    "ShowYourPetHitByMonster=1\n"
    "ShowYourMisses=1\n"
    "ShowOtherMisses=1\n"
    "ShowYouGaveHealth=1\n"
    "ShowMeGotHealth=1\n"
    "ShowMeGotNano=1\n"
    "ShowYouGaveNano=1\n"
    "ShowMeCastNano=1\n"
    "\n"
    "[Nameplates]\n"
    "; 0 = the game's original name tags\n"
    "Enable=1\n"
    "; 0 = Classic (the name in a frame, as the bars), 1 = Modern (level, name over a health bar, brackets)\n"
    "Style=0\n"
    "; Size of the name's capitals in world units; the result on screen is clamped to MinPx..MaxPx\n"
    "NaturalSize=0.14\n"
    "MinPx=11\n"
    "MaxPx=20\n"
    "ShowPlayers=1\n"
    "ShowNpcs=1\n"
    "ShowPets=1\n"
    "; 1 = don't let nameplates overlap: farther ones move up above nearer ones\n"
    "Stack=1\n"
    "; Opacity of plates other than your selected / fight target (0.1-1)\n"
    "OtherOpacity=0.9\n"
    "; Your selected / fight target's plate is this much bigger than the others (1-2, 1.1 = 10% bigger)\n"
    "TargetScale=1.1\n"
    "; Modern style only:\n"
    "; Dark panel behind level, name and health bar (0-1, 0 = none)\n"
    "BackgroundOpacity=0.1\n"
    "; 1 = left-click a nameplate to select that character\n"
    "ClickToTarget=1\n"
    "ShowLevel=1\n"
    "; Title and org\n"
    "ShowOrg=1\n"
    "ShowHealth=1\n"
    "; 1 = your own character always has a nameplate (not in first person)\n"
    "ShowSelf=0\n"
    "; Health bar and level colour: 0 = by level (the game's consider colours), 1 = by health\n"
    "BarColor=0\n"
    "; Brightness of those colours (0.3-1, 1 = the pure colours)\n"
    "BarBrightness=0.9\n"
    "; Font and weight (100-900, 400 = regular, 700 = bold). Applied at game start.\n"
    "Font=Verdana\n"
    "FontWeight=400\n"
    "; Fade in when a plate appears (s), and fade out from FadeStart metres to the game's 30 m range\n"
    "FadeInSec=0.25\n"
    "FadeStart=28\n"
    "; Extra NPCFamily values counted as pets (comma-separated). The known pet families are built in\n"
    "; (95-98 players' pets, 221 Devileet); see Debug=1 output for a character's NPCFamily.\n"
    "PetFamilies=\n"
    "\n"
    "[Bars]\n"
    "; 1 = Clarity's health/nano and target bars instead of the game's; 0 = the game's bars\n"
    "Enable=0\n"
    "; 1 = the bars can't be dragged; a click on one selects whom it shows\n"
    "Locked=0\n"
    "; Size (0.6-2)\n"
    "Scale=0.8\n"
    "; Where the bars are (top-left, GUI units); set when you drag one. -1 = the default place.\n"
    "SelfX=-1\n"
    "SelfY=-1\n"
    "TargetX=-1\n"
    "TargetY=-1\n"
    "NanoX=-1\n"
    "NanoY=-1\n"
    "TotX=-1\n"
    "TotY=-1\n"
    "; The game's timer bars (attack, nano, perk, item...): 0 = unlocked, drag them (a bar to drag shows\n"
    "; while unlocked); 1 = they stay where they are\n"
    "TimersLocked=1\n"
    "; Where the first timer bar is (top-left, pixels; the others stack below it); set when you drag one.\n"
    "; -1 = the game's place.\n"
    "TimersX=-1\n"
    "TimersY=-1\n"
    "\n"
    "[Interface]\n"
    "; Key that hides the game's interface (windows, chat, bars) and shows it again; nameplates and\n"
    "; floating text stay. Ctrl, Shift, Alt and a letter, digit or F1-F12, e.g. Ctrl+Shift+U. Empty = no key.\n"
    "HideUiKey=Ctrl+Shift+U\n"
    "; Keys that turn the minimap and the raid frames on / off, and open / close the damage meter, the friends\n"
    "; list and the item search; each character keeps what it last had. The game doesn't get these keys. Empty = no key.\n"
    "MinimapKey=Alt+M\n"
    "RaidFramesKey=Alt+R\n"
    "DamageMeterKey=Alt+D\n"
    "FriendsKey=Alt+F\n"
    "ItemSearchKey=Alt+S\n"
    "\n"
    "[Effects]\n"
    "; 1 = hide the glowing smoke under the alien ships (ICC Shuttleport, Serenity Islands...; very heavy on the GPU)\n"
    "HideShipSmoke=1\n"
    "; More scenery effects to hide (effect ids, comma-separated; see Debug)\n"
    "Hide=\n"
    "; 1 = on the map in alien mission zones, rooms in green (the game draws them black on black)\n"
    "AlienMap=0\n"
    "; 1 = every dungeon and mission map's rooms in that green (to try AlienMap anywhere)\n"
    "AlienMapTest=0\n"
    "; Advanced mission terminal layout: 1 = the mission terminal's window gets a planet map with the offered missions on\n"
    "; it, a list of them with their rewards, and the chosen reward (Choose... / Clear)\n"
    "MissionMap=1\n"
    "; The mission map's layer (saved when you press - / +; the zoom isn't saved); -1 = the most detailed\n"
    "MissionMapLevel=-1\n"
    "; 1 = team loot rolls (Need / Greed / Pass) and NODROP choices (Take / Release / Forfeit) in a popup with a timer;\n"
    "; drag it by its frame. LootX / LootY: where it is (-1 = the middle of the screen)\n"
    "LootPopup=1\n"
    "LootX=-1\n"
    "LootY=-1\n"
    "; 1 = loot options in the team window: the team's loot rule (.team loot, for its leader) and your automatic passes\n"
    "TeamLoot=1\n"
    "; Pass by itself on loot rolls up to a rarity: 0 = none, 1 = grey, 2 = white, 3 = green, 4 = blue, 5 = purple (and\n"
    "; everything below it; needs LootPopup=1 and TeamLoot=1); an item whose rarity the game doesn't say is left to you\n"
    "LootPassUpTo=0\n"
    "; 1 = log each scenery effect's id once (to find one to hide), each map room-tile size, and the\n"
    "; mission map's missions and window\n"
    "Debug=0\n"
    "\n"
    "[Minimap]\n"
    "; 1 = a minimap while you're indoors (drag it with the left mouse button unless Locked=1). The game's own map\n"
    "; and compass stay as they are.\n"
    "Enable=0\n"
    "Locked=0\n"
    "; The map's side in pixels (80-600) and its opacity (0.2-1)\n"
    "Size=200\n"
    "Opacity=1\n"
    "; Zoom: 1 = the game's own map scale (0.75-1.5); the + / - buttons on the map change it by 0.25\n"
    "Zoom=1\n"
    "; Where it is (saved when you drag it); -1 = the top-right corner\n"
    "X=-1\n"
    "Y=-1\n"
    "\n"
    "[RaidFrames]\n"
    "; 1 = while you're in a raid, everyone in it: health, nano, a column a team; click one to target them\n"
    "Enable=1\n"
    "; 1 = they can't be dragged\n"
    "Locked=0\n"
    "; Their size (0.7-1.5)\n"
    "Scale=1\n"
    "; Where they are (saved when you drag them); -1 = the left side of the screen\n"
    "X=-1\n"
    "Y=-1\n"
    "; How wide their box is, in pixels (saved when you drag its corner): the teams go on in further rows below when they\n"
    "; don't fit side by side; 0 = six side by side\n"
    "Width=0\n"
    "\n"
    "[ActionBars]\n"
    "; 1 = Clarity's action bars: the game's shortcut bars in Clarity's style (the game's options set how many)\n"
    "Enable=0\n"
    "; 1 = the frame can't be dragged and the floating bars' own handles are hidden\n"
    "Locked=1\n"
    "; How many of the first shortcut bars sit in the frame (1-4); the rest float\n"
    "Docked=2\n"
    "; 1 = empty slots show nothing (you can still drop on them)\n"
    "HideEmpty=0\n"
    "; 1 = each slot shows its key\n"
    "ShowKeys=1\n"
    "; 1 = the XP bar across the top of the frame\n"
    "ShowXP=1\n"
    "; 1 = the alien XP bar there too (under the XP bar, or alone)\n"
    "ShowAlienXP=1\n"
    "; Where the frame is (saved when you drag it); -1 = bottom centre\n"
    "X=-1\n"
    "Y=-1\n"
    "; 1 = log the bars and their slots' keys\n"
    "Debug=0\n"
    "\n"
    "[Buffs]\n"
    "; 1 = your running nanos as icons with the time left, in place of the game's NCU window (its button\n"
    "; and key show and hide this instead). Right-click a buff to cancel it.\n"
    "Enable=0\n"
    "; 1 = it can't be moved or resized; 0 = drag it to move it, its bottom-right corner to resize it\n"
    "Locked=0\n"
    "; 1 = shown, 0 = hidden (the game's NCU button and key switch it; per character)\n"
    "Shown=1\n"
    "; Opacity (0.2-1); the icons are the game's own size (scaled, they look bad)\n"
    "Opacity=1\n"
    "; 1 = the icons fill from the top right, as WoW's; 0 = from the top left\n"
    "RightToLeft=0\n"
    "; Where it is and its size (saved when you drag or resize it); -1 = the default\n"
    "X=-1\n"
    "Y=-1\n"
    "W=-1\n"
    "H=-1\n"
    "; 1 = log the nanos read\n"
    "Debug=0\n"
    "; The missing-buff alert: type /auras in chat to pick the nano lines to watch on you and on your target; the\n"
    "; ones missing show near the middle of the screen. 1 = on\n"
    "AlertEnable=1\n"
    "; 1 = it can't be moved; 0 = shown with a sample, drag it to move it\n"
    "AlertLocked=1\n"
    "; Its size (0.5-2.5)\n"
    "AlertSize=1\n"
    "; Where it is (saved when you drag it); -1 = above the middle of the screen\n"
    "AlertX=-1\n"
    "AlertY=-1\n"
    "; (The nano lines watched, set in the /auras window, are in the character's own Clarity.ini, [Auras].)\n";

// "Ctrl+Shift+U", "Alt+F12", "Ctrl+7": modifiers and one key; vk 0 if not understood.
Hotkey ParseHotkey(const wchar_t* text)
{
    Hotkey k;
    std::wstring s(text);
    size_t start = 0;
    while (start <= s.size()) {
        size_t end = s.find(L'+', start);
        if (end == std::wstring::npos)
            end = s.size();
        std::wstring part = s.substr(start, end - start);
        part.erase(0, part.find_first_not_of(L" \t"));
        part.erase(part.find_last_not_of(L" \t") + 1);
        for (wchar_t& ch : part)
            ch = static_cast<wchar_t>(towupper(ch));
        if (part == L"CTRL" || part == L"CONTROL") {
            k.ctrl = true;
        } else if (part == L"SHIFT") {
            k.shift = true;
        } else if (part == L"ALT") {
            k.alt = true;
        } else if (part.size() == 1 && ((part[0] >= L'A' && part[0] <= L'Z') || (part[0] >= L'0' && part[0] <= L'9'))) {
            k.vk = part[0];
        } else if (part.size() >= 2 && part[0] == L'F') {
            const int n = _wtoi(part.c_str() + 1);
            if (n >= 1 && n <= 12)
                k.vk = VK_F1 + n - 1;
        } else if (!part.empty()) {
            return {};
        }
        start = end + 1;
    }
    return k;
}

std::wstring IniPath()
{
    return ModuleDir() + L"Clarity.ini";
}

std::wstring CharPath()
{
    std::lock_guard<std::mutex> lock(g_charLock);
    return g_charPath;
}

// A key's text from one file; false if the file doesn't have it.
constexpr wchar_t kMissing[] = L"\x7F?\x7F";
bool ReadFrom(const std::wstring& file, const wchar_t* section, const wchar_t* key, wchar_t* out, DWORD size)
{
    if (file.empty())
        return false;
    GetPrivateProfileStringW(section, key, kMissing, out, size, file.c_str());
    return wcscmp(out, kMissing) != 0;
}

// The character's value, else the client folder's, else def.
void ReadString(const std::wstring& charFile, const wchar_t* section, const wchar_t* key, const wchar_t* def,
                wchar_t* out, DWORD size)
{
    if (ReadFrom(charFile, section, key, out, size) || ReadFrom(IniPath(), section, key, out, size))
        return;
    wcsncpy_s(out, size, def ? def : L"", _TRUNCATE);
}

// (LoadConfig's: g_loadedChar is the character's file it reads.)
void ReadString(const wchar_t* section, const wchar_t* key, const wchar_t* def, wchar_t* out, DWORD size)
{
    ReadString(g_loadedChar, section, key, def, out, size);
}

float ReadFloat(const wchar_t* section, const wchar_t* key, float def)
{
    wchar_t buf[64];
    ReadString(section, key, L"", buf, 64);
    if (!buf[0])
        return def;
    return static_cast<float>(_wtof(buf));
}

int32_t ReadRgb(const wchar_t* section, const wchar_t* key, int32_t def)
{
    wchar_t buf[64];
    ReadString(section, key, L"", buf, 64);
    if (!buf[0])
        return def;
    if (_wcsicmp(buf, L"game") == 0 || buf[0] == L'-')
        return -1; // the game's own colour
    const wchar_t* p = buf;
    if (*p == L'#')
        ++p;
    return static_cast<int32_t>(wcstoul(p, nullptr, 16) & 0xFFFFFF);
}

// Makes the folders down to a file's, each level (the game makes the character's when it first saves its prefs).
void MakeFolders(const std::wstring& file)
{
    for (size_t at = file.find_first_of(L"\\/", 3); at != std::wstring::npos; at = file.find_first_of(L"\\/", at + 1))
        CreateDirectoryW(file.substr(0, at).c_str(), nullptr);
}

bool GetWriteTime(const std::wstring& path, FILETIME* out)
{
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data))
        return false;
    *out = data.ftLastWriteTime;
    return true;
}

} // namespace

std::wstring ConfigPath()
{
    std::wstring c = CharPath();
    return c.empty() ? IniPath() : c;
}

std::wstring CharacterConfigPath()
{
    return CharPath();
}

void SetCharacterConfigPath(const std::wstring& path)
{
    {
        std::lock_guard<std::mutex> lock(g_charLock);
        if (path == g_charPath)
            return;
        g_charPath = path;
    }
    MakeFolders(path);
    Log("[cfg] character settings: %ls", path.empty() ? L"(none)" : path.c_str());
}

int CharacterEpoch()
{
    return g_charEpoch.load();
}

int ConfigGeneration()
{
    return g_generation.load();
}

void ConfigReadString(const wchar_t* section, const wchar_t* key, const wchar_t* def, wchar_t* out, unsigned size)
{
    ReadString(CharPath(), section, key, def, out, size);
}

int ConfigReadInt(const wchar_t* section, const wchar_t* key, int def)
{
    wchar_t buf[32];
    ConfigReadString(section, key, L"", buf, 32);
    return buf[0] ? _wtoi(buf) : def;
}

const Config& Cfg()
{
    return g_bufs[g_cur.load(std::memory_order_acquire)];
}

void LoadConfig()
{
    const std::wstring path = IniPath();
    // The addon used to be called PRKUI: keep the user's settings.
    const std::wstring old = ModuleDir() + L"PRKUI.ini";
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES &&
        GetFileAttributesW(old.c_str()) != INVALID_FILE_ATTRIBUTES && MoveFileW(old.c_str(), path.c_str()))
        Log("[cfg] renamed PRKUI.ini to Clarity.ini");
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        if (FILE* f = _wfopen(path.c_str(), L"w")) {
            fputs(kDefaultIni, f);
            fclose(f);
            Log("[cfg] wrote default Clarity.ini");
        }
    }
    GetWriteTime(path, &g_lastWrite);
    const std::wstring character = CharPath();
    const bool newCharacter = character != g_loadedChar;
    g_loadedChar = character;
    g_lastWriteChar = {};
    if (!g_loadedChar.empty())
        GetWriteTime(g_loadedChar, &g_lastWriteChar);

    const wchar_t* s = L"FloatingText";
    const int next = 1 - g_cur.load(std::memory_order_relaxed);
    FctConfig& c = g_bufs[next].fct;
    const FctConfig d;
    c.enable = ReadFloat(s, L"Enable", d.enable) != 0.0f;
    c.sizePx = ReadFloat(s, L"SizePx", d.sizePx);
    c.lifetimeSec = ReadFloat(s, L"LifetimeSec", d.lifetimeSec);
    c.risePx = ReadFloat(s, L"RisePx", d.risePx);
    c.popScale = ReadFloat(s, L"PopScale", d.popScale);
    c.popSec = ReadFloat(s, L"PopSec", d.popSec);
    c.fadeStart = ReadFloat(s, L"FadeStart", d.fadeStart);
    c.outline = ReadFloat(s, L"Outline", d.outline) != 0.0f;
    c.outlinePx = ReadFloat(s, L"OutlinePx", d.outlinePx);
    c.outlineRgb = static_cast<uint32_t>(ReadRgb(s, L"OutlineColor", d.outlineRgb));
    c.outlineAlpha = ReadFloat(s, L"OutlineAlpha", d.outlineAlpha);
    c.missRgb = static_cast<uint32_t>(ReadRgb(s, L"MissColor", d.missRgb));
    c.evadeRgb = static_cast<uint32_t>(ReadRgb(s, L"EvadeColor", d.evadeRgb));
    c.resistRgb = static_cast<uint32_t>(ReadRgb(s, L"ResistColor", d.resistRgb));
    c.nanoRgb = static_cast<uint32_t>(ReadRgb(s, L"NanoColor", d.nanoRgb));
    c.shadowPx = ReadFloat(s, L"ShadowPx", d.shadowPx);
    c.critScale = ReadFloat(s, L"CritScale", d.critScale);
    c.glanceScale = ReadFloat(s, L"GlanceScale", d.glanceScale);
    c.actionScale = std::clamp(ReadFloat(s, L"ActionScale", d.actionScale), 0.3f, 1.5f);
    c.drainHeals = ReadFloat(s, L"DrainHeals", d.drainHeals) != 0.0f;
    c.critPop = ReadFloat(s, L"CritPop", d.critPop);
    c.critFlashSec = ReadFloat(s, L"CritFlashSec", d.critFlashSec);
    c.critShakePx = ReadFloat(s, L"CritShakePx", d.critShakePx);
    c.stackWindowSec = ReadFloat(s, L"StackWindowSec", d.stackWindowSec);
    c.jitterPx = ReadFloat(s, L"JitterPx", d.jitterPx);
    c.spreadPx = ReadFloat(s, L"SpreadPx", d.spreadPx);
    c.driftPx = ReadFloat(s, L"DriftPx", d.driftPx);
    // Per combat-log category. The old ShowOthers=1 switched on both "other" categories.
    const bool showOthers = ReadFloat(s, L"ShowOthers", 0.0f) != 0.0f;
    for (int i = 0; i < kCombatGroupCount; ++i) {
        if (!kCombatGroups[i].key[0]) {
            c.showGroup[i] = d.showGroup[i]; // not a combat group
            continue;
        }
        const bool otherGroup = i == 0x09;
        wchar_t key[48];
        swprintf_s(key, L"Show%s", kCombatGroups[i].key);
        c.showGroup[i] = ReadFloat(L"CombatLog", key, (d.showGroup[i] || (otherGroup && showOthers)) ? 1.0f : 0.0f) != 0.0f;
    }
    c.othersSpecials = ReadFloat(s, L"OthersSpecials", d.othersSpecials) != 0.0f;
    c.onTop = ReadFloat(s, L"OnTop", d.onTop) != 0.0f;
    c.headOffset = ReadFloat(s, L"HeadOffset", d.headOffset);
    c.screenMarginPx = ReadFloat(s, L"ScreenMarginPx", d.screenMarginPx);
    c.anchorTop = ReadFloat(s, L"AnchorTop", d.anchorTop);
    c.selfScreenY = ReadFloat(s, L"SelfScreenY", d.selfScreenY);
    c.selfFirstPerson = ReadFloat(s, L"SelfFirstPerson", d.selfFirstPerson) != 0.0f;
    c.selfSigns = ReadFloat(s, L"SelfSigns", d.selfSigns) != 0.0f;
    c.followTarget = ReadFloat(s, L"FollowTarget", d.followTarget) != 0.0f;
    ReadString(s, L"Font", d.fontName, c.fontName, 64);
    c.fontWeight = static_cast<int>(ReadFloat(s, L"FontWeight", static_cast<float>(d.fontWeight)));
    c.debug = ReadFloat(s, L"Debug", d.debug) != 0.0f;

    // Sanity clamps so a typo can't make text vanish or explode.
    if (c.sizePx < 6.0f) c.sizePx = 6.0f;
    if (c.sizePx > 128.0f) c.sizePx = 128.0f;
    if (c.lifetimeSec < 0.3f) c.lifetimeSec = 0.3f;
    if (c.fadeStart < 0.0f) c.fadeStart = 0.0f;
    if (c.fadeStart > 0.99f) c.fadeStart = 0.99f;
    if (c.popSec < 0.0f) c.popSec = 0.0f;

    for (int i = 0; i < kGameColorCount; ++i) {
        wchar_t key[8];
        swprintf(key, 8, L"%d", i);
        c.colors[i] = ReadRgb(L"Colors", key, d.colors[i]);
    }

    NameplateConfig& n = g_bufs[next].np;
    const NameplateConfig dn;
    const wchar_t* ns = L"Nameplates";
    n.enable = ReadFloat(ns, L"Enable", dn.enable) != 0.0f;
    n.style = std::clamp(static_cast<int>(ReadFloat(ns, L"Style", static_cast<float>(dn.style))), 0, 1);
    n.naturalSize = ReadFloat(ns, L"NaturalSize", dn.naturalSize);
    n.minPx = ReadFloat(ns, L"MinPx", dn.minPx);
    n.maxPx = ReadFloat(ns, L"MaxPx", dn.maxPx);
    if (n.maxPx < n.minPx)
        n.maxPx = n.minPx;
    n.showPlayers = ReadFloat(ns, L"ShowPlayers", dn.showPlayers) != 0.0f;
    n.showNpcs = ReadFloat(ns, L"ShowNpcs", dn.showNpcs) != 0.0f;
    n.showPets = ReadFloat(ns, L"ShowPets", dn.showPets) != 0.0f;
    n.stack = ReadFloat(ns, L"Stack", dn.stack) != 0.0f;
    n.otherOpacity = ReadFloat(ns, L"OtherOpacity", dn.otherOpacity);
    n.targetScale = std::clamp(ReadFloat(ns, L"TargetScale", dn.targetScale), 1.0f, 2.0f);
    n.backgroundOpacity = ReadFloat(ns, L"BackgroundOpacity", dn.backgroundOpacity);
    n.clickToTarget = ReadFloat(ns, L"ClickToTarget", dn.clickToTarget) != 0.0f;
    n.showLevel = ReadFloat(ns, L"ShowLevel", dn.showLevel) != 0.0f;
    n.showOrg = ReadFloat(ns, L"ShowOrg", dn.showOrg) != 0.0f;
    n.showHealth = ReadFloat(ns, L"ShowHealth", dn.showHealth) != 0.0f;
    n.showSelf = ReadFloat(ns, L"ShowSelf", dn.showSelf) != 0.0f;
    n.barColor = std::clamp(static_cast<int>(ReadFloat(ns, L"BarColor", static_cast<float>(dn.barColor))), 0, 1);
    n.barBrightness = std::clamp(ReadFloat(ns, L"BarBrightness", dn.barBrightness), 0.3f, 1.0f);
    ReadString(ns, L"Font", dn.fontName, n.fontName, 64);
    n.fontWeight = static_cast<int>(ReadFloat(ns, L"FontWeight", static_cast<float>(dn.fontWeight)));
    n.fadeInSec = ReadFloat(ns, L"FadeInSec", dn.fadeInSec);
    n.fadeStart = ReadFloat(ns, L"FadeStart", dn.fadeStart);
    {
        // The known pet families always apply; PetFamilies only adds to them (older Clarity.ini
        // files list the old defaults, which are already in).
        n.petFamilyCount = dn.petFamilyCount;
        std::copy(dn.petFamilies, dn.petFamilies + dn.petFamilyCount, n.petFamilies);
        wchar_t list[128];
        ReadString(ns, L"PetFamilies", L"", list, 128);
        for (wchar_t* cur = list; *cur && n.petFamilyCount < 16;) {
            wchar_t* end = nullptr;
            const long v = wcstol(cur, &end, 10);
            if (end == cur) {
                ++cur;
                continue;
            }
            if (std::find(n.petFamilies, n.petFamilies + n.petFamilyCount, static_cast<int>(v)) == n.petFamilies + n.petFamilyCount)
                n.petFamilies[n.petFamilyCount++] = static_cast<int>(v);
            cur = end;
        }
    }

    {
        BarsConfig& b = g_bufs[next].bars;
        const BarsConfig db;
        const wchar_t* bs = L"Bars";
        b.enable = ReadFloat(bs, L"Enable", db.enable) != 0.0f;
        b.locked = ReadFloat(bs, L"Locked", db.locked) != 0.0f;
        b.scale = std::clamp(ReadFloat(bs, L"Scale", db.scale), 0.6f, 2.0f);
        b.selfX = ReadFloat(bs, L"SelfX", db.selfX);
        b.selfY = ReadFloat(bs, L"SelfY", db.selfY);
        b.targetX = ReadFloat(bs, L"TargetX", db.targetX);
        b.targetY = ReadFloat(bs, L"TargetY", db.targetY);
        b.nanoX = ReadFloat(bs, L"NanoX", db.nanoX);
        b.nanoY = ReadFloat(bs, L"NanoY", db.nanoY);
        b.totX = ReadFloat(bs, L"TotX", db.totX);
        b.totY = ReadFloat(bs, L"TotY", db.totY);
        b.timersLocked = ReadFloat(bs, L"TimersLocked", db.timersLocked) != 0.0f;
        b.timersX = ReadFloat(bs, L"TimersX", db.timersX);
        b.timersY = ReadFloat(bs, L"TimersY", db.timersY);
    }

    {
        InterfaceConfig& ui = g_bufs[next].ui;
        auto read = [](const wchar_t* name, const wchar_t* def) {
            wchar_t key[64];
            ReadString(L"Interface", name, def, key, 64);
            const Hotkey k = ParseHotkey(key);
            if (key[0] && !k.vk)
                Log("[cfg] %ls '%ls' not understood - no key", name, key);
            return k;
        };
        ui.hideUi = read(L"HideUiKey", L"Ctrl+Shift+U");
        ui.minimap = read(L"MinimapKey", L"Alt+M");
        ui.raidFrames = read(L"RaidFramesKey", L"Alt+R");
        ui.meter = read(L"DamageMeterKey", L"Alt+D");
        ui.friends = read(L"FriendsKey", L"Alt+F");
        ui.items = read(L"ItemSearchKey", L"Alt+S");
    }

    {
        EffectsConfig& e = g_bufs[next].effects;
        const EffectsConfig de;
        e.debug = ReadFloat(L"Effects", L"Debug", de.debug) != 0.0f;
        e.hideShipSmoke = ReadFloat(L"Effects", L"HideShipSmoke", de.hideShipSmoke) != 0.0f;
        e.alienMap = ReadFloat(L"Effects", L"AlienMap", de.alienMap) != 0.0f;
        e.alienMapTest = ReadFloat(L"Effects", L"AlienMapTest", de.alienMapTest) != 0.0f;
        e.missionMap = ReadFloat(L"Effects", L"MissionMap", de.missionMap) != 0.0f;
        e.lootPopup = ReadFloat(L"Effects", L"LootPopup", de.lootPopup) != 0.0f;
        e.teamLoot = ReadFloat(L"Effects", L"TeamLoot", de.teamLoot) != 0.0f;
        e.lootPassUpTo = std::clamp(static_cast<int>(ReadFloat(L"Effects", L"LootPassUpTo", static_cast<float>(de.lootPassUpTo))), 0, 5);
        wchar_t list[256];
        ReadString(L"Effects", L"Hide", L"", list, 256);
        e.hideCount = 0;
        for (wchar_t* cur = list; *cur && e.hideCount < 32;) {
            wchar_t* end = nullptr;
            const long v = wcstol(cur, &end, 10);
            if (end == cur) {
                ++cur;
                continue;
            }
            e.hide[e.hideCount++] = static_cast<int>(v);
            cur = end;
        }
    }

    {
        MinimapConfig& m = g_bufs[next].minimap;
        const MinimapConfig dm;
        m.enable = ReadFloat(L"Minimap", L"Enable", dm.enable) != 0.0f;
        m.locked = ReadFloat(L"Minimap", L"Locked", dm.locked) != 0.0f;
        m.size = std::clamp(ReadFloat(L"Minimap", L"Size", dm.size), 80.0f, 600.0f);
        m.opacity = std::clamp(ReadFloat(L"Minimap", L"Opacity", dm.opacity), 0.2f, 1.0f);
        m.zoom = std::clamp(ReadFloat(L"Minimap", L"Zoom", dm.zoom), 0.75f, 1.5f);
        m.x = ReadFloat(L"Minimap", L"X", dm.x);
        m.y = ReadFloat(L"Minimap", L"Y", dm.y);
        m.debug = ReadFloat(L"Minimap", L"Debug", dm.debug) != 0.0f;
    }

    {
        RaidFramesConfig& r = g_bufs[next].raidFrames;
        const RaidFramesConfig dr;
        r.enable = ReadFloat(L"RaidFrames", L"Enable", dr.enable) != 0.0f;
        r.locked = ReadFloat(L"RaidFrames", L"Locked", dr.locked) != 0.0f;
        r.scale = std::clamp(ReadFloat(L"RaidFrames", L"Scale", dr.scale), 0.7f, 1.5f);
        r.x = ReadFloat(L"RaidFrames", L"X", dr.x);
        r.y = ReadFloat(L"RaidFrames", L"Y", dr.y);
        r.width = std::max(0, static_cast<int>(ReadFloat(L"RaidFrames", L"Width", static_cast<float>(dr.width))));
    }

    {
        ActionBarsConfig& a = g_bufs[next].actionBars;
        const ActionBarsConfig da;
        a.enable = ReadFloat(L"ActionBars", L"Enable", da.enable) != 0.0f;
        a.locked = ReadFloat(L"ActionBars", L"Locked", da.locked) != 0.0f;
        a.docked = std::clamp(static_cast<int>(std::lround(ReadFloat(L"ActionBars", L"Docked", static_cast<float>(da.docked)))), 1, 4);
        a.hideEmpty = ReadFloat(L"ActionBars", L"HideEmpty", da.hideEmpty) != 0.0f;
        a.showKeys = ReadFloat(L"ActionBars", L"ShowKeys", da.showKeys) != 0.0f;
        a.showXp = ReadFloat(L"ActionBars", L"ShowXP", da.showXp) != 0.0f;
        a.showAlienXp = ReadFloat(L"ActionBars", L"ShowAlienXP", da.showAlienXp) != 0.0f;
        a.x = ReadFloat(L"ActionBars", L"X", da.x);
        a.y = ReadFloat(L"ActionBars", L"Y", da.y);
        a.debug = ReadFloat(L"ActionBars", L"Debug", da.debug) != 0.0f;
    }

    {
        BuffsConfig& b = g_bufs[next].buffs;
        const BuffsConfig db;
        b.enable = ReadFloat(L"Buffs", L"Enable", db.enable) != 0.0f;
        b.locked = ReadFloat(L"Buffs", L"Locked", db.locked) != 0.0f;
        b.shown = ReadFloat(L"Buffs", L"Shown", db.shown) != 0.0f;
        b.opacity = std::clamp(ReadFloat(L"Buffs", L"Opacity", db.opacity), 0.2f, 1.0f);
        b.rightToLeft = ReadFloat(L"Buffs", L"RightToLeft", db.rightToLeft) != 0.0f;
        b.x = ReadFloat(L"Buffs", L"X", db.x);
        b.y = ReadFloat(L"Buffs", L"Y", db.y);
        b.w = ReadFloat(L"Buffs", L"W", db.w);
        b.h = ReadFloat(L"Buffs", L"H", db.h);
        b.debug = ReadFloat(L"Buffs", L"Debug", db.debug) != 0.0f;
        // (0.1.24-0.1.26 kept the alert's own settings in the character's [Auras] Enable / Locked / Size.)
        auto alert = [&](const wchar_t* key, const wchar_t* oldKey, float def) {
            wchar_t buf[64];
            if (!ReadFrom(g_loadedChar, L"Buffs", key, buf, 64) && !ReadFrom(g_loadedChar, L"Auras", oldKey, buf, 64))
                return ReadFloat(L"Buffs", key, def);
            return buf[0] ? static_cast<float>(_wtof(buf)) : def;
        };
        b.alertEnable = alert(L"AlertEnable", L"Enable", db.alertEnable) != 0.0f;
        b.alertLocked = alert(L"AlertLocked", L"Locked", db.alertLocked) != 0.0f;
        b.alertSize = std::clamp(alert(L"AlertSize", L"Size", db.alertSize), 0.5f, 2.5f);
        b.alertX = ReadFloat(L"Buffs", L"AlertX", db.alertX);
        b.alertY = ReadFloat(L"Buffs", L"AlertY", db.alertY);
    }

    g_cur.store(next, std::memory_order_release);
    g_generation.fetch_add(1);
    if (newCharacter)
        g_charEpoch.fetch_add(1); // (after the settings: whoever sees it sees the character's)

    if (!g_loadedChar.empty())
        Log("[cfg] the character's settings over Clarity.ini's: %ls", g_loadedChar.c_str());
    Log("[cfg] loaded: FloatingText Enable=%d SizePx=%.1f Lifetime=%.2f Rise=%.0f Outline=%d Shadow=%.1f Debug=%d",
        c.enable, c.sizePx, c.lifetimeSec, c.risePx, c.outline, c.shadowPx, c.debug);
}

bool ReloadConfigIfChanged()
{
    FILETIME now{}, nowChar{};
    const std::wstring character = CharPath();
    const bool changed = character != g_loadedChar ||
                         (GetWriteTime(IniPath(), &now) && CompareFileTime(&now, &g_lastWrite) != 0) ||
                         (!character.empty() && GetWriteTime(character, &nowChar) && CompareFileTime(&nowChar, &g_lastWriteChar) != 0);
    if (!changed)
        return false;
    LoadConfig();
    return true;
}

} // namespace prk
