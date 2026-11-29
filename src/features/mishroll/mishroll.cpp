// The chosen mission reward: the server's answers, and the Mission Reward window (see mishroll.h).
//
// The window is the game's own kind: a DockableView_c in a dock area of its own (see "the Mission Reward window"
// below). In it, laid out by a VLayoutNode: the game's text fields (TextInputView_c, 0x150 bytes, made as TextInputDialogForm_c makes its own: (Rect, label
// position 2, label "", text, 0, 0, font 5), their width set on the TextRenderer_c at TextView +0x1C8), the game's
// Button_c, and LayoutSpacers Clarity paints (gui::AttachPainted). The text fields are read every 100 ms.
#include "mishroll.h"

#include "../../core/chat.h"
#include "../../core/config.h"
#include "../../core/game.h"
#include "../../core/hooks.h"
#include "../../core/log.h"
#include "../../core/signatures.h"
#include "../../core/n3.h"
#include "../../core/wndproc.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace prk::mishroll {

namespace {

bool g_available = false;

bool Debug()
{
    return Cfg().effects.debug;
}

constexpr uint32_t kRdbItem = 1000020; // an item's Identity type (the game's own item lookups)
constexpr int kStatQl = 54, kStatIcon = 79;

// --- the game's GUI ---------------------------------------------------------------------------------

struct GameString { // VS2010 std::string
    union {
        char buf[16];
        const char* ptr;
    };
    uint32_t size;
    uint32_t cap;
    uint32_t alloc;
};

GameString View(const char* s)
{
    GameString g;
    std::memset(&g, 0, sizeof g);
    const size_t len = std::strlen(s);
    if (len < 16) {
        std::memcpy(g.buf, s, len);
        g.cap = 15;
    } else {
        g.ptr = s;
        g.cap = static_cast<uint32_t>(len);
    }
    g.size = static_cast<uint32_t>(len);
    return g;
}

std::string Read(const GameString* g)
{
    if (!g || g->size > 4096)
        return {};
    return std::string(g->cap >= 16 ? g->ptr : g->buf, g->size);
}

using CrtNewFn = void*(__cdecl*)(size_t);
using StringCtorFn = void*(__thiscall*)(void* self, const char* s);
using StringDtorFn = void(__thiscall*)(void* self);
using DockViewCtorFn = void*(__thiscall*)(void* self, const gui::Rect* frame, const void* identity, const void* title, unsigned resizeMask,
                                          unsigned flags);
using DockFn = void(__thiscall*)(void* view, const void* config, const GameString* dockName, bool place);
using WindowFn = void(__thiscall*)(void* window);
using MonitorCtorFn = void*(__thiscall*)(void* self);
using MonitorObjectFn = void(__thiscall*)(void* self, void* object);
using MessageCtorFn = void*(__thiscall*)(void* self, int);
using MessageDtorFn = void(__thiscall*)(void* self);
using ParentFn = void*(__thiscall*)(const void* view);
using ViewCtorFn = void*(__thiscall*)(void* self, const gui::Rect* frame, const void* name, unsigned resizeMask, unsigned flags);
using SetNodeFn = void(__thiscall*)(void* self, void* node);
using NodeCtorFn = void*(__thiscall*)(void* self);
using AddChildFn = void(__thiscall*)(void* self, void* child, bool);
using SpacerCtorFn = void*(__thiscall*)(void* self, const GameString* name, float weight, const gui::Point* min, const gui::Point* max);
using InputCtorFn = void*(__thiscall*)(void* self, const gui::Rect* frame, int labelPos, const GameString* label, const GameString* text,
                                       unsigned, unsigned, int font);
using GetTextFn = const GameString*(__thiscall*)(const void* self);
using SetTextFn = void(__thiscall*)(void* self, const GameString* text);
using GetViewFn = void*(__thiscall*)(void* self);
using RendererSizeFn = void(__thiscall*)(void* renderer, const gui::Point* size);
using ButtonCtorFn = void*(__thiscall*)(void* self, const gui::Rect* frame, const char* name, const void* label, int gfx, unsigned,
                                        unsigned, unsigned, unsigned);
using PreferredFn = gui::Point*(__thiscall*)(const void* self, gui::Point* ret, bool max);
using FocusFn = void(__thiscall*)(void* self, bool focus);

CrtNewFn CrtNew;
StringCtorFn StringCtor;
StringDtorFn StringDtor;
DockViewCtorFn DockViewCtor; // DockableView_c's constructor (signature)
DockFn Dock;                 // DockableView_c's dock (signature)
WindowFn WindowClose;
MonitorCtorFn MonitorCtor;
MonitorObjectFn MonitorObject;
MessageCtorFn MessageCtor;
MessageDtorFn MessageDtor;
ParentFn ParentOf;
ViewCtorFn ViewCtor;
SetNodeFn SetLayoutNode;
NodeCtorFn VLayoutCtor, HLayoutCtor;
SpacerCtorFn SpacerCtor;
InputCtorFn InputCtor;
GetTextFn InputGetText;
SetTextFn InputSetText;
GetViewFn InputTextView;
RendererSizeFn RendererMinSize, RendererMaxSize;
ButtonCtorFn ButtonCtor;
PreferredFn PreferredSize;
FocusFn MakeFocus;

template <typename T>
bool Resolve(T& fn, const char* module, const char* name)
{
    HMODULE m = GetModuleHandleA(module);
    fn = m ? reinterpret_cast<T>(GetProcAddress(m, name)) : nullptr;
    if (!fn)
        Log("[mishroll] missing export %s!%s", module, name);
    return fn != nullptr;
}

constexpr size_t kAlloc = 0x200;        // Window, View, LayoutSpacer (0x138)
constexpr size_t kNodeAlloc = 0x40;     // a LayoutNode (0x2C)
constexpr size_t kInputAlloc = 0x200;   // TextInputView_c (0x150)
constexpr size_t kButtonAlloc = 0x300;  // Button_c (0x230)
constexpr int kAddChildSlot = 0xA0 / 4; // View's virtual AddChild(View*, bool)
constexpr int kTextRenderer = 0x1C8;    // TextView_c: its TextRenderer_c
constexpr int kLabelPos = 2, kInputFont = 5;

struct UtilsString { // Utils.dll String, built and freed by its own functions
    alignas(8) uint8_t buf[0x40] = {};
    explicit UtilsString(const char* s) { StringCtor(buf, s); }
    ~UtilsString() { StringDtor(buf); }
    UtilsString(const UtilsString&) = delete;
    UtilsString& operator=(const UtilsString&) = delete;
};

void AddChild(void* parent, void* child)
{
    void** vt = *static_cast<void***>(parent);
    reinterpret_cast<AddChildFn>(vt[kAddChildSlot])(parent, child, false);
}

void* NewView(unsigned flags = 0)
{
    void* v = CrtNew(kAlloc);
    if (!v)
        return nullptr;
    std::memset(v, 0, kAlloc);
    UtilsString name("");
    const gui::Rect zero{0.0f, 0.0f, 0.0f, 0.0f};
    ViewCtor(v, &zero, name.buf, 5, flags);
    return v;
}

void* NewLayout(NodeCtorFn ctor)
{
    void* n = CrtNew(kNodeAlloc);
    if (!n)
        return nullptr;
    std::memset(n, 0, kNodeAlloc);
    return ctor(n);
}

void* NewSpacer(const char* name, float w, float h)
{
    void* s = CrtNew(kAlloc);
    if (!s)
        return nullptr;
    std::memset(s, 0, kAlloc);
    const GameString n = View(name);
    const gui::Point size{w, h};
    SpacerCtor(s, &n, 0.0f, &size, &size);
    return s;
}

void* NewInput(float width)
{
    void* t = CrtNew(kInputAlloc);
    if (!t)
        return nullptr;
    std::memset(t, 0, kInputAlloc);
    const GameString label = View(""), text = View("");
    const gui::Rect zero{0.0f, 0.0f, 0.0f, 0.0f};
    InputCtor(t, &zero, kLabelPos, &label, &text, 0, 0, kInputFont);
    if (void* tv = InputTextView(t)) // its width, as TextInputDialogForm_c sets its own (height: the text's)
        if (void* renderer = *reinterpret_cast<void**>(static_cast<uint8_t*>(tv) + kTextRenderer)) {
            const gui::Point size{width, -1.0f};
            RendererMinSize(renderer, &size);
            RendererMaxSize(renderer, &size);
        }
    return t;
}

void* NewButton(const char* label, float w, float h)
{
    void* b = CrtNew(kButtonAlloc);
    if (!b)
        return nullptr;
    std::memset(b, 0, kButtonAlloc);
    UtilsString text(label);
    const gui::Rect frame{0.0f, 0.0f, w - 1.0f, h - 1.0f};
    ButtonCtor(b, &frame, "", text.buf, -1, 0, 0, 0, 0);
    return b;
}

std::string InputText(void* input)
{
    return input && InputGetText ? Read(InputGetText(input)) : std::string();
}

void SetInputText(void* input, const std::string& s)
{
    if (!input || !InputSetText)
        return;
    const GameString g = View(s.c_str());
    InputSetText(input, &g);
}

// A view's place on the screen (GUI units, right / bottom exclusive).
gui::Rect ScreenRect(void* view)
{
    const gui::Point tl = gui::ViewToScreen(view, gui::Point{0.0f, 0.0f});
    const gui::Point size = gui::ViewSize(view);
    return gui::Rect{tl.x, tl.y, tl.x + size.x, tl.y + size.y};
}

bool Inside(const gui::Rect& r, float x, float y)
{
    return x >= r.left && y >= r.top && x < r.right && y < r.bottom;
}

// The game's text is Latin-1 (item names: "Über...").
std::wstring Widen(const std::string& s)
{
    std::wstring w;
    w.reserve(s.size());
    for (char c : s)
        w += static_cast<wchar_t>(static_cast<unsigned char>(c));
    return w;
}

// A whole number typed into a field (digits only, at most `digits` of them), else 0.
int Number(const std::string& s, size_t digits)
{
    std::string t = s;
    t.erase(0, t.find_first_not_of(' '));
    t.erase(t.find_last_not_of(' ') + 1);
    if (t.empty() || t.size() > digits || t.find_first_not_of("0123456789") != std::string::npos)
        return 0;
    return std::stoi(t);
}

// An item by its id, as the game has it (the game's own lookups: its name, QL and icon); empty name: none.
struct ItemInfo {
    std::string name;
    int ql = 0, icon = 0;
};

ItemInfo ItemOf(uint32_t id)
{
    static uint32_t lastId = 0; // asked once per id (the window asks every tick)
    static ItemInfo last;
    if (!id)
        return ItemInfo{};
    if (id == lastId)
        return last;
    ItemInfo i;
    const game::Identity item{kRdbItem, id};
    i.name = n3::Name(item);
    const int ql = n3::GetSkill(item, kStatQl), icon = n3::GetSkill(item, kStatIcon);
    i.ql = ql != n3::kNoValue ? ql : 0;
    i.icon = icon != n3::kNoValue ? icon : 0;
    lastId = id;
    last = i;
    return i;
}

// --- the chosen reward: what the server said ----------------------------------------------------------

struct Pin {
    paint::RowState::Kind kind = paint::RowState::kChecking;
    std::string name;
    uint32_t id = 0;
    int ql = 0, lo = 0, hi = 0, cost = 0;
};
Pin g_pin;
uint32_t g_version = 1;
DWORD g_pinAt = 0;          // when the server last said
bool g_askStatus = false;   // say ".mishroll status" on the next tick
DWORD g_saidAt = 0;         // when Clarity last said a command: its answers are kept out of the chat
uint32_t g_sentId = 0;      // the item last asked for
std::string g_reply;        // the server's last answer to the window (shown on its status line)
bool g_replyGood = false;
uint32_t g_replyVersion = 0;
constexpr DWORD kAnswerMs = 5000;

void Changed()
{
    ++g_version;
}

// The first number at or after `from` (commas inside it skipped); -1 if none.
int NumberAfter(const std::string& s, size_t from, size_t* end = nullptr)
{
    size_t i = from;
    while (i < s.size() && !(s[i] >= '0' && s[i] <= '9'))
        ++i;
    if (i >= s.size())
        return -1;
    long long v = 0;
    while (i < s.size() && ((s[i] >= '0' && s[i] <= '9') || (s[i] == ',' && i + 1 < s.size() && s[i + 1] >= '0' && s[i + 1] <= '9'))) {
        if (s[i] != ',')
            v = v * 10 + (s[i] - '0');
        ++i;
    }
    if (end)
        *end = i;
    return static_cast<int>(std::min<long long>(v, 0x7FFFFFFF));
}

// The server has said it three ways:
//   "Pinned: <name>, chosen QL <q> (available QL <lo>-<hi>). ... Each roll costs <n> credits. ..."
//   "Pinned: <name>, scales QL <lo>-<hi>. ... A roll at QL <q> costs <n> credits (...). ..."
//   "Pinned: <name>, fixed QL <q>. ... Each roll costs <n> credits. ..." (an item of one QL)
// Any other way: the first number after the first "QL" is the QL.
// The name ends at the last ", " before the first "QL" (names have commas: "Head Implant: Disease AC, Shiny").
bool ParsePinned(const std::string& t)
{
    const size_t p = t.find("Pinned: ");
    if (p == std::string::npos)
        return false;
    const size_t start = p + 8;
    const size_t firstQl = t.find("QL ", start);
    if (firstQl == std::string::npos)
        return false;
    const size_t c = t.rfind(", ", firstQl);
    if (c == std::string::npos || c <= start)
        return false;
    Pin pin;
    pin.kind = paint::RowState::kChosen;
    pin.name = t.substr(start, c - start);
    for (const char* range : {"available QL", "scales QL"})
        if (const size_t a = t.find(range, c); a != std::string::npos) {
            size_t end = 0;
            pin.lo = NumberAfter(t, a + std::strlen(range), &end);
            pin.hi = NumberAfter(t, end);
            break;
        }
    pin.ql = -1;
    for (const char* chosen : {"chosen QL", "roll at QL", "fixed QL"})
        if (const size_t a = t.find(chosen, c); a != std::string::npos) {
            pin.ql = NumberAfter(t, a + std::strlen(chosen));
            break;
        }
    if (pin.ql <= 0)
        pin.ql = pin.hi > 0 ? pin.hi : NumberAfter(t, firstQl + 3);
    if (pin.ql < 0)
        pin.ql = 0;
    if (pin.lo <= 0 && pin.hi <= 0 && pin.ql > 0) // one QL ("fixed QL")
        pin.lo = pin.hi = pin.ql;
    const size_t cost = t.find("costs ");
    if (cost != std::string::npos)
        pin.cost = std::max(0, NumberAfter(t, cost + 6));
    // Its id: the one last asked for, if that's the item named (a choice made elsewhere: not known).
    if (g_sentId && ItemOf(g_sentId).name == pin.name)
        pin.id = g_sentId;
    else if (g_pin.kind == paint::RowState::kChosen && g_pin.name == pin.name)
        pin.id = g_pin.id;
    g_pin = pin;
    return true;
}

bool OnLine(const char* text, const char* group, const char* /*sender*/)
{
    if (*group && std::strcmp(group, "System") != 0)
        return false;
    const std::string t(text);
    bool about = true;
    const DWORD now = GetTickCount();
    if (t.find("No mission reward pinned") != std::string::npos) {
        if (g_pin.kind != paint::RowState::kNone) {
            g_pin = Pin{};
            g_pin.kind = paint::RowState::kNone;
            Changed();
        }
        g_pinAt = now;
    } else if (t.rfind("Pinned: ", 0) == 0 || (t.find("Pinned: ") != std::string::npos && t.find("QL ") != std::string::npos)) {
        const Pin before = g_pin;
        if (ParsePinned(t)) {
            g_pinAt = now;
            if (before.name != g_pin.name || before.ql != g_pin.ql || before.kind != g_pin.kind || before.cost != g_pin.cost ||
                before.id != g_pin.id)
                Changed();
            g_reply = "Chosen: " + g_pin.name + ", QL " + std::to_string(g_pin.ql);
            g_replyGood = true;
            ++g_replyVersion;
        }
    } else if (t.rfind(".mishroll failed", 0) == 0) {
        std::string why = t.substr(std::min<size_t>(t.size(), 16));
        while (!why.empty() && (why.front() == ' ' || why.front() == '-'))
            why.erase(why.begin());
        if (const size_t h = why.find(" For help"); h != std::string::npos)
            why.resize(h);
        g_reply = why;
        g_replyGood = false;
        ++g_replyVersion; // every answer counts (the same refusal twice is still an answer)
    } else if (t.rfind(".mishroll succeeded", 0) == 0) {
        g_askStatus |= g_pin.kind == paint::RowState::kChecking; // after "clear": what's chosen now
    } else {
        about = t.find("mission reward pool") != std::string::npos || t.find("mishroll") != std::string::npos ||
                t.find("mission reward") != std::string::npos;
    }
    if (about && Debug())
        Log("[mishroll] server: %s", text);
    return about && g_saidAt && now - g_saidAt < kAnswerMs; // the answers to Clarity's own commands stay out of the chat
}

bool SayCommand(const std::string& command)
{
    if (!chat::Say(command.c_str()))
        return false;
    g_saidAt = GetTickCount();
    if (Debug())
        Log("[mishroll] said \"%s\"", command.c_str());
    return true;
}

// --- the Mission Reward window -------------------------------------------------------------------
//
//   Item ID: [ id ]   QL: [ ql ]   [Choose reward]
//   <the item the id is: its name and QL>
//   <the server's answer, or your mission levels>

constexpr int kLineW = 380, kLineH = 22, kIdLabelW = 60, kQlLabelW = 34; // pixels
constexpr float kIdInputW = 80.0f, kQlInputW = 40.0f, kChooseW = 110.0f, kChooseH = 20.0f, kGap = 10.0f; // GUI units

// The window is the game's own kind: a DockableView_c (identity "clarity_mission_reward", tab "Mission Reward") put
// in a dock area of its own name - the dock area is the window (frame, pin / fade, close), saved by the game per
// character (DockAreas/ClarityMissionReward.xml) and opened where it was left. The game deletes the view when its
// window is closed: an ObjectMonitor_c (a weak pointer, as the game's own modules keep their views) says when.
constexpr char kIdentity[] = "clarity_mission_reward", kDockName[] = "ClarityMissionReward", kTitle[] = "Mission Reward";
constexpr size_t kDockViewAlloc = 0x400; // DockableView_c: 0x19C
constexpr size_t kMonitorAlloc = 0x40, kMessageAlloc = 0x80;

struct Popup {
    void* view = nullptr; // the DockableView_c: the content, laid out by a VLayoutNode
    void* monitor = nullptr; // ObjectMonitor_c on it (kept: one is made once)
    void* idLabel = nullptr;
    void* id = nullptr;
    void* qlLabel = nullptr;
    void* ql = nullptr;
    void* choose = nullptr;
    void* item = nullptr;
    void* status = nullptr;
    float k = 1.0f; // GUI units a pixel, when it was made
    gui::Surface idLabelSurf{"reward id label", 128, 32};
    gui::Surface qlLabelSurf{"reward QL label", 64, 32};
    gui::Surface itemSurf{"reward item", 512, 32};
    gui::Surface statusSurf{"reward status", 512, 32};
    std::string itemPainted, statusPainted;
    bool labelsPainted = false;
    bool chooseDown = false;
    uint32_t replySeen = 0;
};
Popup g_popup;
void* g_monitor = nullptr; // the ObjectMonitor_c (made once, reused)

void ForgetPopup()
{
    for (gui::Surface* s : {&g_popup.idLabelSurf, &g_popup.qlLabelSurf, &g_popup.itemSurf, &g_popup.statusSurf})
        gui::Forget(*s);
    g_popup = Popup{};
}

// How many objects the monitor holds: its std::list<BaseObject_c*> at +0x0C (size +0x10), emptied by the object's
// destructor. (Not IsObjectMonitored(object): that looks in the object's own record, +4 - freed once it's deleted,
// and pressing the window's X crashed the game.)
constexpr int kMonitorCount = 0x10;

uint32_t MonitorCount(const void* monitor)
{
    return monitor ? *reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(monitor) + kMonitorCount) : 0;
}

