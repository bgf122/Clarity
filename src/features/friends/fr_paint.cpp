#include "fr_paint.h"

#include "../../core/frame_paint.h"
#include "../../core/text_raster.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <map>
#include <utility>

namespace prk::friends::paint {

namespace {

// (the damage meter's colours)
constexpr uint32_t kPanel = 0x0E1318, kEdge = 0x2B3540, kTrack = 0x141B23, kButton = 0x1C242D, kButtonHover = 0x17766B;
constexpr uint32_t kText = 0xF0F2F4, kDim = 0x8A96A2, kOff = 0x5A6672, kOffline = 0x768290, kZone = 0xBFD8D4;
constexpr int kPad = 6, kColsH = 20, kRowH = 21, kFootH = 6, kScrollW = 4, kAddW = 58, kAddH = 17;

enum { kFontBold, kFontText, kFontSmall, kFontCount };
raster::Font g_fonts[kFontCount];
bool g_tried = false, g_ok = false;

struct TextMask {
    raster::Mask mask;
    float width = 0.0f;
};
std::map<std::pair<int, std::wstring>, TextMask> g_textCache;

float Width(int font, const std::wstring& s)
{
    return g_ok ? g_fonts[font].TextWidth(s.c_str(), static_cast<int>(s.size())) : 0.0f;
}

// align: 0 from x0, 1 up to x1, 2 centred between them.
void Text(gfx::Canvas& c, int font, const std::wstring& s, int x0, int x1, int y, int h, int align, uint32_t rgb)
{
    if (s.empty() || !g_ok)
        return;
    const raster::Font& f = g_fonts[font];
    auto it = g_textCache.find({font, s});
    if (it == g_textCache.end()) {
        if (g_textCache.size() > 1500)
            g_textCache.clear();
        TextMask t;
        t.width = f.TextWidth(s.c_str(), static_cast<int>(s.size()));
        const int w = static_cast<int>(std::ceil(t.width)) + 2, fh = static_cast<int>(std::ceil(f.Height())) + 2;
        t.mask = raster::Rasterize(f, s.c_str(), static_cast<int>(s.size()), 1, 1, w, fh);
        it = g_textCache.emplace(std::make_pair(font, s), std::move(t)).first;
    }
    const float tw = it->second.width;
    const float x = align == 0 ? static_cast<float>(x0) : align == 1 ? x1 - tw : x0 + (x1 - x0 - tw) * 0.5f;
    c.Mask(static_cast<int>(std::lround(x)) - 1, y + static_cast<int>(std::lround((h - f.Height()) * 0.5f)) - 1, it->second.mask, rgb, 1.0f);
}

std::wstring Fit(int font, std::wstring s, int room)
{
    if (Width(font, s) <= room)
        return s;
    while (!s.empty() && Width(font, s + L"...") > room)
        s.pop_back();
    return s + L"...";
}

void Fill(gfx::Canvas& c, int x0, int y0, int x1, int y1, uint32_t rgb)
{
    // (opaque, so written straight: blending each pixel of the whole window took most of a repaint's time)
    const float px[4] = {((rgb >> 16) & 0xFF) / 255.0f, ((rgb >> 8) & 0xFF) / 255.0f, (rgb & 0xFF) / 255.0f, 1.0f};
    for (int y = std::max(0, y0); y < std::min(c.h, y1); ++y)
        for (int x = std::max(0, x0); x < std::min(c.w, x1); ++x)
            std::copy(px, px + 4, &c.px[(static_cast<size_t>(y) * c.w + x) * 4]);
}

int Right(int w, int h, int count)
{
    return w - kPad - (count > RowsIn(h) ? kScrollW + 3 : 0);
}

RECT AddRect(int right, int y)
{
    const int top = y + (kRowH - 2 - kAddH) / 2;
    return RECT{right - kAddW - 1, top, right - 1, top + kAddH};
}

bool Less(const std::wstring& a, const std::wstring& b)
{
    return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(), [](wchar_t x, wchar_t y) { return std::towlower(x) < std::towlower(y); });
}

} // namespace

bool EnsureFonts()
{
    if (g_tried)
        return g_ok;
    g_tried = true;
    g_ok = g_fonts[kFontBold].Create(L"Bahnschrift", 13, 600) && g_fonts[kFontText].Create(L"Bahnschrift", 13, 400) &&
           g_fonts[kFontSmall].Create(L"Bahnschrift", 11, 400);
    return g_ok;
}

std::vector<Row> Rows(std::vector<Person> people, const std::wstring& character)
{
    // (no name: a deleted character)
    people.erase(std::remove_if(people.begin(), people.end(), [](const Person& p) { return p.name.empty(); }), people.end());
    std::stable_sort(people.begin(), people.end(), [](const Person& a, const Person& b) { return Less(a.name, b.name); });
    const std::wstring headings[3] = {L"Online", L"Offline", character.empty() ? L"Only on your other characters" : L"Not on " + character + L"'s list"};
    std::vector<Row> rows;
    for (int group = 0; group < 3; ++group) {
        const size_t at = rows.size();
        for (const Person& p : people)
            if ((!p.mine ? 2 : p.online ? 0 : 1) == group)
                rows.push_back({{}, p});
        if (const size_t n = rows.size() - at)
            rows.insert(rows.begin() + static_cast<ptrdiff_t>(at), Row{headings[group] + L"  " + std::to_wstring(n), {}});
    }
    return rows;
}

