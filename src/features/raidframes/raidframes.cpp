#include "raidframes.h"

#include "rf_paint.h"

#include "../../core/chat.h"
#include "../../core/config.h"
#include "../../core/game.h"
#include "../../core/gui.h"
#include "../../core/log.h"
#include "../../core/n3.h"
#include "../../core/perf.h"
#include "../../core/wndproc.h"
#include "../settings/settings.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace prk::raidframes {

namespace {

namespace rp = paint;

settings::Switch g_switch{"CLR_RfEnable", [](const Config& c) { return c.raidFrames.enable; }};

using SetTargetFn = void(__cdecl*)(const game::Identity& id, bool forced);
SetTargetFn g_setTarget = nullptr; // TargetingModule_t::SetTarget: the selection, as a click on the character

constexpr unsigned kFrontFlags = (gui::kWindowFlags & ~gui::kWindowBack) | gui::kWindowFront; // over the other windows
gui::Surface g_surf{"raid frames", 1024, 1024};
gui::Surface g_carry{"dragged member", 512, 128, kFrontFlags | gui::kWindowNoMouse}; // whom you drag, by the mouse
gui::Surface g_menu{"raid menu", 512, 128, kFrontFlags};
gfx::Canvas g_canvas;             // what it shows
std::vector<std::string> g_cells; // each cell's rp::State, as painted (column by column, kPerTeam each)

// Everyone in the raid (or the made-up one), team by team.
struct Person {
    game::Identity id{};
    int team = 0;
    rp::Member m;
    DWORD nextAt = 0; // (the made-up raid) when their health changes next
};
std::vector<Person> g_shown; // whom each cell shows, as g_cells (an empty name: nobody)
float g_scale = 0.0f;
float g_x = 0.0f, g_y = 0.0f;           // where the player has them (shown higher while they'd reach below the screen)
float g_xSeen = -2.0f, g_ySeen = -2.0f; // [RaidFrames] X / Y as last taken
int g_width = 0, g_widthSeen = -1;      // the box's width in pixels (0: six teams' side by side), likewise
rp::Layout g_layout;
std::vector<Person> g_test; // the made-up raid (/raidframes test), if it's on

// A left press: one that doesn't move targets the cell it's on. One that does drags the box (unlocked), its corner (its
// width), or - you lead the raid - the member to another team, as in the game's raid window.
enum class Drag { None, Box, Corner, Member };
Drag g_drag = Drag::None;
bool g_pressed = false, g_moving = false;
int g_pressedCell = -1;
Person g_dragged;     // (Member)
int g_overTeam = -1;  // the team (0-5) under the mouse while a member is dragged
std::vector<int> g_numbers; // which team (0-5) each shown one is
POINT g_pressAt{};
float g_pressX = 0.0f, g_pressY = 0.0f;
int g_pressW = 0;
DWORD g_resizedAt = 0;

// The menu a right click opens for the leader: the game's raid window's (GUI 0x10102192), its entries and words.
enum class Act { Leader, Kick };
struct Entry {
    Act act;
    std::wstring text;
};
bool g_menuOpen = false;
Person g_menuFor;
std::vector<Entry> g_entries;
float g_menuX = 0.0f, g_menuY = 0.0f; // where it was opened (GUI units)
int g_menuHover = -1, g_menuPressed = -1;
bool g_menuDown = false;  // a left press on it: likewise
bool g_rightDown = false; // a right press of ours: its button-up isn't the game's
int g_rightCell = -1;

constexpr DWORD kResizeEveryMs = 40; // (each step paints it all)
constexpr int kSlopPx = 4;

std::wstring Wide(const std::string& s)
{
    std::wstring w(s.size(), L'\0');
    const int n = s.empty() ? 0 : MultiByteToWideChar(1252, 0, s.data(), static_cast<int>(s.size()), w.data(), static_cast<int>(w.size()));
    w.resize(static_cast<size_t>(n));
    return w;
}

const rp::Icon* ProfessionIcon(int profession)
{
    static std::map<int, rp::Icon> icons;
    if (profession < 1 || profession > 15 || profession == 13) // (there's no 13)
        return nullptr;
    auto it = icons.find(profession);
    if (it == icons.end()) {
        gui::Pixels p = gui::SkinPixels(("GFX_GUI_ICON_PROFESSION_" + std::to_string(profession)).c_str());
        it = icons.emplace(profession, rp::Icon{p.w, p.h, std::move(p.argb)}).first;
    }
    return it->second.w ? &it->second : nullptr;
}

float Share(int value, int max)
{
    return value == n3::kNoValue || max == n3::kNoValue || max <= 0 ? 0.0f : std::clamp(static_cast<float>(value) / max, 0.0f, 1.0f);
}

bool Same(const game::Identity& a, const game::Identity& b)
{
    return a.type == b.type && a.instance == b.instance;
}

std::vector<Person> MakeTest()
{
    std::vector<Person> all;
    for (int n = 0; n < 28; ++n) { // (four teams full, one with room, one empty)
        Person p;
        p.id.instance = static_cast<uint32_t>(n + 1); // (no type: nobody to target)
        p.team = n / rp::kPerTeam;
        p.m.name = L"Member " + std::to_wstring(n + 1);
        p.m.icon = ProfessionIcon(n % 12 + 1);
        p.m.health = n % 5 == 0 ? 1.0f : 1.0f - (n * 37 % 90) / 100.0f;
        p.m.nano = 1.0f - (n * 23 % 80) / 100.0f;
        p.m.leader = n == 0;
        p.m.inRange = n % 7 != 6;
        p.m.dead = n == 9;
        all.push_back(std::move(p));
    }
    return all;
}

// The made-up raid's fight: everyone is hit or healed at times of their own, 0.2-1 s apart; some die and are back later.
void StepTest()
{
    auto roll = [](int n) { return std::rand() % n; };
    const DWORD now = GetTickCount();
    for (Person& p : g_test) {
        rp::Member& m = p.m;
        if (!m.inRange || static_cast<int>(now - p.nextAt) < 0)
            continue;
        const bool first = !p.nextAt;
        p.nextAt = now + 200 + roll(800);
        if (first)
            continue;
        if (m.dead) {
            m.dead = false;
            m.health = 0.4f;
            continue;
        }
        const float by = roll(100) < 55 ? -(1 + roll(14)) / 100.0f : (1 + roll(18)) / 100.0f;
        m.health = std::min(1.0f, m.health + by);
        m.nano = std::clamp(m.nano + (roll(9) - 4) / 100.0f, 0.0f, 1.0f);
        if (m.health <= 0.0f) {
            m.dead = roll(4) == 0;
            m.health = m.dead ? 0.0f : 0.05f;
            if (m.dead)
                p.nextAt = now + 3000 + roll(3000);
        }
    }
}

std::vector<Person> People()
{
    std::vector<Person> all;
    if (!g_switch.On())
        return all;
    if (!g_test.empty())
        return g_test;
    game::Identity target{};
    const bool selected = n3::SelectedTarget(&target);
    for (const n3::RaidMember& r : n3::Raid()) {
        Person p;
        p.id = r.id;
        p.team = r.team;
        p.m.name = Wide(r.name);
        p.m.icon = ProfessionIcon(r.profession);
        p.m.leader = r.leader;
        p.m.inRange = r.inRange;
        p.m.target = selected && Same(target, r.id);
        if (r.inRange) {
            const int health = n3::GetSkill(r.id, n3::kStatHealth);
            p.m.health = Share(health, n3::GetSkill(r.id, n3::kStatLife));
            p.m.nano = Share(n3::GetSkill(r.id, n3::kStatNano), n3::GetSkill(r.id, n3::kStatMaxNano));
            p.m.dead = health != n3::kNoValue && health <= 0;
        }
        all.push_back(std::move(p));
    }
    return all;
}

bool Leading()
{
    return !g_test.empty() || n3::LeadsRaid();
}

int TeamSize(const std::vector<Person>& all, int team)
{
    return static_cast<int>(std::count_if(all.begin(), all.end(), [&](const Person& p) { return p.team == team; }));
}

const Person* Find(const std::vector<Person>& all, const game::Identity& id)
{
    const auto it = std::find_if(all.begin(), all.end(), [&](const Person& p) { return Same(p.id, id); });
    return it == all.end() ? nullptr : &*it;
}

// The dragged member dropped on a team: as the game's window, not on their own or a full one.
void Move(const game::Identity& id, int team)
{
    const std::vector<Person> all = People();
    const Person* p = Find(all, id);
    if (!p || team < 0 || p->team == team || TeamSize(all, team) >= rp::kPerTeam || !Leading())
        return;
    if (g_test.empty()) {
        Log("[raid frames] move %u from team %d to %d", id.instance, p->team + 1, team + 1);
        n3::MoveRaidMember(id, team);
        return;
    }
    for (Person& t : g_test)
        if (Same(t.id, id))
            t.team = team;
    std::stable_sort(g_test.begin(), g_test.end(), [](const Person& a, const Person& b) { return a.team < b.team; });
}

void Run(Act act, const game::Identity& id)
{
    if (!Find(People(), id) || !Leading())
        return;
    if (g_test.empty()) {
        Log("[raid frames] %s %u", act == Act::Kick ? "kick" : "make leader", id.instance);
        act == Act::Kick ? n3::KickMember(id) : n3::MakeLeader(id);
        return;
    }
    if (act == Act::Kick)
        g_test.erase(std::remove_if(g_test.begin(), g_test.end(), [&](const Person& p) { return Same(p.id, id); }), g_test.end());
    else
        for (Person& p : g_test)
            p.m.leader = Same(p.id, id);
}

// The time painting takes in the made-up raid, where everyone's health changes all the time, for the log.
struct Timing {
    double sum = 0.0, worst = 0.0;
    int count = 0;
    DWORD since = 0;

