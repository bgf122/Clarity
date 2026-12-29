#include "dock.h"

#include "config.h"
#include "gui.h"
#include "hooks.h"
#include "log.h"
#include "signatures.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>

namespace prk::dock {

namespace {

struct GameString { // VS2010 std::string
    union {
        char buf[16];
        const char* ptr;
    };
    uint32_t size;
    uint32_t cap;
    uint32_t alloc;
};

GameString StdString(const char* s)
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

using CrtNewFn = void*(__cdecl*)(size_t);
using StringCtorFn = void*(__thiscall*)(void* self, const char* s);
using StringDtorFn = void(__thiscall*)(void* self);
using DockViewCtorFn = void*(__thiscall*)(void* self, const gui::Rect* frame, const void* identity, const void* title, unsigned resizeMask,
                                          unsigned flags);
using DockFn = void(__thiscall*)(void* view, const void* config, const GameString* dockName, bool place);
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

CrtNewFn CrtNew;
StringCtorFn StringCtor;
StringDtorFn StringDtor;
DockViewCtorFn DockViewCtor; // signature
DockFn Dock;                 // signature
MonitorCtorFn MonitorCtor;
MonitorObjectFn MonitorObject;
MessageCtorFn MessageCtor;
MessageDtorFn MessageDtor;
ParentFn ParentOf;
ViewCtorFn ViewCtor;
SetNodeFn SetLayoutNode;
NodeCtorFn VLayoutCtor, HLayoutCtor;
SpacerCtorFn SpacerCtor;
bool g_ok = false;
const char* g_who = "dock";

template <typename T>
bool Resolve(T& fn, const char* module, const char* name)
{
    HMODULE m = GetModuleHandleA(module);
    fn = m ? reinterpret_cast<T>(GetProcAddress(m, name)) : nullptr;
    if (!fn)
        Log("[%s] missing export %s!%s", g_who, module, name);
    return fn != nullptr;
}

constexpr size_t kAlloc = 0x200;          // View, LayoutSpacer (0x138)
constexpr size_t kNodeAlloc = 0x40;       // a LayoutNode (0x2C)
constexpr size_t kDockViewAlloc = 0x400;  // DockableView_c: 0x19C
constexpr size_t kMonitorAlloc = 0x40;    // ObjectMonitor_c
constexpr size_t kMessageAlloc = 0x80;    // Message
constexpr int kAddChildSlot = 0xA0 / 4;   // View's virtual AddChild(View*, bool)
constexpr int kMonitorCount = 0x10;       // ObjectMonitor_c: its std::list<BaseObject_c*> at +0x0C, size +0x10
constexpr int kBaseObject = 8;            // a View's BaseObject_c part
constexpr int kDockName = 0x184;          // DockableView_c: the name of the dock area it's in (std::string), set by the
                                          // game each time it's put in one (GUI 0x10038DC7)
constexpr int kCloseViewSlot = 0xFC / 4;  // DockableView_c's virtual close (GUI 0x10038935), what a window's X calls for
                                          // each view in it: deletes the view, which takes itself out of the window
constexpr wchar_t kPlaces[] = L"Windows"; // Clarity.ini's section

struct UtilsString { // Utils.dll String
    alignas(8) uint8_t buf[0x40] = {};
    explicit UtilsString(const char* s) { StringCtor(buf, s); }
    ~UtilsString() { StringDtor(buf); }
    UtilsString(const UtilsString&) = delete;
    UtilsString& operator=(const UtilsString&) = delete;
};

uint32_t MonitorCount(const void* monitor)
{
    return monitor ? *reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(monitor) + kMonitorCount) : 0;
}

std::wstring Wide(const std::string& s) // (names of ours and the game's: ASCII)
{
    return std::wstring(s.begin(), s.end());
}

// Saves the dock area the view is in when that has changed (dragged out of a window, or into another one).
void NotePlace(Window& w)
{
    const auto* s = reinterpret_cast<const GameString*>(static_cast<const uint8_t*>(w.view) + kDockName);
    if (!w.identity || !s->size || s->size > 200 || s->cap < s->size)
        return;
    const std::string now(s->cap >= 16 ? s->ptr : s->buf, s->size);
    if (now == w.place)
        return;
    const std::wstring file = CharacterConfigPath();
    if (file.empty())
        return;
    w.place = now;
    WritePrivateProfileStringW(kPlaces, Wide(w.identity).c_str(), Wide(now).c_str(), file.c_str());
    Log("[dock] %s is in \"%s\"", w.identity, now.c_str());
}

// The dock area to open a view in.
std::string PlaceOf(const char* identity, const char* dockName)
{
    const std::wstring file = CharacterConfigPath();
    if (file.empty())
        return dockName;
    wchar_t saved[256];
    if (GetPrivateProfileStringW(kPlaces, Wide(identity).c_str(), L"", saved, 256, file.c_str())) {
        std::string out;
        for (const wchar_t* c = saved; *c; ++c)
            out += static_cast<char>(*c);
        return out;
    }
    return PlaceIn(file.substr(0, file.find_last_of(L"/\\") + 1) + L"DockAreas", identity, dockName);
}

void* NewLayout(NodeCtorFn ctor)
{
    void* n = CrtNew(kNodeAlloc);
    if (!n)
        return nullptr;
    std::memset(n, 0, kNodeAlloc);
    return ctor(n);
}

void* NewLaidOut(NodeCtorFn ctor)
{
    void* v = CrtNew(kAlloc);
    void* node = NewLayout(ctor);
    if (!v || !node)
        return nullptr;
    std::memset(v, 0, kAlloc);
    UtilsString name("");
    const gui::Rect zero{0.0f, 0.0f, 0.0f, 0.0f};
    ViewCtor(v, &zero, name.buf, 5, 0);
    SetLayoutNode(v, node);
    return v;
}

} // namespace

