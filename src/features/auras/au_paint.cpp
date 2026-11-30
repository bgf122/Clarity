#include "au_paint.h"

#include "../../core/text_raster.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace prk::auras::paint {

namespace {

constexpr uint32_t kPanel = 0x0E1318, kEdge = 0x2B3540, kRowAlt = 0x131922, kTabOn = 0x1F2733, kGold = 0xFFC83C, kRed = 0xE0503C;
constexpr uint32_t kText = 0xE6E9EC, kDim = 0x8A96A2, kBoxEdge = 0x6A7480, kTick = 0x7ED67E;

raster::Font g_text, g_small;
bool g_tried = false, g_ok = false;
std::map<int, raster::Font> g_alertFonts; // by pixel size

void Fill(gfx::Canvas& c, int x0, int y0, int x1, int y1, uint32_t rgb)
{
    for (int y = std::max(0, y0); y < std::min(c.h, y1); ++y)
        for (int x = std::max(0, x0); x < std::min(c.w, x1); ++x) {
            float* p = &c.px[(static_cast<size_t>(y) * c.w + x) * 4];
            p[0] = ((rgb >> 16) & 0xFF) / 255.0f;
            p[1] = ((rgb >> 8) & 0xFF) / 255.0f;
            p[2] = (rgb & 0xFF) / 255.0f;
            p[3] = 1.0f;
        }
}

void Clear(gfx::Canvas& c, const RECT& r)
{
    for (int y = std::max(0, static_cast<int>(r.top)); y < std::min(c.h, static_cast<int>(r.bottom)); ++y)
        for (int x = std::max(0, static_cast<int>(r.left)); x < std::min(c.w, static_cast<int>(r.right)); ++x)
            std::fill_n(&c.px[(static_cast<size_t>(y) * c.w + x) * 4], 4, 0.0f);
}

void Panel(gfx::Canvas& c, int x0, int y0, int x1, int y1, uint32_t edge, uint32_t fill)
{
    Fill(c, x0, y0, x1, y1, edge);
    Fill(c, x0 + 1, y0 + 1, x1 - 1, y1 - 1, fill);
}

// Text drawn and names cut to fit are kept (drawing text through GDI was most of a repaint, and a resize repaints).
struct TextKey {
    const raster::Font* font;
    std::wstring text;
    int extra; // Fit: the width; Text: -1
    bool operator<(const TextKey& o) const
    {
        if (font != o.font)
            return font < o.font;
        if (extra != o.extra)
            return extra < o.extra;
        return text < o.text;
    }
};
std::map<TextKey, raster::Mask> g_masks;
std::map<TextKey, std::wstring> g_fits;
constexpr size_t kKeep = 400;

void Dashed(gfx::Canvas& c, int x0, int y0, int x1, int y1, uint32_t rgb)
{
    for (int x = x0; x < x1; ++x)
        if ((x / 4) % 2 == 0) {
            Fill(c, x, y0, x + 1, y0 + 1, rgb);
            Fill(c, x, y1 - 1, x + 1, y1, rgb);
        }
    for (int y = y0; y < y1; ++y)
        if ((y / 4) % 2 == 0) {
            Fill(c, x0, y, x0 + 1, y + 1, rgb);
            Fill(c, x1 - 1, y, x1, y + 1, rgb);
        }
}

std::wstring FitUncached(const raster::Font& f, const std::wstring& s, float maxW)
{
    if (f.TextWidth(s.c_str(), static_cast<int>(s.size())) <= maxW)
        return s;
    std::wstring t = s;
    while (!t.empty()) {
        t.pop_back();
        while (!t.empty() && t.back() == L' ')
            t.pop_back();
        const std::wstring cut = t + L"...";
        if (f.TextWidth(cut.c_str(), static_cast<int>(cut.size())) <= maxW)
            return cut;
    }
    return L"...";
}

std::wstring Fit(const raster::Font& f, const std::wstring& s, float maxW)
{
    const TextKey key{&f, s, static_cast<int>(maxW)};
    auto it = g_fits.find(key);
    if (it != g_fits.end())
        return it->second;
    if (g_fits.size() > kKeep)
        g_fits.clear();
    return g_fits.emplace(key, FitUncached(f, s, maxW)).first->second;
}

const raster::Mask& TextMask(const raster::Font& f, const std::wstring& s, int w, int fh)
{
    const TextKey key{&f, s, -1};
    auto it = g_masks.find(key);
    if (it != g_masks.end())
        return it->second;
    if (g_masks.size() > kKeep)
        g_masks.clear();
    return g_masks.emplace(key, raster::Rasterize(f, s.c_str(), static_cast<int>(s.size()), 1, 1, w, fh)).first->second;
}

// Text in the line y..y+h (centred vertically), left at x, or centred on cx when centre.
void Text(gfx::Canvas& c, const raster::Font& f, const std::wstring& s, int x, int y, int h, uint32_t rgb, bool centre = false)
{
    if (s.empty())
        return;
    const float tw = f.TextWidth(s.c_str(), static_cast<int>(s.size()));
    const int w = static_cast<int>(std::ceil(tw)) + 2, fh = static_cast<int>(std::ceil(f.Height())) + 2;
    const int left = centre ? x - static_cast<int>(std::lround(tw * 0.5f)) : x;
    const int top = y + static_cast<int>(std::lround((h - f.Height()) * 0.5f));
    const raster::Mask& m = TextMask(f, s, w, fh);
    c.Mask(left - 1, top - 1, m, rgb, 1.0f);
}

void Box(gfx::Canvas& c, const RECT& r, bool on)
{
    Panel(c, r.left, r.top, r.right, r.bottom, kBoxEdge, 0x0A0E12);
    if (on) // a tick: two strokes
        for (int i = 0; i < 4; ++i) {
            Fill(c, r.left + 3 + i, r.top + 7 + i, r.left + 5 + i, r.top + 9 + i, kTick);
        }
    if (on)
        for (int i = 0; i < 7; ++i)
            Fill(c, r.left + 6 + i, r.top + 10 - i, r.left + 8 + i, r.top + 12 - i, kTick);
}

const raster::Font& AlertFont(int px)
{
    auto it = g_alertFonts.find(px);
    if (it != g_alertFonts.end())
        return it->second;
    raster::Font& f = g_alertFonts[px];
    f.Create(L"Bahnschrift", px, 600);
    return f;
}

constexpr int kListTop = kTabH + 4 + kHeadH;
constexpr int kBox = 16, kScrollW = 5;
int g_pickW = kPickW, g_rows = kVisibleRows;
int MeX() { return g_pickW - 160; }
int TargetX() { return g_pickW - 104; }
int CombatX() { return g_pickW - 48; }

} // namespace

