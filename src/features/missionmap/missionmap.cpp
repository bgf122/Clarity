// The mission map: the mission terminal's window gets a planet map on its right, with the offered missions on
// it as numbered badges in the minimap's look (mm_marker), and - / + buttons of the game's own.
//
// The game's side (GUI, worked out from the mission terminal's window):
//   - InventoryGUIModule_c::SlotOpenMissionSelection (exported) makes the window's view, MissionSelectionView_c
//     (a DockableView_c, GUI 0x100D06AF, "missionselection_window"), and keeps it in a weak pointer at
//     InventoryGUIModule_c +0x770 (ObjectMonitor_c: +0x10 how many, +0x0C -> the first entry, whose +8 is the
//     object's BaseObject_c part, the view + 8). It is hooked: after it, the view is laid out again with the map.
//   - The view lays its children out with a VLayoutNode (the list, the buttons, the sliders, Accept / Cancel).
//     Clarity moves them into a new plain View (the column, given the same VLayoutNode), gives the view an
//     HLayoutNode and adds the column and the map: a LayoutSpacer (GUI 0x101309FD: a View whose preferred
//     size is its min / max) of a fixed width that takes the window's height. Its Render (View's vtable slot,
//     on a copy of its vtable) draws the map with the game's renderer (minimap::DrawPlanetArea). The window's
//     own handlers only resize their views (0x100CFA69: the advanced options' LimitMaxSize), never re-add them.
//   - The offered missions: a MultiListView_c at view +0x1A0; GetItemList = the std::vector<MultiListViewItem_c*>
//     at +0x1B8; each a MissionListEntry_c (0x130 bytes, ctor 0x100D204B) with its mission's Identity at +0x120;
//     an item's +0x30 = selected, +0x38 = its place in the grid.
//   - Where a mission is: N3Msg_GetQuestWorldPos(mission, playfield&, position&, position2&); selecting one
//     (0x100CFCB7) sends position2 and the playfield's instance on GlobalSignals_c +0x158 to the game's mission
//     waypoint (GUIModuleActivator_c 0x1002C8F0), so that's the place on the planet map.
//   - MultiListViewItem_c::Select(true, true) selects an item as a click in the list does (the others
//     deselected, the window's own handler run: the waypoint, the Accept button).
#include "missionmap.h"

#include "mm_list.h"
#include "mm_marker.h"
#include "mm_view.h"

#include "../../core/config.h"
#include "../../core/game.h"
#include "../../core/gui.h"
#include "../../core/hooks.h"
#include "../../core/log.h"
#include "../../core/n3.h"
#include "../../core/planet.h"
#include "../../core/wndproc.h"
#include "../minimap/minimap.h"
#include "../mishroll/mishroll.h"
#include "../mishroll/mr_paint.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace prk::missionmap {

namespace {

namespace mv = view;

// --- the game ---------------------------------------------------------------------------------

struct GuiRect {
    float left, top, right, bottom;
};
struct GuiPoint {
    float x, y;
};
struct GameString { // VS2010 std::string, built in place (short: in the buffer)
    char buf[16];
    uint32_t size;
    uint32_t cap;
};

using InstanceFn = void*(__cdecl*)();
using CrtNewFn = void*(__cdecl*)(size_t);
using QuestPosFn = bool(__thiscall*)(const void* self, const game::Identity& quest, game::Identity& playfield, float* pos,
                                     float* pos2);
using ViewWalkFn = void*(__thiscall*)(const void* view);
using SelectFn = void(__thiscall*)(void* item, bool select, bool notify);
using RemoveChildFn = void(__thiscall*)(void* self, void* child);
using AddChildFn = void(__thiscall*)(void* self, void* child, bool);
using DetachNodeFn = void*(__thiscall*)(void* self);
using SetNodeFn = void(__thiscall*)(void* self, void* node);
using NodeCtorFn = void*(__thiscall*)(void* self);
using StringCtorFn = void*(__thiscall*)(void* self, const char* s);
using StringDtorFn = void(__thiscall*)(void* self);
using ViewCtorFn = void*(__thiscall*)(void* self, const GuiRect* frame, const void* name, unsigned resizeMask, unsigned flags);
using SpacerCtorFn = void*(__thiscall*)(void* self, const GameString* name, float weight, const GuiPoint* min, const GuiPoint* max);
using PreferredFn = GuiPoint*(__thiscall*)(const void* self, GuiPoint* ret, bool max);
using WindowResizeFn = void(__thiscall*)(void* self, float w, float h);
using OpenFn = void(__thiscall*)(void* self, const game::Identity* id, int originator);
using ButtonCtorFn = void*(__thiscall*)(void* self, const GuiRect* frame, const char* name, const void* label, int gfx, unsigned,
                                        unsigned, unsigned, unsigned);
using SetFrameFn = void(__thiscall*)(void* self, const GuiRect* frame, bool);
using EnableFn = void(__thiscall*)(void* self, bool enable);
using IsEnabledFn = bool(__thiscall*)(const void* self);

using QuestListFn = void*(__thiscall*)(const void* self, const game::Identity& quest);
using QuestIntFn = int(__thiscall*)(const void* self, const game::Identity& quest);
QuestListFn QuestActions; // N3Msg_GetQuestActionList: the mission's Quest_t + 0x28
QuestIntFn QuestCash, QuestXp, QuestIcon;
using ItemTextFn = const char*(__thiscall*)(const void* self, const game::Identity& item, const game::Identity& other);
using ItemSkillFn = int(__thiscall*)(const void* self, const game::Identity& item, int stat, int mode, const game::Identity& other);
ItemTextFn ItemName;   // N3Msg_GetName: a reward item's name
ItemSkillFn ItemSkill; // N3Msg_GetSkill: a reward item's icon (stat 79)
using SpacerSizeFn = void(__thiscall*)(void* self, const GuiPoint* size);
SpacerSizeFn SpacerMinSize, SpacerMaxSize; // LayoutSpacer::SetMinSize / SetMaxSize: the list's height
InstanceFn N3Instance, InventoryModule;
CrtNewFn CrtNew;
QuestPosFn QuestWorldPos;
ViewWalkFn BottomChild, HigherSibling, ParentOf;
SelectFn SelectItem;
RemoveChildFn RemoveChild;
DetachNodeFn DetachLayoutNode;
SetNodeFn SetLayoutNode;
NodeCtorFn HLayoutNodeCtor;
StringCtorFn StringCtor;
StringDtorFn StringDtor;
ViewCtorFn ViewCtor;
SpacerCtorFn SpacerCtor;
PreferredFn PreferredSize;
WindowResizeFn WindowResizeTo;
using WindowLimitsFn = void(__thiscall*)(void* self, const GuiPoint* min, const GuiPoint* max);
WindowLimitsFn WindowSizeLimits; // Window::SetSizeLimits: the mission window's least size
void* ViewRender; // View::Render: the vtable slot replaced
OpenFn OpenOriginal;
ButtonCtorFn ButtonCtor; // Button_c(Rect, name, label, gfx -1, 0, 0, 0, 0): the mission window's own buttons
SetFrameFn SetFrame;
EnableFn ViewEnable;
IsEnabledFn ViewIsEnabled;

template <typename T>
bool Resolve(T& fn, const char* module, const char* name)
{
    HMODULE m = GetModuleHandleA(module);
    fn = m ? reinterpret_cast<T>(GetProcAddress(m, name)) : nullptr;
    if (!fn)
        Log("[missionmap] missing export %s!%s", module, name);
    return fn != nullptr;
}

template <typename T>
T At(const void* p, int offset)
{
    return *reinterpret_cast<const T*>(static_cast<const uint8_t*>(p) + offset);
}

constexpr char kViewClass[] = ".?AVMissionSelectionView_c@@";
constexpr char kListClass[] = ".?AVItemListViewBase_c@@"; // a MultiListView_c (GUI 0x100419F8)
constexpr char kListBaseClass[] = ".?AVMultiListView_c@@";
constexpr char kEntryClass[] = ".?AVMissionListEntry_c@@";
constexpr int kModuleMonitor = 0x770; // InventoryGUIModule_c: WeakPointer to the mission view
constexpr int kViewList = 0x1A0, kListItems = 0x1B8;
constexpr int kItemSelected = 0x30, kItemGrid = 0x38, kEntryMission = 0x120;
constexpr int kAddChildSlot = 0xA0 / 4; // View's virtual AddChild(View*, bool), as the mission view's ctor calls it
constexpr size_t kMaxEntries = 32;
constexpr size_t kAlloc = 0x200;      // View 0x128, LayoutSpacer 0x138 (allocated larger, as the bars)
constexpr size_t kNodeAlloc = 0x40;   // HLayoutNode 0x2C
constexpr size_t kButtonAlloc = 0x300; // Button_c 0x230
constexpr int kVtableSlots = 64;      // View's vtable is shorter; only Render's slot is looked for
constexpr float kMapW = 340.0f;       // the map's width, GUI units
constexpr float kMapMinH = 160.0f, kNoLimit = 16000.0f;

bool Debug()
{
    return Cfg().effects.debug;
}

// The mission view the module keeps (its weak pointer), or null.
void* CurrentView()
{
    void* module = InventoryModule ? InventoryModule() : nullptr;
    if (!module)
        return nullptr;
    const uint8_t* monitor = static_cast<const uint8_t*>(module) + kModuleMonitor;
    if (At<int>(monitor, 0x10) == 0)
        return nullptr;
    void* const* entries = At<void* const*>(monitor, 0x0C);
    const uint8_t* first = entries ? static_cast<const uint8_t*>(entries[0]) : nullptr;
    uint8_t* base = first ? At<uint8_t*>(first, 8) : nullptr;
    void* view = base ? base - 8 : nullptr;
    return view && gui::IsClass(view, kViewClass) ? view : nullptr;
}

struct Entry {
    void* item = nullptr;
    game::Identity id{};
    bool selected = false;
    int gx = 0, gy = 0;
};

// The offered missions, in the list's order (by place in its grid).
std::vector<Entry> ReadEntries(void* selectionView)
{
    std::vector<Entry> out;
    void* list = At<void*>(selectionView, kViewList);
    if (!list || !(gui::IsClass(list, kListClass) || gui::IsClass(list, kListBaseClass))) {
        static bool logged = false;
        if (!logged) {
            logged = true;
            Log("[missionmap] the mission list is a %s, not a list view - no missions shown", list ? gui::ClassName(list) : "null");
        }
        return out;
    }
    void* const* begin = At<void* const*>(list, kListItems);
    void* const* end = At<void* const*>(list, kListItems + 4);
    if (!begin || end < begin || static_cast<size_t>(end - begin) > kMaxEntries)
        return out;
    for (void* const* p = begin; p != end; ++p) {
        void* item = *p;
        if (!item || !gui::IsClass(item, kEntryClass))
            continue;
        Entry e;
        e.item = item;
        e.id = At<game::Identity>(item, kEntryMission);
        e.selected = At<uint8_t>(item, kItemSelected) != 0;
        e.gx = At<int>(item, kItemGrid);
        e.gy = At<int>(item, kItemGrid + 4);
        out.push_back(e);
    }
    std::stable_sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return a.gy != b.gy ? a.gy < b.gy : a.gx < b.gx; });
    return out;
}

