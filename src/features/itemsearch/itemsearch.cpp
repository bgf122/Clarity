// The item search window and the quality level slider (see itemsearch.h; the items themselves: is_data).
//
// The item window is GUI.dll's InfoView_c (a DockableView_c, "info_window"), made and deleted by GUIModuleActivator_c,
// which keeps a weak pointer to it (+0xE58). It shows URLs (gui::ShowInfoUrl; handler GUI 0x100EE05C), the last one at
// +0x1A0: "itemref://<low>/<high>/<ql>" is an item between two records (the game makes a passing one,
// N3Msg_CreateDummyItemID, and works out what it does at that QL), "itemid://<type>/<instance>" one that's there. The
// slider shows the item at another QL by such an itemref, so the text is all the game's own.
//
// Back / Forward go through a list of the pages shown (a std::list, each with its URL at +8). A page whose URL is the
// current one's only replaces its text (GUI 0x100EDA84), so the slider gives the current one the new URL first: a drag
// isn't a hundred steps back.
#include "itemsearch.h"

#include "is_data.h"
#include "is_paint.h"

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
#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace prk::itemsearch {

namespace {

struct GameString { // VS2010 std::string
    union {
        char buf[16];
        const char* ptr;
    };
    uint32_t size, cap, alloc;
};

GameString Borrow(const std::string& s) // (s outlives it)
{
    GameString g{};
    if (s.size() < 16) {
        std::copy(s.begin(), s.end(), g.buf);
        g.cap = 15;
    } else {
        g.ptr = s.c_str();
        g.cap = static_cast<uint32_t>(s.size());
    }
    g.size = static_cast<uint32_t>(s.size());
    return g;
}

std::string Read(const void* string)
{
    const auto* g = static_cast<const GameString*>(string);
    if (g->size > 4096 || g->cap < g->size) // (a whole page can be a text:// URL: not one of an item)
        return {};
    return std::string(g->cap >= 16 ? g->ptr : g->buf, g->size);
}

template <typename T>
T At(const void* p, int offset)
{
    return *reinterpret_cast<const T*>(static_cast<const uint8_t*>(p) + offset);
}

bool g_debug = false;
constexpr uint32_t kRdbItem = 1000020; // the Identity type of an item's record

// --- the items ----------------------------------------------------------------------------------------------------

// Read once, on a thread of its own, when they're first needed.
enum Load { kNotYet, kLoading, kReady, kFailed };
std::atomic<int> g_load{kNotYet};
Index g_index;       // the thread's until kReady, then read only
std::string g_error; // likewise until kFailed

DWORD WINAPI LoadThread(void*)
{
    const double from = perf::Now();
    g_error = g_index.Load(ModuleDir() + L"cd_image\\rdb.db");
    if (g_error.empty())
        Log("[items] %u items (%u families) read in %.0f ms", static_cast<unsigned>(g_index.items.size()), static_cast<unsigned>(g_index.families.size()),
            perf::Now() - from);
    else
        Log("[items] not read: %s", g_error.c_str());
    g_load = g_error.empty() ? kReady : kFailed;
    return 0;
}

bool Ready()
{
    int before = kNotYet;
    if (g_load.compare_exchange_strong(before, kLoading)) {
        HANDLE thread = CreateThread(nullptr, 0, &LoadThread, nullptr, 0, nullptr);
        if (thread) {
            SetThreadPriority(thread, THREAD_PRIORITY_BELOW_NORMAL);
            CloseHandle(thread);
        } else {
            g_error = "no thread";
            g_load = kFailed;
        }
    }
    return g_load == kReady;
}

const Item& ItemOf(int i)
{
    return g_index.items[static_cast<size_t>(i)];
}

std::string UrlOf(const Step& s)
{
    return "itemref://" + std::to_string(s.low) + "/" + std::to_string(s.high) + "/" + std::to_string(s.ql);
}

std::wstring Wide(const std::string& s)
{
    std::wstring w(s.size(), L'\0');
    const int n = s.empty() ? 0 : MultiByteToWideChar(1252, 0, s.data(), static_cast<int>(s.size()), w.data(), static_cast<int>(w.size()));
    w.resize(static_cast<size_t>(std::max(0, n)));
    return w;
}

// --- the item window ----------------------------------------------------------------------------------------------

using InstanceFn = void*(__cdecl*)();
using AssignFn = void*(__thiscall*)(void* string, const GameString* from, uint32_t at, uint32_t count);
using ParentFn = void*(__thiscall*)(const void* view);
using VisibleFn = bool(__thiscall*)(const void* view, bool);
using ScrollOffsetFn = void*(__thiscall*)(const void* view, gui::Point* out);

InstanceFn ControlCenter;
ParentFn ViewParent, ViewWindow;
VisibleFn ViewVisible;
ScrollOffsetFn ScrollOffset;
AssignFn StringAssign;          // GUI.dll's own std::string::assign
uint8_t* const* g_page = nullptr; // -> the page shown, in the list Back and Forward go through
uint8_t* const* g_pages = nullptr; // -> that list's end

constexpr int kCcActivator = 0x1A0;  // ControlCenterModule_c: GUIModuleActivator_c
constexpr int kActivatorInfo = 0xE58; // its WeakPointer_c<DockableView_c> to the InfoView_c
constexpr int kInfoUrl = 0x1A0, kInfoText = 0x1BC, kInfoBack = 0x1C0; // InfoView_c: the URL, the TextView_c, the Back button
constexpr int kTextRenderer = 0x1C8; // TextView_c: its TextRenderer_c
constexpr int kScrollToSlot = 0xE8 / 4; // View's virtual ScrollTo(float, float, bool)

void* InfoView()
{
    void* cc = ControlCenter ? ControlCenter() : nullptr;
    void* activator = cc ? At<void*>(cc, kCcActivator) : nullptr;
    if (!activator || !gui::IsClass(activator, ".?AVGUIModuleActivator_c@@"))
        return nullptr;
    const uint8_t* monitor = static_cast<const uint8_t*>(activator) + kActivatorInfo;
    if (At<int>(monitor, 0x10) == 0)
        return nullptr;
    void* const* head = At<void* const*>(monitor, 0x0C);
    const void* first = head ? head[0] : nullptr;
    uint8_t* base = first ? At<uint8_t*>(first, 8) : nullptr;
    void* view = base ? base - 8 : nullptr;
    return view && gui::IsClass(view, ".?AVInfoView_c@@") ? view : nullptr;
}

struct Slider {
    dock::Window win;        // the InfoView_c the slider is in
    void* spacer = nullptr;
    float k = 1.0f;          // GUI units a pixel, when it was made
    bool shown = false;
    gui::Surface surf{"item quality slider", 1024, 64};
    gfx::Canvas last;

