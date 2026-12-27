// The stored friend lists (see friends.h).
//
// The chat server sends a S2C_ADD_BUDDY (0x28, "IID": instance, online, data) per friend after the login and again
// whenever one comes or goes; ppj::Client_c keeps them in a vector (+0x13C) and hands the whole of it to the exported
// ChatGUIModule_c::UpdateBuddyList when something changed (GUI 0x1008A209). The data is one byte: 0 = not a friend but
// somebody you had a tell with (the Friends window's "Recent"; the client asks for those itself, 0x28 with a 0), as
// FriendListController_c reads it (GUI 0x100A5F74); anything else a friend ("Befriend" sends 0x28 with a 1).
//
// Level, profession and zone come from the zone server: BuddyStatusExtended (N3 id 0x7FFF0030), one of PRK's own messages
// (0x7FFF00xx, made for its new client), which this client is sent too and ignores. One per friend, on every login and
// change of zone (seen 2026-12-25). Big-endian, after the 16-byte header: id, Identity (yours), friend's instance, name
// (16-bit length), online (byte), level, profession, playfield (32-bit each), then 00 00 01 - in its order in the new
// client, how many notes (none) and whether log on / off messages are shown.
#include "friends.h"

#include "fr_paint.h"

#include "../../core/chat.h"
#include "../../core/config.h"
#include "../../core/dock.h"
#include "../../core/game.h"
#include "../../core/gui.h"
#include "../../core/hooks.h"
#include "../../core/log.h"
#include "../../core/n3.h"
#include "../../core/perf.h"
#include "../../core/signatures.h"
#include "../../core/wndproc.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace prk::friends {

