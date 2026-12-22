// The loot options in the team window (see teamloot.h).
//
// The window is TeamView_c (GUI 0x100785F0), a DockableView_c made and deleted by TeamViewModule_c::
// SlotTeamViewActivated (exported; hooked), which keeps it in a weak pointer at +0xFC (ObjectMonitor_c: +0x10 how many,
// +0x0C the std::list's head, its first node's +8 the view's BaseObject_c part = view + 8). Its VLayoutNode puts a
// child added later last: one LayoutSpacer after the six member rows, painted with gui::AttachPainted (tl_paint).
//
// The rule is set by saying the command in vicinity, as typing it. The server tells the team in "Team Loot Messages"
// (tl_parse), seen only if one of the chat windows shows that group: so a rule set here shows at once, and a ".team
// failed" from the server right after takes it back. Forgotten when you leave the team; until something is known a team
// is taken to roll for green and better, the server's default. The roll level and the passes show only while the rule is Roll.
#include "teamloot.h"

#include "tl_paint.h"
#include "tl_parse.h"

#include "../../core/chat.h"
#include "../../core/config.h"
#include "../../core/dock.h"
#include "../../core/game.h"
#include "../../core/gui.h"
#include "../../core/hooks.h"
#include "../../core/log.h"
#include "../../core/perf.h"
#include "../../core/wndproc.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace prk::teamloot {