    std::string url;         // the page's, as last seen
    int family = -1;         // of the item it shows; -1: none, or it's there at one QL only
    std::string from;        // the page the slider started from (an item that's there, say), at
    int fromQl = 0;          // this QL: back at it, that page again
    int asked = 0;           // the QL to show (not yet shown while dragging)
    DWORD shownAt = 0;
    paint::Slider view;
};
Slider g_slider;

// The family and QL a page's URL is about. False: not an item, or one Clarity doesn't know.
bool ItemOfUrl(const std::string& url, int* family, int* ql)
{
    uint32_t low = 0, high = 0, type = 0, instance = 0;
    *ql = 0;
    if (sscanf_s(url.c_str(), "itemref://%u/%u/%d", &low, &high, ql) != 3) {
        if (sscanf_s(url.c_str(), "itemid://%u/%u", &type, &instance) != 2 && sscanf_s(url.c_str(), "shopitemid://%u/%u", &type, &instance) != 2)
            return false;
        if (type == kRdbItem) {
            low = high = instance;
        } else {
            // An item that's there: its two records and its QL (stats 702, 703, 701).
            const game::Identity id{type, instance};
            const int a = n3::GetSkill(id, 702), b = n3::GetSkill(id, 703), q = n3::GetSkill(id, 701);
            if (g_debug)
                Log("[items] %s: records %d / %d, QL %d", url.c_str(), a, b, q);
            if (a <= 0 || a == n3::kNoValue)
                return false;
            low = static_cast<uint32_t>(a);
            high = b > 0 && b != n3::kNoValue ? static_cast<uint32_t>(b) : low;
            *ql = q > 0 && q != n3::kNoValue ? q : 0;
        }
    }
    int item = g_index.Find(low);
    if (item < 0)
        item = g_index.Find(high);
    if (item < 0)
        return false;
    *family = ItemOf(item).family;
    if (*ql <= 0)
        *ql = ItemOf(item).ql;
    return true;
}

bool ItemUrl(const std::string& url)
{
    return url.compare(0, 10, "itemref://") == 0 || url.compare(0, 9, "itemid://") == 0 || url.compare(0, 13, "shopitemid://") == 0;
}

bool SliderAlive()
{
    Slider& s = g_slider;
    if (!s.win.view)
        return false;
    if (!dock::Alive(s.win)) { // (deleted with its window, the slider with it)
        gui::Forget(s.surf);
        void* monitor = s.win.monitor;
        s = Slider{};
        s.win.monitor = monitor;
        return false;
    }
    return true;
}

void PaintSlider()
{
    Slider& s = g_slider;
    if (!s.spacer || !s.shown)
        return;
    const int w = std::min(static_cast<int>(gui::ViewSize(s.spacer).x / s.k + 0.01f), paint::kSliderMaxW);
    if (w < paint::kSliderMinW / 2) // (not laid out yet)
        return;
    s.view.ql = s.asked;
    const std::string state = std::to_string(w) + "," + std::to_string(s.family) + "," + std::to_string(s.view.ql) + "," + std::to_string(s.view.hover) + "," +
                              std::to_string(s.view.dragging);
    if (state == s.surf.drawn || !gui::AttachPainted(s.surf, s.spacer, w, paint::kSliderH, s.k))
        return;
    gfx::Canvas c;
    c.Reset(s.surf.w, s.surf.h);
    paint::PaintSlider(c, s.view);
    gui::UploadChanged(s.surf, std::move(c), s.last);
    s.surf.drawn = state;
}

// Under the text and the Back / Forward buttons: the last one in the view they're in (Views/InfoView.xml's vertical one).
bool AddSlider()
{
    Slider& s = g_slider;
    void* back = At<void*>(s.win.view, kInfoBack);
    void* row = back ? ViewParent(back) : nullptr;
    void* column = row ? ViewParent(row) : nullptr;
    HWND hwnd = game::GameWindow();
    if (!column || column == s.win.view || !hwnd)
        return false;
    gui::Point screen{};
    s.k = gui::GuiPerPx(hwnd, &screen);
    constexpr float kNoLimit = 10000.0f;
    s.spacer = dock::MakeSpacer("clarity_item_quality", paint::kSliderMinW * s.k, paint::kSliderH * s.k, kNoLimit, paint::kSliderH * s.k);
    if (!s.spacer)
        return false;
    dock::AddChild(column, s.spacer);
    s.shown = true;
    Log("[items] quality slider added to the item window");
    return true;
}

void ShowSlider(bool show)
{
    Slider& s = g_slider;
    if (show && !s.spacer && !AddSlider())
        return;
    if (!s.spacer || s.shown == show)
        return;
    s.shown = show;
    gui::ViewSetFlags(s.spacer, gui::ViewFlags(s.spacer) | gui::kViewCollapse); // (hidden, it gives up its room)
    gui::ViewShow(s.spacer, show);
}

// What the item window shows now: the slider follows it.
void UpdateSlider()
{
    Slider& s = g_slider;
    if (!SliderAlive()) {
        void* view = InfoView();
        if (!view || !dock::Watch(s.win, view))
            return;
    }
    const std::string url = Read(static_cast<const uint8_t*>(s.win.view) + kInfoUrl);
    if (url != s.url) {
        const bool item = ItemUrl(url);
        if (item && !Ready()) {
            ShowSlider(false);
            return; // (looked at again once they're read)
        }
        s.url = url;
        s.view.dragging = false;
        int family = -1, ql = 0;
        const bool known = item && ItemOfUrl(url, &family, &ql) && g_index.Lowest(family) < g_index.Highest(family);
        s.family = known ? family : -1;
        if (known) {
            s.from = url;
            s.fromQl = ql;
            s.asked = ql;
            s.view.lo = g_index.Lowest(family);
            s.view.hi = g_index.Highest(family);
            s.view.marks.clear();
            const std::string* name = nullptr;
            for (const int i : g_index.families[static_cast<size_t>(family)]) {
                if (name && *name != ItemOf(i).lower)
                    s.view.marks.push_back(ItemOf(i).ql);
                name = &ItemOf(i).lower;
            }
        }
        ShowSlider(known);
    }
    PaintSlider();
}

// The page in the item window at the asked QL.
void ShowAsked()
{
    Slider& s = g_slider;
    const std::string url = s.asked == s.fromQl ? s.from : UrlOf(g_index.At(s.family, s.asked));
    if (url == s.url || !SliderAlive())
        return;
    perf::Slow slow("item at another QL");
    if (g_page && *g_page && *g_page != *g_pages && Read(*g_page + 8) == s.url) {
        const GameString to = Borrow(url);
        StringAssign(*g_page + 8, &to, 0, 0xFFFFFFFF);
    }
    // The text stays where it's scrolled to.
    void* text = At<void*>(s.win.view, kInfoText);
    void* renderer = text ? At<void*>(text, kTextRenderer) : nullptr;
    gui::Point at{};
    if (renderer)
        ScrollOffset(renderer, &at);
    s.url = url; // (UpdateSlider: not another item)
    s.shownAt = GetTickCount();
    gui::ShowInfoUrl(url);
    if (!SliderAlive())
        return;
    if (renderer && renderer == At<void*>(At<void*>(s.win.view, kInfoText), kTextRenderer) && at.y != 0.0f)
        reinterpret_cast<void(__thiscall*)(void*, float, float, bool)>((*static_cast<void***>(renderer))[kScrollToSlot])(renderer, at.x, at.y, true);
}

constexpr DWORD kPageEveryMs = 60; // while dragging

void Ask(int ql, int towards, bool now)
{
    Slider& s = g_slider;
    s.asked = g_index.Snap(s.family, ql, towards);
    PaintSlider();
    if (now || GetTickCount() - s.shownAt >= kPageEveryMs)
        ShowAsked();
}

float GuiPerPixel()
{
    gui::Point screen{};
    HWND hwnd = game::GameWindow();
    return hwnd ? gui::GuiPerPx(hwnd, &screen) : 1.0f;
}

// Whether the mouse (client pixels) is on the view, its window under the mouse and nothing it's in cutting it off there;
// *x, *y: where, in pixels from its top left (also when it isn't on it).
bool Over(void* view, float k, int mx, int my, int* x, int* y)
{
    void* wc = gui::WindowController();
    void* window = view ? ViewWindow(view) : nullptr;
    if (!wc || !window)
        return false;
    const float g = GuiPerPixel(), gx = mx * g, gy = my * g;
    const gui::Point at = gui::ViewToScreen(view, gui::Point{0.0f, 0.0f});
    *x = static_cast<int>((gx - at.x) / k);
    *y = static_cast<int>((gy - at.y) / k);
    if (!gui::WindowVisible(window) || gui::MouseWindow(wc) != window || !ViewVisible(view, false))
        return false;
    for (int i = 0; view && i < 64; ++i, view = ViewParent(view)) {
        const gui::Point tl = gui::ViewToScreen(view, gui::Point{0.0f, 0.0f});
        const gui::Point size = gui::ViewSize(view);
        if (gx < tl.x || gy < tl.y || gx >= tl.x + size.x || gy >= tl.y + size.y)
            return false;
    }
    return true;
}

bool g_swallowUp = false;

// True: the slider's, the game doesn't get it.
bool SliderMouse(UINT msg, WPARAM wp, POINT pt)
{
    Slider& s = g_slider;
    if (!SliderAlive() || !s.spacer || !s.shown || s.family < 0 || s.surf.w <= 0)
        return false;
    int x = 0, y = 0;
    const bool over = Over(s.spacer, s.k, pt.x, pt.y, &x, &y);
    if (s.view.dragging) {
        if (msg == WM_LBUTTONUP || !(wp & MK_LBUTTON)) { // (let go outside the game's window, too)
            s.view.dragging = false;
            ShowAsked();
            PaintSlider();
            return false; // (g_swallowUp takes the release)
        }
        if (msg == WM_MOUSEMOVE)
            Ask(paint::QlAt(x, s.surf.w, s.view.lo, s.view.hi), 0, false);
        return msg == WM_MOUSEMOVE;
    }
    const int part = over ? paint::SliderAt(x, y, s.surf.w) : paint::kNothing;
    if (msg == WM_MOUSEMOVE) {
        if (std::exchange(s.view.hover, part) != part)
            PaintSlider();
        return false;
    }
    if (!over || msg == WM_LBUTTONUP)
        return false;
    if (msg == WM_MOUSEWHEEL) {
        const int by = GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 1 : -1;
        Ask(s.asked + by, by, true);
        return true;
    }
    // A press.
    if (part == paint::kLess || part == paint::kMore) {
        const int by = part == paint::kMore ? 1 : -1;
        Ask(s.asked + by, by, true);
    } else if (part == paint::kTrack) {
        s.view.dragging = true;
        Ask(paint::QlAt(x, s.surf.w, s.view.lo, s.view.hi), 0, true);
    } else {
        return false;
    }
    g_swallowUp = true;
    return true;
}

// --- the search window (as the friends list's) --------------------------------------------------------------------

constexpr char kIdentity[] = "clarity_item_search", kDockName[] = "ClarityItemSearch", kTitle[] = "Item Search";
constexpr float kInputW = 230.0f; // GUI units

struct Icon { // the game's image of an icon, on the list
    int id = 0;
    void* image = nullptr;
    gui::Rect source{};
};

struct Window {
    dock::Window win;
    void* label = nullptr;
    void* input = nullptr;
    void* content = nullptr; // the painted list
    float k = 1.0f;          // GUI units a pixel, when it was made
    gui::Surface labelSurf{"item search label", 64, 32};
    gui::Surface surf{"item search", 1024, 1024};
    gfx::Canvas last;
    std::vector<Icon> icons;
    std::string iconsFor;