uint64_t Key(const game::Identity& id)
{
    return (static_cast<uint64_t>(id.type) << 32) | id.instance;
}

// Where each mission is, asked once (again after a second if the game didn't know yet).
struct Known {
    bool ok = false;
    mv::Place place;
    DWORD triedAt = 0;
};
std::map<uint64_t, Known> g_places;

bool PlaceOf(const game::Identity& id, mv::Place* out)
{
    Known& k = g_places[Key(id)];
    if (k.ok) {
        *out = k.place;
        return true;
    }
    const DWORD now = GetTickCount();
    if (k.triedAt && now - k.triedAt < 1000)
        return false;
    k.triedAt = now;
    const void* n3 = N3Instance ? N3Instance() : nullptr;
    game::Identity pf{};
    float pos[3] = {}, pos2[3] = {};
    if (!n3 || !QuestWorldPos(n3, id, pf, pos, pos2))
        return false;
    k.ok = true;
    k.place = mv::Place{pf.instance, pos2[0], pos2[2]};
    *out = k.place;
    if (Debug()) {
        const int map = minimap::PlanetMapOf(pf.instance);
        const planet::Map* pm = map >= 0 ? minimap::PlanetMap(map) : nullptr;
        const char* zone = "not on the maps";
        if (pm) {
            auto z = pm->zones.find(pf.instance);
            if (z != pm->zones.end())
                zone = z->second.name.c_str();
        }
        Log("[missionmap] mission %u:%u in playfield %u:%u (%s, map %d), at (%.0f, %.0f, %.0f), second position (%.0f, %.0f, %.0f)", id.type,
            id.instance, pf.type, pf.instance, zone, map, pos[0], pos[1], pos[2], pos2[0], pos2[1], pos2[2]);
    }
    return true;
}

// --- the missions' details (the list) ----------------------------------------------------------------
//
// A mission's Quest_t (Gamecode; read from the server by 0x100AB951): N3Msg_GetQuestActionList returns its
// +0x28, so it starts 0x28 before. +0x34 -> its reward: {cash, XP, ..., +0x1C a std::list head, +0x20 its
// count}; each node {next, prev, low id, high id, QL}: a reward item (RDB items, type 1000020). The game names
// an item from its id (N3Msg_GetName on Identity(1000020, id), as its perk tooltips ask, GUI 0x1005F115), and
// its icon is the item's stat 79 (N3Msg_GetSkill on the same Identity).
constexpr uint32_t kRdbItem = 1000020;
constexpr int kStatIcon = 79;

struct Reward {
    uint32_t low = 0, high = 0;
    int ql = 0;
    std::wstring name;
    int icon = 0; // RDB icon id, 0 = none known
};
struct Details {
    std::wstring title;
    int icon = 0; // the mission type's (N3Msg_GetQuestIcon, Quest_t +0x48)
    std::vector<Reward> rewards;
    int cash = 0, xp = 0;
};
std::map<uint64_t, Details> g_details;

std::wstring Wide(const char* s)
{
    std::wstring w;
    for (const char* p = s; p && *p; ++p)
        w += static_cast<wchar_t>(static_cast<unsigned char>(*p)); // the game's text is Latin-1
    return w;
}

const Details& DetailsOf(const game::Identity& id)
{
    auto it = g_details.find(Key(id));
    if (it != g_details.end())
        return it->second;
    Details d;
    const void* n3 = N3Instance ? N3Instance() : nullptr;
    d.title = Wide(n3::Name(id).c_str());
    if (n3) {
        d.cash = QuestCash ? QuestCash(n3, id) : 0;
        d.xp = QuestXp ? QuestXp(n3, id) : 0;
        d.icon = QuestIcon ? QuestIcon(n3, id) : 0;
        const uint8_t* actions = QuestActions ? static_cast<const uint8_t*>(QuestActions(n3, id)) : nullptr;
        const uint8_t* reward = actions ? *reinterpret_cast<const uint8_t* const*>(actions - 0x28 + 0x34) : nullptr;
        if (reward) {
            const uint8_t* head = *reinterpret_cast<const uint8_t* const*>(reward + 0x1C);
            const uint32_t count = *reinterpret_cast<const uint32_t*>(reward + 0x20);
            const uint8_t* node = head ? *reinterpret_cast<const uint8_t* const*>(head) : nullptr;
            for (uint32_t i = 0; node && node != head && i < count && i < 8; ++i) {
                Reward r;
                r.low = *reinterpret_cast<const uint32_t*>(node + 8);
                r.high = *reinterpret_cast<const uint32_t*>(node + 12);
                r.ql = *reinterpret_cast<const int*>(node + 16);
                const game::Identity item{kRdbItem, r.low}, none{0, 0};
                if (ItemName)
                    r.name = Wide(ItemName(n3, item, none));
                if (ItemSkill) {
                    const int icon = ItemSkill(n3, item, kStatIcon, 2, none);
                    r.icon = icon > 0 && icon != n3::kNoValue ? icon : 0;
                }
                d.rewards.push_back(r);
                node = *reinterpret_cast<const uint8_t* const*>(node);
            }
        }
    }
    if (Debug()) {
        std::string rewards;
        for (const Reward& r : d.rewards) {
            char b[64];
            sprintf_s(b, " [%u..%u QL %d icon %d] ", r.low, r.high, r.ql, r.icon);
            rewards += b;
            for (wchar_t ch : r.name)
                rewards += static_cast<char>(ch < 0x100 ? ch : '?'); // Latin-1, as the game gave it
        }
        Log("[missionmap] mission %u:%u: \"%s\" (icon %d), %d cr, %d XP, rewards:%s", id.type, id.instance, n3::Name(id).c_str(), d.icon, d.cash, d.xp,
            rewards.c_str());
    }
    return g_details.emplace(Key(id), std::move(d)).first->second;
}

// --- the map in the window ------------------------------------------------------------------------

void* g_selectionView = nullptr; // the mission view laid out with the map
void* g_mapView = nullptr;       // our LayoutSpacer in it
void* g_column = nullptr;        // the view the window's own children were moved into
bool g_mapShown = true;          // the map view is shown ([Effects] MissionMap as last taken)
void* g_mapVtable[kVtableSlots + 1];

// What's shown (game thread: the timer sets it, Render draws it).
struct Marker {
    mv::Place place;
    int number = 0; // 1.., as in the list
    bool selected = false;
};

// --- the markers: Clarity's numbered gold circles (mm_marker), a texture per number and state -----------

constexpr int kMarkerTex = 64;
std::map<int, void*> g_markerTex; // number * 2 + selected