// The view still there (the monitor forgets it when the game deletes it, with its window; it watches nothing else).
bool PopupAlive(void* /*wc*/)
{
    if (!g_popup.view)
        return false;
    if (MonitorCount(g_monitor) == 0) {
        if (Debug())
            Log("[mishroll] reward window gone (closed)");
        ForgetPopup(); // deleted with its window
        return false;
    }
    return true;
}

// The window the view is in: the one whose root view is its top ancestor (null if none).
void* PopupWindow()
{
    void* wc = gui::WindowController();
    if (!wc || !PopupAlive(wc))
        return nullptr;
    void* top = g_popup.view;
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
    if (!found) // (a window's root view sits under the window controller's root: one more step up)
        gui::ForEachWindow(wc, [&](void* w) {
            void* root = gui::WindowRoot(w);
            if (found || !root)
                return;
            for (void* p = g_popup.view; p; p = ParentOf(p))
                if (p == root) {
                    found = w;
                    return;
                }
        });
    return found;
}

void YourLevels(int* minQl, int* maxQl)
{
    const int level = n3::GetSkill(game::Identity{50000, game::ClientInstance()}, n3::kStatLevel);
    MissionLevels(level > 0 && level < 1000 ? level : 1, minQl, maxQl);
}

bool MakePopup()
{
    gui::Point screen{};
    HWND hwnd = game::GameWindow();
    const float k = hwnd ? gui::GuiPerPx(hwnd, &screen) : 1.0f;
    void* view = CrtNew(kDockViewAlloc);
    void* viewNode = NewLayout(VLayoutCtor);
    void* row = NewView();
    void* rowNode = NewLayout(HLayoutCtor);
    if (!view || !viewNode || !row || !rowNode)
        return false;
    std::memset(view, 0, kDockViewAlloc);
    {
        UtilsString identity(kIdentity), title(kTitle);
        const gui::Rect zero{0.0f, 0.0f, 0.0f, 0.0f};
        DockViewCtor(view, &zero, identity.buf, title.buf, 5, 0); // as the game's own windows' views
    }
    SetLayoutNode(view, viewNode);
    SetLayoutNode(row, rowNode);
    Popup p;
    p.view = view;
    p.k = k;
    p.idLabel = NewSpacer("clarity_reward_id_label", kIdLabelW * k, kLineH * k);
    p.id = NewInput(kIdInputW);
    void* gap1 = NewSpacer("clarity_reward_gap", kGap, kLineH * k);
    p.qlLabel = NewSpacer("clarity_reward_ql_label", kQlLabelW * k, kLineH * k);
    p.ql = NewInput(kQlInputW);
    void* gap2 = NewSpacer("clarity_reward_gap", kGap, kLineH * k);
    p.choose = NewButton("Choose reward", kChooseW, kChooseH);
    p.item = NewSpacer("clarity_reward_item", kLineW * k, kLineH * k);
    p.status = NewSpacer("clarity_reward_status", kLineW * k, kLineH * k);
    if (!p.idLabel || !p.id || !gap1 || !p.qlLabel || !p.ql || !gap2 || !p.choose || !p.item || !p.status)
        return false;
    for (void* v : {p.idLabel, p.id, gap1, p.qlLabel, p.ql, gap2, p.choose})
        AddChild(row, v);
    AddChild(view, row);
    AddChild(view, p.item);
    AddChild(view, p.status);

    // Watched: the game deletes it when its window is closed.
    if (!g_monitor) {
        g_monitor = CrtNew(kMonitorAlloc);
        if (!g_monitor)
            return false;
        std::memset(g_monitor, 0, kMonitorAlloc);
        MonitorCtor(g_monitor);
    }
    MonitorObject(g_monitor, static_cast<uint8_t*>(view) + 8); // its BaseObject_c part

    // Into its own dock area (a new one is placed in the middle; a saved one where it was left).
    alignas(8) uint8_t config[kMessageAlloc] = {};
    MessageCtor(config, 0);
    const GameString dockName = View(kDockName);
    Dock(view, config, &dockName, true);
    MessageDtor(config);

    g_popup = std::move(p);
    g_popup.replySeen = g_replyVersion; // older answers aren't this window's
    if (MakeFocus)
        MakeFocus(g_popup.id, true);
    if (Debug()) {
        void* w = PopupWindow();
        const gui::Rect f = w ? gui::WindowFrame(w) : gui::Rect{};
        Log("[mishroll] reward window made: %s, frame (%.0f, %.0f)-(%.0f, %.0f)", w ? "docked" : "no window found", f.left, f.top, f.right,
            f.bottom);
    }
    return true;
}

