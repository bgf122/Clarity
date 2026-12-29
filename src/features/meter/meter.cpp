// The damage meter (see meter.h). The window is made as /auras' (core/dock, one painted LayoutSpacer).
#include "meter.h"

#include "dm_data.h"
#include "dm_paint.h"

#include "../../core/chat.h"
#include "../../core/config.h"
#include "../../core/dock.h"
#include "../../core/game.h"
#include "../../core/gui.h"
#include "../../core/log.h"
#include "../../core/n3.h"
#include "../../core/perf.h"
#include "../../core/wndproc.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <deque>
#include <set>
#include <string>
#include <utility>

namespace prk::meter {

namespace {

namespace dp = paint;

constexpr uint32_t kTypeCharacter = 50000;
constexpr int kHitCritical = 4; // (as fct)
constexpr int kMaxPets = 10;

Data g_data;
uint32_t g_me = 0; // whose numbers they are

std::string Narrow(const std::wstring& w)
{
    std::string s(w.size(), '\0'); // (1252: a byte a character)
    const int n = w.empty() ? 0 : WideCharToMultiByte(1252, 0, w.data(), static_cast<int>(w.size()), s.data(), static_cast<int>(s.size()), nullptr, nullptr);
    s.resize(static_cast<size_t>(std::max(0, n)));
    return s;
}

std::wstring Wide(const std::string& s)
{
    std::wstring w(s.size(), L'\0');
    const int n = s.empty() ? 0 : MultiByteToWideChar(1252, 0, s.data(), static_cast<int>(s.size()), w.data(), static_cast<int>(w.size()));
    w.resize(static_cast<size_t>(std::max(0, n)));
    return w;
}

bool IsMyPet(const game::Identity& id)
{
    game::Identity pet;
    for (int i = 0; i < kMaxPets && n3::ClientPet(i, &pet); ++i)
        if (pet.type == id.type && pet.instance == id.instance)
            return true;
    return false;
}

// Whose pet an NPC is; 0: not a pet, or not known.
uint32_t OwnerOf(const game::Identity& id, uint32_t me)
{
    return IsMyPet(id) ? me : n3::PetOwner(id);
}

// A player's pet, by its NPC family (as the nameplates tell them).
bool IsPet(const game::Identity& id)
{
    const int family = n3::GetSkill(id, n3::kStatNpcFamily);
    const NameplateConfig& cfg = Cfg().np;
    return std::find(cfg.petFamilies, cfg.petFamilies + cfg.petFamilyCount, family) != cfg.petFamilies + cfg.petFamilyCount;
}

// Each pet once: whether the server says whose it is (a capture of 2026-10-21 had no owner stats on pets).
void LogPet(const game::Identity& id, uint32_t owner)
{
    static std::set<uint32_t> logged;
    if (logged.size() < 100 && logged.insert(id.instance).second)
        Log("[meter] pet \"%s\" %u: owner %u (PetMaster %d, OwnerInstance %d, PetType %d, NPCFamily %d)%s", n3::Name(id).c_str(), id.instance, owner,
            n3::GetSkill(id, n3::kStatPetMaster), n3::GetSkill(id, n3::kStatOwnerInstance), n3::GetSkill(id, n3::kStatPetType),
            n3::GetSkill(id, n3::kStatNpcFamily), IsMyPet(id) ? ", yours" : "");
}

// --- the window -----------------------------------------------------------------------------------------------

constexpr char kIdentity[] = "clarity_damage_meter", kDockName[] = "ClarityDamageMeter", kTitle[] = "Damage Meter";

struct Window {
    dock::Window win;
    void* content = nullptr; // the painted spacer
    float k = 1.0f;          // GUI units a pixel, when it was made
    gui::Surface surf{"damage meter", 1024, 1024};
    gfx::Canvas last; // what was last sent
    int hover = dp::kNone;
    DWORD paintedAt = 0;
    unsigned version = 0; // the numbers it shows
};
Window g_win;
dp::View g_view; // (kept while the window is closed)
constexpr chat::Channel kChannels[dp::kChannels] = {chat::Channel::Vicinity, chat::Channel::Team, chat::Channel::Raid};
constexpr DWORD kPaintEveryMs = 500; // new numbers; a click or the mouse shows at once

bool Alive()
{
    if (!g_win.win.view)
        return false;
    if (!dock::Alive(g_win.win)) {
        gui::Forget(g_win.surf);
        void* monitor = g_win.win.monitor; // (kept: made once)
        g_win = Window{};
        g_win.win.monitor = monitor;
        return false;
    }
    return true;
}

void Paint()
{
    Window& m = g_win;
    const gui::Point size = gui::ViewSize(m.content); // (the size the player gave the window)
    const int w = std::clamp(static_cast<int>(size.x / m.k + 0.5f), dp::kMinW, dp::kMaxW);
    const int h = std::clamp(static_cast<int>(size.y / m.k + 0.5f), dp::Height(dp::kMinRows), dp::Height(dp::kMaxRows));
    if (g_view.fight && !g_data.Fight(g_view.fight))
        g_view.fight = 0, g_view.detail = false; // (a reset, or too long ago)
    if (g_view.detail && dp::Count(g_data, g_view) == 0)
        g_view.detail = false; // (a new fight without them, or a reset)
    g_view.first = std::clamp(g_view.first, 0, std::max(0, dp::Count(g_data, g_view) - dp::RowsIn(h)));
    g_view.post = g_view.post && dp::Count(g_data, g_view) > 0;
    g_view.channels = 0;
    for (int i = 0; g_view.post && i < dp::kChannels; ++i)
        g_view.channels |= chat::CanSay(kChannels[i]) ? 1u << i : 0u;
    const Segment* shown = dp::Shown(g_data, g_view);
    const uint32_t seconds = (shown ? *shown : g_data.session).Time() / 1000; // (the session's go on without new numbers)
    const std::string state = std::to_string(w) + "x" + std::to_string(h) + "," + std::to_string(g_data.version) + "," + std::to_string(seconds) + "," + std::to_string(m.hover) + "," +
                              std::to_string(static_cast<int>(g_view.tab)) + std::to_string(g_view.detail) + "," + std::to_string(g_view.fight) + "," + std::to_string(g_view.key) + "," +
                              std::to_string(g_view.first) + "," + std::to_string(g_view.post) + std::to_string(g_view.channels);
    if (state == m.surf.drawn || !gui::AttachPainted(m.surf, m.content, w, h, m.k))
        return;
    perf::Slow slow("damage meter repaint");
    gfx::Canvas c;
    c.Reset(m.surf.w, m.surf.h);
    dp::Paint(c, g_data, g_view, m.hover);
    gui::UploadChanged(m.surf, std::move(c), m.last);
    m.surf.drawn = state;
    m.version = g_data.version;
    m.paintedAt = GetTickCount();
}

void Open()
{
    gui::Point screen{};
    HWND hwnd = game::GameWindow();
    const float k = hwnd ? gui::GuiPerPx(hwnd, &screen) : 1.0f;
    Window w;
    w.win.monitor = g_win.win.monitor;
    w.k = k;
    void* view = dock::MakeView(w.win, kIdentity, kTitle);
    w.content = dock::MakeSpacer("clarity_damage_meter_content", dp::kMinW * k, dp::Height(dp::kMinRows) * k, dp::kMaxW * k, dp::Height(dp::kMaxRows) * k);
    if (!view || !w.content) {
        Log("[meter] the window couldn't be made");
        return;
    }
    dock::AddChild(view, w.content);
    if (!dock::Open(w.win, kDockName)) {
        Log("[meter] the window couldn't be opened");
        return;
    }
    g_win = std::move(w);
    Paint();
}

// The mouse (client pixels) over the content: what's under it, else kNone.
int HitUnder(int mx, int my, bool* over)
{
    *over = false;
    void* wc = gui::WindowController();
    if (!wc || !Alive())
        return dp::kNone;
    void* window = dock::GameWindow(g_win.win);
    if (!window || !gui::WindowVisible(window) || gui::MouseWindow(wc) != window)
        return dp::kNone;
    gui::Point screen{};
    HWND hwnd = game::GameWindow();
    const float k = hwnd ? gui::GuiPerPx(hwnd, &screen) : 1.0f;
    const gui::Point tl = gui::ViewToScreen(g_win.content, gui::Point{0.0f, 0.0f});
    const gui::Point size = gui::ViewSize(g_win.content);
    const float gx = mx * k, gy = my * k;
    if (gx < tl.x || gy < tl.y || gx >= tl.x + size.x || gy >= tl.y + size.y)
        return dp::kNone;
    *over = true;
    return dp::HitAt(static_cast<int>((gx - tl.x) / g_win.k), static_cast<int>((gy - tl.y) / g_win.k), g_win.surf.w, g_win.surf.h, g_view,
                     dp::Count(g_data, g_view));
}

// The pages of a post still to be said, one each kPageEveryMs (the server minds many lines at once).
std::deque<std::string> g_post;
chat::Channel g_postIn = chat::Channel::Vicinity;
DWORD g_postAt = 0;
constexpr DWORD kPageEveryMs = 700;

void SayNext()
{
    if (g_post.empty())
        return;
    if (chat::SayIn(g_postIn, g_post.front().c_str()))
        g_post.pop_front();
    else
        g_post.clear();
    g_postAt = GetTickCount();
}

// What the window shows, said in a channel.
void Post(chat::Channel channel)
{
    const Segment* seg = dp::Shown(g_data, g_view);
    if (!seg)
        return;
    const Dealer* who = nullptr;
    if (g_view.detail) {
        auto it = seg->dealers.find(g_view.key);
        if (it == seg->dealers.end())
            return;
        who = &it->second;
    }
    g_post.clear();
    for (const std::wstring& line : PostLines(*seg, g_view.tab == dp::Tab::Session, who))
        g_post.push_back(Narrow(line));
    g_postIn = channel;
    SayNext();
}

void Click(int hit)
{
    const bool postOpen = std::exchange(g_view.post, false); // (any click closes the list)
    switch (hit) {
    case dp::kNone:
        if (!postOpen)
            return;
        break;
    case dp::kPost:
        g_view.post = !postOpen;
        break;
    case dp::kPostIn:
    case dp::kPostIn + 1:
    case dp::kPostIn + 2:
        Post(kChannels[hit - dp::kPostIn]);
        break;
    case dp::kTabFight:
    case dp::kTabSession:
    case dp::kTabHistory:
        g_view.tab = hit == dp::kTabFight ? dp::Tab::Fight : hit == dp::kTabSession ? dp::Tab::Session : dp::Tab::History;
        g_view.fight = 0;
        g_view.first = 0;
        break;
    case dp::kReset:
        g_data.Reset();
        g_view.first = 0;
        break;
    case dp::kBack: // (from a player to the fight, from that to the list)
        if (!std::exchange(g_view.detail, false))
            g_view.fight = 0;
        g_view.first = 0;
        break;
    default: {
        if (g_view.detail)
            return;
        // The order the window shows: the numbers may have moved on since it was painted.
        Paint();
        const Segment* seg = dp::Shown(g_data, g_view);
        if (!seg) { // the list of fights
            const std::vector<const Segment*> fights = g_data.Fights();
            if (hit < 0 || hit >= static_cast<int>(fights.size()))
                return;
            g_view.fight = fights[static_cast<size_t>(hit)]->id;
            g_view.first = 0;
            break;
        }
        const std::vector<const Dealer*> ranked = seg->Ranked();
        if (hit < 0 || hit >= static_cast<int>(ranked.size()))
            return;
        g_view.key = ranked[static_cast<size_t>(hit)]->key;
        g_view.detail = true;
        g_view.first = 0;
    }
    }
    g_win.hover = dp::kNone;
    Paint();
}

// --- the command, the timer and the mouse ----------------------------------------------------------------------

bool g_ready = false; // the window can be made
dock::Kept g_kept{L"DamageMeter", &Alive, &Open, [] { dock::Close(g_win.win); }};

bool OnCommand(const char* line)
{
    std::string cmd(line);
    for (char& c : cmd)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    while (!cmd.empty() && cmd.back() == ' ')
        cmd.pop_back();
    if (cmd == "/dd reset") {
        g_data.Reset();
        return true;
    }
    if (cmd.substr(0, cmd.find(' ')) != "/dd")
        return false;
    Toggle();
    return true;
}

constexpr UINT_PTR kTimerId = 0xC1B5;
constexpr UINT kTickMs = 100;
bool g_timerSet = false;

bool OnMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, LRESULT* result)
{
    if (!g_timerSet)
        g_timerSet = SetTimer(hwnd, kTimerId, kTickMs, nullptr) != 0;
    bool over = false;
    switch (msg) {
    case WM_TIMER:
        if (wp != kTimerId)
            return false;
        if (!g_post.empty() && gui::InGame() && GetTickCount() - g_postAt >= kPageEveryMs)
            SayNext();
        g_data.Tick(GetTickCount(), gui::InGame());
        dock::Tick(g_kept);
        // New numbers twice a second at most; a new size at once.
        if (Alive() && gui::InGame() && (g_win.version == g_data.version || GetTickCount() - g_win.paintedAt >= kPaintEveryMs))
            Paint();
        *result = 0;
        return true;
    case WM_MOUSEMOVE: {
        if (!g_win.win.view)
            return false;
        const int hover = HitUnder(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)), &over);
        if (hover != g_win.hover && g_win.win.view) {
            g_win.hover = hover;
            Paint();
        }
        return false;
    }
    case WM_MOUSEWHEEL: {
        if (!g_win.win.view)
            return false;
        POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
        ScreenToClient(hwnd, &pt);
        HitUnder(pt.x, pt.y, &over);
        if (!over)
            return false;
        g_view.first += GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -2 : 2; // (Paint keeps it in the list)
        Paint();
        *result = 0;
        return true;
    }
    case WM_LBUTTONDOWN: {
        if (!g_win.win.view)
            return false;
        const int hit = HitUnder(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)), &over);
        if (over)
            Click(hit);
        else if (g_view.post && g_win.win.view)
            Click(dp::kNone);
        return false; // (the window still gets the press: to the front)
    }
    default:
        return false;
    }
}

} // namespace