void* MarkerTexture(int number, bool selected)
{
    void*& tex = g_markerTex[number * 2 + (selected ? 1 : 0)];
    if (tex)
        return tex;
    const std::vector<uint32_t> px = marker::Paint(number, selected, kMarkerTex, kMarkerTex);
    void* t = game::CreateTextureARGB("clarity_mission_marker", kMarkerTex, kMarkerTex);
    if (t && game::WriteTexture(t, px.data(), kMarkerTex, kMarkerTex))
        tex = t;
    return tex;
}

minimap::AreaMark MarkerMark(float x, float y, const Marker& m)
{
    minimap::AreaMark a;
    a.x = x;
    a.y = y;
    a.tex = MarkerTexture(m.number, m.selected);
    a.w = a.h = static_cast<float>(marker::kCanvas);
    a.u1 = a.v1 = static_cast<float>(marker::kCanvas) / kMarkerTex;
    a.hotX = a.hotY = marker::kCanvas * 0.5f;
    return a;
}
int g_mapIndex = -1;
mv::View g_view;
std::vector<Marker> g_markers;
bool g_haveYou = false;
mv::Place g_you;
std::string g_fittedFor;     // the missions (and map, and size) the view was last set up for

// The layer the player picked with - / +, kept in [Effects] MissionMapLevel (-1: none yet - the most detailed).
// (Only the layer: the zoom is never saved.)
int g_savedLevel = -1;
int g_savedLevelEpoch = -1; // the character it was read for (CharacterEpoch; -1: not read yet)

int SavedLevel()
{
    if (g_savedLevelEpoch != CharacterEpoch()) { // (another character: its own)
        g_savedLevelEpoch = CharacterEpoch();
        g_savedLevel = ConfigReadInt(L"Effects", L"MissionMapLevel", -1);
    }
    return g_savedLevel;
}

void SaveLevel(int level)
{
    if (level == SavedLevel())
        return;
    g_savedLevel = level;
    WritePrivateProfileStringW(L"Effects", L"MissionMapLevel", std::to_wstring(level).c_str(), ConfigPath().c_str());
}
uint64_t g_selectedSeen = 0; // the selected mission the view last went to
GuiRect g_area{};            // the map on the screen as drawn last (GUI units)
bool g_areaKnown = false;

// The - / + buttons: the game's own Button_c (as the mission window's), children of the map view, side by
// side in its bottom-right corner (view coordinates: kButtonW x kButtonH each, kButtonGap apart, kButtonInset
// from the edges). Clicks go to the game (the button shows pressed); Clarity zooms when one is let go over it.
constexpr float kButtonW = 24.0f, kButtonH = 20.0f, kButtonGap = 4.0f, kButtonInset = 6.0f;
void* g_minusButton = nullptr;
void* g_plusButton = nullptr;
GuiPoint g_buttonsPlacedFor{-1.0f, -1.0f}; // the map view's size the buttons were placed for

GuiRect ButtonRect(int i, float w, float h);

// The buttons at their place for the map view's size, and greyed out at the first / last level.
void PlaceButtons()
{
    if (!g_minusButton || !g_mapView)
        return;
    const gui::Point size = gui::ViewSize(g_mapView);
    if (size.x != g_buttonsPlacedFor.x || size.y != g_buttonsPlacedFor.y) {
        g_buttonsPlacedFor = GuiPoint{size.x, size.y};
        for (int i = 0; i < 2; ++i) {
            const GuiRect r = ButtonRect(i, size.x, size.y);
            const GuiRect frame{r.left, r.top, r.right - 1.0f, r.bottom - 1.0f}; // a Rect's right / bottom are inclusive
            SetFrame(i == 0 ? g_minusButton : g_plusButton, &frame, true);
        }
    }
    if (ViewEnable && ViewIsEnabled) {
        const planet::Map* pm = minimap::PlanetMap(g_mapIndex);
        const int levels = pm ? static_cast<int>(pm->levels.size()) : 0;
        const bool minusOn = g_view.level > 0, plusOn = g_view.level < levels - 1;
        if (ViewIsEnabled(g_minusButton) != minusOn)
            ViewEnable(g_minusButton, minusOn);
        if (ViewIsEnabled(g_plusButton) != plusOn)
            ViewEnable(g_plusButton, plusOn);
    }
}

// Button i (0 = -, 1 = +) in a map view w x h (view coordinates, right / bottom exclusive).
GuiRect ButtonRect(int i, float w, float h)
{
    const float right = w - kButtonInset - (i == 0 ? kButtonW + kButtonGap : 0.0f);
    const float bottom = h - kButtonInset;
    return GuiRect{right - kButtonW, bottom - kButtonH, right, bottom};
}

// Each button on the screen: left out of the map's depth (each its own: the map shows in the gap between).
void ButtonHoles(const GuiRect& a, minimap::AreaHole* out)
{
    const float w = a.right - a.left, h = a.bottom - a.top;
    for (int i = 0; i < 2; ++i) {
        const GuiRect r = ButtonRect(i, w, h);
        out[i] = minimap::AreaHole{a.left + r.left, a.top + r.top, a.left + r.right, a.top + r.bottom};
    }
}

// Which button the screen point (GUI units) is on: 0 = -, 1 = +, -1 = neither.
int ButtonAt(float gx, float gy)
{
    if (!g_areaKnown || !g_minusButton)
        return -1;
    const float w = g_area.right - g_area.left, h = g_area.bottom - g_area.top;
    for (int i = 0; i < 2; ++i) {
        const GuiRect r = ButtonRect(i, w, h);
        if (gx >= g_area.left + r.left && gx < g_area.left + r.right && gy >= g_area.top + r.top && gy < g_area.top + r.bottom)
            return i;
    }
    return -1;
}

// The map's area on the screen (GUI units, right / bottom exclusive).
bool Area(GuiRect* out)
{
    if (!g_mapView)
        return false;
    const gui::Point tl = gui::ViewToScreen(g_mapView, gui::Point{0.0f, 0.0f});
    const gui::Point size = gui::ViewSize(g_mapView);
    if (size.x < 8.0f || size.y < 8.0f)
        return false;
    *out = GuiRect{tl.x, tl.y, tl.x + size.x, tl.y + size.y};
    return true;
}

void __fastcall MapRender(void* self, void* /*edx*/, void* viewport, float /*alpha*/, unsigned /*flags*/)
{
    if (self != g_mapView || !Cfg().effects.missionMap || g_fittedFor.empty()) // (not yet: the last window's view would show)
        return;
    GuiRect a;
    if (!Area(&a))
        return;
    g_area = a;
    g_areaKnown = true;
    const planet::Map* pm = minimap::PlanetMap(g_mapIndex);
    if (!pm || g_view.level < 0 || g_view.level >= static_cast<int>(pm->levels.size()))
        return;
    const float w = a.right - a.left, h = a.bottom - a.top;
    const float s = g_view.Scale();
    const float originX = g_view.cx - w * 0.5f / s, originY = g_view.cy - h * 0.5f / s; // the level's pixel at the top-left
    std::vector<minimap::AreaMark> marks;
    marks.reserve(g_markers.size() + 1);
    float x, y;
    if (g_haveYou && mv::LevelPixel(*pm, g_view.level, g_you, &x, &y))
        marks.push_back(minimap::AreaMark{x, y, true, 1.0f});
    for (int pass = 0; pass < 2; ++pass) // the selected one last, on top
        for (const Marker& m : g_markers)
            if (m.selected == (pass == 1) && mv::LevelPixel(*pm, g_view.level, m.place, &x, &y))
                marks.push_back(MarkerMark(x, y, m));
    minimap::AreaHole holes[2];
    ButtonHoles(a, holes);
    minimap::DrawPlanetArea(viewport, g_mapIndex, g_view.level, originX, originY, a.left, a.top, a.right, a.bottom, marks.data(),
                            static_cast<int>(marks.size()), holes, g_minusButton ? 2 : 0, s);
}

// --- the mission list (in the game's icon grid's place) ------------------------------------------------
//
// A LayoutSpacer in the column where the grid was (the grid hidden): its texture painted by mm_list (a card a
// mission: the mission type's icon, the title, a line a reward - its icon and name - the cash and XP; the
// selected one edged in gold), only when what it shows changes. The icons are the game's own
// (ViewSurface_c::Load(icon, 0x80), as the buff frame's) attached to the spacer's own view over the card's
// clear boxes: the mission type's at its own size, the rewards' at half. (In child views of their own, the GUI
// refit the window to its views' preferred size and it collapsed.) A click on a card selects that mission.
constexpr float kListMinW = 260.0f;   // GUI units: the column grows to it (titles and names fit)
constexpr int kListRowsAtFirst = 5;   // the room it starts with: five cards of a reward each