const wchar_t* ProfessionName(uint32_t profession)
{
    static const wchar_t* const names[] = {L"", L"Soldier", L"Martial Artist", L"Engineer", L"Fixer", L"Agent", L"Adventurer", L"Trader", L"Bureaucrat",
                                           L"Enforcer", L"Doctor", L"Nano-Technician", L"Meta-Physicist", L"", L"Keeper", L"Shade"};
    return profession < sizeof names / sizeof names[0] ? names[profession] : L"";
}

std::wstring ZoneName(uint32_t playfield, const std::wstring& gameName)
{
    if (!gameName.empty() || !playfield)
        return gameName;
    if (playfield == 4337)
        return L"Albtraum"; // (its name in the client's data, which the game doesn't give)
    // The client's own zones go up to 8006; the superstores and small shops among them have no name to show.
    if (playfield > 8006)
        return L"Instance";
    return (playfield >= 1180 && playfield <= 1193) || (playfield >= 2001 && playfield <= 2073) ? L"Shop" : L"Indoors";
}

int Height(int rows)
{
    return kColsH + rows * kRowH + kFootH;
}

int RowsIn(int h)
{
    return std::max(0, (h - Height(0)) / kRowH);
}

int HitAt(int x, int y, int w, int h, const std::vector<Row>& rows, int first)
{
    const int count = static_cast<int>(rows.size());
    if (y < kColsH)
        return kNone;
    const int i = (y - kColsH) / kRowH, row = first + i;
    if (i >= RowsIn(h) || row < 0 || row >= count)
        return kNone;
    const Row& r = rows[static_cast<size_t>(row)];
    const RECT add = AddRect(Right(w, h, count), kColsH + i * kRowH);
    const bool there = r.heading.empty() && !r.person.mine && !r.person.adding;
    return there && x >= add.left && x < add.right && y >= add.top && y < add.bottom ? row : kNone;
}

void Paint(gfx::Canvas& c, const std::vector<Row>& rows, const View& v)
{
    EnsureFonts();
    const int w = c.w, h = c.h, shown = RowsIn(h), count = static_cast<int>(rows.size());
    Fill(c, 0, 0, w, h, kEdge);
    Fill(c, 1, 1, w - 1, h - 1, kPanel);
    const int right = Right(w, h, count);
    // Wider: the name gets a little of it, the zone the rest.
    const int nameX = kPad + 8, levelEnd = nameX + 128 + (right - kMinW) / 5, profX = levelEnd + 12, zoneX = profX + 108;
    Text(c, kFontSmall, L"Name", nameX, w, 1, kColsH, 0, kDim);
    Text(c, kFontSmall, L"Level", 0, levelEnd, 1, kColsH, 1, kDim);
    Text(c, kFontSmall, L"Profession", profX, w, 1, kColsH, 0, kDim);
    Text(c, kFontSmall, L"Zone", zoneX, w, 1, kColsH, 0, kDim);

    for (int i = 0; i < shown && v.first + i < count; ++i) {
        const Row& r = rows[static_cast<size_t>(v.first + i)];
        const int y = kColsH + i * kRowH, th = kRowH - 2;
        if (!r.heading.empty()) {
            Text(c, kFontSmall, r.heading, kPad + 2, right, y + 2, th, 0, frame::kTealRgb);
            Fill(c, kPad, y + kRowH - 2, right, y + kRowH - 1, kEdge);
            continue;
        }
        const Person& p = r.person;
        const bool lit = p.mine && p.online;
        const uint32_t text = lit ? kText : p.mine ? kOffline : kDim;
        Fill(c, kPad, y, right, y + th, kTrack);
        if (lit)
            Fill(c, kPad, y, kPad + 2, y + th, frame::kTealRgb);
        const std::wstring level = p.level ? std::to_wstring(p.level) : L"";
        Text(c, lit ? kFontBold : kFontText, Fit(lit ? kFontBold : kFontText, p.name, levelEnd - 30 - nameX), nameX, w, y, th, 0, text);
        Text(c, kFontText, level, 0, levelEnd, y, th, 1, text);
        Text(c, kFontText, ProfessionName(p.profession), profX, w, y, th, 0, text);
        if (p.mine) {
            if (lit)
                Text(c, kFontText, Fit(kFontText, p.zone, right - 6 - zoneX), zoneX, w, y, th, 0, kZone);
            continue;
        }
        const RECT add = AddRect(right, y);
        Text(c, kFontSmall, Fit(kFontSmall, L"on " + p.on, add.left - 6 - zoneX), zoneX, w, y, th, 0, kOffline);
        const bool hover = v.canAdd && !p.adding && v.hover == v.first + i;
        Fill(c, add.left, add.top, add.right, add.bottom, hover ? frame::kTealRgb : kEdge);
        Fill(c, add.left + 1, add.top + 1, add.right - 1, add.bottom - 1, hover ? kButtonHover : kButton);
        Text(c, kFontText, p.adding ? L"Adding..." : L"Add", add.left, add.right, add.top, kAddH, 2, p.adding || !v.canAdd ? kOff : kText);
    }
    if (count == 0)
        Text(c, kFontText, L"No friends caught yet", 0, w, kColsH, shown * kRowH, 2, kDim);
    if (count > shown) {
        const int track = shown * kRowH - 2, bar = std::max(12, track * shown / count);
        const int y = kColsH + (track - bar) * std::clamp(v.first, 0, count - shown) / (count - shown);
        Fill(c, w - kPad - kScrollW, kColsH, w - kPad, kColsH + track, kTrack);
        Fill(c, w - kPad - kScrollW, y, w - kPad, y + bar, frame::kTealRgb);
    }
}

} // namespace prk::friends::paint
