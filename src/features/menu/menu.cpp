// The /clarity window (see menu.h).
//
// The content is one LayoutSpacer painted with gui::AttachPainted (cm_paint), repainted when a switch or the row under
// the mouse changes. A click on a feature's row sets its option (settings::SetOption: applied by the next Flush, so the
// Options window and Clarity.ini follow); the switch shows the new state at once (g_pending) until the settings have it.
#include "menu.h"

#include "cm_paint.h"

#include "../../core/chat.h"
#include "../../core/config.h"
#include "../../core/dock.h"
#include "../../core/game.h"
#include "../../core/gui.h"
#include "../../core/log.h"
#include "../../core/perf.h"
#include "../../core/wndproc.h"
#include "../settings/settings.h"
#include "version.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace prk::menu {

namespace {

namespace mp = paint;

// The features: the option that switches each (its DValue, as on the Options window's pages) and where Cfg() has it.
struct Feature {
    const wchar_t* name;
    const wchar_t* what;
    const char* var;
    bool (*get)(const Config&);
};
const Feature kFeatures[] = {
    {L"Floating Combat Text", L"Crisp damage, heal and nano numbers over the target", "CLR_FctEnable", [](const Config& c) { return c.fct.enable; }},
    {L"Nameplates", L"Framed names, health bars on your targets", "CLR_NpEnable", [](const Config& c) { return c.np.enable; }},
    {L"Frames", L"Your health and nano, fight target and nano target", "CLR_BarsEnable", [](const Config& c) { return c.bars.enable; }},
    {L"Timer Bars Locked", L"The game's timer bars stay where you put them", "CLR_TimersLocked", [](const Config& c) { return c.bars.timersLocked; }},
    {L"Minimap", L"A round map in place of the compass", "CLR_MmEnable", [](const Config& c) { return c.minimap.enable; }},
    {L"Action Bars", L"The shortcut bars in one frame, with keys and XP", "CLR_AbEnable", [](const Config& c) { return c.actionBars.enable; }},
    {L"Buff Frame", L"Buffs and debuffs with the time left", "CLR_BfEnable", [](const Config& c) { return c.buffs.enable; }},
    {L"Missing Buff Alert", L"Icons for nano lines you're missing", "CLR_BfAlertEnable", [](const Config& c) { return c.buffs.alertEnable; }},
    {L"Team Loot Popup", L"Need, Greed or Pass with a timer, and the results", "CLR_LootPopup", [](const Config& c) { return c.effects.lootPopup; }},
    {L"Team Window Loot Options", L"The team's loot rule and your automatic passes", "CLR_TeamLoot", [](const Config& c) { return c.effects.teamLoot; }},
    {L"Advanced Mission Terminal", L"Map, mission list and chosen reward", "CLR_MissionMap", [](const Config& c) { return c.effects.missionMap; }},
    {L"Hide Alien Smoke", L"The heavy smoke under the alien ships", "CLR_HideShipSmoke", [](const Config& c) { return c.effects.hideShipSmoke; }},
    {L"Alien Mission Map", L"Rooms in green on alien mission maps", "CLR_AlienMap", [](const Config& c) { return c.effects.alienMap; }},
};
constexpr int kFeatureCount = static_cast<int>(sizeof kFeatures / sizeof kFeatures[0]);

int g_pending[kFeatureCount]; // the switch's new state until the settings have it (-1: none)
DWORD g_pendingAt[kFeatureCount];
constexpr DWORD kPendingMs = 3000;

bool IsOn(int i)
{
    const bool now = kFeatures[i].get(Cfg());
    if (g_pending[i] >= 0 && ((g_pending[i] != 0) == now || GetTickCount() - g_pendingAt[i] > kPendingMs))
        g_pending[i] = -1;
    return g_pending[i] >= 0 ? g_pending[i] != 0 : now;
}

// --- the window -----------------------------------------------------------------------------------------------

constexpr char kIdentity[] = "clarity_menu", kDockName[] = "ClarityMenu", kTitle[] = "Clarity";

struct Window {
    dock::Window win;
    void* content = nullptr; // the painted spacer
    float k = 1.0f;          // GUI units a pixel, when it was made
    gui::Surface surf{"clarity menu", 512, 1024};
    int hover = -1;
    gfx::Canvas canvas;           // what was last sent
    std::vector<std::string> rows; // what each feature's row shows (on, hovered)
};
Window g_menu;

bool Alive()
{
    if (!g_menu.win.view)
        return false;
    if (!dock::Alive(g_menu.win)) {
        gui::Forget(g_menu.surf);
        void* monitor = g_menu.win.monitor; // (kept: made once)
        g_menu = Window{};
        g_menu.win.monitor = monitor;
        return false;
    }
    return true;
}

// Painted whole the first time; after that only the rows that changed (a switch, the mouse moving onto / off a row),
// and only they are sent: painting and sending it all again on each hover took ~28 ms.
void Paint()
{
    std::vector<mp::Feature> rows;
    std::vector<std::string> states;
    for (int i = 0; i < kFeatureCount; ++i) {
        const bool on = IsOn(i);
        rows.push_back({kFeatures[i].name, kFeatures[i].what, on});
        states.push_back(std::string(on ? "1" : "0") + (g_menu.hover == i ? "h" : ""));
    }
    if (!gui::AttachPainted(g_menu.surf, g_menu.content, mp::kW, mp::Height(kFeatureCount), g_menu.k))
        return;
    gfx::Canvas& c = g_menu.canvas;
    if (g_menu.surf.drawn.empty() || c.w != g_menu.surf.w || c.h != g_menu.surf.h || g_menu.rows.size() != states.size()) {
        perf::Slow slow("clarity menu paint");
        c.Reset(g_menu.surf.w, g_menu.surf.h);
        mp::Paint(c, L"" CLARITY_VERSION, rows, g_menu.hover);
        gui::Upload(g_menu.surf, c);
        g_menu.surf.drawn = "painted";
        g_menu.rows = states;
        return;
    }
    RECT part{c.w, c.h, 0, 0};
    for (int i = 0; i < kFeatureCount; ++i) {
        if (states[static_cast<size_t>(i)] == g_menu.rows[static_cast<size_t>(i)])
            continue;
        mp::PaintFeature(c, i, rows[static_cast<size_t>(i)], g_menu.hover == i);
        const RECT r = mp::FeatureRect(i);
        part.left = std::min(part.left, r.left);
        part.top = std::min(part.top, r.top);
        part.right = std::max(part.right, r.right);
        part.bottom = std::max(part.bottom, r.bottom);
        g_menu.rows[static_cast<size_t>(i)] = states[static_cast<size_t>(i)];
    }
    if (part.right > part.left)
        gui::Upload(g_menu.surf, c, &part);
}

void Open()
{
    if (Alive()) {
        dock::Front(g_menu.win);
        return;
    }
    gui::Point screen{};
    HWND hwnd = game::GameWindow();
    const float k = hwnd ? gui::GuiPerPx(hwnd, &screen) : 1.0f;
    Window w;
    w.win.monitor = g_menu.win.monitor;
    w.k = k;
    void* view = dock::MakeView(w.win, kIdentity, kTitle);
    w.content = dock::MakeSpacer("clarity_menu_content", mp::kW * k, mp::Height(kFeatureCount) * k);
    if (!view || !w.content) {
        Log("[menu] the window couldn't be made");
        return;
    }
    dock::AddChild(view, w.content);
    if (!dock::Open(w.win, kDockName)) {
        Log("[menu] the window couldn't be opened");
        return;
    }
    g_menu = std::move(w);
    Paint();
}

// The mouse (client pixels) over the content: the point in its pixels, else false.
bool Over(int mx, int my, int* px, int* py)
{
    void* wc = gui::WindowController();
    if (!wc || !Alive())
        return false;
    void* window = dock::GameWindow(g_menu.win);
    if (!window || !gui::WindowVisible(window) || gui::MouseWindow(wc) != window)
        return false;
    gui::Point screen{};
    HWND hwnd = game::GameWindow();
    const float k = hwnd ? gui::GuiPerPx(hwnd, &screen) : 1.0f;
    const gui::Point tl = gui::ViewToScreen(g_menu.content, gui::Point{0.0f, 0.0f});
    const gui::Point size = gui::ViewSize(g_menu.content);
    const float gx = mx * k, gy = my * k;
    if (gx < tl.x || gy < tl.y || gx >= tl.x + size.x || gy >= tl.y + size.y)
        return false;
    *px = static_cast<int>((gx - tl.x) / g_menu.k);
    *py = static_cast<int>((gy - tl.y) / g_menu.k);
    return true;
}

int FeatureAt(int x, int y)
{
    for (int i = 0; i < kFeatureCount; ++i) {
        const RECT r = mp::FeatureRect(i);
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom)
            return i;
    }
    return -1;
}