void* g_listView = nullptr;
float g_listH = 0.0f;                 // the height (GUI units) the spacer was given
std::string g_listPainted;            // what the texture shows
std::string g_listIconsFor;           // what the icons were attached for
gui::Surface g_listSurface{"mission list", 512, 1024};
std::vector<void*> g_iconImages;      // on g_listView
std::vector<void*> g_listItems;       // per card, its MultiListViewItem_c
std::vector<game::Identity> g_listIds; // per card, its mission
std::vector<list::Row> g_listRows;    // per card, as painted (for clicks)
GuiRect g_listArea{};
bool g_listAreaKnown = false;

// The chosen reward's row (mishroll), right after the list: painted by mr_paint (the chosen item, its QL, the cost
// a roll), the item's icon attached over its clear box, and the game's own buttons "Choose..." (the Mission
// Reward window) and "Clear" as its children, acted on when let go over the one pressed (as the map's - / +).
void* g_rewardView = nullptr;
void* g_rewardButtons[2] = {};
gui::Surface g_rewardSurface{"reward row", 1024, 64};
std::string g_rewardPainted;
void* g_rewardIcon = nullptr;
int g_rewardIconId = 0;
float g_rewardPlacedW = -1.0f;
int g_rewardDown = -1; // the button pressed, until the release

void ForgetReward()
{
    g_rewardView = nullptr; // deleted with the window (its texture, icon and buttons with it)
    g_rewardButtons[0] = g_rewardButtons[1] = nullptr;
    gui::Forget(g_rewardSurface);
    g_rewardPainted.clear();
    g_rewardIcon = nullptr;
    g_rewardIconId = 0;
    g_rewardPlacedW = -1.0f;
    g_rewardDown = -1;
}

float GuiPerPixel()
{
    gui::Point screen{};
    HWND hwnd = game::GameWindow();
    return hwnd ? gui::GuiPerPx(hwnd, &screen) : 1.0f;
}

// The room for the cards (GUI units): at least five cards of a reward each.
float ListHeight(const std::vector<list::Row>& rows)
{
    const list::Metrics m = list::MetricsFor(1.0f);
    std::vector<list::Row> least(kListRowsAtFirst);
    for (list::Row& r : least)
        r.rewards.resize(1);
    return static_cast<float>(std::max(list::Height(m, rows), list::Height(m, least))) * GuiPerPixel();
}

void ForgetList()
{
    g_listView = nullptr;
    gui::Forget(g_listSurface); // the view owned it and the icons (deleted with the window)
    g_iconImages.clear();
    g_listItems.clear();
    g_listIds.clear();
    g_listRows.clear();
    g_listPainted.clear();
    g_listIconsFor.clear();
    g_listAreaKnown = false;
    ForgetReward();
}

// The reward row: painted when what it shows (or its size) changes; its buttons at its right end.
void UpdateReward(float k)
{
    if (!g_rewardView)
        return;
    const gui::Point size = gui::ViewSize(g_rewardView);
    const int w = static_cast<int>(std::lround(size.x / k)), h = static_cast<int>(std::lround(size.y / k));
    if (w < 80 || h < 10)
        return;
    if (size.x != g_rewardPlacedW && SetFrame) {
        g_rewardPlacedW = size.x;
        for (int i = 0; i < 2; ++i)
            if (g_rewardButtons[i]) {
                const RECT r = mishroll::paint::RowButtonRect(i, w, h);
                const GuiRect frame{r.left * k, r.top * k, r.right * k - 1.0f, r.bottom * k - 1.0f};
                SetFrame(g_rewardButtons[i], &frame, true);
            }
    }
    const std::string state = std::to_string(w) + "x" + std::to_string(h) + "|" + std::to_string(mishroll::Version());
    if (state == g_rewardPainted || !gui::AttachPainted(g_rewardSurface, g_rewardView, w, h, k))
        return;
    mishroll::paint::EnsureFonts();
    gfx::Canvas c;
    c.Reset(g_rewardSurface.w, g_rewardSurface.h);
    mishroll::paint::PaintRow(c, mishroll::Row());
    gui::Upload(g_rewardSurface, c);
    g_rewardPainted = state;
    const int icon = mishroll::RowIcon();
    if (icon != g_rewardIconId) {
        if (g_rewardIcon)
            gui::DestroyImage(g_rewardView, g_rewardIcon);
        g_rewardIcon = nullptr;
        g_rewardIconId = icon;
        if (icon > 0)
            if ((g_rewardIcon = gui::LoadImage(icon, true)) != nullptr) {
                const RECT r = mishroll::paint::RowIconRect(w, h);
                gui::AttachImage(g_rewardView, g_rewardIcon, gui::Rect{r.left * k, r.top * k, r.right * k - 1.0f, r.bottom * k - 1.0f});
            }
    }
}

// The reward row's button under the screen point (GUI units): 0 = "Choose...", 1 = "Clear", -1 = neither.
int RewardButtonAt(float gx, float gy)
{
    for (int i = 0; i < 2; ++i) {
        if (!g_rewardButtons[i])
            continue;
        const gui::Point tl = gui::ViewToScreen(g_rewardButtons[i], gui::Point{0.0f, 0.0f});
        const gui::Point size = gui::ViewSize(g_rewardButtons[i]);
        if (gx >= tl.x && gy >= tl.y && gx < tl.x + size.x && gy < tl.y + size.y)
            return i;
    }
    return -1;
}

void UpdateList(const std::vector<Entry>& entries, float k)
{
    if (!g_listView)
        return;
    const list::Metrics m = list::MetricsFor(1.0f);

    // The cards.
    std::vector<list::Row> cards;
    std::vector<const Details*> details;
    std::string icons; // the icons' ids, in order
    g_listItems.clear();
    g_listIds.clear();
    for (const Entry& e : entries) {
        const Details& d = DetailsOf(e.id);
        list::Row r;
        r.title = d.title;
        icons += std::to_string(d.icon) + ":";
        for (const Reward& rw : d.rewards) {
            r.rewards.push_back(rw.name);
            icons += std::to_string(rw.icon) + ",";
        }
        icons += "|";
        r.cash = d.cash;
        r.xp = d.xp;
        r.selected = e.selected;
        cards.push_back(r);
        details.push_back(&d);
        g_listItems.push_back(e.item);
        g_listIds.push_back(e.id);
    }

    // The room for them (more rewards, or more missions, grow it).
    const float h = ListHeight(cards);
    if (std::fabs(h - g_listH) > 0.5f) {
        g_listH = h;
        const GuiPoint min{kListMinW, h}, max{kNoLimit, h};
        SpacerMinSize(g_listView, &min);
        SpacerMaxSize(g_listView, &max);
    }
    const gui::Point size = gui::ViewSize(g_listView);
    const gui::Point tl = gui::ViewToScreen(g_listView, gui::Point{0.0f, 0.0f});
    g_listArea = GuiRect{tl.x, tl.y, tl.x + size.x, tl.y + size.y};
    g_listAreaKnown = size.x > 8.0f && size.y > 8.0f;
    g_listRows = cards;
    if (!g_listAreaKnown)
        return;
    const int w = static_cast<int>(std::lround(size.x / k)), hp = static_cast<int>(std::lround(size.y / k));

    std::string state = std::to_string(w) + "x" + std::to_string(hp) + "|";
    for (size_t i = 0; i < entries.size(); ++i)
        state += std::to_string(Key(entries[i].id)) + (entries[i].selected ? "s," : ",");
    if (state != g_listPainted && gui::AttachPainted(g_listSurface, g_listView, w, hp, k)) {
        list::EnsureFonts(1.0f);
        gfx::Canvas c;
        c.Reset(g_listSurface.w, g_listSurface.h);
        list::Paint(c, m, cards);
        gui::Upload(g_listSurface, c);
        g_listPainted = state;
    }

    // The icons, attached again when the missions change: the mission type's on the left at its own size, each
    // reward's in its line at half size.
    if (icons != g_listIconsFor) {
        g_listIconsFor = icons;
        for (void* img : g_iconImages)
            gui::DestroyImage(g_listView, img);
        g_iconImages.clear();
        auto attach = [&](int id, const RECT& r) {
            if (id <= 0)
                return;
            if (void* img = gui::LoadImage(id, true)) {
                gui::AttachImage(g_listView, img, gui::Rect{r.left * k, r.top * k, r.right * k - 1.0f, r.bottom * k - 1.0f});
                g_iconImages.push_back(img);
            }
        };
        for (int i = 0; i < static_cast<int>(details.size()); ++i) {
            const Details& d = *details[static_cast<size_t>(i)];
            attach(d.icon, list::IconRect(m, cards, i));
            for (int j = 0; j < static_cast<int>(d.rewards.size()); ++j)
                attach(d.rewards[static_cast<size_t>(j)].icon, list::RewardIconRect(m, cards, i, j));
        }
    }
}

