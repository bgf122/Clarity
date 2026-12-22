// The team loot popup (see lootroll.h).
//
// The lines: chat::AddRawListener (the line's HTML, links included), read by lr_parse. A line comes once per chat
// window that shows its group, so the same line within a few seconds is taken once. Only lines from a group whose name
// has "Loot" in it ("Team Loot Messages"), or the game's own info lines, are read: a player can't send in those, so a
// button only ever says what the server offered.
//
// The rows: a painted gui::Surface window each (in front of the other windows), the game's icon of the item on it,
// the time bar repainted on a copy of the row (lr_paint PaintBar) and sent alone (TickRect) when what it shows
// changes. Windows are kept and reused for later rows (slot i shows the i-th row).
//
// Passed by themselves ([Effects] LootPassUpTo, picked in the team window): a new row whose item's rarity (stat 688 of the id the page gives) is
// that or below is taken out before it's shown and its own Pass command said, one at a time (g_passing). The page's colour
// isn't the rarity (it's the title's yellow), so an item without an id or a rarity stays for the player.
//
// The results ("Loot Rolls", as WoW's): one more painted window, every result since the game started, newest first,
// the items' icons on it. At most lp::kResMaxH high: what doesn't fit is hidden (painted cut at the body's edges, the
// icons cut with their source frames) and the mouse wheel over it scrolls (g_listScroll, pixels). Only "/lootroll"
// opens it (again, or the X, closes it); a result doesn't.
#include "lootroll.h"

#include "lr_paint.h"
#include "lr_parse.h"

#include "../../core/chat.h"
#include "../../core/config.h"
#include "../../core/game.h"
#include "../../core/gui.h"
#include "../../core/log.h"
#include "../../core/n3.h"
#include "../../core/perf.h"
#include "../../core/wndproc.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace prk::lootroll {

