#include "rf_paint.h"

#include "../../core/frame_paint.h"
#include "../../core/text_raster.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace prk::raidframes::paint {

namespace {

using gfx::Canvas;

constexpr int kCellW = 104, kCellMinW = 88, kCellMaxW = 170, kPad = 6, kGrip = 13, kCellH = 32, kGapX = 4, kGapY = 2, kHeadH = 14, kGapRow = 6, kNanoH = 4, kIconPx = 16;
constexpr uint32_t kEdge = 0x07090B, kEmpty = 0x1D2227, kFar = 0x171A1E, kNanoEmpty = 0x10161F, kNano = 0x3C7DD6;
constexpr uint32_t kName = 0xF2F4F6, kLeader = 0xFFD257, kFarName = 0x737B84, kFarLeader = 0x8C7B48, kTarget = 0xFFD257, kDead = 0xE0655A;

enum { kFontName, kFontSmall, kFontCount };
raster::Font g_fonts[kFontCount];
float g_scale = 0.0f;
bool g_ok = false;

struct TextMask {
    raster::Mask text, outline;
    float width = 0.0f;
};
std::map<std::pair<int, std::wstring>, TextMask> g_text; // each made once and kept

int S(float v, float scale)
{
    return static_cast<int>(std::lround(v * scale));
}

float Width(int font, const std::wstring& s)
{
    return g_ok ? g_fonts[font].TextWidth(s.c_str(), static_cast<int>(s.size())) : 0.0f;
}

const TextMask& Text(int font, const std::wstring& s)
{
    auto it = g_text.find({font, s});
    if (it == g_text.end()) {
        if (g_text.size() > 400)
            g_text.clear();
        const raster::Font& f = g_fonts[font];
        TextMask t;
        t.width = Width(font, s);
        const int w = static_cast<int>(std::ceil(t.width)) + 4, h = static_cast<int>(std::ceil(f.Height())) + 4;
        t.text = raster::Rasterize(f, s.c_str(), static_cast<int>(s.size()), 2, 2, w, h);
        t.outline = raster::Dilate(t.text, 1);
        it = g_text.emplace(std::make_pair(font, s), std::move(t)).first;
    }
    return it->second;
}

// Text on a dark outline (it lies over bars), its middle at y. right: it ends at x instead of starting there.
void Draw(Canvas& c, int font, const std::wstring& s, int x, float y, uint32_t rgb, bool right = false)
{
    if (s.empty() || !g_ok)
        return;
    const TextMask& t = Text(font, s);
    const int left = (right ? x - static_cast<int>(std::ceil(t.width)) : x) - 2;
    const int top = static_cast<int>(std::lround(y - g_fonts[font].Height() * 0.5f)) - 2;
    c.Mask(left, top, t.outline, 0x000000, 0.75f);
    c.Mask(left, top, t.text, rgb, 1.0f);
}

std::wstring Fit(const std::wstring& name, float room)
{
    if (Width(kFontName, name) <= room)
        return name;
    std::wstring s = name;
    while (!s.empty() && Width(kFontName, s + L"\u2026") > room)
        s.pop_back();
    return s + L"\u2026";
}

void Box(Canvas& c, int x0, int y0, int x1, int y1, uint32_t top, uint32_t bottom)
{
    for (int y = y0; y < y1; ++y) {
        const uint32_t rgb = Canvas::Mix(top, bottom, y1 - y0 > 1 ? static_cast<float>(y - y0) / (y1 - y0 - 1) : 0.0f);
        for (int x = x0; x < x1; ++x)
            c.Blend(x, y, rgb, 1.0f);
    }
}

// Green while there's plenty, amber at half, red when low.
uint32_t HealthRgb(float f)
{
    constexpr uint32_t kFull = 0x2F8F57, kHalf = 0xB98A22, kLow = 0xB5342B;
    return f >= 0.5f ? Canvas::Mix(kHalf, kFull, std::min(1.0f, (f - 0.5f) / 0.3f)) : Canvas::Mix(kLow, kHalf, std::clamp((f - 0.2f) / 0.3f, 0.0f, 1.0f));
}

int Percent(float f) // (never 0 for someone alive, nor 100 for someone hurt)
{
    return std::clamp(static_cast<int>(f * 100.0f), f > 0.0f ? 1 : 0, 100);
}

int Filled(float f, int inner) // of a cell's width inside its edge
{
    return std::clamp(static_cast<int>(std::lround(f * inner)), f > 0.0f ? 1 : 0, inner);
}

void PaintIcon(Canvas& c, const Icon& icon, int x, int y, int size, float dim)
{
    if (icon.w <= 0 || icon.h <= 0)
        return;
    if (icon.w == size && icon.h == size) { // its own size
        for (int j = 0; j < size; ++j)
            for (int i = 0; i < size; ++i) {
                const uint32_t v = icon.argb[static_cast<size_t>(j) * size + i];
                c.Blend(x + i, y + j, v & 0xFFFFFF, (v >> 24) / 255.0f * dim);
            }
        return;
    }
    for (int j = 0; j < size; ++j)
        for (int i = 0; i < size; ++i) { // each pixel the average of what it covers in the icon
            float r = 0, g = 0, b = 0, a = 0;
            constexpr int kN = 4;
            for (int k = 0; k < kN * kN; ++k) {
                const int sx = std::min(icon.w - 1, static_cast<int>((i + (k % kN + 0.5f) / kN) * icon.w / size));
                const int sy = std::min(icon.h - 1, static_cast<int>((j + (k / kN + 0.5f) / kN) * icon.h / size));
                const uint32_t v = icon.argb[static_cast<size_t>(sy) * icon.w + sx];
                const float al = (v >> 24) / 255.0f;
                r += ((v >> 16) & 0xFF) * al, g += ((v >> 8) & 0xFF) * al, b += (v & 0xFF) * al, a += al;
            }
            if (a <= 0.0f)
                continue;
            const uint32_t rgb = static_cast<uint32_t>(r / a) << 16 | static_cast<uint32_t>(g / a) << 8 | static_cast<uint32_t>(b / a);
            c.Blend(x + i, y + j, rgb, a / (kN * kN) * dim);
        }
}

} // namespace