// What's typed, if it can be sent: the id and the QL (else 0).
void Typed(int* id, int* ql)
{
    *id = Number(InputText(g_popup.id), 9);
    *ql = Number(InputText(g_popup.ql), 3);
    if (*ql > 250)
        *ql = 0;
}

void Paint(gui::Surface& s, void* view, int w, std::string& painted, const std::wstring& text, uint32_t rgb)
{
    std::string state = std::to_string(rgb) + "|";
    for (wchar_t ch : text)
        state += std::to_string(static_cast<unsigned>(ch)) + ",";
    if (state == painted || !gui::AttachPainted(s, view, w, kLineH, g_popup.k))
        return;
    gfx::Canvas c;
    c.Reset(s.w, s.h);
    paint::PaintLine(c, text, rgb);
    gui::Upload(s, c);
    painted = state;
}

void PaintPopup()
{
    Popup& p = g_popup;

    if (!p.labelsPainted) {
        std::string none1, none2;
        Paint(p.idLabelSurf, p.idLabel, kIdLabelW, none1, L"Item ID:", paint::kTextRgb);
        Paint(p.qlLabelSurf, p.qlLabel, kQlLabelW, none2, L"QL:", paint::kTextRgb);
        p.labelsPainted = !none1.empty() && !none2.empty();
    }

    int id, ql;
    Typed(&id, &ql);
    int minQl, maxQl;
    YourLevels(&minQl, &maxQl);

    // The item the id is.
    std::wstring itemText = L"Type an item's id and the QL you want";
    uint32_t itemRgb = paint::kDimRgb;
    if (id > 0) {
        const ItemInfo it = ItemOf(static_cast<uint32_t>(id));
        if (it.name.empty()) {
            itemText = L"No item with id " + std::to_wstring(id);
            itemRgb = paint::kBadRgb;
        } else {
            itemText = Widen(it.name) + (it.ql > 0 ? L"  (QL " + std::to_wstring(it.ql) + L")" : L"");
            itemRgb = paint::kTextRgb;
        }
    }
    Paint(p.itemSurf, p.item, kLineW, p.itemPainted, itemText, itemRgb);

    // The server's answer, else your mission levels.
    std::wstring statusText = L"Your mission levels: QL " + std::to_wstring(minQl) + L"–" + std::to_wstring(maxQl);
    uint32_t statusRgb = paint::kDimRgb;
    if (p.replySeen != g_replyVersion && !g_reply.empty()) {
        statusText = Widen(g_reply);
        statusRgb = g_replyGood ? paint::kGoodRgb : paint::kBadRgb;
    }
    Paint(p.statusSurf, p.status, kLineW, p.statusPainted, statusText, statusRgb);

}