void OnCombat(int event, uint8_t* target, int amount, uint8_t* attacker, const char* special, int hitType)
{
    if (!target || !attacker || amount <= 0 || attacker == target) // (no attacker: nobody to credit)
        return;
    const bool hasName = event >= 0x31 && event <= 0x33 && special;
    Hit hit;
    hit.source = SourceOf(event, hasName ? Wide(special).c_str() : nullptr);
    if (hit.source.empty())
        return;
    const uint32_t me = game::ClientInstance();
    if (!me)
        return;
    if (me != g_me) { // another character: its own numbers
        g_me = me;
        g_data.Reset();
        g_post.clear();
    }
    hit.amount = amount;
    hit.critical = IsRegularHit(event) && hitType == kHitCritical;

    game::Identity id{0, 0};
    if (!game::IdentityOf(attacker, &id) || id.type != kTypeCharacter)
        return;
    if (id.instance != me && n3::IsNpc(id)) { // a pet's damage is its owner's
        const uint32_t owner = OwnerOf(id, me);
        if (owner || IsPet(id))
            LogPet(id, owner);
        if (!owner)
            return; // a monster, or a pet that could be anybody's
        hit.source = L"Pet: " + Wide(n3::Name(id));
        id = {kTypeCharacter, owner};
    }
    std::string name;
    if (id.instance == me) {
        hit.who = Who::You;
        name = n3::Name(id);
        hit.profession = n3::GetSkill(id, n3::kStatProfession);
    } else if (!n3::InMyTeam(id.instance, &name, &hit.profession)) {
        return;
    }
    hit.key = (static_cast<uint64_t>(id.type) << 32) | id.instance;
    game::Identity on{0, 0};
    if (game::IdentityOf(target, &on))
        hit.target = (static_cast<uint64_t>(on.type) << 32) | on.instance;
    SYSTEMTIME t{};
    GetLocalTime(&t);
    hit.clock = t.wHour * 60 + t.wMinute;
    g_data.Add(hit, GetTickCount(), [&] { return Wide(name); }, [&] { return hit.target ? Wide(n3::Name(on)) : std::wstring(); });
}

void Toggle()
{
    if (g_ready)
        dock::Toggle(g_kept);
}

bool Install()
{
    if (!gui::Init("meter") || !dock::Init("meter") || !chat::Init() || !n3::Init() || !dp::EnsureFonts()) {
        Log("[meter] disabled");
        return false;
    }
    g_ready = true;
    chat::AddCommandHandler(&OnCommand);
    wndproc::Add(&OnMessage, "damage meter");
    Log("[meter] ready: /dd");
    return true;
}

} // namespace prk::meter