namespace {

namespace tp = paint;

using InstanceFn = void*(__cdecl*)();
using ModuleBoolFn = bool(__thiscall*)(const void* module);
using ActivatedFn = void(__thiscall*)(void* module, void* guiModule, bool open);
using ViewVisibleFn = bool(__thiscall*)(const void* view, bool);
using ViewObjectFn = void*(__thiscall*)(const void* view);

InstanceFn TeamModule;
ModuleBoolFn InTeam, IsLeader;
ViewVisibleFn ViewVisible;
ViewObjectFn ViewWindow, ViewParent;
using SpacerSizeFn = void(__thiscall*)(void* spacer, const gui::Point* size);
SpacerSizeFn SpacerMinSize, SpacerMaxSize;
ActivatedFn g_activatedOriginal;

constexpr int kModuleView = 0xFC; // TeamViewModule_c: WeakPointer_c<TeamView_c>
constexpr char kViewClass[] = ".?AVTeamView_c@@";
constexpr float kNoLimit = 10000.0f;

template <typename T>
T At(const void* p, int offset)
{
    return *reinterpret_cast<const T*>(static_cast<const uint8_t*>(p) + offset);
}

// The team window's view, while it's there.
void* CurrentView()
{
    void* module = TeamModule();
    if (!module)
        return nullptr;
    const uint8_t* monitor = static_cast<const uint8_t*>(module) + kModuleView;
    if (At<int>(monitor, 0x10) == 0)
        return nullptr;
    void* const* head = At<void* const*>(monitor, 0x0C);
    const void* first = head ? head[0] : nullptr;
    uint8_t* base = first ? At<uint8_t*>(first, 8) : nullptr;
    void* view = base ? base - 8 : nullptr;
    return view && gui::IsClass(view, kViewClass) ? view : nullptr;
}

// --- what's set -------------------------------------------------------------------------------------------------

struct Loot {
    int rule = tp::kRuleUnknown;
    int level = tp::kDefaultLevel;
};
Loot g_loot, g_before; // set last from here or announced; and what showed before that (taken back if the server refuses)
DWORD g_saidAt = 0;    // when it was said (0: nothing waiting for an answer)
constexpr DWORD kAnswerMs = 5000;

const char* const kRuleWords[tp::kRuleCount] = {"all", "leader", "alpha", "roll"};
const char* const kLevelWords[tp::kLevels] = {"all", "white", "green", "blue", "purple"};

const char* const kPassWords[tp::kPasses] = {"nothing", "up to Trash", "up to Normal", "up to Exotic", "up to Quest", "up to Social"};
int g_pendingPass = -1; // what was just picked, until the settings have it (-1: nothing)
DWORD g_pendingAt = 0;
constexpr DWORD kPendingMs = 3000;

int PassNow()
{
    const int now = Cfg().effects.lootPassUpTo;
    if (g_pendingPass >= 0 && (g_pendingPass == now || GetTickCount() - g_pendingAt > kPendingMs))
        g_pendingPass = -1;
    return g_pendingPass >= 0 ? g_pendingPass : now;
}

void Set(int rule, int level)
{
    std::string line = std::string(".team loot ") + kRuleWords[rule];
    if (rule == tp::kRuleRoll)
        line += std::string(" ") + kLevelWords[level];
    if (!chat::Say(line.c_str())) {
        Log("[teamloot] \"%s\" couldn't be said", line.c_str());
        return;
    }
    Log("[teamloot] said \"%s\"", line.c_str());
    if (!g_saidAt)
        g_before = g_loot;
    g_loot = Loot{rule, rule == tp::kRuleRoll ? level : g_loot.level}; // (the level is kept for the next Roll)
    g_saidAt = std::max<DWORD>(GetTickCount(), 1);
}

// The server's announcement of the rule, whoever set it; and its refusal (".team failed - Usage: ...").
void OnRawLine(const char* html, const char* group, const char* /*sender*/)
{
    if (!html || !group)
        return;
    if (std::strstr(group, "Loot")) { // ("Team Loot Messages": players can't send in it)
        int rule = 0, level = 0;
        if (!ParseRule(html, &rule, &level))
            return;
        if (rule == tp::kRuleUnknown) {
            Log("[teamloot] a rule Clarity doesn't know: %s", html);
            return;
        }
        if (Cfg().effects.debug)
            Log("[teamloot] rule %d, level %d: %s", rule, level, html);
        g_loot = Loot{rule, level >= 0 ? level : g_loot.level};
        g_saidAt = 0;
        return;
    }
    if (!g_saidAt || std::strcmp(group, "System") != 0)
        return;
    if (GetTickCount() - g_saidAt > kAnswerMs) {
        g_saidAt = 0;
        return;
    }
    if (Cfg().effects.debug)
        Log("[teamloot] after the command: %s", html);
    if (std::strstr(html, ".team failed")) {
        g_loot = g_before;
        g_saidAt = 0;
        Log("[teamloot] refused: %s", html);
    }
}

// --- the rows in the window -------------------------------------------------------------------------------------

void* g_view = nullptr;    // the TeamView_c the rows are in
void* g_spacer = nullptr;  // the rows
float g_k = 1.0f;          // GUI units a pixel, when they were made
int g_rule = tp::kRuleUnknown; // the rule they show (their height)
bool g_shown = true;
int g_hover = -1, g_tipFor = -2;
int g_open = -1, g_itemHover = -1; // the open drop-down (tp::kLevelField / kPassField), the line the mouse is on
std::string g_tipState;
gui::Surface g_surf{"team loot options", 512, 128};
gfx::Canvas g_canvas;
constexpr unsigned kFrontFlags = (gui::kWindowFlags & ~gui::kWindowBack) | gui::kWindowFront; // over the other windows
gui::Surface g_list{"team loot list", 256, 128, kFrontFlags}; // the open drop-down's list

void CloseList()
{
    if (g_open < 0)
        return;
    g_open = g_itemHover = -1;
    gui::Show(g_list, false);
}

void ForgetRows()
{
    CloseList();
    gui::Forget(g_surf); // (the view owned the texture)
    g_view = g_spacer = nullptr;
    g_hover = -1;
    g_tipFor = -2;
}

bool Alive()
{
    if (g_view && CurrentView() != g_view)
        ForgetRows();
    return g_view != nullptr;
}

tp::State StateNow()
{
    tp::State s;
    void* module = TeamModule();
    const bool team = module && InTeam(module);
    s.canSet = team && IsLeader(module);
    if (!team) {
        g_loot = Loot{};
        g_saidAt = 0;
    }
    s.rule = team && g_loot.rule == tp::kRuleUnknown ? tp::kRuleRoll : g_loot.rule; // (Roll: the server's default)
    s.level = g_loot.level;
    s.note = !team ? L"no team" : !s.canSet ? L"leader sets it" : L"";
    s.pass = PassNow();
    s.passOn = Cfg().effects.lootPopup;
    s.hover = g_hover;
    s.open = g_open;
    return s;
}

std::string ToolTip(int hit, const tp::State& s)
{
    static const char* const kRuleTips[tp::kRuleCount] = {
        "Free for all: every member may loot.", "Only the team leader may loot.", "Each kill goes to the next member in alphabetical order.",
        "Members roll Need, Greed or Pass for items."};
    if (hit < 0 || g_open >= 0)
        return "";
    if (hit == tp::kPassField)
        return std::string("Rolls you pass on automatically: items of this rarity and every lower one.") +
               (s.passOn ? "" : "<br>Needs the Team Loot Popup (Options, Clarity, Misc).");
    std::string t = hit == tp::kLevelField ? "The team rolls for items of this rarity and every higher one." : kRuleTips[hit];
    if (!s.canSet)
        t += "<br>Only the team leader can set this.";
    return t + (g_loot.rule == tp::kRuleUnknown ? "<br>Not announced yet: the server's default is shown." : "");
}

// The rows' height for the rule: the window makes room for the roll rows, or takes it back.
void Resize(int rule)
{
    const int was = tp::Height(g_rule), now = tp::Height(rule);
    g_rule = rule;
    if (was == now)
        return;
    const gui::Point min{tp::kMinW * g_k, now * g_k}, max{kNoLimit, now * g_k};
    if (now > was) { // (the greatest never under the least)
        SpacerMaxSize(g_spacer, &max);
        SpacerMinSize(g_spacer, &min);
    } else {
        SpacerMinSize(g_spacer, &min);
        SpacerMaxSize(g_spacer, &max);
    }
}

void Paint()
{
    const int rule = StateNow().rule;
    Resize(rule);
    if (tp::Height(rule) < tp::kFullH) { // (the drop-downs are gone)
        CloseList();
        if (g_hover >= tp::kLevelField)
            g_hover = -1;
    }
    const gui::Point size = gui::ViewSize(g_spacer);
    const int w = std::min(static_cast<int>(size.x / g_k + 0.01f), tp::kMaxW);
    if (w < 40) // (not laid out yet)
        return;
    const tp::State s = StateNow();
    const std::string tip = ToolTip(g_hover, s);
    if (g_hover != g_tipFor || tip != g_tipState) {
        g_tipFor = g_hover;
        g_tipState = tip;
        gui::SetToolTip(g_spacer, "", tip);
        gui::RefreshToolTip();
    }
    if (!gui::AttachPainted(g_surf, g_spacer, w, tp::Height(s.rule), g_k))
        return;
    std::string state = std::to_string(s.rule) + "," + std::to_string(s.level) + (s.canSet ? "L" : "-") + (s.passOn ? "P" : "-") + std::to_string(s.pass) + "," +
                        std::to_string(s.hover) + "," + std::to_string(s.open) + "," + std::to_string(s.note.size());
    if (state == g_surf.drawn)
        return;
    perf::Slow slow("team loot paint");
    if (g_surf.drawn.empty() && Cfg().effects.debug)
        Log("[teamloot] rows %d px wide (view %.0f x %.0f, %.2f units a pixel)", w, size.x, size.y, g_k);
    g_canvas.Reset(g_surf.w, g_surf.h);
    tp::Paint(g_canvas, s);
    gui::Upload(g_surf, g_canvas);
    g_surf.drawn = state;
}

// The open drop-down's list: under its box (over it if there's no room), as long as the box can be seen.
void PaintOpenList()
{
    if (g_open < 0)
        return;
    const tp::State s = StateNow();
    HWND hwnd = game::GameWindow();
    void* window = ViewWindow(g_spacer);
    if (!hwnd || !g_shown || !ViewVisible(g_spacer, false) || !window || !gui::WindowVisible(window) ||
        !(g_open == tp::kLevelField ? s.canSet : s.passOn)) {
        CloseList();
        return;
    }
    gui::Point screen{};
    gui::GuiPerPx(hwnd, &screen);
    if (!gui::Ensure(g_list, tp::kListW, tp::ListH(g_open), g_k)) {
        g_open = -1;
        return;
    }
    const RECT r = tp::HitRect(g_open, g_surf.w);
    const gui::Point tl = gui::ViewToScreen(g_spacer, gui::Point{0.0f, 0.0f});
    const float w = tp::kListW * g_k, h = tp::ListH(g_open) * g_k;
    float y = tl.y + (r.bottom + 1) * g_k;
    if (y + h > screen.y)
        y = tl.y + (r.top - 1) * g_k - h;
    gui::MoveTo(g_list, std::round(std::clamp(tl.x + r.right * g_k - w, 0.0f, std::max(0.0f, screen.x - w))), std::round(std::max(0.0f, y)));
    const std::string state =
        std::to_string(g_open) + "," + std::to_string(s.level) + "," + std::to_string(s.pass) + "," + std::to_string(g_itemHover);
    if (state != g_list.drawn) {
        gfx::Canvas c;
        c.Reset(g_list.w, g_list.h);
        tp::PaintList(c, s, g_itemHover);
        gui::Upload(g_list, c);
        g_list.drawn = state;
    }
    if (!gui::WindowVisible(g_list.window)) {
        gui::Show(g_list, true);
        gui::WindowFront(g_list.window);
    }
}

// Whether the mouse (client pixels) is over the open list; *item = the line it's on (-1: its edge).
bool OverList(HWND hwnd, int mx, int my, int* item)
{
    if (g_open < 0 || !g_list.window)
        return false;
    gui::Point screen{};
    const float k = gui::GuiPerPx(hwnd, &screen);
    const float x = (mx * k - g_list.x) / g_k, y = (my * k - g_list.y) / g_k;
    if (x < 0.0f || y < 0.0f || x >= g_list.w || y >= g_list.h)
        return false;
    *item = tp::ItemAt(static_cast<int>(x), static_cast<int>(y), g_open);
    return true;
}

// Adds the rows to a team window that doesn't have them; hides them while they're off in the options.
void Update()
{
    const bool on = Cfg().effects.teamLoot;
    if (void* wc = gui::WindowController())
        gui::Check(wc, g_list);
    if (!Alive()) {
        void* view = on ? CurrentView() : nullptr;
        HWND hwnd = game::GameWindow();
        if (!view || !hwnd)
            return;
        gui::Point screen{};
        const float k = gui::GuiPerPx(hwnd, &screen);
        const int rule = StateNow().rule;
        const float h = tp::Height(rule) * k;
        void* spacer = dock::MakeSpacer("clarity_team_loot", tp::kMinW * k, h, kNoLimit, h);
        if (!spacer)
            return;
        dock::AddChild(view, spacer);
        g_view = view;
        g_spacer = spacer;
        g_k = k;
        g_rule = rule;
        g_shown = true;
        Log("[teamloot] loot options added to the team window");
    }
    if (on != g_shown) {
        g_shown = on;
        gui::ViewSetFlags(g_spacer, gui::ViewFlags(g_spacer) | gui::kViewCollapse); // (hidden, it gives up its room)
        gui::ViewShow(g_spacer, on);
    }
    if (on)
        Paint();
    PaintOpenList();
}

void __fastcall Hook_Activated(void* self, void* /*edx*/, void* guiModule, bool open)
{
    if (!open || !CurrentView()) // it goes, or a new one comes (maybe where the last one was)
        ForgetRows();
    g_activatedOriginal(self, guiModule, open);
    if (open && !g_view)
        Update(); // now, not on the next tick: it opens with them
}

// What the mouse (client pixels) is on: -2 not over the rows, -1 between the boxes.
int HitUnder(HWND hwnd, int mx, int my)
{
    void* wc = gui::WindowController();
    if (!wc || !Alive() || !g_shown || g_surf.w <= 0 || !ViewVisible(g_spacer, false))
        return -2;
    void* window = ViewWindow(g_spacer);
    if (!window || gui::MouseWindow(wc) != window)
        return -2;
    gui::Point screen{};
    const float k = gui::GuiPerPx(hwnd, &screen);
    const float gx = mx * k, gy = my * k;
    // Inside the rows and everything they're in (the roll-up column scrolls: what's scrolled out isn't there).
    void* v = g_spacer;
    for (int i = 0; v && i < 64; ++i, v = ViewParent(v)) {
        const gui::Point tl = gui::ViewToScreen(v, gui::Point{0.0f, 0.0f});
        const gui::Point size = gui::ViewSize(v);
        if (gx < tl.x || gy < tl.y || gx >= tl.x + size.x || gy >= tl.y + size.y)
            return -2;
    }
    const gui::Point tl = gui::ViewToScreen(g_spacer, gui::Point{0.0f, 0.0f});
    return tp::HitAt(static_cast<int>((gx - tl.x) / g_k), static_cast<int>((gy - tl.y) / g_k), g_surf.w, g_rule);
}

// A rule, or a drop-down's box (opens its list, or closes it).
void Click(int hit)
{
    const tp::State s = StateNow();
    const int open = g_open;
    CloseList();
    if (hit < tp::kLevelField) {
        if (s.canSet)
            Set(hit, g_loot.level);
    } else if (hit != open && (hit == tp::kLevelField ? s.canSet : s.passOn)) {
        g_open = hit;
    }
}

// A line of the open list: chosen, and the list closed.
void ClickItem(int item)
{
    const int open = g_open;
    CloseList();
    if (open == tp::kLevelField) {
        if (StateNow().canSet)
            Set(tp::kRuleRoll, item);
        return;
    }
    g_pendingPass = item;
    g_pendingAt = GetTickCount();
    WritePrivateProfileStringW(L"Effects", L"LootPassUpTo", std::to_wstring(item).c_str(), ConfigPath().c_str()); // (the character's)
    Log("[teamloot] pass by itself: %s", kPassWords[item]);
}

constexpr UINT_PTR kTimerId = 0xC1B4;
constexpr UINT kTickMs = 100;
bool g_timerSet = false, g_swallowUp = false;

bool OnMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, LRESULT* result)
{
    if (!g_timerSet)
        g_timerSet = SetTimer(hwnd, kTimerId, kTickMs, nullptr) != 0;
    switch (msg) {
    case WM_TIMER:
        if (wp != kTimerId)
            return false;
        if (gui::InGame())
            Update();
        *result = 0;
        return true;
    case WM_MOUSEMOVE: {
        if (!g_view)
            return false;
        const int mx = static_cast<short>(LOWORD(lp)), my = static_cast<short>(HIWORD(lp));
        int item = -1;
        const bool list = OverList(hwnd, mx, my, &item);
        const int hover = list ? -1 : std::max(-1, HitUnder(hwnd, mx, my));
        if ((hover != g_hover || item != g_itemHover) && Alive()) {
            g_hover = hover;
            g_itemHover = item;
            Paint();
            PaintOpenList();
        }
        return false;
    }
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        g_swallowUp = false;
        if (!g_view)
            return false;
        const int mx = static_cast<short>(LOWORD(lp)), my = static_cast<short>(HIWORD(lp));
        int item = -1;
        if (Alive() && OverList(hwnd, mx, my, &item)) {
            if (item >= 0)
                ClickItem(item);
        } else {
            const int hit = HitUnder(hwnd, mx, my);
            if (hit < 0) { // elsewhere: the list closes, and the game has the press
                CloseList();
                return false;
            }
            Click(hit);
        }
        Paint();
        PaintOpenList();
        g_swallowUp = true; // (a press the game got would start dragging the roll-up column)
        *result = 0;
        return true;
    }
    case WM_LBUTTONUP:
        if (!g_swallowUp)
            return false;
        g_swallowUp = false;
        *result = 0;
        return true;
    default:
        return false;
    }
}