bool EnsureFonts(float scale)
{
    if (scale == g_scale)
        return g_ok;
    for (raster::Font& f : g_fonts)
        f.Destroy();
    g_text.clear();
    g_scale = scale;
    g_ok = g_fonts[kFontName].Create(L"Bahnschrift", std::max(9, S(13, scale)), 600) && g_fonts[kFontSmall].Create(L"Bahnschrift", std::max(8, S(11, scale)), 600);
    return g_ok;
}

static int GripSize(float scale)
{
    return std::max(12, S(kGrip, scale));
}

int DefaultWidth(float scale)
{
    return kTeams * S(kCellW, scale) + (kTeams - 1) * S(kGapX, scale) + 2 * S(kPad, scale);
}

int MinWidth(float scale)
{
    return S(kCellMinW, scale) + 2 * S(kPad, scale);
}

Layout Fit(const std::vector<int>& teams, int width, int maxW, int maxH, float scale, bool tight)
{
    const int pad = S(kPad, scale), gap = S(kGapX, scale), least = S(kCellMinW, scale), most = S(kCellMaxW, scale);
    const int count = static_cast<int>(teams.size());
    auto wide = [&](int columns, int cell) { return columns * (cell + gap) - gap + 2 * pad; };
    Layout l;
    l.w = std::clamp(width, MinWidth(scale), std::min(maxW, wide(kTeams, most)));
    l.columns = std::clamp((l.w - 2 * pad + gap) / (least + gap), 1, kTeams);
    for (;; ++l.columns) {
        l.w = std::max(l.w, wide(l.columns, least));
        l.cellW = std::min((l.w - 2 * pad + gap) / l.columns - gap, most);
        l.teams.clear();
        l.bottoms.clear();
        int y = pad;
        for (int i = 0; i < count; i += l.columns) {
            int rows = 1;
            for (int t = i; t < std::min(count, i + l.columns); ++t) {
                l.teams.push_back(POINT{pad + (t - i) * (l.cellW + gap), y});
                rows = std::max(rows, teams[static_cast<size_t>(t)]);
            }
            y += S(kHeadH, scale) + rows * (S(kCellH, scale) + S(kGapY, scale)) - S(kGapY, scale);
            l.bottoms.resize(l.teams.size(), y);
            if (i + l.columns < count)
                y += S(kGapRow, scale);
        }
        l.h = y + (tight ? pad : GripSize(scale) + 1); // (unlocked: room for the grip under the last team)
        if (l.h <= maxH || l.columns >= std::min(count, kTeams) || wide(l.columns + 1, least) > maxW)
            break;
    }
    if (tight)
        l.w = wide(std::min(count, l.columns), l.cellW);
    return l;
}