void UpdatePopup(void* wc)
{
    static bool wasShown = false;
    void* window = PopupAlive(wc) ? PopupWindow() : nullptr;
    const bool shown = window && gui::WindowVisible(window);
    if (shown != wasShown && Debug())
        Log("[mishroll] reward window %s", shown ? "shown" : "hidden");
    wasShown = shown;
    if (shown)
        PaintPopup();
}

// The window's own word on the status line (as an answer is shown).
void Tell(const std::string& text)
{
    g_reply = text;
    g_replyGood = false;
    ++g_replyVersion;
}

// ".mishroll <id> <QL>", or ".mishroll <id>" with no QL typed (the server picks the QL).
void Choose()
{
    int id, ql;
    Typed(&id, &ql);
    std::string qlText = InputText(g_popup.ql);
    qlText.erase(0, qlText.find_first_not_of(' '));
    qlText.erase(qlText.find_last_not_of(' ') + 1);
    if (id <= 0) {
        Tell("Type the item's id");
        return;
    }
    if (!qlText.empty() && ql <= 0) {
        Tell("The QL is a number from 1 to 250 (or leave it empty)");
        return;
    }
    g_sentId = static_cast<uint32_t>(id);
    std::string command = ".mishroll " + std::to_string(id);
    if (ql > 0)
        command += " " + std::to_string(ql);
    if (!SayCommand(command))
        Tell("Couldn't say the command (no vicinity chat yet)");
}

