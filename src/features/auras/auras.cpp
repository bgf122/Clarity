// The missing-buff alert (see auras.h).
//
// The game's side:
//   - your learned nanos: N3Msg_GetNanoSpellList() - a std::list<int> of nano ids; the game makes their Identity as
//     (0xCF1B, id) (GUI 0x100D481D);
//   - a nano's school: stat 405 (1 Combat, 2 Medical, 3 Protection, 4 Psi, 5 Space; GUI 0x10032FBD names them with
//     LDBface::GetText(10000, "NanoSchool_Combat" ...)); its lines: stats 75, 546, 547, 548, 549, 550 (0x10036086:
//     one "Nanoline:" each, named by LDBface::GetText(2009, line)); its icon: stat 79 (else 183);
//   - the nanos running on a character: N3Msg_GetNanoTemplateInfoList(Identity) - SimpleChar_t +0x1C0 -> +0x20, the
//     same list as your own (a std::list of NanoTemplateInfo_c, the nano's Identity at node +8); null for what isn't a
//     character. The game's own target NCU view reads it, so the client keeps it for others too.
#include "auras.h"

#include "au_paint.h"

#include "../../core/chat.h"
#include "../../core/config.h"
#include "../../core/dock.h"
#include "../../core/game.h"
#include "../../core/gui.h"
#include "../../core/log.h"
#include "../../core/n3.h"
#include "../../core/perf.h"
#include "../../core/wndproc.h"
#include "../settings/settings.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace prk::auras {