// The card under the screen point (GUI units): its index, or -1.
int CardAt(float gx, float gy)
{
    if (!g_listAreaKnown || gx < g_listArea.left || gx >= g_listArea.right || gy < g_listArea.top || gy >= g_listArea.bottom)
        return -1;
    const float k = GuiPerPixel();
    const int i = list::CardAt(list::MetricsFor(1.0f), g_listRows, static_cast<int>((gx - g_listArea.left) / k),
                               static_cast<int>((gy - g_listArea.top) / k), static_cast<int>((g_listArea.right - g_listArea.left) / k));
    return i < static_cast<int>(g_listItems.size()) ? i : -1;
}

// Lays the mission view out again with the map on its right (see the top of the file).
void AddMap(void* selectionView)
{
    std::vector<void*> children;
    for (void* c = BottomChild(selectionView); c && children.size() < 64; c = HigherSibling(c))
        children.push_back(c);
    void* node = DetachLayoutNode(selectionView);
    void* column = CrtNew(kAlloc);
    void* hnode = CrtNew(kNodeAlloc);
    void* spacer = CrtNew(kAlloc);
    if (!node || !column || !hnode || !spacer || children.empty()) {
        if (node)
            SetLayoutNode(selectionView, node);
        Log("[missionmap] the mission window couldn't be laid out again (%zu views, layout %p) - no map", children.size(), node);
        return;
    }
    memset(column, 0, kAlloc);
    memset(hnode, 0, kNodeAlloc);
    memset(spacer, 0, kAlloc);
    alignas(8) uint8_t empty[0x40] = {};
    StringCtor(empty, "");
    const GuiRect zero{0.0f, 0.0f, 0.0f, 0.0f};
    ViewCtor(column, &zero, empty, 5, 0); // as the view's own containers
    StringDtor(empty);
    SetLayoutNode(column, node);
    auto addChild = [](void* parent, void* child) {
        void** vt = *static_cast<void***>(parent);
        reinterpret_cast<AddChildFn>(vt[kAddChildSlot])(parent, child, false);
    };
    // The mission list in the game's icon grid's place: the grid hidden (giving up its room, View flag 0x100),
    // a spacer right after it (the column lays its children out in order), painted by Update.
    void* grid = At<void*>(selectionView, kViewList);
    const bool gridHere = std::find(children.begin(), children.end(), grid) != children.end();
    if (!gridHere)
        Log("[missionmap] the mission grid isn't one of the window's views - no list");
    void* list = gridHere && SpacerMinSize && SpacerMaxSize ? CrtNew(kAlloc) : nullptr;
    if (list) {
        memset(list, 0, kAlloc);
        GameString listName{};
        strcpy_s(listName.buf, "clarity_list");
        listName.size = static_cast<uint32_t>(strlen(listName.buf));
        listName.cap = 15;
        const float h = ListHeight({});
        const GuiPoint min{kListMinW, h}, max{kNoLimit, h};
        SpacerCtor(list, &listName, 0.0f, &min, &max);
    }
    // The chosen reward's row right after the list, with the game's buttons on it.
    void* reward = list && mishroll::Available() && ButtonCtor && SetFrame ? CrtNew(kAlloc) : nullptr;
    void* rewardButtons[2] = {};
    if (reward) {
        memset(reward, 0, kAlloc);
        GameString rewardName{};
        strcpy_s(rewardName.buf, "clarity_reward");
        rewardName.size = static_cast<uint32_t>(strlen(rewardName.buf));
        rewardName.cap = 15;
        const float h = mishroll::paint::kRowH * GuiPerPixel();
        const GuiPoint min{kListMinW, h}, max{kNoLimit, h};
        SpacerCtor(reward, &rewardName, 0.0f, &min, &max);
        const char* labels[2] = {"Choose...", "Clear"};
        for (int i = 0; i < 2; ++i) {
            void* b = CrtNew(kButtonAlloc);
            if (!b)
                continue;
            memset(b, 0, kButtonAlloc);
            alignas(8) uint8_t text[0x40] = {};
            StringCtor(text, labels[i]);
            const GuiRect frame{0.0f, 0.0f, mishroll::paint::kRowButtonW - 1.0f, mishroll::paint::kRowButtonH - 1.0f};
            ButtonCtor(b, &frame, "", text, -1, 0, 0, 0, 0);
            StringDtor(text);
            addChild(reward, b);
            rewardButtons[i] = b;
        }
    }
    for (void* c : children) {
        RemoveChild(selectionView, c);
        addChild(column, c);
        if (c == grid && list) {
            addChild(column, list);
            if (reward)
                addChild(column, reward);
            gui::ViewSetFlags(grid, gui::ViewFlags(grid) | gui::kViewCollapse);
            gui::ViewShow(grid, false);
        }
    }
    ForgetList();
    g_rewardView = reward;
    g_rewardButtons[0] = rewardButtons[0];
    g_rewardButtons[1] = rewardButtons[1];
    g_listView = list;
    g_listH = list ? ListHeight({}) : 0.0f;
    HLayoutNodeCtor(hnode);
    SetLayoutNode(selectionView, hnode);

    // The map: a spacer of the map's width that takes the window's height, drawn by MapRender.
    GameString name{};
    strcpy_s(name.buf, "clarity_map");
    name.size = static_cast<uint32_t>(strlen(name.buf));
    name.cap = 15;
    const GuiPoint min{kMapW, kMapMinH}, max{kMapW, kNoLimit};
    SpacerCtor(spacer, &name, 0.0f, &min, &max);
    void** vt = *static_cast<void***>(spacer);
    int slot = -1;
    g_mapVtable[0] = vt[-1]; // its RTTI, for IsClass
    for (int i = 0; i < kVtableSlots; ++i) {
        g_mapVtable[i + 1] = vt[i];
        if (vt[i] == ViewRender && slot < 0)
            slot = i;
    }
    if (slot >= 0) {
        g_mapVtable[slot + 1] = reinterpret_cast<void*>(&MapRender);
        *static_cast<void***>(spacer) = &g_mapVtable[1];
    } else {
        Log("[missionmap] View::Render not in the spacer's vtable - the map won't draw");
    }
    addChild(selectionView, column);
    addChild(selectionView, spacer);

    // - and +: the game's own buttons on the map (placed by Update as the map's size changes).
    g_minusButton = g_plusButton = nullptr;
    if (ButtonCtor && SetFrame) {
        auto button = [&](const char* label) -> void* {
            void* b = CrtNew(kButtonAlloc);
            if (!b)
                return nullptr;
            memset(b, 0, kButtonAlloc);
            alignas(8) uint8_t text[0x40] = {};
            StringCtor(text, label);
            const GuiRect frame{0.0f, 0.0f, kButtonW - 1.0f, kButtonH - 1.0f};
            ButtonCtor(b, &frame, "", text, -1, 0, 0, 0, 0);
            StringDtor(text);
            addChild(spacer, b);
            return b;
        };
        g_minusButton = button("-");
        g_plusButton = g_minusButton ? button("+") : nullptr;
        if (!g_plusButton)
            g_minusButton = nullptr;
    }
    g_buttonsPlacedFor = GuiPoint{-1.0f, -1.0f};
    g_selectionView = selectionView;
    g_mapView = spacer;
    g_column = column;
    g_mapShown = true;
    g_fittedFor.clear();
    g_areaKnown = false;
    Log("[missionmap] mission window laid out with the map (%zu views moved, Render slot %d)", children.size(), slot);
}

// The window the mission view is in: the window whose root view is the view's top ancestor.
void* WindowOf(void* wc, void* v)
{
    void* top = v;
    for (int i = 0; i < 64; ++i) {
        void* p = ParentOf(top);
        if (!p)
            break;
        top = p;
    }
    void* found = nullptr;
    gui::ForEachWindow(wc, [&](void* w) {
        if (!found && gui::WindowRoot(w) == top)
            found = w;
    });
    // (the window's root view sits under the window controller's root: one more step up)
    if (!found)
        gui::ForEachWindow(wc, [&](void* w) {
            void* root = gui::WindowRoot(w);
            if (!found && root) {
                for (void* p = v; p; p = ParentOf(p))
                    if (p == root) {
                        found = w;
                        break;
                    }
            }
        });
    return found;
}

void* g_window = nullptr;  // the mission window, while it's open
void* g_widened = nullptr; // the window last made big enough for the column and the map
DWORD g_widenedAt = 0;     // when it was last checked
float g_limitW = 0.0f, g_limitH = 0.0f;       // the size limit last set on it (its least)
float g_sizeSeenW = 0.0f, g_sizeSeenH = 0.0f; // its size as last seen
DWORD g_sizeChangedAt = 0;                    // when it last changed
bool g_sizeToSave = false;                    // changed since it was last kept