// --- the game window: timer and mouse ------------------------------------------------------------

constexpr UINT_PTR kTimerId = 0xC1AF;
constexpr UINT kTickMs = 100;
bool g_timerSet = false;
constexpr DWORD kStatusFreshMs = 30000;

void Tick()
{
    if (!gui::InGame())
        return;
    if (g_askStatus && SayCommand(".mishroll status"))
        g_askStatus = false;
    UpdatePopup(gui::WindowController());
}

bool OverChoose(int mx, int my)
{
    void* wc = gui::WindowController();
    void* window = wc && PopupAlive(wc) ? PopupWindow() : nullptr;
    if (!window || !gui::WindowVisible(window) || gui::MouseWindow(wc) != window)
        return false;
    gui::Point screen{};
    HWND hwnd = game::GameWindow();
    const float k = hwnd ? gui::GuiPerPx(hwnd, &screen) : 1.0f;
    return Inside(ScreenRect(g_popup.choose), mx * k, my * k);
}

bool OnMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, LRESULT* result)
{
    if (!g_timerSet)
        g_timerSet = SetTimer(hwnd, kTimerId, kTickMs, nullptr) != 0;
    switch (msg) {
    case WM_TIMER:
        if (wp != kTimerId)
            return false;
        Tick();
        *result = 0;
        return true;
    case WM_LBUTTONDOWN:
        if (OverChoose(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))))
            g_popup.chooseDown = true; // the button shows the press; chosen on the release
        return false;
    case WM_LBUTTONUP:
        if (g_popup.chooseDown) {
            g_popup.chooseDown = false;
            if (OverChoose(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))))
                Choose();
        }
        return false;
    default:
        return false;
    }
}

} // namespace