namespace {

namespace ap = paint;

bool Debug()
{
    return Cfg().buffs.debug;
}

// --- the game ---------------------------------------------------------------------------------------

struct GameString { // VS2010 std::string
    union {
        char buf[16];
        char* ptr;
    };
    uint32_t size;
    uint32_t cap;
    uint32_t alloc;
};

using InstanceFn = void*(__cdecl*)();
using ListFn = const void*(__thiscall*)(const void* self);
using ListOfFn = const void*(__thiscall*)(const void* self, const game::Identity& who);
using LdbIdFn = GameString*(__cdecl*)(GameString* ret, unsigned category, unsigned id);
using LdbKeyFn = GameString*(__cdecl*)(GameString* ret, unsigned category, const char* key);
using CrtDeleteFn = void(__cdecl*)(void*);

InstanceFn N3Instance;
ListFn SpellList;  // N3Msg_GetNanoSpellList
ListFn MyNanos;    // N3Msg_GetNanoTemplateInfoList()
ListOfFn NanosOf;  // N3Msg_GetNanoTemplateInfoList(Identity)
LdbIdFn LdbText;   // LDBface::GetText(category, id)
LdbKeyFn LdbTextKey; // LDBface::GetText(category, key)
CrtDeleteFn CrtDelete;

template <typename T>
bool Resolve(T& fn, const char* module, const char* name)
{
    HMODULE m = GetModuleHandleA(module);
    fn = m ? reinterpret_cast<T>(GetProcAddress(m, name)) : nullptr;
    if (!fn)
        Log("[auras] missing export %s!%s", module, name);
    return fn != nullptr;
}

constexpr uint32_t kNanoType = 0xCF1B;
constexpr int kStatSchool = 405, kStatIcon = 79, kStatNcuIcon = 183;
constexpr int kLineStats[6] = {75, 546, 547, 548, 549, 550};
constexpr unsigned kLdbLines = 2009, kLdbSchools = 10000;

// Takes a string the game returned (its CRT allocated it): the text, the memory freed.
std::string Take(GameString& s)
{
    std::string out;
    if (s.size < 0x10000)
        out.assign(s.cap >= 16 ? s.ptr : s.buf, s.size);
    if (s.cap >= 16 && s.ptr && CrtDelete)
        CrtDelete(s.ptr);
    return out;
}

std::wstring Widen(const std::string& s) // the game's text is Latin-1
{
    std::wstring w;
    for (char c : s)
        w += static_cast<wchar_t>(static_cast<unsigned char>(c));
    return w;
}

// Walks a VS2010 std::list the game returned: each node's value at +8.
template <typename F>
void ForEachNode(const void* list, F&& f)
{
    const void* head = list ? *static_cast<const void* const*>(list) : nullptr;
    if (!head)
        return;
    int guard = 0;
    for (const void* node = *static_cast<const void* const*>(head); node && node != head && guard < 2048;
         node = *static_cast<const void* const*>(node), ++guard)
        f(static_cast<const uint8_t*>(node) + 8);
}

uint64_t Key(const game::Identity& id)
{
    return (static_cast<uint64_t>(id.type) << 32) | id.instance;
}

int Stat(const game::Identity& id, int stat)
{
    const int v = n3::GetSkill(id, stat);
    return v == n3::kNoValue ? 0 : v;
}

// A nano's lines (cached: they never change).
std::unordered_map<uint64_t, std::array<int, 6>> g_nanoLines;

const std::array<int, 6>& LinesOf(const game::Identity& nano)
{
    auto it = g_nanoLines.find(Key(nano));
    if (it != g_nanoLines.end())
        return it->second;
    std::array<int, 6> lines{};
    for (int i = 0; i < 6; ++i) {
        const int v = Stat(nano, kLineStats[i]);
        lines[static_cast<size_t>(i)] = v > 0 && v != static_cast<int>(nano.instance) ? v : 0; // (as the info window)
    }
    return g_nanoLines.emplace(Key(nano), lines).first->second;
}

std::map<int, std::wstring> g_lineNames;

const std::wstring& LineName(int line)
{
    auto it = g_lineNames.find(line);
    if (it != g_lineNames.end())
        return it->second;
    std::wstring name;
    if (LdbText) {
        GameString s{};
        LdbText(&s, kLdbLines, static_cast<unsigned>(line));
        name = Widen(Take(s));
    }
    if (name.empty())
        name = L"Nano line " + std::to_wstring(line);
    return g_lineNames.emplace(line, name).first->second;
}

std::wstring g_schoolNames[ap::kSchools];

void ReadSchoolNames()
{
    static const char* const keys[ap::kSchools] = {"NanoSchool_Combat", "NanoSchool_Medical", "NanoSchool_Prot", "NanoSchool_Psi",
                                                   "NanoSchool_Space"};
    static const wchar_t* const fallback[ap::kSchools] = {L"Combat", L"Medical", L"Protection", L"Psi", L"Space"};
    for (int i = 0; i < ap::kSchools; ++i) {
        std::wstring name;
        if (LdbTextKey) {
            GameString s{};
            LdbTextKey(&s, kLdbSchools, keys[i]);
            name = Widen(Take(s));
        }
        g_schoolNames[i] = name.empty() || name[0] == L'<' ? fallback[i] : name;
    }
}

// --- your learned nanos' lines ------------------------------------------------------------------------

struct Line {
    int id = 0;
    int school = 0;
    int icon = 0;
};
std::map<int, Line> g_lines; // by line id
size_t g_spellsSeen = SIZE_MAX;

void ReadLines()
{
    void* n3 = N3Instance ? N3Instance() : nullptr;
    const void* spells = n3 && SpellList ? SpellList(n3) : nullptr;
    size_t count = 0;
    ForEachNode(spells, [&](const uint8_t*) { ++count; });
    if (count == g_spellsSeen)
        return;
    g_spellsSeen = count;
    g_lines.clear();
    ForEachNode(spells, [&](const uint8_t* value) {
        const game::Identity nano{kNanoType, *reinterpret_cast<const uint32_t*>(value)};
        const int school = Stat(nano, kStatSchool);
        int icon = Stat(nano, kStatIcon);
        if (icon <= 0)
            icon = Stat(nano, kStatNcuIcon);
        for (int line : LinesOf(nano)) {
            if (line <= 0 || g_lines.count(line))
                continue;
            g_lines[line] = Line{line, school, icon};
        }
    });
    if (Debug())
        Log("[auras] %zu nanos learned: %zu nano lines", count, g_lines.size());
}

// --- what's watched (per character: Prefs/<account>/Char<id>/Clarity.ini, [Auras] Me / Target / Combat) -------

// The character's prefs folder, as the game makes it (Preferences_t::GetCharacterPath, GUI 0x101245F9: "%s%s/%s%u" of
// AnarchyPath_t::GetPrefsPath(), Client_t::s_cPlayerName - the account - "Char" and the CharacterID DValue). Not that
// function itself: it keeps the first path it makes. Empty before a character is in.
using PrefsPathFn = const GameString*(__cdecl*)();
using GetDValueFn = void*(__cdecl*)(void* ret, const void* name, bool);
using VariantIntFn = int(__thiscall*)(const void* self);
using VariantDtorFn = void(__thiscall*)(void* self);
using UtilsStringFn = void*(__thiscall*)(void* self, const char* s);
using UtilsStringDtorFn = void(__thiscall*)(void* self);

PrefsPathFn PrefsPath;
const GameString* PlayerName; // Client_t::s_cPlayerName (data)
GetDValueFn GetDValue;
VariantIntFn VariantAsInt;
VariantDtorFn VariantDtor;
UtilsStringFn UtilsString;
UtilsStringDtorFn UtilsStringDtor;

std::string Text(const GameString* s)
{
    if (!s || s->size > 4096)
        return {};
    return std::string(s->cap >= 16 ? s->ptr : s->buf, s->size);
}

std::wstring CharacterFile()
{
    if (!PrefsPath || !PlayerName || !GetDValue || !VariantAsInt || !UtilsString)
        return {};
    const std::string prefs = Text(PrefsPath()), account = Text(PlayerName);
    alignas(8) uint8_t name[0x40] = {}, value[0x40] = {};
    UtilsString(name, "CharacterID");
    GetDValue(value, name, false);
    const int id = VariantAsInt(value);
    VariantDtor(value);
    UtilsStringDtor(name);
    if (prefs.empty() || account.empty() || id <= 0)
        return {};
    const std::string path = prefs + account + "/Char" + std::to_string(static_cast<unsigned>(id)) + "/Clarity.ini";
    wchar_t wide[MAX_PATH * 2] = {};
    if (!MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, wide, MAX_PATH * 2))
        return {};
    return wide;
}

std::set<int> g_watchMe, g_watchTarget;
std::set<int> g_combatOnly; // lines whose alert shows only in combat
std::wstring g_watchFile; // the character's file they were read from (empty: none yet)

std::set<int> ReadSet(const wchar_t* key)
{
    wchar_t buf[2048] = {};
    GetPrivateProfileStringW(L"Auras", key, L"", buf, 2048, g_watchFile.c_str());
    std::set<int> out;
    std::wstringstream ss(buf);
    std::wstring item;
    while (std::getline(ss, item, L','))
        if (const int v = _wtoi(item.c_str()); v > 0)
            out.insert(v);
    return out;
}