template <typename T>
bool Resolve(T& fn, const char* name)
{
    HMODULE m = GetModuleHandleA("GUI.dll");
    fn = m ? reinterpret_cast<T>(GetProcAddress(m, name)) : nullptr;
    if (!fn)
        Log("[teamloot] missing export GUI.dll!%s", name);
    return fn != nullptr;
}

} // namespace

bool Install()
{
    void* activated = nullptr;
    bool ok = Resolve(TeamModule, "?GetInstanceIfAny@TeamViewModule_c@@SAPAV1@XZ");
    ok &= Resolve(InTeam, "?IsInTeam@TeamViewModule_c@@QBE_NXZ");
    ok &= Resolve(IsLeader, "?IsTeamLeader@TeamViewModule_c@@QBE_NXZ");
    ok &= Resolve(ViewVisible, "?IsVisible@View@@QBE_N_N@Z");
    ok &= Resolve(ViewWindow, "?GetWindow@View@@QBEPAVWindow@@XZ");
    ok &= Resolve(ViewParent, "?GetParent@View@@QBEPAV1@XZ");
    ok &= Resolve(SpacerMinSize, "?SetMinSize@LayoutSpacer@@QAEXABVPoint@@@Z");
    ok &= Resolve(SpacerMaxSize, "?SetMaxSize@LayoutSpacer@@QAEXABVPoint@@@Z");
    ok &= Resolve(activated, "?SlotTeamViewActivated@TeamViewModule_c@@AAEXPAVGUIModuleBase_c@@_N@Z");
    if (!ok || !gui::Init("teamloot") || !dock::Init("teamloot") || !chat::Init() || !tp::EnsureFonts() ||
        !InstallHook("TeamViewModule_c::SlotTeamViewActivated", activated, &Hook_Activated, &g_activatedOriginal)) {
        Log("[teamloot] disabled");
        return false;
    }
    chat::AddRawListener(&OnRawLine);
    wndproc::Add(&OnMessage, "teamloot");
    Log("[teamloot] ready: loot options in the team window");
    return true;
}

} // namespace prk::teamloot