namespace {

namespace lp = paint;

bool Debug()
{
    return Cfg().effects.debug;
}

bool Enabled()
{
    return Cfg().effects.lootPopup;
}

constexpr uint32_t kRdbItem = 1000020; // an item's Identity type
constexpr int kStatIcon = 79;
constexpr int kStatRarity = 688;
constexpr DWORD kPassEveryMs = 300;    // between passes said by themselves
constexpr int kMaxRows = 8;            // shown at once (more wait their turn)
constexpr int kGap = 4;                // pixels between rows
constexpr int kScrollStep = 44;        // the results list's scroll a wheel step (two roll lines)
constexpr DWORD kSameLineMs = 3000;    // the same line again within this: another chat window printing it
constexpr int kDefaultSeconds = 60;    // a page that doesn't say how long
// The game's item slot (GFX_GUI_MULTILISTVIEW_SLOT_48_CLOSED: AFCM.dll's table of GUI image names, which the active
// GUI's Graphics.uvgi resolves - so it's that GUI's own, e.g. ndGUI's) put under each icon: attached before the icon,
// so the icon is drawn first and the slot fills its clear pixels (gui::AttachImage).
constexpr int kSlotImage = 0x11D;
constexpr unsigned kFrontFlags = (gui::kWindowFlags & ~gui::kWindowBack) | gui::kWindowFront; // over the other windows

std::wstring Widen(const std::string& s) // the game's text is Latin-1
{
    std::wstring w;
    w.reserve(s.size());
    for (char c : s)
        w += static_cast<wchar_t>(static_cast<unsigned char>(c));
    return w;
}

bool ContainsNoCase(const std::string& s, const char* what)
{
    std::string a = s, b = what;
    for (char& c : a)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (char& c : b)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return a.find(b) != std::string::npos;
}

int IconOfIds(uint32_t low, uint32_t high)
{
    const uint32_t id = low ? low : high;
    if (!id)
        return 0;
    const int icon = n3::GetSkill(game::Identity{kRdbItem, id}, kStatIcon);
    return icon != n3::kNoValue && icon > 0 ? icon : 0;
}

// The item's name colour: the game's for its rarity, else (no id) the page's; 0 = none.
uint32_t NameColour(uint32_t low, uint32_t high, uint32_t pageRgb)
{
    const uint32_t id = low ? low : high;
    const uint32_t rgb = id ? n3::RarityRgb(game::Identity{kRdbItem, id}) : 0;
    return rgb ? rgb | 0xFF000000u : pageRgb;
}

// The item's rarity (1-5, see lr_parse); 0 if the game doesn't say.
int RarityOf(const Item& item)
{
    const uint32_t id = item.lowId ? item.lowId : item.highId;
    if (!id)
        return 0;
    const int v = n3::GetSkill(game::Identity{kRdbItem, id}, kStatRarity);
    return v >= 1 && v <= kRarities ? v : 0;
}

// "QL 1 Nanobot Infusion Device" -> 1, "Nanobot Infusion Device".
void SplitQl(const std::string& text, int* ql, std::string* name)
{
    *ql = 0;
    *name = text;
    if (text.rfind("QL ", 0) == 0) {
        size_t i = 3;
        int v = 0;
        while (i < text.size() && text[i] >= '0' && text[i] <= '9')
            v = v * 10 + (text[i++] - '0');
        if (i > 3 && i < text.size() && text[i] == ' ') {
            *ql = v;
            *name = text.substr(i + 1);
        }
    }
}

// --- the rows ---------------------------------------------------------------------------------------------------

struct Row {
    uint32_t serial = 0;
    Item item;
    bool nodrop = false, test = false;
    DWORD start = 0, totalMs = 0;
    bool done = false;
    bool sorted = false; // looked at for passing by itself (SortNew)
    int passChoice = -1; // in g_passing: its Pass choice
};
std::vector<Row> g_rows; // oldest first
std::deque<Row> g_passing; // to be passed by themselves, never shown
DWORD g_passedAt = 0;
uint32_t g_serial = 0;

// What an offer said about an item (its ids and colour), for its result (which names it only).
struct Known {
    uint32_t lowId = 0, highId = 0, rgb = 0;
};
std::map<std::string, Known> g_known; // by the item's text

// A window a row is shown in.
struct Slot {
    gui::Surface surf{"loot row", 512, 128};
    uint32_t serial = 0;      // the row it was painted for
    std::string baseState;    // what the row shows (which row, its icon)
    std::string choiceState;  // what its choices show (hover, pressed)
    std::string tickState;    // what the bar shows
    gfx::Canvas clean;        // the row without its choices (a hover paints them again over a copy of their part)
    gfx::Canvas shown;        // what was last sent
    void* icon = nullptr;
    void* slotImage = nullptr; // the game's item slot under it
    void* iconWindow = nullptr;
    uint32_t iconFor = 0;     // the row's serial the icon is for
};
std::vector<std::unique_ptr<Slot>> g_slots;

// The part `r` of `from` into `to` (same size).
void CopyPart(const gfx::Canvas& from, gfx::Canvas& to, const RECT& r)
{
    for (int y = std::max(0, static_cast<int>(r.top)); y < std::min(to.h, static_cast<int>(r.bottom)); ++y) {
        const size_t at = (static_cast<size_t>(y) * to.w + std::max(0, static_cast<int>(r.left))) * 4;
        const size_t n = static_cast<size_t>(std::max(0, std::min(to.w, static_cast<int>(r.right)) - std::max(0, static_cast<int>(r.left)))) * 4;
        std::copy(from.px.begin() + static_cast<std::ptrdiff_t>(at), from.px.begin() + static_cast<std::ptrdiff_t>(at + n),
                  to.px.begin() + static_cast<std::ptrdiff_t>(at));
    }
}

void Grow(RECT& u, const RECT& r)
{
    if (r.right <= r.left)
        return;
    if (u.right <= u.left) {
        u = r;
        return;
    }
    u.left = std::min(u.left, r.left), u.top = std::min(u.top, r.top);
    u.right = std::max(u.right, r.right), u.bottom = std::max(u.bottom, r.bottom);
}

// The game's slot under an icon, then the icon (in that order: the icon is drawn first). Both null if there's no icon.
// An image at r (pixels) in the view, cut to the rows of `clip` (the part outside isn't shown); false if none is in it.
bool AttachClipped(void* view, void* img, const RECT& r, const RECT* clip, float k)
{
    const int top = clip ? std::max(r.top, clip->top) : r.top, bottom = clip ? std::min(r.bottom, clip->bottom) : r.bottom;
    if (bottom <= top)
        return false;
    gui::AttachImage(view, img, gui::Rect{r.left * k, top * k, r.right * k - 1.0f, bottom * k - 1.0f});
    if (top != r.top || bottom != r.bottom) { // the same rows of the image
        const gui::Rect src = gui::ImageSource(img);
        const float sh = src.bottom - src.top + 1.0f, rh = static_cast<float>(r.bottom - r.top);
        gui::SetImageFrames(img, gui::Rect{src.left, src.top + (top - r.top) * sh / rh, src.right, src.top + (bottom - r.top) * sh / rh - 1.0f},
                            gui::Rect{r.left * k, top * k, r.right * k - 1.0f, bottom * k - 1.0f});
    }
    return true;
}

void AttachIcon(void* view, int icon, const RECT& ir, float k, void** slotOut, void** iconOut, const RECT* clip = nullptr)
{
    *slotOut = *iconOut = nullptr;
    if (icon <= 0)
        return;
    void* img = gui::LoadImage(icon, true);
    if (!img)
        return;
    if (void* slot = gui::LoadImage(kSlotImage, false)) {
        if (AttachClipped(view, slot, lp::SlotRect(ir), clip, k))
            *slotOut = slot;
        else
            gui::DestroyImage(nullptr, slot);
    }
    if (AttachClipped(view, img, ir, clip, k))
        *iconOut = img;
    else
        gui::DestroyImage(nullptr, img);
}

uint32_t g_hoverSerial = 0; // the row under the mouse (its serial) and its button there
int g_hoverButton = -1;
uint32_t g_pressSerial = 0;
int g_pressButton = -1;
enum Drag { kNoDrag, kDragStack, kDragList } g_drag = kNoDrag;
POINT g_dragFrom{};
float g_dragX = 0.0f, g_dragY = 0.0f;
float g_x = -1.0f, g_y = -1.0f;   // the stack's top-left, GUI units (-1: the default)
float g_lx = -1.0f, g_ly = -1.0f; // the results list's
bool g_placeRead = false;
int g_placeEpoch = -1; // the character whose places were read (another one's settings loaded: read again)

void ReadPlace()
{
    g_placeRead = true;
    g_placeEpoch = CharacterEpoch();
    g_x = static_cast<float>(ConfigReadInt(L"Effects", L"LootX", -1));
    g_y = static_cast<float>(ConfigReadInt(L"Effects", L"LootY", -1));
    g_lx = static_cast<float>(ConfigReadInt(L"Effects", L"LootListX", -1));
    g_ly = static_cast<float>(ConfigReadInt(L"Effects", L"LootListY", -1));
}

void SavePlace(const wchar_t* keyX, const wchar_t* keyY, float x, float y)
{
    const std::wstring path = ConfigPath();
    wchar_t v[32];
    swprintf_s(v, L"%d", static_cast<int>(std::lround(x)));
    WritePrivateProfileStringW(L"Effects", keyX, v, path.c_str());
    swprintf_s(v, L"%d", static_cast<int>(std::lround(y)));
    WritePrivateProfileStringW(L"Effects", keyY, v, path.c_str());
}

void AddOffer(const Offer& offer, bool test)
{
    const DWORD now = GetTickCount();
    const int seconds = offer.seconds > 0 ? offer.seconds : kDefaultSeconds;
    for (const Item& item : offer.items) {
        // The same item's choices again (a page shown again, or the NODROP choice after its roll): the newer wins.
        for (Row& r : g_rows)
            if (!r.done && r.item.slot == item.slot && !r.item.choices.empty() && !item.choices.empty() &&
                r.item.choices[0].command == item.choices[0].command)
                r.done = true;
        Row row;
        row.serial = ++g_serial;
        row.item = item;
        row.nodrop = offer.nodrop;
        row.test = test;
        row.start = now;
        row.totalMs = static_cast<DWORD>(seconds) * 1000;
        g_rows.push_back(std::move(row));
        if (item.lowId || item.highId || item.rgb) {
            if (g_known.size() > 200)
                g_known.clear();
            g_known[item.text] = Known{item.lowId, item.highId, item.rgb};
        }
    }
}

// --- the results ----------------------------------------------------------------------------------------------------

struct ResultEntry {
    Result result;
    std::string name;
    int ql = 0;
    Known item;
};
std::deque<ResultEntry> g_results; // newest first, every one since the game started
uint32_t g_resultsVersion = 0;
bool g_listOpen = false;
int g_listScroll = 0; // pixels the results are scrolled (the wheel)

void AddResult(const Result& result)
{
    // Its roll is over: the first open roll of that item closes.
    for (Row& r : g_rows)
        if (!r.done && !r.nodrop && (r.item.text == result.item || r.item.name == result.item)) {
            r.done = true;
            break;
        }
    ResultEntry e;
    e.result = result;
    SplitQl(result.item, &e.ql, &e.name);
    if (auto it = g_known.find(result.item); it != g_known.end())
        e.item = it->second;
    g_results.push_front(std::move(e));
    g_listScroll = 0; // (the newest at the top)
    ++g_resultsVersion;
    if (Debug())
        Log("[lootroll] %s won %s (%zu rolls)", result.winner.c_str(), result.item.c_str(), result.rolls.size());
}

std::string g_lastLine;
DWORD g_lastLineAt = 0;

void OnRawLine(const char* html, const char* group, const char* /*sender*/)
{
    if (!Enabled() || !html || !*html)
        return;
    const std::string g = group ? group : "";
    if (!g.empty() && !ContainsNoCase(g, "loot"))
        return;
    const std::string line(html);
    const bool link = ContainsNoCase(line, "chatcmd:") || ContainsNoCase(line, "text://");
    const bool won = line.find(" won ") != std::string::npos;
    if (!link && !won)
        return;
    const DWORD now = GetTickCount();
    if (line == g_lastLine && now - g_lastLineAt < kSameLineMs) // (another chat window)
        return;
    g_lastLine = line;
    g_lastLineAt = now;
    if (Debug())
        Log("[lootroll] line (%s): %s", g.empty() ? "info" : g.c_str(), html);
    Offer offer;
    if (link && ParseOffer(line, &offer)) {
        AddOffer(offer, false);
        if (Debug()) {
            Log("[lootroll] offer \"%s\": %zu items, %d s%s", offer.title.c_str(), offer.items.size(), offer.seconds,
                offer.nodrop ? ", NODROP" : "");
            for (const Item& it : offer.items) {
                std::string choices;
                for (const Choice& c : it.choices)
                    choices += " [" + c.label + "] " + c.command + ";";
                Log("[lootroll]   %s (ids %u/%u, colour %08X):%s", it.text.c_str(), it.lowId, it.highId, it.rgb, choices.c_str());
            }
        }
        return;
    }
    Result result;
    if (won && ParseResult(PlainText(line), &result))
        AddResult(result);
}

// --- painting and placing -------------------------------------------------------------------------------------------

std::vector<std::wstring> Labels(const Row& r)
{
    std::vector<std::wstring> out;
    for (const Choice& c : r.item.choices)
        if (static_cast<int>(out.size()) < lp::kMaxButtons)
            out.push_back(Widen(c.label));
    return out;
}

void HideFrom(size_t first)
{
    for (size_t i = first; i < g_slots.size(); ++i)
        gui::Show(g_slots[i]->surf, false);
}

// The stack's top-left (GUI units), kept on the screen.
void StackPlace(const gui::Point& screen, float k, float* x, float* y)
{
    const float rowW = lp::kW * k, rowH = lp::kH * k;
    *x = std::clamp(g_x >= 0.0f ? g_x : std::round((screen.x - rowW) * 0.5f), 0.0f, std::max(0.0f, screen.x - rowW));
    *y = std::clamp(g_y >= 0.0f ? g_y : std::round(screen.y * 0.58f), 0.0f, std::max(0.0f, screen.y - rowH));
}

void UpdateRows(const gui::Point& screen, float k, DWORD now)
{
    if (g_rows.empty()) {
        HideFrom(0);
        return;
    }
    const float rowH = lp::kH * k, step = (lp::kH + kGap) * k;
    const size_t shown = std::min<size_t>(g_rows.size(), kMaxRows);
    float x, y;
    StackPlace(screen, k, &x, &y);
    while (g_slots.size() < shown) {
        auto s = std::make_unique<Slot>();
        s->surf.flags = kFrontFlags;
        g_slots.push_back(std::move(s));
    }
    for (size_t i = 0; i < shown; ++i) {
        const Row& r = g_rows[i];
        Slot& s = *g_slots[i];
        if (!gui::Ensure(s.surf, lp::kW, lp::kH, k))
            continue;
        if (s.surf.window != s.iconWindow) { // (a new window: the old one's view owned the icon)
            s.icon = s.slotImage = nullptr;
            s.iconFor = 0;
            s.iconWindow = s.surf.window;
            s.baseState.clear();
        }
        gui::MoveTo(s.surf, x, std::min(y + i * step, std::max(0.0f, screen.y - rowH)));
        const bool fresh = !gui::WindowVisible(s.surf.window);
        gui::Show(s.surf, true);
        if (fresh)
            gui::WindowFront(s.surf.window);

        const int icon = IconOfIds(r.item.lowId, r.item.highId);
        const std::vector<std::wstring> labels = Labels(r);
        const int hover = g_hoverSerial == r.serial ? g_hoverButton : -1;
        const int pressed = g_pressSerial == r.serial && hover == g_pressButton ? g_pressButton : -1;
        // Painted whole for a new row; after that a hover or press repaints just the choices (over a copy of the clean
        // row's part there) and the time just the bar, and only what changed is sent (a whole row took ~25 ms).
        lp::RowView v;
        v.name = Widen(r.item.name.empty() ? r.item.text : r.item.name);
        v.ql = r.item.ql;
        v.nameRgb = NameColour(r.item.lowId, r.item.highId, r.item.rgb);
        v.tag = r.nodrop ? L"NODROP" : r.test ? L"TEST" : L"";
        v.buttons = labels;
        v.hover = hover;
        v.pressed = pressed;
        v.hasIcon = icon > 0;
        const std::string baseState = std::to_string(r.serial) + "|" + std::to_string(icon > 0) + "|" + std::to_string(v.nameRgb);
        const std::string choiceState = std::to_string(hover) + "|" + std::to_string(pressed);
        bool whole = false;
        RECT part{0, 0, 0, 0};
        if (baseState != s.baseState || s.shown.w != s.surf.w || s.shown.h != s.surf.h) {
            perf::Slow slow("loot row paint");
            s.clean.Reset(s.surf.w, s.surf.h);
            lp::PaintRowBase(s.clean, v);
            s.shown = s.clean;
            lp::PaintChoices(s.shown, v);
            s.baseState = baseState;
            s.choiceState = choiceState;
            s.tickState.clear();
            whole = true;
        } else if (choiceState != s.choiceState) {
            perf::Slow slow("loot row choices");
            const RECT cr = lp::ChoicesRect(labels);
            CopyPart(s.clean, s.shown, cr);
            lp::PaintChoices(s.shown, v);
            s.choiceState = choiceState;
            Grow(part, cr);
        }
        const DWORD left = r.totalMs - std::min(r.totalMs, now - r.start);
        const float fraction = r.totalMs ? static_cast<float>(left) / r.totalMs : 0.0f;
        const RECT bar = lp::BarRect(labels);
        const std::string tickState = std::to_string(std::lround(fraction * (bar.right - bar.left) * 2.0f));
        if (tickState != s.tickState) {
            lp::PaintBar(s.shown, labels, fraction);
            s.tickState = tickState;
            Grow(part, lp::TickRect(labels));
        }
        if (whole)
            gui::Upload(s.surf, s.shown);
        else if (part.right > part.left)
            gui::Upload(s.surf, s.shown, &part);
        if (s.iconFor != r.serial) {
            for (void* img : {s.icon, s.slotImage})
                if (img)
                    gui::DestroyImage(s.surf.view, img);
            s.iconFor = r.serial;
            AttachIcon(s.surf.view, icon, lp::IconRect(), k, &s.slotImage, &s.icon);
        }
        s.serial = r.serial;
    }
    HideFrom(shown);
}

// --- the results list -----------------------------------------------------------------------------------------------

struct List {
    gui::Surface surf{"loot results", 512, 1024};
    std::string state;
    gfx::Canvas clean, shown; // painted with the X not hovered / what was last sent
    bool closeShown = false;  // the X as sent
    std::vector<void*> icons;
    void* iconWindow = nullptr;
    std::string iconsFor;
};
List g_list;
bool g_closeHover = false;

// Every result kept, newest first, and each one's height on the list: made again only when the results change.
struct AllResults {
    std::vector<lp::ResultView> views;
    std::vector<int> heights;
    int sum = 0;
    uint32_t version = ~0u;
};
AllResults g_all;

const AllResults& AllViews()
{
    if (g_all.version == g_resultsVersion)
        return g_all;
    g_all = AllResults{};
    g_all.version = g_resultsVersion;
    std::vector<lp::ResultView>& out = g_all.views;
    for (const ResultEntry& e : g_results) {
        lp::ResultView v;
        v.name = Widen(e.name);
        v.ql = e.ql;
        v.nameRgb = NameColour(e.item.lowId, e.item.highId, e.item.rgb);
        v.hasIcon = IconOfIds(e.item.lowId, e.item.highId) > 0;
        bool winnerMarked = false;
        for (const RollEntry& r : e.result.rolls) {
            lp::ResultLine l;
            l.who = Widen(r.who);
            l.kind = static_cast<lp::Kind>(r.kind);
            l.value = r.value;
            l.you = r.who == "You";
            if (!winnerMarked && r.who == e.result.winner && (e.result.kind == kOther || r.kind == e.result.kind))
                l.won = winnerMarked = true;
            v.lines.push_back(l);
        }
        if (!winnerMarked) // (no lists in the line: the winner alone)
            v.lines.insert(v.lines.begin(), lp::ResultLine{Widen(e.result.winner), static_cast<lp::Kind>(e.result.kind), e.result.value, true,
                                                           e.result.winner == "You"});
        g_all.heights.push_back(lp::ResultItemHeight(v));
        g_all.sum += g_all.heights.back();
        out.push_back(std::move(v));
    }
    return g_all;
}

void UpdateList(const gui::Point& screen, float k)
{
    if (!g_listOpen) {
        gui::Show(g_list.surf, false);
        return;
    }
    // As high as the results need, at most its most height, the texture and the screen; what doesn't fit is hidden
    // and scrolled to.
    const AllResults& all = AllViews();
    const int chrome = lp::ResultsHeight({}); // (the heading and the bottom margin)
    const int h = std::min({chrome + all.sum, lp::kResMaxH, g_list.surf.texH, static_cast<int>(screen.y / k)});
    g_listScroll = std::clamp(g_listScroll, 0, std::max(0, chrome + all.sum - h));
    g_list.surf.flags = kFrontFlags;
    if (g_list.surf.h != h) // (another size: Ensure resizes it; painted again)
        g_list.state.clear();
    if (!gui::Ensure(g_list.surf, lp::kResW, h, k))
        return;
    if (g_list.surf.window != g_list.iconWindow) {
        g_list.icons.clear(); // (the old window's view owned them)
        g_list.iconsFor.clear();
        g_list.iconWindow = g_list.surf.window;
        g_list.state.clear();
    }
    // Its place: where it was put, else right of the rolls.
    float sx, sy;
    StackPlace(screen, k, &sx, &sy);
    const float w = lp::kResW * k, hh = h * k;
    const float x = std::clamp(g_lx >= 0.0f ? g_lx : sx + (lp::kW + kGap * 2) * k, 0.0f, std::max(0.0f, screen.x - w));
    const float y = std::clamp(g_ly >= 0.0f ? g_ly : sy, 0.0f, std::max(0.0f, screen.y - hh));
    gui::MoveTo(g_list.surf, x, y);
    const bool fresh = !gui::WindowVisible(g_list.surf.window);
    gui::Show(g_list.surf, true);
    if (fresh)
        gui::WindowFront(g_list.surf.window);
    const std::string state = std::to_string(g_resultsVersion) + "|" + std::to_string(g_listScroll) + "|" + std::to_string(h);
    if (state != g_list.state || g_list.shown.w != g_list.surf.w || g_list.shown.h != g_list.surf.h) {
        perf::Slow slow("loot list repaint");
        g_list.clean.Reset(g_list.surf.w, g_list.surf.h);
        lp::PaintResults(g_list.clean, all.views, false, g_listScroll);
        g_list.shown = g_list.clean;
        if (g_closeHover)
            lp::PaintClose(g_list.shown, true);
        g_list.closeShown = g_closeHover;
        gui::Upload(g_list.surf, g_list.shown);
        g_list.state = state;
    } else if (g_closeHover != g_list.closeShown) { // the X alone
        const RECT xr = lp::ResultsCloseRect();
        CopyPart(g_list.clean, g_list.shown, xr);
        if (g_closeHover)
            lp::PaintClose(g_list.shown, true);
        g_list.closeShown = g_closeHover;
        gui::Upload(g_list.surf, g_list.shown, &xr);
    }
    const std::string& iconsFor = state;
    if (iconsFor != g_list.iconsFor) {
        for (void* img : g_list.icons)
            gui::DestroyImage(g_list.surf.view, img);
        g_list.icons.clear();
        g_list.iconsFor = iconsFor;
        const RECT body = lp::ResultsBody(h);
        int top = body.top - g_listScroll; // (each result's top)
        for (size_t i = 0; i < all.views.size() && i < g_results.size() && top < body.bottom; top += all.heights[i++]) {
            if (top + all.heights[i] <= body.top)
                continue;
            void *slot = nullptr, *img = nullptr;
            const ResultEntry& e = g_results[i];
            AttachIcon(g_list.surf.view, IconOfIds(e.item.lowId, e.item.highId), lp::ResultIconRect(top), k, &slot, &img, &body);
            for (void* p : {slot, img})
                if (p)
                    g_list.icons.push_back(p);
        }
    }
}

void Choose(Row& r, int button);

// The new rows: those to pass by themselves go to g_passing before they're ever shown.
void SortNew()
{
    const EffectsConfig& e = Cfg().effects;
    const int upTo = e.teamLoot ? e.lootPassUpTo : 0; // (without the team window's options there'd be nowhere to see it)
    if (upTo <= 0) {
        for (Row& r : g_rows)
            r.sorted = true;
        return;
    }
    for (size_t i = 0; i < g_rows.size();) {
        Row& r = g_rows[i];
        if (r.sorted) {
            ++i;
            continue;
        }
        r.sorted = true;
        const int rarity = RarityOf(r.item);
        r.passChoice = AutoPassChoice(r.item, rarity, upTo);
        Log("[lootroll] %s (id %u): rarity %d, %s", r.item.text.c_str(), r.item.lowId ? r.item.lowId : r.item.highId, rarity,
            r.passChoice >= 0 ? "passed by itself" : "left to you");
        if (r.passChoice < 0) {
            ++i;
            continue;
        }
        g_passing.push_back(std::move(r));
        g_rows.erase(g_rows.begin() + static_cast<std::ptrdiff_t>(i));
    }
}

// Says the next pass; one that can't be said is shown for the player instead.
void SayPasses(DWORD now)
{
    if (g_passing.empty() || now - g_passedAt < kPassEveryMs)
        return;
    Row r = std::move(g_passing.front());
    g_passing.pop_front();
    g_passedAt = now;
    if (now - r.start >= r.totalMs)
        return;
    Choose(r, r.passChoice);
    if (!r.done)
        g_rows.push_back(std::move(r));
}

void Update(HWND hwnd)
{
    void* wc = gui::WindowController();
    if (!wc)
        return;
    for (auto& s : g_slots)
        gui::Check(wc, s->surf);
    gui::Check(wc, g_list.surf);
    const DWORD now = GetTickCount();
    g_rows.erase(std::remove_if(g_rows.begin(), g_rows.end(), [&](const Row& r) { return r.done || now - r.start >= r.totalMs; }),
                 g_rows.end());
    if (!Enabled() || !gui::InGame()) {
        g_rows.clear();
        g_passing.clear();
        g_listOpen = false;
        HideFrom(0);
        gui::Show(g_list.surf, false);
        return;
    }
    if (!g_placeRead || (g_placeEpoch != CharacterEpoch() && g_drag == kNoDrag))
        ReadPlace();
    SortNew();
    SayPasses(now);
    gui::Point screen{};
    const float k = gui::GuiPerPx(hwnd, &screen);
    UpdateRows(screen, k, now);
    UpdateList(screen, k);
}

// --- the mouse ----------------------------------------------------------------------------------------------------

// The point (client pixels) in a painted window's pixels, if it's over it.
bool Over(const gui::Surface& s, HWND hwnd, int mx, int my, int* px, int* py)
{
    if (!s.window || !gui::WindowVisible(s.window))
        return false;
    gui::Point screen{};
    const float k = gui::GuiPerPx(hwnd, &screen);
    const float gx = mx * k, gy = my * k;
    const gui::Rect f = gui::WindowFrame(s.window);
    if (gx < f.left || gy < f.top || gx >= f.left + s.gw || gy >= f.top + s.gh)
        return false;
    *px = static_cast<int>((gx - f.left) / k);
    *py = static_cast<int>((gy - f.top) / k);
    return true;
}

// The row (index in g_rows) under the mouse, and the point in its pixels; -1 if none.
int RowAt(HWND hwnd, int mx, int my, int* px, int* py)
{
    for (size_t i = 0; i < g_slots.size() && i < g_rows.size(); ++i)
        if (g_slots[i]->serial == g_rows[i].serial && Over(g_slots[i]->surf, hwnd, mx, my, px, py))
            return static_cast<int>(i);
    return -1;
}

bool InRect(const RECT& r, int x, int y)
{
    return x >= r.left && y >= r.top && x < r.right && y < r.bottom;
}

void Choose(Row& r, int button)
{
    if (button < 0 || button >= static_cast<int>(r.item.choices.size()))
        return;
    const Choice& c = r.item.choices[static_cast<size_t>(button)];
    if (r.test) {
        Log("[lootroll] test row: [%s] would say \"%s\"", c.label.c_str(), c.command.c_str());
        r.done = true;
        return;
    }
    if (!chat::Say(c.command.c_str())) {
        Log("[lootroll] couldn't say \"%s\" (no vicinity chat yet)", c.command.c_str());
        return;
    }
    Log("[lootroll] %s: [%s] said \"%s\"", r.item.text.c_str(), c.label.c_str(), c.command.c_str());
    r.done = true;
}

void SetHover(uint32_t serial, int button)
{
    g_hoverSerial = serial;
    g_hoverButton = button;
}

// --- the test rows ------------------------------------------------------------------------------------------------

void ShowTest()
{
    // (Their items' rarities: white and blue, so ticking those to pass by themselves shows here too.)
    // As the server's pages look (the links' commands for a slot that isn't there: test rows say nothing anyway).
    const char* roll =
        "Testbot opened Remains of a Test Dummy. Rolling 2 items for the team (180s). <a href=\"text://Team loot: Remains of a Test "
        "Dummy<br><br><a href='itemref://209284/209284/1'>QL 1 Nanobot Infusion Device</a><br><a href='chatcmd:///say .need 901'>[Need]</a>   <a href='chatcmd:///say .greed "
        "901'>[Greed]</a>   <a href='chatcmd:///say .pass 901'>[Pass]</a><br><br><a href='itemref://227643/227643/220'>QL 220 Finely Refined Notum</a><br><a href='chatcmd:///say "
        ".need 902'>[Need]</a>   <a href='chatcmd:///say .greed 902'>[Greed]</a>   <a href='chatcmd:///say .pass 902'>[Pass]</a><br><br>"
        "Choose within 180 seconds. No choice counts as Pass.\">[Choose]</a>";
    const char* nodrop =
        "QL 1 Nanobot Infusion Device is NODROP, so it is yours to take, release or forfeit (60s). <a href=\"text://You won a NODROP "
        "item<br><br><a href='itemref://209284/209284/1'>QL 1 Nanobot Infusion Device</a><br><br><a href='chatcmd:///say .take 903'>[Take]</a> It goes into your "
        "inventory.<br><a href='chatcmd:///say .release 903'>[Release]</a> It stays on the remains, free to loot.<br><a "
        "href='chatcmd:///say .forfeit 903'>[Forfeit]</a> It passes to the next highest roller.<br><br>Choose within 60 seconds, or "
        "you take it.\">[Choose]</a>";
    for (const char* line : {roll, nodrop}) {
        Offer offer;
        if (ParseOffer(line, &offer))
            AddOffer(offer, true);
    }
    for (const char* line : {"Megavoltz won QL 9 Ring of Zern with a Need roll of 76. Need: Megavoltz 76, You 48. Greed: Virtuelle 14.",
                             "You won QL 1 Nanobot Infusion Device with a Need roll of 73. Need: You 73, Sarky 1. Greed: Virtuelle 81."}) {
        Result result;
        if (ParseResult(line, &result))
            AddResult(result);
    }
    g_listOpen = true; // (a result doesn't open it)
    Log("[lootroll] test rows and results shown (the rows' buttons say nothing)");
}

bool OnCommand(const char* line)
{
    std::string cmd(line);
    for (char& c : cmd)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (cmd.rfind("/lootroll", 0) != 0)
        return false;
    if (cmd.find("test") != std::string::npos) {
        ShowTest();
    } else if (cmd.find("clear") != std::string::npos) {
        for (Row& r : g_rows)
            r.done = true;
    } else { // the results list, to stay (again: closed)
        g_listOpen = !g_listOpen;
        g_listScroll = 0;
        ++g_resultsVersion;
    }
    return true;
}

// --- the game window ----------------------------------------------------------------------------------------------

constexpr UINT_PTR kTimerId = 0xC1B1;
constexpr UINT kTickMs = 50;
bool g_timerSet = false;

void EndDrag()
{
    if (g_drag == kDragStack)
        SavePlace(L"LootX", L"LootY", g_x, g_y);
    else if (g_drag == kDragList)
        SavePlace(L"LootListX", L"LootListY", g_lx, g_ly);
    g_drag = kNoDrag;
}

bool OnMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, LRESULT* result)
{
    if (!g_timerSet)
        g_timerSet = SetTimer(hwnd, kTimerId, kTickMs, nullptr) != 0;
    switch (msg) {
    case WM_TIMER:
        if (wp != kTimerId)
            return false;
        if (!g_rows.empty() || !g_passing.empty() || !g_slots.empty() || g_listOpen || g_list.surf.window)
            Update(hwnd);
        else if (static bool warmed = false; !warmed && gui::InGame()) { // (once, before any roll: see lp::WarmUp)
            warmed = true;
            perf::Slow slow("loot icons warm-up");
            lp::WarmUp();
        }
        *result = 0;
        return true;
    case WM_MOUSEWHEEL: { // over the list: scrolls it
        POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
        ScreenToClient(hwnd, &pt);
        int px = 0, py = 0;
        if (!g_listOpen || !Over(g_list.surf, hwnd, pt.x, pt.y, &px, &py))
            return false;
        g_listScroll = std::max(0, g_listScroll + (GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -kScrollStep : kScrollStep)); // (UpdateList keeps it in range)
        Update(hwnd);
        *result = 0;
        return true;
    }
    case WM_MOUSEMOVE: {
        const int mx = static_cast<short>(LOWORD(lp)), my = static_cast<short>(HIWORD(lp));
        if (g_drag != kNoDrag) {
            gui::Point screen{};
            const float k = gui::GuiPerPx(hwnd, &screen);
            (g_drag == kDragStack ? g_x : g_lx) = std::round(g_dragX + (mx - g_dragFrom.x) * k);
            (g_drag == kDragStack ? g_y : g_ly) = std::round(g_dragY + (my - g_dragFrom.y) * k);
            Update(hwnd);
            *result = 0;
            return true;
        }
        int px = 0, py = 0;
        g_closeHover = Over(g_list.surf, hwnd, mx, my, &px, &py) && InRect(lp::ResultsCloseRect(), px, py);
        if (g_rows.empty())
            return false;
        const int row = RowAt(hwnd, mx, my, &px, &py);
        if (row < 0)
            SetHover(0, -1);
        else
            SetHover(g_rows[static_cast<size_t>(row)].serial, lp::ButtonAt(px, py, Labels(g_rows[static_cast<size_t>(row)])));
        return false;
    }
    case WM_LBUTTONDOWN: {
        const int mx = static_cast<short>(LOWORD(lp)), my = static_cast<short>(HIWORD(lp));
        int px = 0, py = 0;
        if (Over(g_list.surf, hwnd, mx, my, &px, &py)) {
            if (InRect(lp::ResultsCloseRect(), px, py)) { // the X
                g_listOpen = false;
                Update(hwnd);
                *result = 0;
                return true;
            }
            if (!g_placeRead)
                ReadPlace();
            const gui::Rect f = gui::WindowFrame(g_list.surf.window);
            g_drag = kDragList;
            g_dragFrom = {mx, my};
            g_dragX = f.left;
            g_dragY = f.top;
            SetCapture(hwnd);
            *result = 0;
            return true;
        }
        const int row = RowAt(hwnd, mx, my, &px, &py);
        if (row < 0)
            return false;
        const Row& r = g_rows[static_cast<size_t>(row)];
        const int button = lp::ButtonAt(px, py, Labels(r));
        if (button >= 0) { // pressed: chosen on the release over it
            g_pressSerial = r.serial;
            g_pressButton = button;
            SetHover(r.serial, button);
        } else if (GetKeyState(VK_SHIFT) < 0 && (r.item.lowId || r.item.highId)) { // shift-click: the item's info
            const uint32_t lo = r.item.lowId ? r.item.lowId : r.item.highId, hi = r.item.highId ? r.item.highId : lo;
            gui::ShowInfoUrl("itemref://" + std::to_string(lo) + "/" + std::to_string(hi) + "/" + std::to_string(r.item.ql));
            *result = 0;
            return true;
        } else { // the frame: drag the stack
            if (!g_placeRead)
                ReadPlace();
            const gui::Rect f = gui::WindowFrame(g_slots[0]->surf.window);
            g_drag = kDragStack;
            g_dragFrom = {mx, my};
            g_dragX = f.left;
            g_dragY = f.top;
        }
        SetCapture(hwnd);
        Update(hwnd);
        *result = 0;
        return true;
    }
    case WM_LBUTTONUP: {
        if (g_drag == kNoDrag && !g_pressSerial)
            return false;
        if (g_drag != kNoDrag) {
            EndDrag();
        } else {
            const int mx = static_cast<short>(LOWORD(lp)), my = static_cast<short>(HIWORD(lp));
            int px = 0, py = 0;
            const int row = RowAt(hwnd, mx, my, &px, &py);
            if (row >= 0) {
                Row& r = g_rows[static_cast<size_t>(row)];
                if (r.serial == g_pressSerial && lp::ButtonAt(px, py, Labels(r)) == g_pressButton)
                    Choose(r, g_pressButton);
            }
            g_pressSerial = 0;
            g_pressButton = -1;
        }
        if (GetCapture() == hwnd)
            ReleaseCapture();
        Update(hwnd);
        *result = 0;
        return true;
    }
    case WM_CAPTURECHANGED:
        if (g_drag != kNoDrag)
            EndDrag();
        g_pressSerial = 0;
        g_pressButton = -1;
        return false;
    default:
        return false;
    }
}

} // namespace

bool Install()
{
    if (!gui::Init("lootroll") || !chat::Init() || !n3::Init() || !lp::EnsureFonts()) {
        Log("[lootroll] disabled");
        return false;
    }
    chat::AddRawListener(&OnRawLine);
    chat::AddCommandHandler(&OnCommand);
    wndproc::Add(&OnMessage, "lootroll");
    Log("[lootroll] ready: team loot rolls in a popup (/lootroll: the results; /lootroll test: sample rows)");
    return true;
}

} // namespace prk::lootroll