std::string PlaceIn(const std::wstring& folder, const std::string& identity, const std::string& dockName)
{
    const auto read = [](const std::wstring& path) {
        std::ifstream f(path.c_str(), std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    };
    const std::string listed = "&quot;" + identity + "&quot;"; // (among its "docked_view_identities")
    const std::string own = read(folder + L"\\" + Wide(dockName) + L".xml");
    if (own.find(listed) != std::string::npos)
        return dockName;
    // The newest "DockArea<n>" that lists it: pulled out of a window, it got the first free number.
    int best = -1;
    WIN32_FIND_DATAW found;
    const HANDLE h = FindFirstFileW((folder + L"\\DockArea*.xml").c_str(), &found);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            const int n = _wtoi(found.cFileName + 8);
            if (n > best && read(folder + L"\\" + found.cFileName).find(listed) != std::string::npos)
                best = n;
        } while (FindNextFileW(h, &found));
        FindClose(h);
    }
    if (best >= 0)
        return "DockArea" + std::to_string(best);
    const size_t views = own.find("docked_view_identities");
    const bool others = views != std::string::npos && own.find("&quot;", views) != std::string::npos;
    return others ? "" : dockName;
}

bool Init(const char* who)
{
    if (g_ok)
        return true;
    g_who = who;
    const char* gui = "GUI.dll";
    bool ok = true;
    DockViewCtor = reinterpret_cast<DockViewCtorFn>(FindUnique(SIG_DOCKABLE_VIEW_CTOR, "DockableView_c constructor"));
    Dock = reinterpret_cast<DockFn>(FindUnique(SIG_DOCKABLE_VIEW_DOCK, "DockableView_c dock"));
    ok &= DockViewCtor && Dock;
    ok &= Resolve(CrtNew, "msvcr100.dll", "??2@YAPAXI@Z");
    ok &= Resolve(StringCtor, "Utils.dll", "??0String@@QAE@PBD@Z");
    ok &= Resolve(StringDtor, "Utils.dll", "??1String@@QAE@XZ");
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
    g_ok = ok;
    return ok;
}

void* MakeView(Window& w, const char* identity, const char* title)
{
    if (!g_ok)
        return nullptr;
    void* view = CrtNew(kDockViewAlloc);
    void* node = NewLayout(VLayoutCtor);
    if (!view || !node)
        return nullptr;
    std::memset(view, 0, kDockViewAlloc);
    {
        UtilsString id(identity), name(title);
        const gui::Rect zero{0.0f, 0.0f, 0.0f, 0.0f};
        DockViewCtor(view, &zero, id.buf, name.buf, 5, 0); // as the game's own windows' views
    }
    SetLayoutNode(view, node);
    w.view = view;
    w.identity = identity;
    return view;
}