void Switch(int i)
{
    const bool on = !IsOn(i);
    g_pending[i] = on ? 1 : 0;
    g_pendingAt[i] = GetTickCount();
    settings::SetOption(kFeatures[i].var, on ? 1.0 : 0.0);
    Log("[menu] %ls %s", kFeatures[i].name, on ? "on" : "off");
}

// --- the command, the timer and the mouse ----------------------------------------------------------------------

bool OnCommand(const char* line)
{
    std::string cmd(line);
    cmd = cmd.substr(0, cmd.find(' '));
    for (char& c : cmd)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (cmd != "/clarity")
        return false;
    Open();
    return true;
}

constexpr UINT_PTR kTimerId = 0xC1B2;
constexpr UINT kTickMs = 100;
bool g_timerSet = false;

bool OnMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, LRESULT* result)
{
    if (!g_timerSet)
        g_timerSet = SetTimer(hwnd, kTimerId, kTickMs, nullptr) != 0;
    switch (msg) {
    case WM_TIMER:
        if (wp != kTimerId)
            return false;
        if (Alive() && gui::InGame()) // (a setting changed elsewhere shows here too)
            Paint();
        *result = 0;
        return true;
    case WM_MOUSEMOVE: {
        if (!g_menu.win.view)
            return false;
        int px = 0, py = 0;
        const int hover = Over(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)), &px, &py) ? FeatureAt(px, py) : -1;
        if (hover != g_menu.hover) {
            g_menu.hover = hover;
            Paint();
        }
        return false;
    }
    case WM_LBUTTONDOWN: {
        int px = 0, py = 0;
        if (!g_menu.win.view || !Over(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)), &px, &py))
            return false;
        if (const int i = FeatureAt(px, py); i >= 0) {
            Switch(i);
            Paint();
        }
        return false; // (the window still gets the press: to the front)
    }
    default:
        return false;
    }
}

} // namespace

bool Install()
{
    for (int& p : g_pending)
        p = -1;
    if (!gui::Init("menu") || !dock::Init("menu") || !chat::Init() || !mp::EnsureFonts()) {
        Log("[menu] disabled");
        return false;
    }
    chat::AddCommandHandler(&OnCommand);
    wndproc::Add(&OnMessage, "menu");
    Log("[menu] ready: /clarity");
    return true;
}

} // namespace prk::menu