    void Add(const char* what, double ms)
    {
        const DWORD now = GetTickCount();
        if (!count)
            since = now;
        sum += ms;
        worst = std::max(worst, ms);
        ++count;
        if (now - since < 5000)
            return;
        Log("[raid frames] test, %s: %d in %u ms, %.2f ms each, the longest %.2f", what, count, now - since, sum / count, worst);
        *this = Timing{};
    }
};
Timing g_wholeTime, g_cellTime;

// Painted whole when the layout changes (only what differs is sent), else only the cells that changed, each sent by itself.
void Paint(const std::vector<rp::Team>& teams, const rp::Layout& l, float scale, bool locked)
{
    std::string layout = std::to_string(scale) + (locked ? "L" : "U") + std::to_string(l.w) + "x" + std::to_string(l.h) + "/" + std::to_string(l.cellW);
    const bool dragging = g_moving && g_drag == Drag::Member;
    if (dragging)
        layout += "d" + std::to_string(g_overTeam);
    for (const rp::Team& t : teams)
        layout += "," + std::to_string(t.number) + ":" + std::to_string(t.members.size());
    std::vector<std::string> cells(teams.size() * rp::kPerTeam);
    for (size_t t = 0; t < teams.size(); ++t)
        for (size_t i = 0; i < teams[t].members.size(); ++i)
            cells[t * rp::kPerTeam + i] = rp::State(teams[t].members[i], l.cellW);
    const bool whole = g_surf.drawn != layout;
    if (!whole && cells == g_cells)
        return;
    const double start = perf::Now();
    perf::Slow slow(whole ? "raid frames paint" : "raid frames cells");
    if (whole) {
        gfx::Canvas c;
        c.Reset(l.w, l.h);
        if (!locked)
            rp::PaintBox(c, l, scale);
        for (size_t t = 0; t < teams.size(); ++t) {
            const int size = static_cast<int>(teams[t].members.size());
            const bool over = dragging && teams[t].number == g_overTeam && g_overTeam != g_dragged.team;
            rp::PaintHeading(c, l.teams[t], teams[t].number, scale,
                             !over ? rp::Heading::Normal : size < rp::kPerTeam ? rp::Heading::Lit : rp::Heading::Full);
            if (dragging && size < rp::kPerTeam && teams[t].number != g_dragged.team)
                rp::PaintSlot(c, rp::CellRect(l, static_cast<int>(t), size, scale), over, scale);
        }
        for (size_t t = 0; t < teams.size(); ++t)
            for (size_t i = 0; i < teams[t].members.size(); ++i)
                rp::PaintCell(c, rp::CellRect(l, static_cast<int>(t), static_cast<int>(i), scale), teams[t].members[i], scale);
        gui::UploadChanged(g_surf, std::move(c), g_canvas);
        g_surf.drawn = layout;
        g_cells = std::move(cells);
    } else {
        for (size_t n = 0; n < cells.size(); ++n) {
            if (cells[n] == g_cells[n])
                continue;
            const size_t t = n / rp::kPerTeam, i = n % rp::kPerTeam;
            const RECT at = rp::CellRect(l, static_cast<int>(t), static_cast<int>(i), scale);
            rp::PaintCell(g_canvas, at, teams[t].members[i], scale);
            gui::Upload(g_surf, g_canvas, &at);
        }
        g_cells = std::move(cells);
    }
    if (!g_test.empty())
        whole ? g_wholeTime.Add("all of it", perf::Now() - start) : g_cellTime.Add("bars", perf::Now() - start);
}

void Place(const gui::Point& screen)
{
    const float x = std::clamp(g_x, 0.0f, std::max(0.0f, screen.x - g_surf.gw)), y = std::clamp(g_y, 0.0f, std::max(0.0f, screen.y - g_surf.gh));
    if (x != g_surf.x || y != g_surf.y)
        gui::MoveTo(g_surf, x, y);
}

void CloseMenu()
{
    g_menuOpen = false;
    g_menuHover = g_menuPressed = -1;
    gui::Show(g_menu, false);
}

void HideAll()
{
    g_pressed = g_moving = false;
    g_drag = Drag::None;
    CloseMenu();
    gui::Show(g_carry, false);
    gui::Show(g_surf, false);
}

std::vector<std::wstring> EntryTexts()
{
    std::vector<std::wstring> out;
    for (const Entry& e : g_entries)
        out.push_back(e.text);
    return out;
}

void ShowMenu(const gui::Point& screen, float k)
{
    const std::vector<std::wstring> texts = EntryTexts();
    if (!gui::Ensure(g_menu, rp::MenuWidth(texts, g_scale), rp::MenuHeight(static_cast<int>(texts.size()), g_scale), k)) {
        g_menuOpen = false;
        return;
    }
    gui::MoveTo(g_menu, std::clamp(g_menuX, 0.0f, std::max(0.0f, screen.x - g_menu.gw)), std::clamp(g_menuY, 0.0f, std::max(0.0f, screen.y - g_menu.gh)));
    std::string state = std::to_string(g_menuHover) + "/" + std::to_string(g_menuFor.id.instance) + "/" + std::to_string(texts.size());
    if (state != g_menu.drawn) {
        gfx::Canvas c;
        c.Reset(g_menu.w, g_menu.h);
        rp::PaintMenu(c, texts, g_menuHover, g_scale);
        gui::Upload(g_menu, c);
        g_menu.drawn = std::move(state);
    }
    if (!gui::WindowVisible(g_menu.window)) {
        gui::Show(g_menu, true);
        gui::WindowFront(g_menu.window);
    }
}

// The dragged member's cell, beside the mouse.
void ShowCarry(HWND hwnd)
{
    POINT p{};
    gui::Point screen{};
    const float k = gui::GuiPerPx(hwnd, &screen);
    RECT cell = rp::CellRect(g_layout, 0, 0, g_scale);
    OffsetRect(&cell, -cell.left, -cell.top);
    if (!GetCursorPos(&p) || !ScreenToClient(hwnd, &p) || !gui::Ensure(g_carry, cell.right, cell.bottom, k))
        return;
    gui::MoveTo(g_carry, (p.x + 14) * k, (p.y + 10) * k);
    const std::string state = rp::State(g_dragged.m, cell.right);
    if (state != g_carry.drawn) {
        gfx::Canvas c;
        c.Reset(cell.right, cell.bottom);
        rp::PaintCell(c, cell, g_dragged.m, g_scale);
        gui::Upload(g_carry, c);
        g_carry.drawn = state;
    }
    if (!gui::WindowVisible(g_carry.window)) {
        gui::Show(g_carry, true);
        gui::WindowFront(g_carry.window);
    }
}

// The teams to show - while a member is dragged the empty ones too, after the others - and whom each cell shows.
std::vector<rp::Team> Teams(const std::vector<Person>& all, bool dragging)
{
    std::vector<rp::Team> teams;
    g_shown.clear();
    for (const Person& p : all) {
        if (teams.empty() || teams.back().number != p.team)
            teams.push_back(rp::Team{p.team, {}});
        std::vector<rp::Member>& members = teams.back().members;
        if (members.size() >= rp::kPerTeam)
            continue;
        g_shown.resize(teams.size() * rp::kPerTeam);
        g_shown[(teams.size() - 1) * rp::kPerTeam + members.size()] = p;
        members.push_back(p.m);
        members.back().lifted = dragging && Same(p.id, g_dragged.id);
    }
    for (int t = 0; dragging && t < rp::kTeams; ++t)
        if (!TeamSize(all, t))
            teams.push_back(rp::Team{t, {}});
    g_numbers.clear();
    for (const rp::Team& t : teams)
        g_numbers.push_back(t.number);
    return teams;
}

void Update(HWND hwnd)
{
    void* wc = gui::WindowController();
    if (!wc || !gui::InGame()) {
        g_test.clear();
        HideAll();
        return;
    }
    gui::Check(wc, g_surf);
    gui::Check(wc, g_carry);
    gui::Check(wc, g_menu);
    const std::vector<Person> all = People();
    if (all.empty()) {
        HideAll();
        return;
    }
    if (g_drag == Drag::Member && !Find(all, g_dragged.id)) { // they left the raid
        g_drag = Drag::None;
        g_pressedCell = -1;
        gui::Show(g_carry, false);
    }
    if (g_menuOpen && (!Find(all, g_menuFor.id) || !Leading()))
        CloseMenu();
    const bool dragging = g_moving && g_drag == Drag::Member;
    const std::vector<rp::Team> teams = Teams(all, dragging);
    const RaidFramesConfig& cfg = Cfg().raidFrames;
    if (cfg.scale != g_scale) {
        g_scale = cfg.scale;
        rp::EnsureFonts(g_scale);
        g_surf.drawn.clear();
    }
    if (g_drag != Drag::Corner && cfg.width != g_widthSeen)
        g_width = g_widthSeen = cfg.width;
    std::vector<int> sizes;
    for (const rp::Team& t : teams)
        sizes.push_back(static_cast<int>(t.members.size()) + (dragging && t.number != g_dragged.team && t.members.size() < rp::kPerTeam ? 1 : 0));
    gui::Point screen{};
    const float k = gui::GuiPerPx(hwnd, &screen);
    const int maxW = std::min(g_surf.texW, static_cast<int>(screen.x / k)), maxH = std::min(g_surf.texH, static_cast<int>(screen.y / k));
    g_layout = rp::Fit(sizes, g_width > 0 ? g_width : rp::DefaultWidth(g_scale), maxW, maxH, g_scale, cfg.locked);
    if (!gui::Ensure(g_surf, g_layout.w, g_layout.h, k))
        return;
    if (!g_moving && (cfg.x != g_xSeen || cfg.y != g_ySeen)) {
        g_xSeen = cfg.x;
        g_ySeen = cfg.y;
        g_x = cfg.x >= 0.0f ? cfg.x : 16.0f * k;
        g_y = cfg.y >= 0.0f ? cfg.y : screen.y * 0.25f;
    }
    Place(screen);
    Paint(teams, g_layout, g_scale, cfg.locked);
    gui::Show(g_surf, true);
    if (g_menuOpen)
        ShowMenu(screen, k);
}

// --- the mouse ------------------------------------------------------------------------------------------------

// A client-area point on the frames' picture (whatever is over it).
POINT OnSurface(HWND hwnd, const gui::Surface& s, int mx, int my)
{
    gui::Point screen{};
    const float k = gui::GuiPerPx(hwnd, &screen);
    if (s.gw <= 0.0f || s.gh <= 0.0f)
        return POINT{-1, -1};
    return POINT{static_cast<int>(std::floor((mx * k - s.x) * s.w / s.gw)), static_cast<int>(std::floor((my * k - s.y) * s.h / s.gh))};
}

bool Inside(const gui::Surface& s, POINT p)
{
    return p.x >= 0 && p.y >= 0 && p.x < s.w && p.y < s.h;
}

// The cell under a client-area point; -1: none. *over: it's on the box; *grip: on its corner.
int CellAt(HWND hwnd, int mx, int my, bool* over, bool* grip)
{
    *over = *grip = false;
    void* wc = gui::WindowController();
    if (!wc || !g_surf.window || !gui::InWindowList(wc, g_surf.window) || !gui::WindowVisible(g_surf.window) || gui::MouseWindow(wc) != g_surf.window)
        return -1;
    const POINT p = OnSurface(hwnd, g_surf, mx, my);
    if (!Inside(g_surf, p))
        return -1;
    *over = true;
    const RECT corner = rp::GripRect(g_layout, g_scale);
    if (!Cfg().raidFrames.locked && PtInRect(&corner, p)) {
        *grip = true;
        return -1;
    }
    for (size_t n = 0; n < g_shown.size() && n / rp::kPerTeam < g_layout.teams.size(); ++n) {
        const RECT r = rp::CellRect(g_layout, static_cast<int>(n / rp::kPerTeam), static_cast<int>(n % rp::kPerTeam), g_scale);
        if (!g_shown[n].m.name.empty() && PtInRect(&r, p))
            return static_cast<int>(n);
    }
    return -1;
}

// The menu's entry under a client-area point; *over: it's on the menu.
int EntryAt(HWND hwnd, int mx, int my, bool* over)
{
    const POINT p = OnSurface(hwnd, g_menu, mx, my);
    *over = g_menuOpen && g_menu.window && Inside(g_menu, p);
    return *over ? rp::MenuItemAt(p.y, static_cast<int>(g_entries.size()), g_scale) : -1;
}

void OpenMenu(HWND hwnd, int cell, int mx, int my)
{
    CloseMenu();
    if (cell < 0 || cell >= static_cast<int>(g_shown.size()) || g_shown[static_cast<size_t>(cell)].m.name.empty() || !Leading())
        return;
    g_menuFor = g_shown[static_cast<size_t>(cell)];
    const std::wstring& name = g_menuFor.m.name;
    g_entries.clear();
    if (g_menuFor.team == 0)
        g_entries.push_back({Act::Leader, L"Make " + name + L" leader"});
    g_entries.push_back({Act::Kick, L"Kick " + name});
    gui::Point screen{};
    const float k = gui::GuiPerPx(hwnd, &screen);
    g_menuX = mx * k;
    g_menuY = my * k;
    g_menu.drawn.clear();
    g_menuOpen = true;
    ShowMenu(screen, k);
}

void Target(int cell)
{
    if (g_setTarget && cell >= 0 && cell < static_cast<int>(g_shown.size()) && g_shown[static_cast<size_t>(cell)].id.type)
        g_setTarget(g_shown[static_cast<size_t>(cell)].id, false);
}

// The left button is up (done), or the press was taken away.
void EndPress(bool done)
{
    if (!g_pressed)
        return;
    g_pressed = false; // (before ReleaseCapture, which sends WM_CAPTURECHANGED)
    const bool moved = std::exchange(g_moving, false);
    const Drag drag = std::exchange(g_drag, Drag::None);
    gui::Show(g_carry, false);
    if (GetCapture())
        ReleaseCapture();
    if (!moved) {
        if (done)
            Target(g_pressedCell);
        return;
    }
    if (drag == Drag::Member && done)
        Move(g_dragged.id, g_overTeam);
    if (drag != Drag::Box && drag != Drag::Corner)
        return;
    wchar_t v[32];
    if (drag == Drag::Corner) {
        swprintf_s(v, L"%d", g_width);
        WritePrivateProfileStringW(L"RaidFrames", L"Width", v, ConfigPath().c_str());
        g_widthSeen = Cfg().raidFrames.width; // (as below)
        return;
    }
    g_x = g_surf.x;
    g_y = g_surf.y;
    swprintf_s(v, L"%.0f", g_surf.x);
    WritePrivateProfileStringW(L"RaidFrames", L"X", v, ConfigPath().c_str());
    swprintf_s(v, L"%.0f", g_surf.y);
    WritePrivateProfileStringW(L"RaidFrames", L"Y", v, ConfigPath().c_str());
    g_xSeen = Cfg().raidFrames.x; // (until Clarity.ini is read again, its old place isn't a change to take)
    g_ySeen = Cfg().raidFrames.y;
}

bool OnCommand(const char* line)
{
    std::string cmd(line);
    for (char& c : cmd)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (cmd != "/raidframes test")
        return false;
    g_test = g_test.empty() ? MakeTest() : std::vector<Person>{};
    if (!g_test.empty() && !g_switch.On())
        g_switch.Set(true); // (there'd be nothing to see)
    return true;
}

constexpr UINT_PTR kTimerId = 0xC1B7;
constexpr UINT kTickMs = 30;
bool g_timerSet = false;

bool OnMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, LRESULT* result)
{
    if (!g_timerSet)
        g_timerSet = SetTimer(hwnd, kTimerId, kTickMs, nullptr) != 0;
    const int mx = static_cast<short>(LOWORD(lp)), my = static_cast<short>(HIWORD(lp));
    switch (msg) {
    case WM_TIMER:
        if (wp != kTimerId)
            return false;
        StepTest();
        Update(hwnd);
        break;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        if (g_menuOpen) {
            bool onMenu = false;
            const int entry = EntryAt(hwnd, mx, my, &onMenu);
            if (onMenu) {
                g_menuPressed = entry;
                g_menuDown = true;
                break;
            }
            CloseMenu();
        }
        if (g_pressed || (wp & (MK_RBUTTON | MK_SHIFT | MK_CONTROL)))
            return false;
        bool over = false, grip = false;
        const int cell = CellAt(hwnd, mx, my, &over, &grip);
        const bool locked = Cfg().raidFrames.locked;
        if (!over || (cell < 0 && locked))
            return false;
        g_pressed = true;
        g_moving = false;
        g_drag = grip ? Drag::Corner : cell >= 0 && Leading() ? Drag::Member : locked ? Drag::None : Drag::Box;
        if (g_drag == Drag::Member)
            g_dragged = g_shown[static_cast<size_t>(cell)];
        g_overTeam = -1;
        g_pressW = g_layout.w;
        g_pressedCell = cell;
        g_pressAt = {mx, my};
        g_pressX = g_surf.x;
        g_pressY = g_surf.y;
        SetCapture(hwnd);
        break;
    }
    case WM_MOUSEMOVE: {
        if (g_menuOpen) {
            bool onMenu = false;
            const int entry = EntryAt(hwnd, mx, my, &onMenu);
            if (entry != g_menuHover) {
                g_menuHover = entry;
                gui::Point screen{};
                const float k = gui::GuiPerPx(hwnd, &screen);
                ShowMenu(screen, k);
            }
        }
        if (!g_pressed)
            return false;
        if (g_drag == Drag::None || (!g_moving && std::abs(mx - g_pressAt.x) <= kSlopPx && std::abs(my - g_pressAt.y) <= kSlopPx))
            break;
        const bool started = !std::exchange(g_moving, true);
        gui::Point screen{};
        const float k = gui::GuiPerPx(hwnd, &screen);
        if (g_drag == Drag::Member) {
            if (started)
                Update(hwnd); // (the free places, and the empty teams, before the mouse is looked up in them)
            const int t = rp::TeamAt(g_layout, OnSurface(hwnd, g_surf, mx, my));
            const int team = t >= 0 && t < static_cast<int>(g_numbers.size()) ? g_numbers[static_cast<size_t>(t)] : -1;
            if (team != g_overTeam) {
                g_overTeam = team;
                Update(hwnd);
            }
            if (g_drag == Drag::Member)
                ShowCarry(hwnd);
            break;
        }
        if (g_drag == Drag::Corner) { // the width only: the height follows
            const int was = g_width;
            g_width = std::clamp(g_pressW + mx - static_cast<int>(g_pressAt.x), rp::MinWidth(g_scale), g_surf.texW);
            if (g_width != was && GetTickCount() - g_resizedAt >= kResizeEveryMs) {
                g_resizedAt = GetTickCount();
                Update(hwnd);
            }
            break;
        }
        g_x = std::round(g_pressX + (mx - g_pressAt.x) * k);
        g_y = std::round(g_pressY + (my - g_pressAt.y) * k);
        Place(screen);
        break;
    }
    case WM_RBUTTONDOWN:
    case WM_RBUTTONDBLCLK: {
        if (g_pressed) { // it takes back a drag
            EndPress(false);
            g_rightDown = true;
            g_rightCell = -1;
            break;
        }
        CloseMenu();
        bool over = false, grip = false;
        const int cell = CellAt(hwnd, mx, my, &over, &grip);
        if (cell < 0 || !Leading())
            return false;
        g_rightDown = true;
        g_rightCell = cell;
        break;
    }
    case WM_RBUTTONUP: {
        if (!std::exchange(g_rightDown, false))
            return false;
        bool over = false, grip = false;
        if (const int cell = CellAt(hwnd, mx, my, &over, &grip); cell >= 0 && cell == g_rightCell)
            OpenMenu(hwnd, cell, mx, my);
        break;
    }
    case WM_LBUTTONUP:
        if (std::exchange(g_menuDown, false)) {
            bool onMenu = false;
            const int entry = EntryAt(hwnd, mx, my, &onMenu);
            if (entry >= 0 && entry == g_menuPressed) {
                const Act act = g_entries[static_cast<size_t>(entry)].act;
                CloseMenu();
                Run(act, g_menuFor.id);
            }
            break;
        }
        if (!g_pressed)
            return false;
        EndPress(true);
        break;
    case WM_CAPTURECHANGED:
    case WM_KILLFOCUS:
        EndPress(false);
        return false;
    default:
        return false;
    }
    *result = 0;
    return true;
}

} // namespace

void Toggle()
{
    g_switch.Set(!g_switch.On());
}

bool Install()
{
    if (!gui::Init("raid frames") || !n3::Init()) {
        Log("[raid frames] disabled");
        return false;
    }
    if (HMODULE gui = GetModuleHandleA("GUI.dll"))
        g_setTarget = reinterpret_cast<SetTargetFn>(GetProcAddress(gui, "?SetTarget@TargetingModule_t@@CAXABVIdentity_t@@_N@Z"));
    if (chat::Init())
        chat::AddCommandHandler(&OnCommand);
    wndproc::Add(&OnMessage, "raid frames");
    Log("[raid frames] ready");
    return true;
}

} // namespace prk::raidframes