bool Watch(Window& w, void* view)
{
    if (!g_ok || !view)
        return false;
    if (!w.monitor) {
        w.monitor = CrtNew(kMonitorAlloc);
        if (!w.monitor)
            return false;
        std::memset(w.monitor, 0, kMonitorAlloc);
        MonitorCtor(w.monitor);
    }
    w.view = view;
    MonitorObject(w.monitor, static_cast<uint8_t*>(view) + kBaseObject);
    return true;
}

bool Open(Window& w, const char* dockName)
{
    if (!Watch(w, w.view))
        return false;
    alignas(8) uint8_t config[kMessageAlloc] = {};
    MessageCtor(config, 0);
    const std::string place = PlaceOf(w.identity, dockName);
    const GameString name = StdString(place.c_str());
    Dock(w.view, config, &name, true);
    MessageDtor(config);
    NotePlace(w);
    return true;
}

bool Alive(Window& w)
{
    if (!w.view)
        return false;
    if (MonitorCount(w.monitor) == 0) {
        w.view = nullptr; // deleted with its window
        return false;
    }
    NotePlace(w);
    return true;
}

void* GameWindow(Window& w)
{
    void* wc = gui::WindowController();
    if (!wc || !Alive(w))
        return nullptr;
    void* top = w.view;
    for (int i = 0; i < 64; ++i) {
        void* p = ParentOf(top);
        if (!p)
            break;
        top = p;
    }
    void* found = nullptr;
    gui::ForEachWindow(wc, [&](void* win) {
        if (!found && gui::WindowRoot(win) == top)
            found = win;
    });
    if (!found) // (a window's root view sits under the window controller's root: one more step up)
        gui::ForEachWindow(wc, [&](void* win) {
            void* root = gui::WindowRoot(win);
            if (found || !root)
                return;
            for (void* p = w.view; p; p = ParentOf(p))
                if (p == root) {
                    found = win;
                    return;
                }
        });
    return found;
}

void Front(Window& w)
{
    if (void* win = GameWindow(w)) {
        gui::WindowSetShown(win, true);
        gui::WindowFront(win);
    }
}

void Close(Window& w)
{
    if (Alive(w))
        reinterpret_cast<void(__thiscall*)(void*)>((*static_cast<void***>(w.view))[kCloseViewSlot])(w.view);
}

// --- the game's text field ------------------------------------------------------------------------------

namespace {

using InputCtorFn = void*(__thiscall*)(void* self, const gui::Rect* frame, int labelPos, const GameString* label, const GameString* text, unsigned,
                                       unsigned, int font);
using GetTextFn = const GameString*(__thiscall*)(const void* self);
using GetViewFn = void*(__thiscall*)(void* self);
using RendererSizeFn = void(__thiscall*)(void* renderer, const gui::Point* size);
using FocusFn = void(__thiscall*)(void* self, bool focus);
using KeyboardFocusFn = void*(__thiscall*)(void* self, bool focus);

InputCtorFn InputCtor;
GetTextFn InputGetText;
GetViewFn InputTextView;
RendererSizeFn RendererMinSize, RendererMaxSize;
FocusFn MakeFocus, ActivateWindow;
KeyboardFocusFn MakeKeyboardFocus;
GetViewFn ViewWindow;
bool g_inputOk = false;

constexpr size_t kInputAlloc = 0x200;  // TextInputView_c (0x150)
constexpr int kTextRenderer = 0x1C8;   // TextView_c: its TextRenderer_c
constexpr int kLabelPos = 2, kInputFont = 5;

} // namespace