bool EnsureFonts()
{
    if (g_tried)
        return g_ok;
    g_tried = true;
    g_ok = g_text.Create(L"Bahnschrift", 13, 400) && g_small.Create(L"Bahnschrift", 12, 400);
    return g_ok;
}

// --- the picker ---

int PickerHeight(int rows)
{
    return kListTop + rows * kRowH + 2;
}

void SetPickerSize(int w, int h)
{
    g_pickW = std::clamp(w, kMinPickW, kMaxPickW);
    g_rows = std::clamp((h - kListTop - 2) / kRowH, kMinRows, kMaxRows);
}

int PickerWidth()
{
    return g_pickW;
}

int VisibleRows()
{
    return g_rows;
}

RECT TabRect(int school)
{
    const int w = g_pickW / kSchools, i = std::clamp(school, 1, kSchools) - 1;
    return RECT{i * w, 0, i == kSchools - 1 ? g_pickW : (i + 1) * w, kTabH};
}

RECT PickIconRect(int visibleIndex)
{
    const int y = kListTop + visibleIndex * kRowH + (kRowH - kRowIcon) / 2;
    return RECT{6, y, 6 + kRowIcon, y + kRowIcon};
}

RECT MeBox(int visibleIndex)
{
    const int y = kListTop + visibleIndex * kRowH + (kRowH - kBox) / 2;
    return RECT{MeX() + 8, y, MeX() + 8 + kBox, y + kBox};
}

RECT TargetBox(int visibleIndex)
{
    const int y = kListTop + visibleIndex * kRowH + (kRowH - kBox) / 2;
    return RECT{TargetX() + 8, y, TargetX() + 8 + kBox, y + kBox};
}

RECT CombatBox(int visibleIndex)
{
    const int y = kListTop + visibleIndex * kRowH + (kRowH - kBox) / 2;
    return RECT{CombatX() + 8, y, CombatX() + 8 + kBox, y + kBox};
}

int RowAt(int y, int first, int count)
{
    if (y < kListTop)
        return -1;
    const int i = (y - kListTop) / kRowH;
    return i < g_rows && first + i < count ? first + i : -1;
}