void WriteSet(const wchar_t* key, const std::set<int>& set)
{
    if (g_watchFile.empty())
        return;
    std::wstring s;
    for (int v : set)
        s += (s.empty() ? L"" : L",") + std::to_wstring(v);
    WritePrivateProfileStringW(L"Auras", key, s.c_str(), g_watchFile.c_str());
}

// The alert's own settings, per character too: on / off, Locked and Size are options (the Buffs page), the place is
// the alert's. A character's are brought back when it comes in (and put in the options, so the window shows them);
// a change made in this game is saved to the character's file. They're taken from the options' changes, never from
// Clarity.ini - two games running at once share that, and one would have saved the other's character's settings.
// A character with none saved keeps the current ones.
struct CharSettings {
    bool enable = true, locked = true;
    float size = 1.0f;
};
CharSettings g_charSettings;   // the character's (before one is in: Clarity.ini's)
bool g_charSettingsSet = false;
float g_placeX = -1.0f, g_placeY = -1.0f; // where the alert was (before a box a line): the boxes' row centres there
int g_charEpoch = 0; // counts characters coming in (the boxes read their places again)

// Changed in this game's options (from the init thread): taken by the game thread's tick.
std::atomic<int> g_optEnable{-1}, g_optLocked{-1};
std::atomic<int> g_optSize{-1}; // per mille

const CharSettings& Settings()
{
    if (!g_charSettingsSet) {
        const BuffsConfig& b = Cfg().buffs;
        g_charSettings = CharSettings{b.alertEnable, b.alertLocked, b.alertSize};
    }
    return g_charSettings;
}

float ReadNumber(const wchar_t* key, float fallback)
{
    wchar_t buf[64] = {};
    GetPrivateProfileStringW(L"Auras", key, L"", buf, 64, g_watchFile.c_str());
    return buf[0] ? static_cast<float>(_wtof(buf)) : fallback;
}

void WriteNumber(const wchar_t* key, float v)
{
    if (g_watchFile.empty())
        return;
    wchar_t buf[64];
    swprintf_s(buf, L"%g", v);
    WritePrivateProfileStringW(L"Auras", key, buf, g_watchFile.c_str());
}

void SaveSettings()
{
    const CharSettings& c = g_charSettings;
    WriteNumber(L"Enable", c.enable ? 1.0f : 0.0f);
    WriteNumber(L"Locked", c.locked ? 1.0f : 0.0f);
    WriteNumber(L"Size", c.size);
}

// The character's watches and settings (read again when another character comes in).
void ReadWatches()
{
    const std::wstring file = CharacterFile();
    if (file == g_watchFile)
        return;
    g_watchFile = file;
    ++g_charEpoch;
    g_watchMe.clear();
    g_watchTarget.clear();
    g_combatOnly.clear();
    g_placeX = g_placeY = -1.0f;
    const BuffsConfig& b = Cfg().buffs;
    g_charSettingsSet = false;
    const CharSettings now = Settings();
    if (!file.empty()) {
        g_watchMe = ReadSet(L"Me");
        g_watchTarget = ReadSet(L"Target");
        g_combatOnly = ReadSet(L"Combat");
        g_placeX = ReadNumber(L"X", b.alertX); // (none saved yet: where it was)
        g_placeY = ReadNumber(L"Y", b.alertY);
        CharSettings c;
        c.enable = ReadNumber(L"Enable", now.enable ? 1.0f : 0.0f) != 0.0f;
        c.locked = ReadNumber(L"Locked", now.locked ? 1.0f : 0.0f) != 0.0f;
        c.size = std::clamp(ReadNumber(L"Size", now.size), 0.5f, 2.5f);
        g_charSettings = c;
        g_charSettingsSet = true;
        SaveSettings();
        // The options window follows (and Clarity.ini; this comes back through OnOptionChanged as the same values).
        settings::SetOption("CLR_BfAlertEnable", c.enable ? 1.0 : 0.0);
        settings::SetOption("CLR_BfAlertLocked", c.locked ? 1.0 : 0.0);
        settings::SetOption("CLR_BfAlertSize", c.size);
    }
    Log("[auras] %zu lines watched on you, %zu on targets (%ls)", g_watchMe.size(), g_watchTarget.size(),
        file.empty() ? L"no character" : file.c_str());
}

void OnOptionChanged(const char* var, double value) // (init thread)
{
    if (strcmp(var, "CLR_BfAlertEnable") == 0)
        g_optEnable.store(value != 0.0 ? 1 : 0);
    else if (strcmp(var, "CLR_BfAlertLocked") == 0)
        g_optLocked.store(value != 0.0 ? 1 : 0);
    else if (strcmp(var, "CLR_BfAlertSize") == 0)
        g_optSize.store(static_cast<int>(std::lround(value * 1000.0)));
}

// This game's option changes: the character's settings, saved.
void FollowSettings()
{
    const int enable = g_optEnable.exchange(-1), locked = g_optLocked.exchange(-1), size = g_optSize.exchange(-1);
    if (enable < 0 && locked < 0 && size < 0)
        return;
    Settings();
    g_charSettingsSet = true;
    if (enable >= 0)
        g_charSettings.enable = enable != 0;
    if (locked >= 0)
        g_charSettings.locked = locked != 0;
    if (size >= 0)
        g_charSettings.size = std::clamp(size / 1000.0f, 0.5f, 2.5f);
    SaveSettings();
}