namespace {

struct GameString { // VS2010 std::string
    union {
        char buf[16];
        const char* ptr;
    };
    uint32_t size, cap, alloc;
};

struct Buddy { // ppj::Client_c::Buddy_t
    uint32_t id;
    GameString name;
    int online; // 1 = online
    const uint8_t* dataBegin;
    const uint8_t* dataEnd;
    const uint8_t* dataRoom;
    uint32_t alloc;
};
static_assert(sizeof(Buddy) == 0x34, "Buddy_t");

struct BuddyVector {
    const Buddy* begin;
    const Buddy* end;
};

constexpr size_t kMaxBuddies = 5000; // (more: not the vector it's taken for)

std::string Text(const GameString& s)
{
    if (s.size > 64)
        return {};
    return std::string(s.cap >= 16 ? s.ptr : s.buf, s.size);
}

bool g_debug = false;

// What BuddyStatusExtended said, by instance (written by whichever thread reads the connection).
struct Status {
    std::string name;
    bool online = false;
    uint32_t level = 0, profession = 0, playfield = 0;
    long long at = 0; // Unix time
    bool operator==(const Status& o) const
    {
        return name == o.name && online == o.online && level == o.level && profession == o.profession && playfield == o.playfield;
    }
};
std::mutex g_statusLock;
std::map<uint32_t, Status> g_status;
uint32_t g_statusOf = 0; // whose friends they are
std::vector<std::pair<uint32_t, Status>> g_statusNew; // changed since the last tick (to log)
std::atomic<bool> g_statusChanged{false};

// The list as last sent, and what was last written (game thread).
struct Friend {
    std::string name;
    bool online = false;
};
uint32_t g_owner = 0;
std::map<uint32_t, Friend> g_friends;
unsigned g_version = 0; // counts up when there's something new to show
std::wstring g_written; // the section as last written
uint32_t g_writtenOwner = 0;
DWORD g_changedAt = 0; // 0 = nothing to write

using UpdateFn = void(__thiscall*)(void* self, const BuddyVector* list);
UpdateFn g_updateOriginal = nullptr;

void __fastcall Hook_Update(void* self, void* /*edx*/, const BuddyVector* list)
{
    g_updateOriginal(self, list);
    if (!list || list->end < list->begin || static_cast<size_t>(list->end - list->begin) > kMaxBuddies)
        return;
    std::map<uint32_t, Friend> friends;
    int online = 0, recent = 0;
    for (const Buddy* b = list->begin; b != list->end; ++b) {
        if (b->dataEnd - b->dataBegin == 1 && *b->dataBegin == 0) {
            ++recent;
            continue;
        }
        online += b->online == 1;
        friends[b->id] = {Text(b->name), b->online == 1};
    }
    if (g_debug) {
        Log("[friends] list: %u friends, %d online, %d recent", static_cast<unsigned>(friends.size()), online, recent);
        for (const Buddy* b = list->begin; b != list->end; ++b) {
            std::string data;
            char hex[4];
            for (const uint8_t* p = b->dataBegin; p < b->dataEnd && data.size() < 96; ++p) {
                sprintf_s(hex, "%02X ", *p);
                data += hex;
            }
            // Each one once, and again only if what the server says of it changes.
            static std::map<uint32_t, std::string> seen;
            const std::string line = Text(b->name) + (b->online == 1 ? " online" : " offline") + ", data " + data;
            if (std::exchange(seen[b->id], line) != line)
                Log("[friends]   %u %s", b->id, line.c_str());
        }
    }
    {
        // Gone offline: where they were is no longer where they are (a new login is told anew).
        std::lock_guard lock(g_statusLock);
        for (const auto& [id, f] : friends) {
            const auto was = g_friends.find(id);
            const auto status = g_status.find(id);
            if (!f.online && was != g_friends.end() && was->second.online && status != g_status.end())
                status->second.online = false, status->second.playfield = 0;
        }
    }
    g_friends = std::move(friends);
    g_owner = game::ClientInstance();
    ++g_version;
    g_changedAt = std::max<DWORD>(GetTickCount(), 1);
}

// Written once the list has been still for a while: after the login it comes in pieces.
constexpr DWORD kQuietMs = 5000;

void Write()
{
    // (none at all: also what a list cut off by a lost connection looks like, so the stored one stays)
    if (g_friends.empty() || !g_owner || g_owner == 0xFFFFFFFF)
        return;
    std::wstring section;
    const auto add = [&section](const std::string& key, const std::string& value) {
        for (const char c : key + "=" + value)
            section += static_cast<wchar_t>(static_cast<unsigned char>(c));
        section += L'\0';
    };
    if (game::ClientInstance() != g_owner) // (logged out, or somebody else already)
        return;
    const std::wstring file = ModuleDir() + L"ClarityFriends.ini";
    const std::wstring owner = std::to_wstring(g_owner);
    add("Character", n3::Name({50000, g_owner}));
    {
        std::lock_guard lock(g_statusLock);
        for (const auto& [id, f] : g_friends) {
            const std::string& name = f.name;
            const auto it = g_status.find(id);
            if (it != g_status.end() && it->second.level) {
                const Status& s = it->second;
                add(std::to_string(id), (name.empty() ? s.name : name) + "," + std::to_string(s.level) + "," + std::to_string(s.profession) +
                                            "," + std::to_string(s.playfield) + "," + std::to_string(s.at));
                continue;
            }
            // Nothing heard this time: what's stored stays.
            wchar_t wide[128] = {};
            GetPrivateProfileStringW(owner.c_str(), std::to_wstring(id).c_str(), L"", wide, 128, file.c_str());
            std::string old;
            for (const wchar_t* c = wide; *c; ++c)
                old += static_cast<char>(*c);
            const size_t comma = std::min(old.find(','), old.size());
            add(std::to_string(id), (name.empty() ? old.substr(0, comma) : name) + (comma < old.size() ? old.substr(comma) : ",0,0,0,0"));
        }
    }
    section += L'\0';
    if (g_owner == g_writtenOwner && section == g_written)
        return;
    if (!WritePrivateProfileSectionW(owner.c_str(), section.c_str(), file.c_str())) {
        Log("[friends] list not saved (error %lu)", GetLastError());
        return;
    }
    Log("[friends] saved %u friends of character %u", static_cast<unsigned>(g_friends.size()), g_owner);
    g_written = std::move(section);
    g_writtenOwner = g_owner;
}

// --- everybody's lists --------------------------------------------------------------------------------------------

struct Known {
    std::string name;
    uint32_t level = 0, profession = 0;
    long long at = 0;
};
struct Stored { // a character's section of ClarityFriends.ini
    std::string character;
    std::map<uint32_t, Known> friends;
};
std::map<uint32_t, Stored> g_stored;
FILETIME g_storedTime{};

std::string Narrow(const wchar_t* w)
{
    std::string s;
    for (; *w; ++w)
        s += static_cast<char>(*w);
    return s;
}

// Reads the file again if it has changed (this game's own writing, or another's running beside it).
void ReadStored()
{
    const std::wstring file = ModuleDir() + L"ClarityFriends.ini";
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (!GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &info) || CompareFileTime(&info.ftLastWriteTime, &g_storedTime) == 0)
        return;
    g_storedTime = info.ftLastWriteTime;
    g_stored.clear();
    std::vector<wchar_t> names(16384), lines(262144); // (each ends with an empty string)
    GetPrivateProfileSectionNamesW(names.data(), static_cast<DWORD>(names.size()), file.c_str());
    for (const wchar_t* owner = names.data(); *owner; owner += wcslen(owner) + 1) {
        const uint32_t id = wcstoul(owner, nullptr, 10);
        if (!id)
            continue;
        Stored& s = g_stored[id];
        GetPrivateProfileSectionW(owner, lines.data(), static_cast<DWORD>(lines.size()), file.c_str());
        for (const wchar_t* line = lines.data(); *line; line += wcslen(line) + 1) {
            const std::string text = Narrow(line);
            const size_t equals = text.find('=');
            if (equals == std::string::npos)
                continue;
            const std::string value = text.substr(equals + 1);
            if (text.compare(0, equals, "Character") == 0) {
                s.character = value;
                continue;
            }
            const uint32_t who = strtoul(text.c_str(), nullptr, 10);
            const size_t comma = std::min(value.find(','), value.size());
            if (!who)
                continue;
            Known k;
            k.name = value.substr(0, comma);
            unsigned playfield = 0;
            sscanf_s(value.c_str() + comma, ",%u,%u,%u,%lld", &k.level, &k.profession, &playfield, &k.at);
            s.friends[who] = std::move(k);
        }
    }
    ++g_version;
}