    std::string text;      // what was searched for
    bool searched = false; // (with the items read)
    std::vector<Hit> hits;
    unsigned version = 0; // counts the searches
    int first = 0, hover = paint::kNone;
};
Window g_win;

bool Alive()
{
    if (!g_win.win.view)
        return false;
    if (!dock::Alive(g_win.win)) {
        gui::Forget(g_win.labelSurf); // (the views owned the textures and the icons)
        gui::Forget(g_win.surf);
        void* monitor = g_win.win.monitor;
        g_win = Window{};
        g_win.win.monitor = monitor;
        return false;
    }
    return true;
}

uint32_t RarityRgb(const Item& item)
{
    static std::map<int, uint32_t> colours; // (one item of each rarity asked)
    const auto it = colours.find(item.rarity);
    if (it != colours.end())
        return it->second;
    const uint32_t rgb = n3::RarityRgb({kRdbItem, item.id});
    return colours[item.rarity] = rgb ? rgb : 0xF0F2F4;
}

// The icons of the rows shown, half size; those still shown are moved, not loaded again.
void PlaceIcons(int places)
{
    Window& m = g_win;
    std::string want;
    for (int i = 0; i < places; ++i)
        want += std::to_string(ItemOf(m.hits[static_cast<size_t>(m.first + i)].item).icon) + ",";
    if (want == m.iconsFor)
        return;
    m.iconsFor = want;
    perf::Slow slow("item search icons");
    std::vector<Icon> had = std::move(m.icons);
    m.icons.clear();
    for (int i = 0; i < places; ++i) {
        const int id = ItemOf(m.hits[static_cast<size_t>(m.first + i)].item).icon;
        if (id <= 0)
            continue;
        const RECT r = paint::IconRect(i);
        const gui::Rect to{r.left * m.k, r.top * m.k, r.right * m.k - 1.0f, r.bottom * m.k - 1.0f};
        const auto it = std::find_if(had.begin(), had.end(), [id](const Icon& h) { return h.id == id; });
        if (it != had.end()) {
            gui::SetImageFrames(it->image, it->source, to);
            m.icons.push_back(*it);
            had.erase(it);
        } else if (void* image = gui::LoadImage(id, true)) {
            gui::AttachImage(m.content, image, to);
            m.icons.push_back({id, image, gui::ImageSource(image)});
        }
    }
    for (const Icon& h : had)
        gui::DestroyImage(m.content, h.image);
}

void Search()
{
    Window& m = g_win;
    const bool ready = Ready();
    const std::string text = dock::InputText(m.input);
    if (text == m.text && ready == m.searched)
        return;
    perf::Slow slow("item search");
    m.text = text;
    m.searched = ready;
    m.hits = ready ? g_index.Search(text) : std::vector<Hit>{};
    m.first = 0;
    ++m.version;
}

void Paint()
{
    Window& m = g_win;
    if (m.labelSurf.drawn.empty() && gui::AttachPainted(m.labelSurf, m.label, paint::kLabelW, paint::kLabelH, m.k)) {
        gfx::Canvas c;
        c.Reset(paint::kLabelW, paint::kLabelH);
        paint::PaintLabel(c);
        gui::Upload(m.labelSurf, c);
        m.labelSurf.drawn = "label";
    }
    const gui::Point size = gui::ViewSize(m.content); // (the size the player gave the window)
    const int w = std::clamp(static_cast<int>(size.x / m.k + 0.5f), paint::kMinW, paint::kMaxW);
    const int h = std::clamp(static_cast<int>(size.y / m.k + 0.5f), paint::Height(paint::kMinRows), paint::Height(paint::kMaxRows));
    const int count = static_cast<int>(m.hits.size());
    m.first = std::clamp(m.first, 0, std::max(0, count - paint::RowsIn(h)));
    const int places = std::min(paint::RowsIn(h), count - m.first), load = g_load;
    const std::string state = std::to_string(w) + "x" + std::to_string(h) + "," + std::to_string(m.version) + "," + std::to_string(m.first) + "," +
                              std::to_string(m.hover) + "," + std::to_string(load) + "," + std::to_string(g_slider.family);
    if (state == m.surf.drawn || !gui::AttachPainted(m.surf, m.content, w, h, m.k))
        return;
    perf::Slow slow("item search repaint");
    paint::List l;
    l.count = count;
    l.first = m.first;
    l.hover = m.hover;
    if (load == kFailed)
        l.note = L"The game's items couldn't be read (see Clarity.log)";
    else if (load != kReady)
        l.note = L"Reading the game's items...";
    else if (!count)
        l.note = m.text.size() < static_cast<size_t>(kMinQuery) ? L"Type a part of an item's name, or its id" : L"No item with that name";
    for (int i = 0; i < places; ++i) {
        const Item& item = ItemOf(m.hits[static_cast<size_t>(m.first + i)].item);
        l.rows.push_back({Wide(item.name), RarityRgb(item), g_index.Lowest(item.family), g_index.Highest(item.family), item.family == g_slider.family});
    }
    gfx::Canvas c;
    c.Reset(m.surf.w, m.surf.h);
    paint::PaintList(c, l);
    gui::UploadChanged(m.surf, std::move(c), m.last);
    m.surf.drawn = state;
    PlaceIcons(places);
}

void Open()
{
    Ready();
    const float k = GuiPerPixel();
    Window w;
    w.win.monitor = g_win.win.monitor;
    w.k = k;
    void* view = dock::MakeView(w.win, kIdentity, kTitle);
    void* row = dock::MakeRow();
    w.label = dock::MakeSpacer("clarity_item_search_label", paint::kLabelW * k, paint::kLabelH * k);
    w.input = dock::MakeInput(kInputW);
    void* rest = dock::MakeSpacer("clarity_item_search_rest", 1.0f, paint::kLabelH * k, 10000.0f, paint::kLabelH * k);
    w.content = dock::MakeSpacer("clarity_item_search_list", paint::kMinW * k, paint::Height(paint::kMinRows) * k, paint::kMaxW * k,
                                 paint::Height(paint::kMaxRows) * k);
    if (!view || !row || !w.label || !w.input || !rest || !w.content) {
        Log("[items] the window couldn't be made");
        return;
    }
    for (void* v : {w.label, w.input, rest})
        dock::AddChild(row, v);
    dock::AddChild(view, row);
    dock::AddChild(view, w.content);
    if (!dock::Open(w.win, kDockName)) {
        Log("[items] the window couldn't be opened");
        return;
    }
    g_win = std::move(w);
    Paint();
}

bool g_ready = false;
dock::Kept g_kept{L"ItemSearch", &Alive, &Open, [] { dock::Close(g_win.win); }};

// True: the list's, the game doesn't get it.
bool ListMouse(UINT msg, WPARAM wp, POINT pt)
{
    if (!Alive() || g_win.surf.w <= 0)
        return false;
    Window& m = g_win;
    int x = 0, y = 0;
    const bool over = Over(m.content, m.k, pt.x, pt.y, &x, &y);
    const int row = over ? paint::RowAt(x, y, m.surf.w, m.surf.h, static_cast<int>(m.hits.size()), m.first) : paint::kNone;
    if (msg == WM_MOUSEMOVE) {
        if (std::exchange(m.hover, row) != row)
            Paint();
        return false;
    }
    if (over && msg == WM_MOUSEWHEEL) {
        m.first += GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -3 : 3; // (Paint keeps it in the list)
        m.hover = paint::kNone;
        Paint();
        return true;
    }
    if (msg == WM_LBUTTONDOWN && row != paint::kNone) {
        // (the page that's shown, asked for again, closes the item window: not what a double click means)
        static DWORD clickedAt = 0;
        static int clicked = -1;
        const int hit = m.hits[static_cast<size_t>(row)].item;
        const DWORD now = GetTickCount();
        const bool again = hit == clicked && now - clickedAt < GetDoubleClickTime();
        clicked = hit;
        clickedAt = now;
        if (again)
            return false;
        const Item& item = ItemOf(hit);
        const std::string url = UrlOf({item.id, item.id, item.ql});
        if (g_debug)
            Log("[items] \"%s\": %s", item.name.c_str(), url.c_str());
        gui::ShowInfoUrl(url);
        UpdateSlider(); // (with it at once, not on the next tick)
        Paint();
    }
    return false; // (the window still gets the press: to the front)
}

bool g_focusNext = false; // the keyboard to the search field on the next tick

bool OnCommand(const char* line)
{
    std::string cmd(line);
    for (char& c : cmd)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (cmd.substr(0, cmd.find(' ')) != "/items")
        return false;
    Toggle();
    g_focusNext = Alive(); // (again: the chat line is still handling its Enter, and may move the keyboard after this)
    return true;
}

constexpr UINT_PTR kTimerId = 0xC1B8;
bool g_timerSet = false;

bool OnMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, LRESULT* result)
{
    if (!g_timerSet)
        g_timerSet = SetTimer(hwnd, kTimerId, 100, nullptr) != 0;
    switch (msg) {
    case WM_TIMER:
        if (wp != kTimerId)
            return false;
        dock::Tick(g_kept);
        if (gui::InGame()) {
            UpdateSlider();
            if (g_slider.view.dragging)
                ShowAsked();
            if (Alive()) {
                if (std::exchange(g_focusNext, false))
                    dock::FocusInput(g_win.input);
                Search();
                Paint();
            }
        }
        *result = 0;
        return true;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        g_swallowUp = false;
        [[fallthrough]];
    case WM_MOUSEMOVE:
    case WM_MOUSEWHEEL:
    case WM_LBUTTONUP: {
        POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
        if (msg == WM_MOUSEWHEEL)
            ScreenToClient(hwnd, &pt);
        bool taken = SliderMouse(msg, wp, pt);
        if (!taken)
            taken = ListMouse(msg == WM_LBUTTONDBLCLK ? WM_LBUTTONDOWN : msg, wp, pt);
        if (msg == WM_LBUTTONUP && std::exchange(g_swallowUp, false))
            taken = true;
        if (taken)
            *result = 0;
        return taken;
    }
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
        Log("[items] missing export GUI.dll!%s", name);
    return fn != nullptr;
}

} // namespace