void SetLocked(bool locked) // the "i" menu: at once, and in the options
{
    Settings();
    g_charSettingsSet = true;
    g_charSettings.locked = locked;
    SaveSettings();
    settings::SetOption("CLR_BfAlertLocked", locked ? 1.0 : 0.0);
}

// --- what's missing ---------------------------------------------------------------------------------

// You in combat: the game's own state (n3::InCombat - you're fighting, or someone near is fighting you). *now is it as
// it is; the result is held a few seconds after it ends, so a "You" box doesn't flash up between one kill and the
// next pull. "Target" boxes go by *now (no hold: a box for a target you've left shouldn't stay).
constexpr float kCombatRange = 80.0f; // metres
constexpr DWORD kCombatHoldMs = 3000;
bool g_combatSeen = false;
DWORD g_combatAt = 0; // when you were last seen in combat

bool YouInCombat(bool* rightNow)
{
    const DWORD now = GetTickCount();
    *rightNow = n3::InCombat(game::Identity{50000, game::ClientInstance()}, kCombatRange);
    if (*rightNow) {
        g_combatSeen = true;
        g_combatAt = now;
    }
    const bool combat = g_combatSeen && now - g_combatAt < kCombatHoldMs;
    static bool was = false;
    if (combat != was && Debug())
        Log("[auras] %s combat", combat ? "in" : "out of");
    was = combat;
    return combat;
}

std::set<int> RunningLines(const void* nanoList)
{
    std::set<int> out;
    ForEachNode(nanoList, [&](const uint8_t* value) {
        const game::Identity nano = *reinterpret_cast<const game::Identity*>(value);
        for (int line : LinesOf(nano))
            if (line > 0)
                out.insert(line);
    });
    return out;
}

struct Missing {
    int line;
    bool target;
};

std::vector<Missing> FindMissing()
{
    std::vector<Missing> out;
    void* n3 = N3Instance ? N3Instance() : nullptr;
    if (!n3)
        return out;
    if (!g_watchMe.empty() && MyNanos) {
        const std::set<int> mine = RunningLines(MyNanos(n3));
        for (int line : g_watchMe)
            if (!mine.count(line))
                out.push_back({line, false});
    }
    game::Identity target{};
    const game::Identity self{50000, game::ClientInstance()};
    if (!g_watchTarget.empty() && NanosOf && n3::SelectedTarget(&target) && target.type && Key(target) != Key(self))
        if (const void* list = NanosOf(n3, target)) { // (null: not a character - nothing to say)
            const std::set<int> theirs = RunningLines(list);
            for (int line : g_watchTarget)
                if (!theirs.count(line))
                    out.push_back({line, true});
        }
    return out;
}

// --- the alert: a box a watched line, each placed on its own ---------------------------------------------

struct Box {
    gui::Surface surf{"missing buff box", 512, 512};
    void* icon = nullptr;
    std::string iconFor;
    void* iconWindow = nullptr;
    int epoch = -1;                       // the character its place was read for
    float placeX = -1.0f, placeY = -1.0f; // saved (centre-top, GUI units; -1: none yet)
    float x = 0.0f, y = 0.0f;             // where it is now
};
std::map<int, std::unique_ptr<Box>> g_boxes; // by line
SIZE g_iconNative{48, 48}; // the game's icon size (measured from the first one loaded)
int g_dragLine = 0;        // the box being dragged
POINT g_dragFrom{};
float g_dragX = 0.0f, g_dragY = 0.0f;
constexpr DWORD kPulseMs = 1600;
constexpr uint32_t kYouRgb = 0xFFC83C, kTargetRgb = 0xE0503C, kBothRgb = 0xF08C3C, kPlaceRgb = 0x2FB8A8;

void HideAlert()
{
    for (auto& [line, box] : g_boxes)
        gui::Show(box->surf, false);
}

std::wstring PlaceKey(const wchar_t* axis, int line)
{
    return axis + std::to_wstring(line);
}