std::wstring Wide(const std::string& s)
{
    std::wstring w(s.size(), L'\0');
    const int n = s.empty() ? 0 : MultiByteToWideChar(1252, 0, s.data(), static_cast<int>(s.size()), w.data(), static_cast<int>(w.size()));
    w.resize(static_cast<size_t>(std::max(0, n)));
    return w;
}

// Those Add was clicked for, until they're on the list or the server has had its time.
std::map<uint32_t, DWORD> g_adding;
constexpr DWORD kAddingMs = 10000;

std::vector<paint::Row> MakeRows()
{
    const uint32_t me = game::ClientInstance();
    std::map<uint32_t, paint::Person> people;
    std::map<uint32_t, long long> heard;
    // What's stored: names, the newest level and profession, who else has them.
    for (const auto& [owner, list] : g_stored) {
        for (const auto& [id, k] : list.friends) {
            paint::Person& p = people[id];
            p.id = id;
            if (p.name.empty())
                p.name = Wide(k.name);
            if (k.level && k.at >= heard[id])
                p.level = k.level, p.profession = k.profession, heard[id] = k.at;
            if (owner != me)
                p.on += (p.on.empty() ? L"" : L", ") + (list.character.empty() ? std::to_wstring(owner) : Wide(list.character));
            else if (g_owner != me || g_changedAt)
                p.mine = true; // (the list hasn't come yet, or only pieces of it)
        }
    }
    if (g_owner == me) {
        std::lock_guard lock(g_statusLock);
        for (const auto& [id, f] : g_friends) {
            paint::Person& p = people[id];
            p.id = id;
            p.mine = true;
            p.online = f.online;
            if (!f.name.empty())
                p.name = Wide(f.name);
            const auto it = g_status.find(id);
            if (it == g_status.end())
                continue;
            const Status& s = it->second;
            if (p.name.empty())
                p.name = Wide(s.name);
            if (s.level)
                p.level = s.level, p.profession = s.profession;
            if (f.online && s.online)
                p.zone = paint::ZoneName(s.playfield, Wide(n3::PlayfieldName(s.playfield)));
        }
    }
    std::vector<paint::Person> list;
    for (auto& [id, p] : people) {
        if (id == me || (!p.mine && p.on.empty())) // (yourself; one just taken off this character's list)
            continue;
        if (p.mine)
            g_adding.erase(id);
        p.adding = g_adding.count(id) != 0;
        list.push_back(std::move(p));
    }
    return paint::Rows(std::move(list), Wide(n3::Name({50000, me})));
}

// --- adding -------------------------------------------------------------------------------------------------------

using ConnectionFn = uint8_t*(__cdecl*)();
using BefriendFn = void(__thiscall*)(void* client, uint32_t instance, const uint8_t* data, int length);
ConnectionFn g_connection = nullptr;
BefriendFn g_befriend = nullptr;