void PaintPicker(gfx::Canvas& c, const std::wstring (&schools)[kSchools], int school, const std::vector<PickRow>& rows, int first,
                 const std::wstring& empty)
{
    EnsureFonts();
    Panel(c, 0, 0, c.w, c.h, kEdge, kPanel);
    for (int s = 1; s <= kSchools; ++s) {
        const RECT r = TabRect(s);
        const bool on = s == school;
        Panel(c, r.left, r.top, r.right, r.bottom, kEdge, on ? kTabOn : kPanel);
        if (on)
            Fill(c, r.left + 1, r.bottom - 3, r.right - 1, r.bottom - 1, kGold);
        if (g_ok)
            Text(c, g_text, Fit(g_text, schools[s - 1], static_cast<float>(r.right - r.left - 6)), (r.left + r.right) / 2, r.top, kTabH,
                 on ? kText : kDim, true);
    }
    if (!g_ok)
        return;
    const int headY = kTabH + 4;
    Text(c, g_small, L"Nano line", 36, headY, kHeadH, kDim);
    Text(c, g_small, L"Me", MeX() + 16, headY, kHeadH, kDim, true);
    Text(c, g_small, L"Target", TargetX() + 16, headY, kHeadH, kDim, true);
    Text(c, g_small, L"Combat", CombatX() + 16, headY, kHeadH, kDim, true);
    Fill(c, 1, kListTop - 1, c.w - 1, kListTop, kEdge);
    const bool scroll = static_cast<int>(rows.size()) > g_rows;
    for (int i = 0; i < g_rows && first + i < static_cast<int>(rows.size()); ++i) {
        const PickRow& r = rows[static_cast<size_t>(first + i)];
        const int y = kListTop + i * kRowH;
        if (i % 2 == 1)
            Fill(c, 1, y, c.w - 1 - (scroll ? kScrollW + 2 : 0), y + kRowH, kRowAlt);
        Text(c, g_text, Fit(g_text, r.name, static_cast<float>(MeX() - 36 - 6)), 36, y, kRowH, kText);
        Box(c, MeBox(i), r.me);
        Box(c, TargetBox(i), r.target);
        Box(c, CombatBox(i), r.combat);
        Clear(c, PickIconRect(i));
    }
    if (rows.empty())
        Text(c, g_text, empty, c.w / 2, kListTop + 8, kRowH, kDim, true);
    if (scroll) {
        const int top = kListTop + 1, h = c.h - top - 2, n = static_cast<int>(rows.size());
        const int barH = std::max(12, h * g_rows / n);
        const int barY = top + (h - barH) * first / std::max(1, n - g_rows);
        Fill(c, c.w - 2 - kScrollW, top, c.w - 2, top + h, 0x161C24);
        Fill(c, c.w - 2 - kScrollW, barY, c.w - 2, barY + barH, 0x4A5563);
    }
}

// --- the alert ---

AlertMetrics AlertMetricsFor(float scale, int iconW, int iconH)
{
    AlertMetrics m;
    m.scale = scale;
    m.icon = std::max(8, static_cast<int>(std::lround(iconH * scale)));
    m.iconW = std::max(8, static_cast<int>(std::lround(iconW * scale)));
    const int pad = std::max(3, static_cast<int>(std::lround(6 * scale)));
    m.labelH = std::max(10, static_cast<int>(std::lround(15 * scale)));
    m.cellW = std::max(m.iconW + 2 * pad, static_cast<int>(std::lround(64 * scale)));
    m.iconX = (m.cellW - m.iconW) / 2;
    m.iconY = pad;
    m.labelY = m.iconY + m.icon + std::max(1, static_cast<int>(std::lround(2 * scale))); // right under the icon
    m.cellH = m.labelY + m.labelH + pad;
    m.gap = std::max(4, static_cast<int>(std::lround(8 * scale)));
    return m;
}

RECT AlertIconRect(const AlertMetrics& m)
{
    return RECT{m.iconX, m.iconY, m.iconX + m.iconW, m.iconY + m.icon};
}

void PaintCard(gfx::Canvas& c, const AlertMetrics& m, const std::wstring& label, uint32_t rgb, bool dashed)
{
    std::fill(c.px.begin(), c.px.end(), 0.0f);
    if (dashed) {
        Panel(c, 0, 0, m.cellW, m.cellH, kEdge, kPanel);
        Dashed(c, 0, 0, m.cellW, m.cellH, rgb);
    } else {
        Panel(c, 0, 0, m.cellW, m.cellH, rgb, kPanel);
        Panel(c, 1, 1, m.cellW - 1, m.cellH - 1, rgb, kPanel); // a 2 px edge
    }
    const raster::Font& f = AlertFont(std::max(9, static_cast<int>(std::lround(12 * m.scale))));
    Text(c, f, label, m.cellW / 2, m.labelY, m.labelH, rgb, true);
    Clear(c, AlertIconRect(m));
}

} // namespace prk::auras::paint