void UpdateAlert(HWND hwnd)
{
    const CharSettings& opt = Settings();
    void* wc = gui::WindowController();
    if (!wc)
        return;
    for (auto& [line, box] : g_boxes)
        gui::Check(wc, box->surf);
    if (!opt.enable || !gui::InGame()) {
        HideAlert();
        return;
    }
    // Each watched line: missing on you / on your target.
    std::map<int, std::pair<bool, bool>> lines;
    for (int line : g_watchMe)
        lines[line];
    for (int line : g_watchTarget)
        lines[line];
    bool fightingNow = false;
    const bool fighting = YouInCombat(&fightingNow);
    for (const Missing& x : FindMissing())
        if (!g_combatOnly.count(x.line) || (x.target ? fightingNow : fighting)) // (combat-only lines: only in combat)
            (x.target ? lines[x.line].second : lines[x.line].first) = true;

    gui::Point screen{};
    const float k = gui::GuiPerPx(hwnd, &screen);
    const ap::AlertMetrics m = ap::AlertMetricsFor(opt.size, g_iconNative.cx, g_iconNative.cy);
    const float phase = static_cast<float>(GetTickCount() % kPulseMs) / kPulseMs;
    const float pulse = 0.72f + 0.28f * (0.5f + 0.5f * std::cos(phase * 6.2831853f));
    const int count = static_cast<int>(lines.size());
    int index = 0;
    for (auto& [line, missing] : lines) {
        const int at = index++;
        auto& slot = g_boxes[line];
        if (!slot)
            slot = std::make_unique<Box>();
        Box& box = *slot;
        const bool any = missing.first || missing.second;
        const bool place = !any && !opt.locked; // unlocked: every watched line's box, to place it
        if (!any && !place) {
            gui::Show(box.surf, false);
            continue;
        }
        if (box.epoch != g_charEpoch) { // this character's place for it
            box.epoch = g_charEpoch;
            box.placeX = ReadNumber(PlaceKey(L"X", line).c_str(), -1.0f);
            box.placeY = ReadNumber(PlaceKey(L"Y", line).c_str(), -1.0f);
        }
        if (!gui::Ensure(box.surf, m.cellW, m.cellH, k))
            continue;
        if (box.surf.window != box.iconWindow) {
            box.icon = nullptr; // (the window's view owned it)
            box.iconFor.clear();
            box.iconWindow = box.surf.window;
        }
        if (g_dragLine != line) {
            // None saved yet: in a row with the others round where the alert was.
            const float step = (m.cellW + m.gap) * k;
            const float cx = g_placeX >= 0.0f ? g_placeX : std::round(screen.x * 0.5f);
            const float cy = g_placeY >= 0.0f ? g_placeY : std::round(screen.y * 0.28f);
            box.x = box.placeX >= 0.0f ? box.placeX : std::round(cx + (at - (count - 1) * 0.5f) * step);
            box.y = box.placeY >= 0.0f ? box.placeY : cy;
        }
        const float left = std::clamp(std::round(box.x - box.surf.gw * 0.5f), 0.0f, std::max(0.0f, screen.x - box.surf.gw));
        const float top = std::clamp(box.y, 0.0f, std::max(0.0f, screen.y - box.surf.gh));
        gui::MoveTo(box.surf, left, top);
        gui::MouseThrough(box.surf.window, opt.locked); // locked: clicks go through it
        gui::Show(box.surf, true);

        const wchar_t* label = missing.first && missing.second ? L"Both" : missing.second ? L"Target" : L"You";
        uint32_t rgb = missing.first && missing.second ? kBothRgb : missing.second ? kTargetRgb : kYouRgb;
        if (place) { // the sides it's watched on
            const bool me = g_watchMe.count(line) > 0, them = g_watchTarget.count(line) > 0;
            label = me && them ? L"Both" : them ? L"Target" : L"You";
            rgb = kPlaceRgb;
        }
        const std::string state = std::to_string(m.cellW) + "x" + std::to_string(m.cellH) + "|" + std::to_string(rgb) + "|" +
                                  std::to_string(reinterpret_cast<uintptr_t>(label)) + (place ? "|place" : "");
        if (state != box.surf.drawn) {
            gfx::Canvas c;
            c.Reset(box.surf.w, box.surf.h);
            ap::PaintCard(c, m, label, rgb, place);
            gui::Upload(box.surf, c);
            box.surf.drawn = state;
        }
        auto it = g_lines.find(line);
        const int id = it != g_lines.end() ? it->second.icon : 0;
        const std::string iconFor = std::to_string(id) + "|" + std::to_string(m.iconW) + "x" + std::to_string(m.icon);
        if (iconFor != box.iconFor) {
            if (box.icon)
                gui::DestroyImage(box.surf.view, box.icon);
            box.icon = nullptr;
            box.iconFor = iconFor;
            if (id > 0)
                if (void* img = gui::LoadImage(id, true)) {
                    // Its own size (one of two side by side: the left): the boxes are laid out for it.
                    const gui::Rect src = gui::ImageSource(img);
                    int nw = static_cast<int>(src.right - src.left + 1.5f), nh = static_cast<int>(src.bottom - src.top + 1.5f);
                    const bool pair = nw * 2 >= nh * 3;
                    if (pair)
                        nw /= 2;
                    if (nw > 0 && nh > 0 && (nw != g_iconNative.cx || nh != g_iconNative.cy)) {
                        Log("[auras] icon %d is %dx%d%s: the boxes are laid out for that", id, nw, nh, pair ? " (left of two)" : "");
                        g_iconNative = SIZE{nw, nh};
                        for (auto& [l, b] : g_boxes) { // all painted again for it next tick
                            b->surf.drawn.clear();
                            b->iconFor.clear();
                        }
                    }
                    const RECT r = ap::AlertIconRect(m);
                    gui::AttachImage(box.surf.view, img, gui::Rect{r.left * k, r.top * k, r.right * k - 1.0f, r.bottom * k - 1.0f}, pair);
                    box.icon = img;
                }
        }
        gui::SetOpacity(box.surf, place ? 1.0f : pulse); // a gentle pulse while it's missing
    }
    for (auto& [line, box] : g_boxes) // no longer watched
        if (!lines.count(line))
            gui::Show(box->surf, false);
}

// --- the /auras picker --------------------------------------------------------------------------------

constexpr char kIdentity[] = "clarity_auras", kDockName[] = "ClarityAuras", kTitle[] = "Missing Buff Alert";

struct Picker {
    dock::Window win;
    void* list = nullptr; // the painted spacer
    float k = 1.0f;
    gui::Surface surf{"auras picker", 1024, 1024};
    gfx::Canvas last; // what was last sent (a change sends only the part that differs)
    std::vector<void*> icons;
    std::string iconsFor;
    int school = 0;
    int first = 0;
    std::vector<int> rows; // the shown school's lines, by name
};
Picker g_picker;