void* ChatClient()
{
    uint8_t* connection = g_connection && gui::InGame() ? g_connection() : nullptr;
    return connection ? *reinterpret_cast<void**>(connection + 0x30) : nullptr;
}

// As the game's "Befriend"; the server answers with the friend, which comes in with the list.
void Befriend(uint32_t id)
{
    void* client = ChatClient();
    if (!client || g_adding.count(id))
        return;
    const uint8_t isFriend = 1;
    g_befriend(client, id, &isFriend, 1);
    g_adding[id] = GetTickCount();
    ++g_version;
    Log("[friends] asked to add %u", id);
}

// --- the window (as the damage meter's) ---------------------------------------------------------------------------

constexpr char kIdentity[] = "clarity_friends", kDockName[] = "ClarityFriends", kTitle[] = "Friends";

struct Window {
    dock::Window win;
    void* content = nullptr; // the painted spacer
    float k = 1.0f;          // GUI units a pixel, when it was made
    gui::Surface surf{"friends", 1024, 1024};
    gfx::Canvas last; // what was last sent
    std::vector<paint::Row> rows;
    unsigned version = ~0u; // the lists its rows were made from
    uint32_t me = 0;
    paint::View view;
};
Window g_win;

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
    const uint32_t me = game::ClientInstance();
    if (m.version != g_version || m.me != me) {
        if (m.me != me)
            g_adding.clear();
        m.version = g_version;
        m.me = me;
        m.rows = MakeRows();
    }
    const gui::Point size = gui::ViewSize(m.content); // (the size the player gave the window)
    const int w = std::clamp(static_cast<int>(size.x / m.k + 0.5f), paint::kMinW, paint::kMaxW);
    const int h = std::clamp(static_cast<int>(size.y / m.k + 0.5f), paint::Height(paint::kMinRows), paint::Height(paint::kMaxRows));
    m.view.first = std::clamp(m.view.first, 0, std::max(0, static_cast<int>(m.rows.size()) - paint::RowsIn(h)));
    m.view.canAdd = ChatClient() != nullptr;
    const std::string state = std::to_string(w) + "x" + std::to_string(h) + "," + std::to_string(m.version) + "," + std::to_string(me) + "," +
                              std::to_string(m.view.first) + "," + std::to_string(m.view.hover) + "," + std::to_string(m.view.canAdd);
    if (state == m.surf.drawn || !gui::AttachPainted(m.surf, m.content, w, h, m.k))
        return;
    perf::Slow slow("friends repaint");
    gfx::Canvas c;
    c.Reset(m.surf.w, m.surf.h);
    paint::Paint(c, m.rows, m.view);
    gui::UploadChanged(m.surf, std::move(c), m.last);
    m.surf.drawn = state;
}

void Open()
{
    ReadStored();
    gui::Point screen{};
    HWND hwnd = game::GameWindow();
    const float k = hwnd ? gui::GuiPerPx(hwnd, &screen) : 1.0f;
    Window w;
    w.win.monitor = g_win.win.monitor;
    w.k = k;
    void* view = dock::MakeView(w.win, kIdentity, kTitle);
    w.content = dock::MakeSpacer("clarity_friends_content", paint::kMinW * k, paint::Height(paint::kMinRows) * k, paint::kMaxW * k,
                                 paint::Height(paint::kMaxRows) * k);
    if (!view || !w.content) {
        Log("[friends] the window couldn't be made");
        return;
    }
    dock::AddChild(view, w.content);
    if (!dock::Open(w.win, kDockName)) {
        Log("[friends] the window couldn't be opened");
        return;
    }
    g_win = std::move(w);
    Paint();
}

// The mouse (client pixels) over the content: the row whose Add is there, else kNone.
int HitUnder(int mx, int my, bool* over)
{
    *over = false;
    void* wc = gui::WindowController();
    if (!wc || !Alive())
        return paint::kNone;
    void* window = dock::GameWindow(g_win.win);
    if (!window || !gui::WindowVisible(window) || gui::MouseWindow(wc) != window)
        return paint::kNone;
    gui::Point screen{};
    HWND hwnd = game::GameWindow();
    const float k = hwnd ? gui::GuiPerPx(hwnd, &screen) : 1.0f;
    const gui::Point tl = gui::ViewToScreen(g_win.content, gui::Point{0.0f, 0.0f});
    const gui::Point size = gui::ViewSize(g_win.content);
    const float gx = mx * k, gy = my * k;
    if (gx < tl.x || gy < tl.y || gx >= tl.x + size.x || gy >= tl.y + size.y)
        return paint::kNone;
    *over = true;
    return paint::HitAt(static_cast<int>((gx - tl.x) / g_win.k), static_cast<int>((gy - tl.y) / g_win.k), g_win.surf.w, g_win.surf.h, g_win.rows,
                        g_win.view.first);
}