RECT CellRect(const Layout& l, int team, int row, float scale)
{
    const POINT at = l.teams[static_cast<size_t>(team)];
    const int y = at.y + S(kHeadH, scale) + row * (S(kCellH, scale) + S(kGapY, scale));
    return RECT{at.x, y, at.x + l.cellW, y + S(kCellH, scale)};
}

int TeamAt(const Layout& l, POINT p)
{
    for (size_t t = 0; t < l.teams.size(); ++t)
        if (p.x >= l.teams[t].x && p.x < l.teams[t].x + l.cellW && p.y >= l.teams[t].y && p.y < l.bottoms[t])
            return static_cast<int>(t);
    return -1;
}

RECT GripRect(const Layout& l, float scale)
{
    const int g = GripSize(scale);
    return RECT{l.w - g, l.h - g, l.w, l.h};
}

void PaintBox(Canvas& c, const Layout& l, float scale)
{
    const float W = static_cast<float>(l.w), H = static_cast<float>(l.h);
    c.RoundRect(0.0f, 0.0f, W, H, 4.0f, 0x0B0C0E, 0x0B0C0E, 0.55f);
    c.RoundRect(1.0f, 1.0f, W - 1.0f, H - 1.0f, 3.0f, 0x141619, 0x101214, 0.6f);
    for (int x = 2; x < l.w - 2; x += 6)
        for (float y : {1.0f, H - 1.5f})
            c.Line(static_cast<float>(x), y, std::min(W - 2.0f, x + 3.0f), y, 1.0f, frame::kTealRgb, 0.7f);
    for (int y = 2; y < l.h - 2; y += 6)
        for (float x : {1.0f, W - 1.5f})
            c.Line(x, static_cast<float>(y), x, std::min(H - 2.0f, y + 3.0f), 1.0f, frame::kTealRgb, 0.7f);
    const RECT g = GripRect(l, scale);
    const float size = static_cast<float>(g.right - g.left);
    for (int i = 0; i < 3; ++i) {
        const float d = 3.0f + i * size / 3.5f;
        c.Line(W - 2.0f - d, H - 2.0f, W - 2.0f, H - 2.0f - d, 1.5f, 0x9AA0A6, 0.9f);
    }
}

std::string State(const Member& m, int cellW)
{
    std::string s;
    for (wchar_t ch : m.name)
        s += std::to_string(static_cast<unsigned>(ch)) + ' ';
    s += '|' + std::to_string(reinterpret_cast<uintptr_t>(m.icon)) + (m.leader ? "L" : "") + (m.target ? "T" : "") + (m.lifted ? "^" : "");
    if (m.inRange)
        s += (m.dead ? "D" : "N") + std::to_string(Filled(m.health, cellW - 2)) + ',' + std::to_string(Percent(m.health)) + ',' + std::to_string(Filled(m.nano, cellW - 2));
    return s;
}

void PaintCell(Canvas& c, const RECT& at, const Member& m, float scale)
{
    const int x0 = at.left, y0 = at.top, x1 = at.right, y1 = at.bottom;
    const int edge = m.target ? std::max(1, S(2, scale)) : 1;
    Box(c, x0, y0, x1, y1, m.target ? kTarget : kEdge, m.target ? kTarget : kEdge);
    const int ix = x0 + 1, iy = y0 + 1, iw = x1 - x0 - 2, ny = y1 - 1 - std::max(2, S(kNanoH, scale));
    const bool bars = m.inRange && !m.dead && !m.lifted;
    Box(c, ix, iy, ix + iw, y1 - 1, bars ? kEmpty : kFar, bars ? gfx::Darker(kEmpty, 0.8f) : kFar);
    if (bars) {
        const uint32_t rgb = HealthRgb(m.health);
        Box(c, ix, iy, ix + Filled(m.health, iw), ny - 1, Canvas::Mix(rgb, 0xFFFFFF, 0.14f), gfx::Darker(rgb, 0.78f));
        Box(c, ix, ny - 1, ix + iw, ny, kEdge, kEdge);
        Box(c, ix, ny, ix + iw, y1 - 1, kNanoEmpty, kNanoEmpty);
        Box(c, ix, ny, ix + Filled(m.nano, iw), y1 - 1, Canvas::Mix(kNano, 0xFFFFFF, 0.12f), kNano);
    }
    if (m.target) // (its gold edge over the bars' ends)
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x)
                if (x < x0 + edge || y < y0 + edge || x >= x1 - edge || y >= y1 - edge)
                    c.Blend(x, y, kTarget, 1.0f);
    const float mid = bars ? (iy + ny - 1) * 0.5f : (y0 + y1) * 0.5f;
    const int icon = S(kIconPx, scale), pad = S(4, scale);
    int left = x0 + pad, right = x1 - pad;
    if (m.icon) {
        PaintIcon(c, *m.icon, left, static_cast<int>(std::lround(mid - icon * 0.5f)), icon, m.inRange && !m.lifted ? 1.0f : 0.4f);
        left += icon + S(4, scale);
    }
    std::wstring note;
    if (m.inRange && m.dead && !m.lifted)
        note = L"dead";
    else if (bars && m.health < 1.0f)
        note = std::to_wstring(Percent(m.health));
    if (!note.empty()) {
        Draw(c, kFontSmall, note, right, mid, m.dead ? kDead : kName, true);
        right -= static_cast<int>(std::ceil(Width(kFontSmall, note))) + S(3, scale);
    }
    const uint32_t rgb = m.inRange && !m.dead && !m.lifted ? (m.leader ? kLeader : kName) : (m.leader ? kFarLeader : kFarName);
    Draw(c, kFontName, Fit(m.name, static_cast<float>(right - left)), left, mid, rgb);
}