void ForgetPicker()
{
    gui::Forget(g_picker.surf);
    void* monitor = g_picker.win.monitor;
    g_picker = Picker{};
    g_picker.win.monitor = monitor;
}

bool PickerAlive()
{
    if (!g_picker.win.view)
        return false;
    if (!dock::Alive(g_picker.win)) {
        ForgetPicker();
        return false;
    }
    return true;
}

void PickerRows()
{
    g_picker.rows.clear();
    for (const auto& [id, line] : g_lines)
        if (line.school == g_picker.school)
            g_picker.rows.push_back(id);
    std::sort(g_picker.rows.begin(), g_picker.rows.end(), [](int a, int b) { return LineName(a) < LineName(b); });
    g_picker.first = std::clamp(g_picker.first, 0, std::max(0, static_cast<int>(g_picker.rows.size()) - ap::VisibleRows()));
}

void PaintPicker()
{
    Picker& p = g_picker;
    const float k = p.k;
    // The size the player gave the window: the list's view (whole pixels; the layout keeps it in the spacer's limits).
    const gui::Point size = gui::ViewSize(p.list);
    const int w = std::clamp(static_cast<int>(size.x / k + 0.5f), ap::kMinPickW, ap::kMaxPickW);
    const int h = std::clamp(static_cast<int>(size.y / k + 0.5f), ap::PickerHeight(ap::kMinRows), ap::PickerHeight(ap::kMaxRows));
    ap::SetPickerSize(w, h);
    p.first = std::clamp(p.first, 0, std::max(0, static_cast<int>(p.rows.size()) - ap::VisibleRows()));
    std::vector<ap::PickRow> rows;
    std::string state = std::to_string(w) + "x" + std::to_string(h) + "|" + std::to_string(p.school) + "|" + std::to_string(p.first) + "|";
    for (int id : p.rows) {
        rows.push_back({LineName(id), g_watchMe.count(id) > 0, g_watchTarget.count(id) > 0, g_combatOnly.count(id) > 0});
        state += std::to_string(id) + (g_watchMe.count(id) ? "m" : "") + (g_watchTarget.count(id) ? "t" : "") +
                 (g_combatOnly.count(id) ? "c" : "") + ",";
    }
    if (state != p.surf.drawn && gui::AttachPainted(p.surf, p.list, w, h, k)) {
        perf::Slow slow("auras picker repaint");
        gfx::Canvas c;
        c.Reset(p.surf.w, p.surf.h);
        ap::PaintPicker(c, g_schoolNames, p.school, rows, p.first, L"No nanos of this school learned");
        // The same size as what's there: only the rows and columns that changed (a tick: one small box).
        RECT part{c.w, c.h, 0, 0};
        const bool same = !p.surf.drawn.empty() && p.last.w == c.w && p.last.h == c.h;
        if (same) {
            const size_t rowFloats = static_cast<size_t>(c.w) * 4;
            for (int y = 0; y < c.h; ++y) {
                const float* a = &c.px[y * rowFloats];
                const float* b = &p.last.px[y * rowFloats];
                if (std::memcmp(a, b, rowFloats * sizeof(float)) == 0)
                    continue;
                int x0 = 0, x1 = c.w;
                while (x0 < x1 && std::memcmp(a + x0 * 4, b + x0 * 4, 4 * sizeof(float)) == 0)
                    ++x0;
                while (x1 > x0 && std::memcmp(a + (x1 - 1) * 4, b + (x1 - 1) * 4, 4 * sizeof(float)) == 0)
                    --x1;
                part.left = std::min<LONG>(part.left, x0);
                part.right = std::max<LONG>(part.right, x1);
                part.top = std::min<LONG>(part.top, y);
                part.bottom = y + 1;
            }
        }
        if (!same)
            gui::Upload(p.surf, c);
        else if (part.right > part.left)
            gui::Upload(p.surf, c, &part);
        p.last = std::move(c);
        p.surf.drawn = state;
    }
    std::string icons; // (by row: the icons sit at the left, whatever the width)
    for (int i = 0; i < ap::VisibleRows() && p.first + i < static_cast<int>(p.rows.size()); ++i)
        icons += std::to_string(g_lines[p.rows[static_cast<size_t>(p.first + i)]].icon) + ",";
    if (icons != p.iconsFor) {
        for (void* img : p.icons)
            gui::DestroyImage(p.list, img);
        p.icons.clear();
        p.iconsFor = icons;
        for (int i = 0; i < ap::VisibleRows() && p.first + i < static_cast<int>(p.rows.size()); ++i) {
            const int id = g_lines[p.rows[static_cast<size_t>(p.first + i)]].icon;
            if (id <= 0)
                continue;
            if (void* img = gui::LoadImage(id, true)) {
                const RECT r = ap::PickIconRect(i);
                gui::AttachImage(p.list, img, gui::Rect{r.left * k, r.top * k, r.right * k - 1.0f, r.bottom * k - 1.0f});
                p.icons.push_back(img);
            }
        }
    }
}