bool InitInput(const char* who)
{
    if (g_inputOk)
        return true;
    if (!Init(who))
        return false;
    g_who = who;
    const char* gui = "GUI.dll";
    bool ok = Resolve(InputCtor, gui,
                      "??0TextInputView_c@@QAE@ABVRect@@W4LabelPosition_e@0@ABV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@2IIW4FontID_e@@@Z");
    ok &= Resolve(InputGetText, gui, "?GetText@TextInputView_c@@QBEABV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@XZ");
    ok &= Resolve(InputTextView, gui, "?GetTextView@TextInputView_c@@QAEPAVTextView_c@@XZ");
    ok &= Resolve(RendererMinSize, gui, "?SetMinPreferredSize@TextRenderer_c@@QAEXABVPoint@@@Z");
    ok &= Resolve(RendererMaxSize, gui, "?SetMaxPreferredSize@TextRenderer_c@@QAEXABVPoint@@@Z");
    Resolve(MakeFocus, gui, "?MakeFocus@View@@UAEX_N@Z");
    Resolve(ActivateWindow, gui, "?MakeFocus@Window@@QAEX_N@Z");
    Resolve(MakeKeyboardFocus, gui, "?MakeKeyboardFocus@TextView_c@@UAEPAVView@@_N@Z");
    Resolve(ViewWindow, gui, "?GetWindow@View@@QBEPAVWindow@@XZ");
    g_inputOk = ok;
    return ok;
}