bool g_ready = false; // the window can be made
dock::Kept g_kept{L"Friends", &Alive, &Open, [] { dock::Close(g_win.win); }};

bool OnCommand(const char* line)
{
    std::string cmd(line);
    for (char& c : cmd)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (cmd.substr(0, cmd.find(' ')) != "/friends")
        return false;
    Toggle();
    return true;
}

constexpr UINT_PTR kTimerId = 0xC1B6;
constexpr DWORD kFileEveryMs = 2000;
bool g_timerSet = false;
DWORD g_fileAt = 0;

void TickWindow()
{
    if (g_ready)
        dock::Tick(g_kept);
    if (!Alive() || !gui::InGame())
        return;
    const DWORD now = GetTickCount();
    if (now - g_fileAt >= kFileEveryMs) {
        g_fileAt = now;
        ReadStored();
    }
    for (auto it = g_adding.begin(); it != g_adding.end();) {
        if (now - it->second < kAddingMs) {
            ++it;
            continue;
        }
        Log("[friends] %u wasn't added", it->first);
        it = g_adding.erase(it);
        ++g_version;
    }
    Paint();
}

// The mouse on the window; false: not for it.
bool OnMouse(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, LRESULT* result)
{
    POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
    if (msg == WM_MOUSEWHEEL)
        ScreenToClient(hwnd, &pt);
    bool over = false;
    const int hit = HitUnder(pt.x, pt.y, &over);
    if (!g_win.win.view)
        return false;
    if (msg == WM_MOUSEMOVE) {
        if (std::exchange(g_win.view.hover, hit) != hit)
            Paint();
        return false;
    }
    if (!over)
        return false;
    if (msg == WM_MOUSEWHEEL) {
        g_win.view.first += GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -3 : 3; // (Paint keeps it in the list)
        Paint();
        *result = 0;
        return true;
    }
    if (hit != paint::kNone) { // (the rows as painted: they're only made again in Paint)
        Befriend(g_win.rows[static_cast<size_t>(hit)].person.id);
        Paint();
    }
    return false; // (the window still gets the press: to the front)
}

bool OnMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, LRESULT* result)
{
    if (!g_timerSet)
        g_timerSet = SetTimer(hwnd, kTimerId, 100, nullptr) != 0;
    if (msg == WM_MOUSEMOVE || msg == WM_MOUSEWHEEL || msg == WM_LBUTTONDOWN)
        return g_win.win.view && OnMouse(hwnd, msg, wp, lp, result);
    if (msg != WM_TIMER || wp != kTimerId)
        return false;
    if (g_statusChanged.exchange(false)) {
        ++g_version;
        g_changedAt = std::max<DWORD>(GetTickCount(), 1);
        std::vector<std::pair<uint32_t, Status>> fresh;
        {
            std::lock_guard lock(g_statusLock);
            fresh.swap(g_statusNew);
        }
        for (const auto& [id, s] : fresh) {
            if (g_debug)
                Log("[friends] status: %u %s %s, level %u, profession %u, playfield %u \"%s\"", id, s.name.c_str(),
                    s.online ? "online" : "offline", s.level, s.profession, s.playfield, n3::PlayfieldName(s.playfield).c_str());
        }
    }
    if (g_changedAt && GetTickCount() - g_changedAt > kQuietMs) {
        g_changedAt = 0;
        Write();
        ++g_version;
    }
    TickWindow();
    *result = 0;
    return true;
}

// --- BuddyStatusExtended ------------------------------------------------------------------------------------

// MessageProtocol's DataBlockToMessage(length, data), through Connection.dll's import slot (the call at 0x10001ACC):
// every message from the zone server, whole and unpacked, on whichever thread reads the connection. Only looks.
using ToMessageFn = void*(__cdecl*)(unsigned length, const uint8_t* data);
ToMessageFn g_toMessageNext = nullptr;
std::atomic<int> g_own{0};