void OpenPicker()
{
    ReadLines();
    if (PickerAlive()) {
        dock::Front(g_picker.win);
        return;
    }
    gui::Point screen{};
    HWND hwnd = game::GameWindow();
    const float k = hwnd ? gui::GuiPerPx(hwnd, &screen) : 1.0f;
    Picker p;
    p.win.monitor = g_picker.win.monitor;
    p.k = k;
    void* view = dock::MakeView(p.win, kIdentity, kTitle);
    // Resizable: from the least to the most the list can show (the dock area saves the size the player gives it).
    p.list = dock::MakeSpacer("clarity_auras_list", ap::kMinPickW * k, ap::PickerHeight(ap::kMinRows) * k, ap::kMaxPickW * k,
                              ap::PickerHeight(ap::kMaxRows) * k);
    if (!view || !p.list) {
        Log("[auras] the window couldn't be made");
        return;
    }
    dock::AddChild(view, p.list);
    if (!dock::Open(p.win, kDockName)) {
        Log("[auras] the window couldn't be opened");
        return;
    }
    // The school with the most lines to start with.
    int counts[ap::kSchools + 1] = {};
    for (const auto& [id, line] : g_lines)
        if (line.school >= 1 && line.school <= ap::kSchools)
            ++counts[line.school];
    p.school = 1;
    for (int s = 2; s <= ap::kSchools; ++s)
        if (counts[s] > counts[p.school])
            p.school = s;
    g_picker = std::move(p);
    PickerRows();
    PaintPicker();
    if (Debug())
        Log("[auras] picker opened: %zu lines, school %d", g_lines.size(), g_picker.school);
}

// The mouse (client pixels) over the picker's list: its point in the list's pixels, else false.
bool OverPicker(int mx, int my, int* px, int* py)
{
    void* wc = gui::WindowController();
    if (!wc || !PickerAlive())
        return false;
    void* window = dock::GameWindow(g_picker.win);
    if (!window || !gui::WindowVisible(window) || gui::MouseWindow(wc) != window)
        return false;
    gui::Point screen{};
    HWND hwnd = game::GameWindow();
    const float k = hwnd ? gui::GuiPerPx(hwnd, &screen) : 1.0f;
    const gui::Point tl = gui::ViewToScreen(g_picker.list, gui::Point{0.0f, 0.0f});
    const gui::Point size = gui::ViewSize(g_picker.list);
    const float gx = mx * k, gy = my * k;
    if (gx < tl.x || gy < tl.y || gx >= tl.x + size.x || gy >= tl.y + size.y)
        return false;
    *px = static_cast<int>((gx - tl.x) / g_picker.k);
    *py = static_cast<int>((gy - tl.y) / g_picker.k);
    return true;
}

bool Inside(const RECT& r, int x, int y)
{
    return x >= r.left && y >= r.top && x < r.right && y < r.bottom;
}

// A click in the picker: a school's tab, or a line's "Me" / "Target" / "Combat" box (the row's box widened to its column).
bool ClickPicker(int x, int y)
{
    for (int s = 1; s <= ap::kSchools; ++s)
        if (Inside(ap::TabRect(s), x, y)) {
            if (s != g_picker.school) {
                g_picker.school = s;
                g_picker.first = 0;
                PickerRows();
            }
            return true;
        }
    const int row = ap::RowAt(y, g_picker.first, static_cast<int>(g_picker.rows.size()));
    if (row < 0)
        return false;
    const int i = row - g_picker.first, line = g_picker.rows[static_cast<size_t>(row)];
    const RECT me = ap::MeBox(i), target = ap::TargetBox(i), combat = ap::CombatBox(i);
    auto toggle = [&](std::set<int>& set, const wchar_t* key) {
        if (!set.erase(line))
            set.insert(line);
        WriteSet(key, set);
    };
    if (x >= me.left - 12 && x < me.right + 12)
        toggle(g_watchMe, L"Me");
    else if (x >= target.left - 12 && x < target.right + 12)
        toggle(g_watchTarget, L"Target");
    else if (x >= combat.left - 12 && x < combat.right + 12)
        toggle(g_combatOnly, L"Combat");
    else
        return false;
    return true;
}

// --- the game window: command, timer and mouse --------------------------------------------------------

bool OnCommand(const char* line)
{
    std::string cmd(line);
    cmd = cmd.substr(0, cmd.find(' '));
    for (char& c : cmd)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (cmd != "/auras" && cmd != "/aura")
        return false;
    OpenPicker();
    return true;
}

constexpr UINT_PTR kTimerId = 0xC1B0;
constexpr UINT kTickMs = 100;
bool g_timerSet = false;
DWORD g_linesCheckedAt = 0;

void Tick(HWND hwnd)
{
    FollowSettings();
    if (!gui::InGame()) {
        HideAlert();
        return;
    }
    if (g_schoolNames[0].empty())
        ReadSchoolNames();
    if (GetTickCount() - g_linesCheckedAt > 1000) { // a nano learned: its lines
        g_linesCheckedAt = GetTickCount();
        ReadWatches(); // (another character: its own)
        ReadLines();
    }
    UpdateAlert(hwnd);
    if (PickerAlive())
        PaintPicker();
}

void SaveBoxPlace() // (the character's)
{
    auto it = g_boxes.find(g_dragLine);
    g_dragLine = 0;
    if (it == g_boxes.end())
        return;
    Box& box = *it->second;
    box.placeX = std::round(box.x);
    box.placeY = std::round(box.y);
    WriteNumber(PlaceKey(L"X", it->first).c_str(), box.placeX);
    WriteNumber(PlaceKey(L"Y", it->first).c_str(), box.placeY);
}