void* MakeInput(float width)
{
    void* t = g_inputOk ? CrtNew(kInputAlloc) : nullptr;
    if (!t)
        return nullptr;
    std::memset(t, 0, kInputAlloc);
    const GameString label = StdString(""), text = StdString("");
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

std::string InputText(void* input)
{
    const GameString* s = input && g_inputOk ? InputGetText(input) : nullptr;
    return s && s->size <= 4096 ? std::string(s->cap >= 16 ? s->ptr : s->buf, s->size) : std::string();
}

void FocusInput(void* input)
{
    // As LoginWindow_c::Focus (GUI 0x10014AD1): MakeFocus only names the window's focus view, the keys go where
    // MakeKeyboardFocus says, and both are the inner TextView_c's (the TextInputView_c itself takes no text).
    void* text = input && g_inputOk ? InputTextView(input) : nullptr;
    void* window = text && ViewWindow ? ViewWindow(text) : nullptr;
    if (!window || !MakeFocus || !ActivateWindow || !MakeKeyboardFocus)
        return;
    ActivateWindow(window, true);
    MakeFocus(text, true);
    MakeKeyboardFocus(text, true);
}

// --- entries in the window's "i" menu -------------------------------------------------------------------

namespace {

using MenuSlotFn = void(__thiscall*)(void* border, void* menu);
using MenuFn = void(__thiscall*)(void* menu);
using AppendFn = void*(__thiscall*)(void* menu, const void* data, const GameString* label, int id, void* subMenu);
using ItemBoolFn = void(__thiscall*)(void* item, bool);
using HighlightedFn = void*(__thiscall*)(void* menu);
using ItemCountFn = int(__thiscall*)(const void* menu);
using ItemAtFn = void*(__thiscall*)(void* menu, int index);
using VariantIntFn = void*(__thiscall*)(void* self, int);
using VariantDtorFn = void(__thiscall*)(void* self);
using PinStateFn = bool(__thiscall*)(const void* border);
using DeletingDtorFn = void(__thiscall*)(void* self, unsigned flags);

constexpr int kBorderWindow = 0x1A8; // WndBorder: its Window
constexpr int kBorderMenu = 0x208;   // WndBorder: the icon's PopupMenu_c

MenuSlotFn g_openingOriginal, g_closedOriginal;
MenuFn g_activateOriginal;
AppendFn MenuAppend;
ItemBoolFn ItemMakeBoolean, ItemCheck;
HighlightedFn MenuHighlighted;
ItemCountFn MenuItemCount;
ItemAtFn MenuItemAt;
VariantIntFn VariantInt;
VariantDtorFn VariantDtor;
PinStateFn PinState;
bool g_menuHooked = false, g_menuOk = false;

struct Toggle {
    Window* w;
    const char* label;
    bool (*get)();
    void (*set)(bool);
};
Toggle g_toggles[4];
int g_toggleCount = 0;

struct Added { // an entry of ours in an open menu
    void* menu;
    void* item;
    int toggle;
};
Added g_added[8];
int g_addedCount = 0;

bool InMenu(void* menu, void* item)
{
    const int n = MenuItemCount(menu);
    for (int i = 0; i < n && i < 256; ++i)
        if (MenuItemAt(menu, i) == item)
            return true;
    return false;
}

void __fastcall Hook_MenuOpening(void* border, void* /*edx*/, void* menu)
{
    g_openingOriginal(border, menu);
    if (!border)
        return;
    void* window = *reinterpret_cast<void**>(static_cast<uint8_t*>(border) + kBorderWindow);
    void* own = *reinterpret_cast<void**>(static_cast<uint8_t*>(border) + kBorderMenu);
    if (!window || !own)
        return;
    for (int t = 0; t < g_toggleCount; ++t) {
        const Toggle& toggle = g_toggles[t];
        if (!toggle.w->view || GameWindow(*toggle.w) != window || g_addedCount >= 8)
            continue;
        alignas(8) uint8_t data[0x40] = {};
        VariantInt(data, -1);
        const GameString label = StdString(toggle.label);
        void* item = MenuAppend(own, data, &label, -1, nullptr);
        VariantDtor(data);
        if (!item)
            continue;
        ItemMakeBoolean(item, true);
        ItemCheck(item, toggle.get());
        g_added[g_addedCount++] = {own, item, t};
        Log("[dock] menu: \"%s\" %s (pin %d)", toggle.label, toggle.get() ? "ticked" : "not ticked", PinState(border) ? 1 : 0);
    }
}

void __fastcall Hook_MenuClosed(void* border, void* /*edx*/, void* menu)
{
    void* own = border ? *reinterpret_cast<void**>(static_cast<uint8_t*>(border) + kBorderMenu) : nullptr;
    for (int i = 0; i < g_addedCount;) {
        if (g_added[i].menu != own) {
            ++i;
            continue;
        }
        void* item = g_added[i].item;
        if (InMenu(own, item)) // (as the game deletes its own entries here)
            reinterpret_cast<DeletingDtorFn>((*static_cast<void***>(item))[0])(item, 1);
        g_added[i] = g_added[--g_addedCount];
    }
    g_closedOriginal(border, menu);
}

void __fastcall Hook_MenuActivate(void* menu, void* /*edx*/)
{
    if (g_addedCount > 0) {
        void* item = MenuHighlighted(menu);
        for (int i = 0; item && i < g_addedCount; ++i)
            if (g_added[i].menu == menu && g_added[i].item == item) {
                const Toggle& toggle = g_toggles[g_added[i].toggle];
                toggle.set(!toggle.get());
                break;
            }
    }
    g_activateOriginal(menu);
}

bool HookMenu()
{
    if (g_menuHooked)
        return g_menuOk;
    g_menuHooked = true;
    const char* gui = "GUI.dll";
    void *opening = nullptr, *closed = nullptr, *activate = nullptr;
    bool ok = Resolve(opening, gui, "?SlotIconMenuOpening@WndBorder@@AAEXPAVPopupMenu_c@@@Z");
    ok &= Resolve(closed, gui, "?SlotIconMenuClosed@WndBorder@@AAEXPAVPopupMenu_c@@@Z");
    ok &= Resolve(activate, gui, "?ActivateHighlightedItem@PopupMenu_c@@QAEXXZ");
    ok &= Resolve(MenuAppend, gui,
                  "?AppendMenuEntry@PopupMenu_c@@QAEPAVPopupMenuItem_c@@ABVVariant@@ABV?$basic_string@DU?$char_traits@D@std@@V?$"
                  "allocator@D@2@@std@@HPAV1@@Z");
    ok &= Resolve(ItemMakeBoolean, gui, "?MakeBoolean@PopupMenuItem_c@@QAEX_N@Z");
    ok &= Resolve(ItemCheck, gui, "?Check@PopupMenuItem_c@@QAEX_N@Z");
    ok &= Resolve(MenuHighlighted, gui, "?GetHighlightedItem@PopupMenu_c@@QAEPAVPopupMenuItem_c@@XZ");
    ok &= Resolve(MenuItemCount, gui, "?GetItemCount@PopupMenu_c@@QBEHXZ");
    ok &= Resolve(MenuItemAt, gui, "?GetMenuItem@PopupMenu_c@@QAEPAVPopupMenuItem_c@@H@Z");
    ok &= Resolve(PinState, gui, "?GetPinButtonState@WndBorder@@QBE_NXZ");
    ok &= Resolve(VariantInt, "Utils.dll", "??0Variant@@QAE@H@Z");
    ok &= Resolve(VariantDtor, "Utils.dll", "??1Variant@@QAE@XZ");
    ok = ok && InstallHook("window menu opening", opening, &Hook_MenuOpening, &g_openingOriginal) &&
         InstallHook("window menu closed", closed, &Hook_MenuClosed, &g_closedOriginal) &&
         InstallHook("menu entry chosen", activate, &Hook_MenuActivate, &g_activateOriginal);
    g_menuOk = ok;
    return ok;
}

} // namespace

namespace {

constexpr DWORD kSettleMs = 3000; // in game this long: the interface is made and the character's settings are read
constexpr DWORD kClosedMs = 1500; // gone this long while in game: the player closed it

void Save(Kept& k, bool open)
{
    k.want = open;
    k.goneAt = 0;
    WritePrivateProfileStringW(k.section, L"Shown", open ? L"1" : L"0", ConfigPath().c_str());
}

} // namespace

void Toggle(Kept& k)
{
    if (k.alive()) {
        k.close();
        Save(k, false);
        return;
    }
    k.open();
    if (k.alive())
        Save(k, true);
}

void Tick(Kept& k)
{
    const DWORD now = std::max<DWORD>(GetTickCount(), 1);
    if (!gui::InGame()) {
        k.inAt = k.goneAt = 0;
        return;
    }
    if (!k.inAt)
        k.inAt = now;
    if (now - k.inAt < kSettleMs)
        return;
    const bool alive = k.alive();
    if (k.epoch != CharacterEpoch()) { // another character: as it left it
        k.epoch = CharacterEpoch();
        k.want = ConfigReadInt(k.section, L"Shown", 0) != 0;
        k.goneAt = 0;
        if (k.want && !alive)
            k.open();
        else if (!k.want && alive)
            k.close();
        return;
    }
    if (!k.want || alive) {
        k.goneAt = 0;
        return;
    }
    if (now - k.inAt < kSettleMs + 500) { // back in as the same character
        k.open();
        return;
    }
    if (!k.goneAt)
        k.goneAt = now;
    else if (now - k.goneAt >= kClosedMs)
        Save(k, false);
}

void AddMenuToggle(Window& w, const char* label, bool (*get)(), void (*set)(bool))
{
    if (!g_ok || !get || !set || g_toggleCount >= 4 || !HookMenu())
        return;
    g_toggles[g_toggleCount++] = {&w, label, get, set};
}

void AddChild(void* parent, void* child)
{
    void** vt = *static_cast<void***>(parent);
    reinterpret_cast<AddChildFn>(vt[kAddChildSlot])(parent, child, false);
}

void* MakeSpacer(const char* name, float w, float h)
{
    if (!g_ok)
        return nullptr;
    void* s = CrtNew(kAlloc);
    if (!s)
        return nullptr;
    std::memset(s, 0, kAlloc);
    const GameString n = StdString(name);
    const gui::Point size{w, h};
    SpacerCtor(s, &n, 0.0f, &size, &size);
    return s;
}

void* MakeSpacer(const char* name, float minW, float minH, float maxW, float maxH)
{
    if (!g_ok)
        return nullptr;
    void* s = CrtNew(kAlloc);
    if (!s)
        return nullptr;
    std::memset(s, 0, kAlloc);
    const GameString n = StdString(name);
    const gui::Point least{minW, minH}, most{maxW, maxH};
    SpacerCtor(s, &n, 1.0f, &least, &most); // (a weight: the room the window gets goes to it)
    return s;
}

void* MakeRow()
{
    return g_ok ? NewLaidOut(HLayoutCtor) : nullptr;
}

void* MakeColumn()
{
    return g_ok ? NewLaidOut(VLayoutCtor) : nullptr;
}

} // namespace prk::dock