void Toggle()
{
    if (!g_ready)
        return;
    dock::Toggle(g_kept);
    if (Alive()) // (only when the player opens it: at login it opens by itself, and they may be running)
        dock::FocusInput(g_win.input);
}

bool Install()
{
    g_debug = ConfigReadInt(L"ItemSearch", L"Debug", 0) != 0;
    bool ok = Resolve(ControlCenter, "?GetInstanceIfAny@ControlCenterModule_c@@SAPAV1@XZ");
    ok &= Resolve(ViewParent, "?GetParent@View@@QBEPAV1@XZ");
    ok &= Resolve(ViewWindow, "?GetWindow@View@@QBEPAVWindow@@XZ");
    ok &= Resolve(ViewVisible, "?IsVisible@View@@QBE_N_N@Z");
    ok &= Resolve(ScrollOffset, "?GetScrollOffset@View@@QBE?AVPoint@@XZ");
    if (!ok || !gui::Init("items") || !dock::InitInput("items") || !chat::Init() || !n3::Init() || !paint::EnsureFonts()) {
        Log("[items] disabled");
        return false;
    }
    if (uint8_t* back = FindUnique(SIG_INFO_BACK, "the item window's Back")) {
        g_page = *reinterpret_cast<uint8_t* const**>(back + kInfoBackPage);
        g_pages = *reinterpret_cast<uint8_t* const**>(back + kInfoBackPages);
        uint8_t* call = back + kInfoBackAssign;
        StringAssign = reinterpret_cast<AssignFn>(call + 5 + *reinterpret_cast<const int32_t*>(call + 1));
    } // (without it the slider works; each QL shown is a page to go back to)
    wndproc::Add(&OnMessage, "item search");
    chat::AddCommandHandler(&OnCommand);
    g_ready = true;
    Log("[items] ready: /items");
    return true;
}

} // namespace prk::itemsearch