void MissionLevels(int level, int* minQl, int* maxQl)
{
    *minQl = std::clamp(level * 7 / 10, 1, 250);
    *maxQl = std::clamp(level * 179 / 100, 1, 250);
}

paint::RowState Row()
{
    paint::RowState s;
    s.kind = g_pin.kind;
    s.name = Widen(g_pin.name);
    s.ql = g_pin.ql;
    s.lo = g_pin.lo;
    s.hi = g_pin.hi;
    s.cost = g_pin.cost;
    return s;
}

int RowIcon()
{
    return g_pin.kind == paint::RowState::kChosen && g_pin.id ? ItemOf(g_pin.id).icon : 0;
}

uint32_t Version()
{
    return g_version;
}

void MissionWindowOpened()
{
    if (!g_pinAt || GetTickCount() - g_pinAt > kStatusFreshMs)
        g_askStatus = true;
}

void OpenPicker()
{
    void* wc = gui::WindowController();
    if (PopupAlive(wc)) { // already open: to the front
        if (void* window = PopupWindow()) {
            gui::WindowSetShown(window, true);
            gui::WindowFront(window);
        }
        if (MakeFocus)
            MakeFocus(g_popup.id, true);
        return;
    }
    if (!MakePopup())
        Log("[mishroll] the reward window couldn't be made");
}