bool OnMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, LRESULT* result)
{
    if (!g_timerSet)
        g_timerSet = SetTimer(hwnd, kTimerId, kTickMs, nullptr) != 0;
    switch (msg) {
    case WM_TIMER:
        if (wp != kTimerId)
            return false;
        Tick(hwnd);
        *result = 0;
        return true;
    case WM_MOUSEWHEEL: {
        POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
        ScreenToClient(hwnd, &pt);
        int px, py;
        if (!OverPicker(pt.x, pt.y, &px, &py))
            return false;
        const int most = std::max(0, static_cast<int>(g_picker.rows.size()) - ap::VisibleRows());
        g_picker.first = std::clamp(g_picker.first + (GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -3 : 3), 0, most);
        PaintPicker();
        *result = 0;
        return true;
    }
    case WM_LBUTTONDOWN: {
        const int mx = static_cast<short>(LOWORD(lp)), my = static_cast<short>(HIWORD(lp));
        int px, py;
        if (OverPicker(mx, my, &px, &py)) {
            if (ClickPicker(px, py))
                PaintPicker();
            return false;
        }
        // Unlocked: a press on a box drags it.
        void* wc = gui::WindowController();
        if (Settings().locked || !wc)
            return false;
        void* under = gui::MouseWindow(wc);
        for (auto& [line, box] : g_boxes)
            if (under && box->surf.window == under && gui::WindowVisible(under)) {
                g_dragLine = line;
                g_dragFrom = {mx, my};
                g_dragX = box->x;
                g_dragY = box->y;
                SetCapture(hwnd);
                *result = 0;
                return true;
            }
        return false;
    }
    case WM_MOUSEMOVE:
        if (!g_dragLine)
            return false;
        if (auto it = g_boxes.find(g_dragLine); it != g_boxes.end()) {
            gui::Point screen{};
            const float k = gui::GuiPerPx(hwnd, &screen);
            it->second->x = std::round(g_dragX + (static_cast<short>(LOWORD(lp)) - g_dragFrom.x) * k);
            it->second->y = std::round(g_dragY + (static_cast<short>(HIWORD(lp)) - g_dragFrom.y) * k);
            UpdateAlert(hwnd);
        }
        *result = 0;
        return true;
    case WM_LBUTTONUP:
        if (!g_dragLine)
            return false;
        SaveBoxPlace();
        if (GetCapture() == hwnd)
            ReleaseCapture();
        *result = 0;
        return true;
    case WM_CAPTURECHANGED:
        if (g_dragLine)
            SaveBoxPlace();
        return false;
    default:
        return false;
    }
}

} // namespace

bool Install()
{
    const char* ifc = "Interfaces.dll";
    bool ok = gui::Init("auras") && dock::Init("auras") && chat::Init() && n3::Init();
    ok &= Resolve(N3Instance, ifc, "?GetInstance@N3InterfaceModule_t@@SAPAV1@XZ");
    ok &= Resolve(SpellList, ifc, "?N3Msg_GetNanoSpellList@N3InterfaceModule_t@@QBEPBV?$list@HV?$allocator@H@std@@@std@@XZ");
    ok &= Resolve(MyNanos, ifc,
                  "?N3Msg_GetNanoTemplateInfoList@N3InterfaceModule_t@@QBEPAV?$list@VNanoTemplateInfo_c@@V?$allocator@VNanoTemplateInfo_c@@@std@@@"
                  "std@@XZ");
    ok &= Resolve(NanosOf, ifc,
                  "?N3Msg_GetNanoTemplateInfoList@N3InterfaceModule_t@@QBEPAV?$list@VNanoTemplateInfo_c@@V?$allocator@VNanoTemplateInfo_c@@@std@@@"
                  "std@@ABVIdentity_t@@@Z");
    ok &= Resolve(CrtDelete, "msvcr100.dll", "??3@YAXPAX@Z");
    ok &= Resolve(PrefsPath, "BinaryIO.dll", "?GetPrefsPath@AnarchyPath_t@@SAABV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@XZ");
    ok &= Resolve(PlayerName, ifc, "?s_cPlayerName@Client_t@@0V?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@A");
    ok &= Resolve(GetDValue, "Utils.dll", "?GetDValue@DistributedValue_c@@SA?AVVariant@@ABVString@@_N@Z");
    ok &= Resolve(VariantAsInt, "Utils.dll", "?AsInt32@Variant@@QBEJXZ");
    ok &= Resolve(VariantDtor, "Utils.dll", "??1Variant@@QAE@XZ");
    ok &= Resolve(UtilsString, "Utils.dll", "??0String@@QAE@PBD@Z");
    ok &= Resolve(UtilsStringDtor, "Utils.dll", "??1String@@QAE@XZ");
    Resolve(LdbText, "ldb.dll", "?GetText@LDBface@@SA?AV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@II@Z");
    Resolve(LdbTextKey, "ldb.dll", "?GetText@LDBface@@SA?AV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@IPBD@Z");
    if (!ok || !ap::EnsureFonts()) {
        Log("[auras] disabled");
        return false;
    }
    chat::AddCommandHandler(&OnCommand);
    // The alert's lock, also in the window's "i" menu (as on the Buffs page).
    dock::AddMenuToggle(
        g_picker.win, "Lock Alert", [] { return Settings().locked; }, &SetLocked);
    settings::AddChangeListener(&OnOptionChanged);
    wndproc::Add(&OnMessage, "auras");
    Log("[auras] ready: /auras picks the nano lines to watch");
    return true;
}

} // namespace prk::auras