// The mission window is still the one with our map in it.
bool Valid()
{
    if (!g_selectionView)
        return false;
    if (CurrentView() != g_selectionView) {
        if (g_sizeToSave && g_sizeSeenW > 0.0f) { // closed within a second of a resize: kept now
            g_sizeToSave = false;
            WritePrivateProfileStringW(L"Effects", L"MissionWindowW", std::to_wstring(static_cast<int>(g_sizeSeenW)).c_str(), ConfigPath().c_str());
            WritePrivateProfileStringW(L"Effects", L"MissionWindowH", std::to_wstring(static_cast<int>(g_sizeSeenH)).c_str(), ConfigPath().c_str());
        }
        if (g_rewardView)
            mishroll::ClosePicker(); // the Mission Reward window goes with it
        g_selectionView = g_mapView = g_column = nullptr;
        g_minusButton = g_plusButton = nullptr;
        g_window = nullptr;
        g_widened = nullptr;
        g_limitW = g_limitH = 0.0f;
        g_areaKnown = false;
        ForgetList();
        return false;
    }
    return true;
}

// The map's choice: the selected mission's map, else the first one's on a map, else yours.
int ChooseMap(int youMap)
{
    for (const Marker& m : g_markers)
        if (m.selected) {
            const int map = minimap::PlanetMapOf(m.place.zone);
            if (map >= 0)
                return map;
        }
    for (const Marker& m : g_markers) {
        const int map = minimap::PlanetMapOf(m.place.zone);
        if (map >= 0)
            return map;
    }
    return youMap >= 0 ? youMap : 0;
}

// The mission window's size (see below); right after it's opened (from the open hook, before it's first drawn:
// on the next tick it showed its saved frame for a moment), then once a second.
void SizeWindow()
{
    // The window's size. Its least: as wide as the column wants and the map, as high as the column wants (the
    // list makes it taller) - set as its size limit, so it can't be dragged smaller. The player's own size
    // ([Effects] MissionWindowW / H, kept when it has stayed the same for a second) when it's opened: the game
    // opens it at the frame it saved with the character (DockArea*.xml), which it doesn't update until it saves
    // the prefs. Checked once a second (more rewards grow the list, so the least).
    if (g_window && (g_window != g_widened || GetTickCount() - g_widenedAt >= 1000) && PreferredSize && WindowResizeTo) {
        const bool opened = g_window != g_widened;
        g_widened = g_window;
        g_widenedAt = GetTickCount();
        GuiPoint want{};
        PreferredSize(g_column, &want, false);
        const gui::Rect f = gui::WindowFrame(g_window);
        const gui::Point inner = gui::ViewSize(g_selectionView);
        const float frameW = f.right - f.left + 1.0f, frameH = f.bottom - f.top + 1.0f;
        const float needW = std::ceil((frameW - inner.x) + want.x + kMapW + 1.0f);
        const float needH = std::ceil((frameH - inner.y) + std::max(want.y, kMapMinH) + 1.0f);
        if (want.x > 0.0f) {
            if (WindowSizeLimits && (needW != g_limitW || needH != g_limitH)) {
                g_limitW = needW;
                g_limitH = needH;
                const GuiPoint min{needW, needH}, max{kNoLimit, kNoLimit};
                WindowSizeLimits(g_window, &min, &max);
            }
            float w = frameW, h = frameH;
            if (opened) { // the player's size, if it's known
                const float savedW = static_cast<float>(ConfigReadInt(L"Effects", L"MissionWindowW", 0));
                const float savedH = static_cast<float>(ConfigReadInt(L"Effects", L"MissionWindowH", 0));
                if (savedW > 0.0f && savedH > 0.0f) {
                    w = savedW;
                    h = savedH;
                }
            }
            w = std::max(w, needW);
            h = std::max(h, needH);
            if (std::fabs(w - frameW) > 0.5f || std::fabs(h - frameH) > 0.5f) {
                WindowResizeTo(g_window, w, h);
                if (Debug())
                    Log("[missionmap] mission window %.0f x %.0f (least %.0f x %.0f): made %.0f x %.0f", frameW, frameH, needW, needH, w, h);
            }
            g_sizeSeenW = w;
            g_sizeSeenH = h;
        }
    } else if (g_window) {
        // The player's size: kept once it has stayed the same for a second.
        const gui::Rect f = gui::WindowFrame(g_window);
        const float w = std::round(f.right - f.left + 1.0f), h = std::round(f.bottom - f.top + 1.0f);
        if (w != g_sizeSeenW || h != g_sizeSeenH) {
            g_sizeSeenW = w;
            g_sizeSeenH = h;
            g_sizeChangedAt = GetTickCount();
            g_sizeToSave = true;
        } else if (g_sizeToSave && GetTickCount() - g_sizeChangedAt >= 1000) {
            g_sizeToSave = false;
            WritePrivateProfileStringW(L"Effects", L"MissionWindowW", std::to_wstring(static_cast<int>(w)).c_str(), ConfigPath().c_str());
            WritePrivateProfileStringW(L"Effects", L"MissionWindowH", std::to_wstring(static_cast<int>(h)).c_str(), ConfigPath().c_str());
            if (Debug())
                Log("[missionmap] mission window size kept: %.0f x %.0f", w, h);
        }
    }
}

void Update(HWND hwnd);

void __fastcall OpenHook(void* self, void* /*edx*/, const game::Identity* id, int originator)
{
    OpenOriginal(self, id, originator);
    if (!Cfg().effects.missionMap)
        return;
    void* v = CurrentView();
    if (v && v != g_selectionView) {
        AddMap(v);
        if (g_rewardView)
            mishroll::MissionWindowOpened(); // what's chosen, if not known lately
        // Its size now, before it's drawn (else it shows its saved frame until the next tick).
        if (void* wc = gui::WindowController(); wc && g_selectionView == v) {
            g_window = WindowOf(wc, v);
            if (g_window) {
                g_widened = nullptr;
                SizeWindow();
                if (HWND hwnd = game::GameWindow())
                    Update(hwnd); // the missions, the list and the map's view now, not on the next tick
            }
            if (Debug())
                Log("[missionmap] opened: its window %s", g_window ? "there - sized before it's drawn" : "not made yet - sized on the next tick");
        }
    }
}

void Update(HWND hwnd)
{
    void* wc = gui::WindowController();
    if (!wc || !Valid())
        return;
    const bool on = Cfg().effects.missionMap;
    if (on != g_mapShown) { // turned off in the options: the map gives up its room (View flag 0x100)
        g_mapShown = on;
        gui::ViewSetFlags(g_mapView, gui::ViewFlags(g_mapView) | gui::kViewCollapse);
        gui::ViewShow(g_mapView, on);
    }
    if (!on)
        return;
    if (!g_window || !gui::InWindowList(wc, g_window))
        g_window = WindowOf(wc, g_selectionView);

    SizeWindow();

    // The missions and you.
    const std::vector<Entry> entries = ReadEntries(g_selectionView);
    UpdateList(entries, GuiPerPixel());
    UpdateReward(GuiPerPixel());
    g_markers.clear();
    std::string ids;
    uint64_t selected = 0;
    mv::Place selectedPlace;
    for (size_t i = 0; i < entries.size(); ++i) {
        const Entry& e = entries[i];
        ids += std::to_string(e.id.type) + ":" + std::to_string(e.id.instance) + ",";
        Marker m;
        m.number = static_cast<int>(i) + 1;
        m.selected = e.selected;
        if (!PlaceOf(e.id, &m.place))
            continue;
        if (e.selected) {
            selected = Key(e.id);
            selectedPlace = m.place;
        }
        g_markers.push_back(m);
    }
    int youMap = -1;
    uint32_t youZone = 0;
    float yx = 0.0f, yz = 0.0f;
    g_haveYou = minimap::PlanetSpot(&youMap, &youZone, &yx, &yz);
    g_you = mv::Place{youZone, yx, yz};
    const int map = ChooseMap(g_haveYou ? youMap : -1);
    g_mapIndex = map;
    const planet::Map* pm = minimap::PlanetMap(map);
    GuiRect a;
    if (!pm || !Area(&a))
        return;
    const float w = a.right - a.left, h = a.bottom - a.top;

    // When the missions (or the map, or its size) change: the layer the player last picked with - / + ([Effects]
    // MissionMapLevel; the most detailed one until then), zoomed (the wheel's steps, 1:1 down to 50%) so every
    // marker fits, centred on them - or, where they don't fit there, the next less detailed layer where they
    // do, for this view only. With no missions: 1:1, centred on you. Then on the selected mission, below, if
    // there is one.
    ids += "/" + std::to_string(map) + "/" + std::to_string(static_cast<int>(w)) + "x" + std::to_string(static_cast<int>(h));
    if (ids != g_fittedFor) {
        g_fittedFor = ids;
        const int levels = static_cast<int>(pm->levels.size());
        const int layer = SavedLevel() >= 0 ? std::min(SavedLevel(), levels - 1) : levels - 1;
        std::vector<mv::Place> places;
        for (const Marker& m : g_markers)
            places.push_back(m.place);
        // Every marker at a readable zoom (50% or more): the saved layer if they fit there, else the next less
        // detailed one where they do, for this view only (the saved layer stays); the overview whatever it takes.
        bool placed = false;
        for (int level = layer; level >= 0; --level) {
            bool fits = false;
            if (!mv::FitOnLevel(*pm, places, level, w, h, &g_view, &fits))
                break; // none of the missions is on the map
            placed = true;
            if (fits)
                break;
        }
        if (!placed) { // no missions on the map: 1:1 on the layer, on you (else the middle)
            g_view = mv::View{};
            g_view.level = layer;
            float x = 0.0f, y = 0.0f;
            const planet::Level& l = pm->levels[static_cast<size_t>(layer)];
            if (g_haveYou && mv::LevelPixel(*pm, layer, g_you, &x, &y)) {
                g_view.cx = x;
                g_view.cy = y;
            } else {
                g_view.cx = (l.left + l.right) * 0.5f;
                g_view.cy = (l.top + l.bottom) * 0.5f;
            }
            mv::Clamp(*pm, &g_view, w, h);
        }
        g_selectedSeen = 0; // centred on the selected one below, if there is one
        if (Debug())
            Log("[missionmap] %zu missions (%zu placed), map %d, %.0f x %.0f: layer %d of %d (saved %d), zoom %.2f, at (%.0f, %.0f)",
                entries.size(), g_markers.size(), map, w, h, g_view.level, levels, layer, g_view.Scale(), g_view.cx, g_view.cy);
    }
    // A mission selected (in the list or on the map): back on the saved layer (the fit may have shown a less
    // detailed one), 1:1, centred on it.
    if (selected != g_selectedSeen) {
        g_selectedSeen = selected;
        const int levels = static_cast<int>(pm->levels.size());
        const int layer = SavedLevel() >= 0 ? std::min(SavedLevel(), levels - 1) : levels - 1;
        float x, y;
        if (selected && mv::LevelPixel(*pm, layer, selectedPlace, &x, &y)) {
            g_view.level = layer;
            g_view.scale = mv::kUnscaled;
            g_view.cx = x;
            g_view.cy = y;
            mv::Clamp(*pm, &g_view, w, h);
            if (Debug())
                Log("[missionmap] selected mission in playfield %u: centred at (%.0f, %.0f), level %d", selectedPlace.zone, g_view.cx, g_view.cy,
                    g_view.level);
        }
    }
    PlaceButtons();
    (void)hwnd;
}