void ClosePicker()
{
    if (void* window = PopupWindow()) {
        if (Debug())
            Log("[mishroll] reward window closed with the mission window");
        WindowClose(window); // as its own close button (the game deletes it and the view)
    }
}

void ClearReward()
{
    if (SayCommand(".mishroll clear")) {
        g_pin = Pin{}; // checking: asked again once the server says it's done
        Changed();
    }
}

bool Install()
{
    const char* gui = "GUI.dll";
    bool ok = gui::Init("mishroll") && chat::Init() && n3::Init();
    ok &= Resolve(CrtNew, "msvcr100.dll", "??2@YAPAXI@Z");
    ok &= Resolve(StringCtor, "Utils.dll", "??0String@@QAE@PBD@Z");
    ok &= Resolve(StringDtor, "Utils.dll", "??1String@@QAE@XZ");
    DockViewCtor = reinterpret_cast<DockViewCtorFn>(FindUnique(SIG_DOCKABLE_VIEW_CTOR, "DockableView_c constructor"));
    Dock = reinterpret_cast<DockFn>(FindUnique(SIG_DOCKABLE_VIEW_DOCK, "DockableView_c dock"));
    ok &= DockViewCtor && Dock;
    ok &= Resolve(WindowClose, gui, "?Close@Window@@QAEXXZ");
    ok &= Resolve(ParentOf, gui, "?GetParent@View@@QBEPAV1@XZ");
    ok &= Resolve(MonitorCtor, "Utils.dll", "??0ObjectMonitor_c@@QAE@XZ");
    ok &= Resolve(MonitorObject, "Utils.dll", "?MonitorObject@ObjectMonitor_c@@QAEXPAVBaseObject_c@@@Z");
    ok &= Resolve(MessageCtor, "Utils.dll", "??0Message@@QAE@H@Z");
    ok &= Resolve(MessageDtor, "Utils.dll", "??1Message@@UAE@XZ");
    ok &= Resolve(ViewCtor, gui, "??0View@@QAE@ABVRect@@ABVString@@II@Z");
    ok &= Resolve(SetLayoutNode, gui, "?SetLayoutNode@View@@QAEXPAVLayoutNode@@@Z");
    ok &= Resolve(VLayoutCtor, gui, "??0VLayoutNode@@QAE@XZ");
    ok &= Resolve(HLayoutCtor, gui, "??0HLayoutNode@@QAE@XZ");
    ok &= Resolve(SpacerCtor, gui,
                  "??0LayoutSpacer@@QAE@ABV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@MABVPoint@@1@Z");
    ok &= Resolve(InputCtor, gui,
                  "??0TextInputView_c@@QAE@ABVRect@@W4LabelPosition_e@0@ABV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@2IIW4FontID_e@@@Z");
    ok &= Resolve(InputGetText, gui, "?GetText@TextInputView_c@@QBEABV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@XZ");
    ok &= Resolve(InputSetText, gui, "?SetText@TextInputView_c@@QAEXABV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@@Z");
    ok &= Resolve(InputTextView, gui, "?GetTextView@TextInputView_c@@QAEPAVTextView_c@@XZ");
    ok &= Resolve(RendererMinSize, gui, "?SetMinPreferredSize@TextRenderer_c@@QAEXABVPoint@@@Z");
    ok &= Resolve(RendererMaxSize, gui, "?SetMaxPreferredSize@TextRenderer_c@@QAEXABVPoint@@@Z");
    ok &= Resolve(ButtonCtor, gui, "??0Button_c@@QAE@ABVRect@@PBDABVString@@HIIII@Z");
    ok &= Resolve(PreferredSize, gui, "?GetPreferredSize@View@@UBE?AVPoint@@_N@Z");
    Resolve(MakeFocus, gui, "?MakeFocus@View@@UAEX_N@Z");
    if (!ok) {
        Log("[mishroll] disabled");
        return false;
    }
    chat::SetListener(&OnLine);
    wndproc::Add(&OnMessage, "mishroll");
    g_available = true;
    Log("[mishroll] ready");
    return true;
}

bool Available()
{
    return g_available;
}

} // namespace prk::mishroll