uint32_t Big(const uint8_t* p, int bytes)
{
    uint32_t v = 0;
    while (bytes--)
        v = v << 8 | *p++;
    return v;
}

void ReadStatus(const uint8_t* data, unsigned length)
{
    constexpr unsigned kName = 34, kAfterName = 13; // the name's place; online, level, profession, playfield
    if (length < kName + kAfterName)
        return;
    const unsigned size = Big(data + 32, 2);
    if (size > 64 || length < kName + size + kAfterName)
        return;
    const uint8_t* p = data + kName + size;
    Status s;
    s.name.assign(reinterpret_cast<const char*>(data) + kName, size);
    s.online = p[0] != 0;
    s.level = Big(p + 1, 4);
    s.profession = Big(p + 5, 4);
    s.playfield = Big(p + 9, 4);
    s.at = _time64(nullptr);
    const uint32_t id = Big(data + 28, 4);
    const uint32_t mine = Big(data + 24, 4);
    std::lock_guard lock(g_statusLock);
    if (g_statusOf != mine) { // another character: what was heard of the last one's friends is old
        g_statusOf = mine;
        g_status.clear();
    }
    Status& known = g_status[id];
    const bool changed = !(known == s);
    known = s;
    if (changed) {
        g_statusNew.emplace_back(id, std::move(s));
        g_statusChanged = true;
    }
}

void* __cdecl Hook_ToMessage(unsigned length, const uint8_t* data)
{
    // The header is 16 bytes, an N3 message's id the four after it (big-endian).
    const bool own = data && length >= 20 && data[16] == 0x7F && data[17] == 0xFF && data[18] == 0x00;
    if (own && data[19] == 0x30)
        ReadStatus(data, length);
    if (own && g_debug && ++g_own <= 20) {
        std::string hex;
        char byte[4];
        for (unsigned i = 0; i < length && i < 160; ++i) {
            sprintf_s(byte, "%02X ", data[i]);
            hex += byte;
        }
        Log("[friends] PRK message, %u bytes: %s", length, hex.c_str());
    }
    return g_toMessageNext(length, data);
}

void InstallStatus()
{
    HMODULE connection = GetModuleHandleA("Connection.dll");
    void** slot = connection ? FindImportSlot(connection, "?DataBlockToMessage@") : nullptr;
    if (slot && *slot) {
        g_toMessageNext = reinterpret_cast<ToMessageFn>(*slot);
        if (!WritePointer(slot, reinterpret_cast<void*>(&Hook_ToMessage)))
            g_toMessageNext = nullptr;
    }
    Log("[friends] level and zone: %s", g_toMessageNext ? "yes" : "no (import not found)");
}

} // namespace

void Toggle()
{
    if (g_ready)
        dock::Toggle(g_kept);
}

bool Install()
{
    g_debug = ConfigReadInt(L"Friends", L"Debug", 0) != 0;
    InstallStatus();
    HMODULE gui = GetModuleHandleA("GUI.dll");
    void* update = gui ? reinterpret_cast<void*>(GetProcAddress(gui,
                             "?UpdateBuddyList@ChatGUIModule_c@@QAEXABV?$vector@UBuddy_t@Client_c@ppj@@V?$allocator@UBuddy_t@"
                             "Client_c@ppj@@@std@@@std@@@Z"))
                       : nullptr;
    if (!update || !InstallHook("friend list", update, &Hook_Update, &g_updateOriginal)) {
        Log("[friends] disabled");
        return false;
    }
    wndproc::Add(&OnMessage, "friends");
    // The window; without it the lists are still caught.
    if (!gui::Init("friends") || !dock::Init("friends") || !chat::Init() || !n3::Init() || !paint::EnsureFonts()) {
        Log("[friends] no window");
        return true;
    }
    if (uint8_t* site = FindUnique(SIG_BEFRIEND, "befriend")) {
        const auto target = [site](int at) { return site + at + 5 + *reinterpret_cast<const int32_t*>(site + at + 1); };
        g_connection = reinterpret_cast<ConnectionFn>(target(0x07));
        g_befriend = reinterpret_cast<BefriendFn>(target(0x29));
    }
    chat::AddCommandHandler(&OnCommand);
    g_ready = true;
    Log("[friends] ready: /friends%s", g_befriend ? "" : " (can't add)");
    return true;
}

} // namespace prk::friends