// --- the game window: timer and mouse -----------------------------------------------------------

constexpr UINT_PTR kTimerId = 0xC1AE;
constexpr UINT kTickMs = 100;
bool g_timerSet = false;
bool g_panning = false;
bool g_panMoved = false;
POINT g_panMouse{};
mv::View g_panFrom;
bool g_swallowUp = false;
int g_buttonDown = -1; // the - (0) / + (1) button pressed, until the release

// The mouse (client pixels) on the map, nothing over it there: its point in GUI units.
bool OverMap(HWND hwnd, int mx, int my, float* gx, float* gy)
{
    void* wc = gui::WindowController();
    if (!wc || !g_window || !g_areaKnown || !Valid() || !Cfg().effects.missionMap || gui::MouseWindow(wc) != g_window)
        return false;
    gui::Point screen{};
    const float k = gui::GuiPerPx(hwnd, &screen);
    *gx = mx * k;
    *gy = my * k;
    return *gx >= g_area.left && *gy >= g_area.top && *gx < g_area.right && *gy < g_area.bottom;
}

// Selects the mission whose marker is under (gx, gy) in the game's list, as a click on it there.
bool ClickMarker(float gx, float gy)
{
    const planet::Map* pm = minimap::PlanetMap(g_mapIndex);
    if (!pm)
        return false;
    const float w = g_area.right - g_area.left, h = g_area.bottom - g_area.top;
    const float s = g_view.Scale();
    const float ox = g_view.cx - w * 0.5f / s, oy = g_view.cy - h * 0.5f / s;
    const std::vector<Entry> entries = ReadEntries(g_selectionView);
    // The selected one is on top: tried first; then the rest, the last drawn first.
    for (int pass = 0; pass < 2; ++pass)
        for (int i = static_cast<int>(entries.size()) - 1; i >= 0; --i) {
            const Entry& e = entries[static_cast<size_t>(i)];
            if (e.selected != (pass == 0))
                continue;
            mv::Place p;
            float x, y;
            if (!PlaceOf(e.id, &p) || !mv::LevelPixel(*pm, g_view.level, p, &x, &y))
                continue;
            const float cx = std::round(g_area.left + (x - ox) * s), cy = std::round(g_area.top + (y - oy) * s); // the circle's centre
            const float hit = marker::HitRadius(e.selected);
            if ((gx - cx) * (gx - cx) + (gy - cy) * (gy - cy) <= hit * hit) {
                if (!e.selected)
                    SelectItem(e.item, true, true);
                if (Debug())
                    Log("[missionmap] marker clicked: mission %u:%u", e.id.type, e.id.instance);
                return true;
            }
        }
    return false;
}

// - / +: the next level less / more detailed, 1:1, the map's middle staying where it is.
void StepLevel(int step)
{
    const planet::Map* pm = minimap::PlanetMap(g_mapIndex);
    if (!pm)
        return;
    const int to = std::clamp(g_view.level + step, 0, static_cast<int>(pm->levels.size()) - 1);
    if (to == g_view.level)
        return;
    g_view = mv::ToLevel(*pm, g_view, to);
    mv::Clamp(*pm, &g_view, g_area.right - g_area.left, g_area.bottom - g_area.top);
}

// The wheel: the level shown, scaled a step up / down (kScales), the spot under the mouse staying under it.
void ZoomScale(int step, float gx, float gy)
{
    const planet::Map* pm = minimap::PlanetMap(g_mapIndex);
    if (!pm)
        return;
    const int to = std::clamp(g_view.scale + step, 0, mv::kScaleCount - 1);
    if (to == g_view.scale)
        return;
    const float w = g_area.right - g_area.left, h = g_area.bottom - g_area.top;
    const float dx = gx - (g_area.left + w * 0.5f), dy = gy - (g_area.top + h * 0.5f); // GUI units from the middle
    const float under_x = g_view.cx + dx / g_view.Scale(), under_y = g_view.cy + dy / g_view.Scale();
    g_view.scale = to;
    g_view.cx = under_x - dx / g_view.Scale();
    g_view.cy = under_y - dy / g_view.Scale();
    mv::Clamp(*pm, &g_view, w, h);
}

void EndPan()
{
    if (!g_panning)
        return;
    g_panning = false;
    if (GetCapture())
        ReleaseCapture();
}