void PaintHeading(Canvas& c, POINT at, int team, float scale, Heading look)
{
    // (nothing behind it: drawn without half-clear pixels, which would block what's under them)
    const std::wstring s = L"Team " + std::to_wstring(team + 1) + (look == Heading::Full ? L" full" : L"");
    const uint32_t rgb = look == Heading::Full ? 0xFF7A6E : look == Heading::Lit ? frame::kTealRgb : 0xE4E8EB;
    if (!g_ok)
        return;
    const TextMask& t = Text(kFontSmall, s);
    const raster::Mask edge = raster::Dilate(t.text, 2);
    const int left = at.x, top = at.y + (S(kHeadH, scale) - t.text.h) / 2;
    for (int y = 0; y < t.text.h; ++y)
        for (int x = 0; x < t.text.w; ++x) {
            if (edge.At(x, y) < 0.35f)
                continue;
            c.Blend(left + x, top + y, 0x0A0C0E, 1.0f);
            c.Blend(left + x, top + y, rgb, t.text.At(x, y));
        }
}

void PaintSlot(Canvas& c, const RECT& at, bool lit, float scale)
{
    Box(c, at.left, at.top, at.right, at.bottom, lit ? 0x16423F : 0x12161A, lit ? 0x103230 : 0x12161A);
    const uint32_t rgb = lit ? frame::kTealRgb : 0x4A5560;
    const int dash = std::max(3, S(4, scale));
    for (int y = at.top; y < at.bottom; ++y)
        for (int x = at.left; x < at.right; ++x) {
            const bool side = x == at.left || x == at.right - 1, ends = y == at.top || y == at.bottom - 1;
            if ((side || ends) && (lit || ((side ? y - at.top : x - at.left) / dash) % 2 == 0))
                c.Blend(x, y, rgb, 1.0f);
        }
}

static constexpr int kItemH = 22, kMenuEdge = 4, kItemPad = 9;

int MenuWidth(const std::vector<std::wstring>& items, float scale)
{
    float w = 0.0f;
    for (const std::wstring& s : items)
        w = std::max(w, Width(kFontName, s));
    return static_cast<int>(std::ceil(w)) + 2 * S(kItemPad, scale) + 2;
}

int MenuHeight(int items, float scale)
{
    return items * S(kItemH, scale) + 2 * S(kMenuEdge, scale);
}

int MenuItemAt(int y, int items, float scale)
{
    const int in = y - S(kMenuEdge, scale), i = in / S(kItemH, scale);
    return in >= 0 && i < items ? i : -1;
}

void PaintMenu(Canvas& c, const std::vector<std::wstring>& items, int hover, float scale)
{
    Box(c, 0, 0, c.w, c.h, 0x3A434B, 0x3A434B);
    Box(c, 1, 1, c.w - 1, c.h - 1, 0x14181C, 0x101316);
    for (size_t i = 0; i < items.size(); ++i) {
        const int y = S(kMenuEdge, scale) + static_cast<int>(i) * S(kItemH, scale);
        const bool lit = static_cast<int>(i) == hover;
        if (lit)
            Box(c, 2, y, c.w - 2, y + S(kItemH, scale), 0x1B4A47, 0x164040);
        Draw(c, kFontName, items[i], 1 + S(kItemPad, scale), y + S(kItemH, scale) * 0.5f, lit ? 0xFFFFFF : 0xD6DBE0);
    }
}

} // namespace prk::raidframes::paint