bool OnMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, LRESULT* result)
{
    if (!g_timerSet)
        g_timerSet = SetTimer(hwnd, kTimerId, kTickMs, nullptr) != 0;
    switch (msg) {
    case WM_TIMER:
        if (wp != kTimerId)
            return false;
        Update(hwnd);
        *result = 0;
        return true;
    case WM_MOUSEWHEEL: {
        POINT p{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))}; // screen
        ScreenToClient(hwnd, &p);
        float gx, gy;
        if (!OverMap(hwnd, p.x, p.y, &gx, &gy))
            return false;
        const int delta = GET_WHEEL_DELTA_WPARAM(wp);
        if (delta != 0)
            ZoomScale(delta > 0 ? 1 : -1, gx, gy);
        *result = 0;
        return true;
    }
    case WM_LBUTTONDOWN: {
        // A card of the mission list: that mission selected, as a click on its icon in the game's grid.
        if (void* wc = gui::WindowController(); !g_panning && wc && g_window && Valid() && gui::MouseWindow(wc) == g_window) {
            const float k = GuiPerPixel();
            // The reward row's buttons: the press is the button's (it shows it); acted on at the release.
            if (const int b = RewardButtonAt(static_cast<short>(LOWORD(lp)) * k, static_cast<short>(HIWORD(lp)) * k); b >= 0) {
                g_rewardDown = b;
                return false;
            }
            const int card = CardAt(static_cast<short>(LOWORD(lp)) * k, static_cast<short>(HIWORD(lp)) * k);
            if (card >= 0 && (wp & MK_SHIFT) && card < static_cast<int>(g_listIds.size())) {
                // Shift: on a reward line, that item's info at the reward's QL (an item link, as the mission info
                // window's rewards and chat links: "itemref://low/high/QL", InfoViewModule_c::ShowURL; GUI
                // 0x10085CB5); elsewhere on the card, the mission's info, as a shift-click on it in the game's
                // grid (GUI 0x100CF975).
                const game::Identity id = g_listIds[static_cast<size_t>(card)];
                char url[64];
                sprintf_s(url, "itemid://%u/%u", id.type, id.instance);
                const int reward = list::RewardAt(list::MetricsFor(1.0f), g_listRows, card,
                                                  static_cast<int>((static_cast<short>(LOWORD(lp)) * k - g_listArea.left) / k),
                                                  static_cast<int>((static_cast<short>(HIWORD(lp)) * k - g_listArea.top) / k));
                const Details& d = DetailsOf(id);
                if (reward >= 0 && reward < static_cast<int>(d.rewards.size())) {
                    const Reward& r = d.rewards[static_cast<size_t>(reward)];
                    sprintf_s(url, "itemref://%u/%u/%d", r.low, r.high, r.ql);
                }
                const bool shown = gui::ShowInfoUrl(url);
                if (Debug())
                    Log("[missionmap] shift-click: %s%s", url, shown ? "" : " - failed");
                g_swallowUp = true;
                *result = 0;
                return true;
            }
            if (card >= 0) {
                SelectItem(g_listItems[static_cast<size_t>(card)], true, true);
                Update(hwnd); // the gold edge and the map at once
                g_swallowUp = true;
                *result = 0;
                return true;
            }
        }
        float gx, gy;
        if (g_panning || !OverMap(hwnd, static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)), &gx, &gy))
            return false;
        // - / +: the game's buttons take the press themselves (they show it); the zoom comes on the release.
        if (const int button = ButtonAt(gx, gy); button >= 0) {
            g_buttonDown = button;
            return false;
        }
        if (!ClickMarker(gx, gy)) {
            g_panning = true;
            g_panMoved = false;
            g_panMouse = {static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
            g_panFrom = g_view;
            SetCapture(hwnd);
        }
        g_swallowUp = true;
        *result = 0;
        return true;
    }
    case WM_MOUSEMOVE: {
        if (!g_panning)
            return false;
        const planet::Map* pm = minimap::PlanetMap(g_mapIndex);
        const int dx = static_cast<short>(LOWORD(lp)) - g_panMouse.x, dy = static_cast<short>(HIWORD(lp)) - g_panMouse.y;
        if (std::abs(dx) + std::abs(dy) > 2)
            g_panMoved = true;
        if (pm && g_panMoved && g_areaKnown) {
            gui::Point screen{};
            const float k = gui::GuiPerPx(hwnd, &screen);
            g_view = g_panFrom;
            g_view.cx -= dx * k / g_view.Scale();
            g_view.cy -= dy * k / g_view.Scale();
            mv::Clamp(*pm, &g_view, g_area.right - g_area.left, g_area.bottom - g_area.top);
        }
        *result = 0;
        return true;
    }
    case WM_LBUTTONUP:
        EndPan();
        if (g_rewardDown >= 0) { // let go over the reward row's button it was pressed on
            const int pressed = g_rewardDown;
            g_rewardDown = -1;
            const float k = GuiPerPixel();
            void* wc = gui::WindowController();
            if (wc && g_window && Valid() && gui::MouseWindow(wc) == g_window &&
                RewardButtonAt(static_cast<short>(LOWORD(lp)) * k, static_cast<short>(HIWORD(lp)) * k) == pressed) {
                if (pressed == 0)
                    mishroll::OpenPicker();
                else
                    mishroll::ClearReward();
                UpdateReward(k);
            }
            return false; // the button sees its release
        }
        if (g_buttonDown >= 0) { // let go over the button it was pressed on: a level more / less detailed
            const int pressed = g_buttonDown;
            g_buttonDown = -1;
            float gx, gy;
            if (OverMap(hwnd, static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)), &gx, &gy) && ButtonAt(gx, gy) == pressed) {
                StepLevel(pressed == 0 ? -1 : 1);
                SaveLevel(g_view.level); // the layer picked: used from now on (saved; the zoom isn't)
                PlaceButtons(); // greyed out at once at the first / last level
            }
            return false; // the button sees its release
        }
        if (!g_swallowUp)
            return false;
        g_swallowUp = false;
        *result = 0;
        return true;
    case WM_CAPTURECHANGED:
    case WM_KILLFOCUS:
        EndPan();
        return false;
    default:
        return false;
    }
}

} // namespace

bool Install()
{
    const char* gui = "GUI.dll";
    const char* ifc = "Interfaces.dll";
    bool ok = gui::Init("missionmap");
    ok &= Resolve(CrtNew, "msvcr100.dll", "??2@YAPAXI@Z");
    ok &= Resolve(StringCtor, "Utils.dll", "??0String@@QAE@PBD@Z");
    ok &= Resolve(StringDtor, "Utils.dll", "??1String@@QAE@XZ");
    ok &= Resolve(N3Instance, ifc, "?GetInstance@N3InterfaceModule_t@@SAPAV1@XZ");
    ok &= Resolve(QuestWorldPos, ifc, "?N3Msg_GetQuestWorldPos@N3InterfaceModule_t@@QBE_NABVIdentity_t@@AAV2@AAVVector3_t@@2@Z");
    ok &= Resolve(InventoryModule, gui, "?GetInstanceIfAny@InventoryGUIModule_c@@SAPAV1@XZ");
    ok &= Resolve(BottomChild, gui, "?GetBottomChild@View@@QBEPAV1@XZ");
    ok &= Resolve(HigherSibling, gui, "?GetHigherSibling@View@@QBEPAV1@XZ");
    ok &= Resolve(ParentOf, gui, "?GetParent@View@@QBEPAV1@XZ");
    ok &= Resolve(SelectItem, gui, "?Select@MultiListViewItem_c@@QAEX_N0@Z");
    ok &= Resolve(RemoveChild, gui, "?RemoveChild@View@@QAEXPAV1@@Z");
    ok &= Resolve(DetachLayoutNode, gui, "?DetachLayoutNode@View@@QAEPAVLayoutNode@@XZ");
    ok &= Resolve(SetLayoutNode, gui, "?SetLayoutNode@View@@QAEXPAVLayoutNode@@@Z");
    ok &= Resolve(HLayoutNodeCtor, gui, "??0HLayoutNode@@QAE@XZ");
    ok &= Resolve(ViewCtor, gui, "??0View@@QAE@ABVRect@@ABVString@@II@Z");
    ok &= Resolve(SpacerCtor, gui,
                  "??0LayoutSpacer@@QAE@ABV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@MABVPoint@@1@Z");
    ok &= Resolve(ViewRender, gui, "?Render@View@@UAEXPAVRViewPort_t@@MI@Z");
    void* open = nullptr;
    ok &= Resolve(open, gui, "?SlotOpenMissionSelection@InventoryGUIModule_c@@AAEXABVIdentity_t@@W4QuestOriginator_e@GameData@@@Z");
    // Optional: the missions' details (the list, in the works; Debug=1 dumps them).
    Resolve(QuestActions, ifc,
            "?N3Msg_GetQuestActionList@N3InterfaceModule_t@@QAEPAV?$list@PAVQuestAction_t@@V?$allocator@PAVQuestAction_t@@@std@@@std@@ABVIdentity_t@@@Z");
    Resolve(QuestCash, ifc, "?N3Msg_QuestGetCashReward@N3InterfaceModule_t@@QAEHABVIdentity_t@@@Z");
    Resolve(QuestXp, ifc, "?N3Msg_QuestGetXPReward@N3InterfaceModule_t@@QAEHABVIdentity_t@@@Z");
    Resolve(QuestIcon, ifc, "?N3Msg_GetQuestIcon@N3InterfaceModule_t@@QAEHABVIdentity_t@@@Z");
    Resolve(ItemName, ifc, "?N3Msg_GetName@N3InterfaceModule_t@@QBEPBDABVIdentity_t@@0@Z");
    Resolve(ItemSkill, ifc, "?N3Msg_GetSkill@N3InterfaceModule_t@@QBEHABVIdentity_t@@W4Stat_e@GameData@@H0@Z");
    Resolve(SpacerMinSize, gui, "?SetMinSize@LayoutSpacer@@QAEXABVPoint@@@Z");
    Resolve(SpacerMaxSize, gui, "?SetMaxSize@LayoutSpacer@@QAEXABVPoint@@@Z");
    // Optional: the - / + buttons (the mouse wheel zooms without them).
    Resolve(ButtonCtor, gui, "??0Button_c@@QAE@ABVRect@@PBDABVString@@HIIII@Z");
    Resolve(SetFrame, gui, "?SetFrame@View@@UAEXABVRect@@_N@Z");
    Resolve(ViewEnable, gui, "?Enable@View@@QAEX_N@Z");
    Resolve(ViewIsEnabled, gui, "?IsEnabled@View@@QBE_NXZ");
    // Optional: making the window wide enough when it keeps a smaller saved size.
    Resolve(PreferredSize, gui, "?GetPreferredSize@View@@UBE?AVPoint@@_N@Z");
    Resolve(WindowResizeTo, gui, "?ResizeTo@Window@@QAEXMM@Z");
    Resolve(WindowSizeLimits, gui, "?SetSizeLimits@Window@@QAEXABVPoint@@0@Z");
    if (!ok || !InstallHook("InventoryGUIModule_c::SlotOpenMissionSelection", open, &OpenHook, &OpenOriginal)) {
        Log("[missionmap] disabled");
        return false;
    }
    wndproc::Add(&OnMessage, "mission map");
    Log("[missionmap] ready");
    return true;
}

} // namespace prk::missionmap
