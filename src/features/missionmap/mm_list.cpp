#include "mm_list.h"

#include "../../core/frame_paint.h"
#include "../../core/text_raster.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace prk::missionmap::list {

namespace {

constexpr uint32_t kCard = 0x0E1318, kCardEdge = 0x2B3540, kSelectedEdge = 0xFFC83C;
constexpr uint32_t kTitleRgb = 0xE6E9EC, kRewardRgb = 0xFFB347, kCashRgb = 0xE8C547, kXpRgb = 0x9FC8FF, kDimRgb = 0x8A96A2;

enum { kFontTitle, kFontReward, kFontSmall, kFontCount };
raster::Font g_fonts[kFontCount];
float g_fontScale = 0.0f;
bool g_fontsOk = false;

// Opaque fill (the cards: every pixel opaque or clear).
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

// A box left clear: a game icon goes there (on the same view; either may be drawn first).
void Clear(gfx::Canvas& c, const RECT& r)
{
    for (int y = std::max(0, static_cast<int>(r.top)); y < std::min(c.h, static_cast<int>(r.bottom)); ++y)
        for (int x = std::max(0, static_cast<int>(r.left)); x < std::min(c.w, static_cast<int>(r.right)); ++x)
            std::fill_n(&c.px[(static_cast<size_t>(y) * c.w + x) * 4], 4, 0.0f);
}

// The text cut to `maxW` pixels with "..." if it's longer.
std::wstring Fit(const raster::Font& f, const std::wstring& s, float maxW)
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

// Text with its top-left at (x, y), over the opaque card (antialiased: the card under it is opaque).
float Text(gfx::Canvas& c, int font, const std::wstring& s, int x, int y, uint32_t rgb)
{
    if (s.empty() || !g_fontsOk)
        return 0.0f;
    const raster::Font& f = g_fonts[font];
    const float tw = f.TextWidth(s.c_str(), static_cast<int>(s.size()));
    const int w = static_cast<int>(std::ceil(tw)) + 2, h = static_cast<int>(std::ceil(f.Height())) + 2;
    const raster::Mask m = raster::Rasterize(f, s.c_str(), static_cast<int>(s.size()), 1, 1, w, h);
    c.Mask(x - 1, y - 1, m, rgb, 1.0f);
    return tw;
}

// Text vertically centred in a line from y to y + h.
float TextIn(gfx::Canvas& c, int font, const std::wstring& s, int x, int y, int h, uint32_t rgb)
{
    if (!g_fontsOk)
        return 0.0f;
    return Text(c, font, s, x, y + static_cast<int>(std::lround((h - g_fonts[font].Height()) * 0.5f)), rgb);
}

std::wstring Grouped(int v)
{
    std::wstring g = std::to_wstring(v < 0 ? -v : v);
    for (int i = static_cast<int>(g.size()) - 3; i > 0; i -= 3)
        g.insert(static_cast<size_t>(i), L",");
    return v < 0 ? L"-" + g : g;
}

int Top(const Metrics& m, const std::vector<Row>& rows, int i)
{
    int y = 0;
    for (int k = 0; k < i && k < static_cast<int>(rows.size()); ++k)
        y += CardHeight(m, rows[static_cast<size_t>(k)]) + m.gap;
    return y;
}

} // namespace

Metrics MetricsFor(float scale)
{
    Metrics m;
    m.pad = std::max(2, frame::Px(3, scale));
    m.gap = std::max(2, frame::Px(3, scale));
    m.icon = 48;       // the game's icons, at their own size
    m.rewardIcon = 24; // and at half
    m.textX = m.pad + m.icon + std::max(5, frame::Px(7, scale));
    m.titleH = std::max(14, frame::Px(17, scale));
    m.rewardH = m.rewardIcon + 2;
    m.moneyH = std::max(14, frame::Px(17, scale));
    return m;
}

int CardHeight(const Metrics& m, const Row& r)
{
    const int text = m.titleH + static_cast<int>(r.rewards.size()) * m.rewardH + m.moneyH;
    return 2 * m.pad + std::max(m.icon, text);
}

int Height(const Metrics& m, const std::vector<Row>& rows)
{
    return rows.empty() ? 0 : Top(m, rows, static_cast<int>(rows.size())) - m.gap;
}

RECT CardRect(const Metrics& m, const std::vector<Row>& rows, int i, int w)
{
    const int y = Top(m, rows, i);
    return RECT{0, y, w, y + CardHeight(m, rows[static_cast<size_t>(i)])};
}

RECT IconRect(const Metrics& m, const std::vector<Row>& rows, int i)
{
    // Centred in the card's height (cards with more rewards are taller).
    const int y = Top(m, rows, i) + (CardHeight(m, rows[static_cast<size_t>(i)]) - m.icon) / 2;
    return RECT{m.pad, y, m.pad + m.icon, y + m.icon};
}

RECT RewardIconRect(const Metrics& m, const std::vector<Row>& rows, int i, int j)
{
    const int y = Top(m, rows, i) + m.pad + m.titleH + j * m.rewardH + (m.rewardH - m.rewardIcon) / 2;
    return RECT{m.textX, y, m.textX + m.rewardIcon, y + m.rewardIcon};
}

int CardAt(const Metrics& m, const std::vector<Row>& rows, int x, int y, int w)
{
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const RECT r = CardRect(m, rows, i, w);
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom)
            return i;
    }
    return -1;
}

int RewardAt(const Metrics& m, const std::vector<Row>& rows, int i, int x, int y)
{
    if (i < 0 || i >= static_cast<int>(rows.size()) || x < m.textX)
        return -1;
    const int first = Top(m, rows, i) + m.pad + m.titleH;
    if (y < first)
        return -1;
    const int j = (y - first) / m.rewardH;
    return j < static_cast<int>(rows[static_cast<size_t>(i)].rewards.size()) ? j : -1;
}

bool EnsureFonts(float scale)
{
    if (scale == g_fontScale)
        return g_fontsOk;
    for (raster::Font& f : g_fonts)
        f.Destroy();
    g_fontScale = scale;
    g_fontsOk = g_fonts[kFontTitle].Create(L"Bahnschrift", std::max(10, frame::Px(13, scale)), 400) &&
                g_fonts[kFontReward].Create(L"Bahnschrift", std::max(10, frame::Px(13, scale)), 600) &&
                g_fonts[kFontSmall].Create(L"Bahnschrift", std::max(9, frame::Px(12, scale)), 400);
    return g_fontsOk;
}

void Paint(gfx::Canvas& c, const Metrics& m, const std::vector<Row>& rows)
{
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const Row& r = rows[static_cast<size_t>(i)];
        const RECT card = CardRect(m, rows, i, c.w);
        // The card: an edge (gold when selected), the dark inside.
        Fill(c, card.left, card.top, card.right, card.bottom, r.selected ? kSelectedEdge : kCardEdge);
        Fill(c, card.left + 1, card.top + 1, card.right - 1, card.bottom - 1, kCard);
        Clear(c, IconRect(m, rows, i));
        if (!g_fontsOk)
            continue;
        const int x = card.left + m.textX, maxW = card.right - 4 - x;
        int y = card.top + m.pad;
        TextIn(c, kFontTitle, Fit(g_fonts[kFontTitle], r.title, static_cast<float>(maxW)), x, y, m.titleH, kTitleRgb);
        y += m.titleH;
        for (int j = 0; j < static_cast<int>(r.rewards.size()); ++j) {
            Clear(c, RewardIconRect(m, rows, i, j));
            const int nx = x + m.rewardIcon + 5;
            TextIn(c, kFontReward, Fit(g_fonts[kFontReward], r.rewards[static_cast<size_t>(j)], static_cast<float>(card.right - 4 - nx)), nx, y,
                   m.rewardH, kRewardRgb);
            y += m.rewardH;
        }
        float w = TextIn(c, kFontSmall, Grouped(r.cash) + L" cr", x, y, m.moneyH, kCashRgb);
        w += TextIn(c, kFontSmall, L"  ·  ", x + static_cast<int>(std::ceil(w)), y, m.moneyH, kDimRgb);
        TextIn(c, kFontSmall, Grouped(r.xp) + L" XP", x + static_cast<int>(std::ceil(w)), y, m.moneyH, kXpRgb);
    }
}

} // namespace prk::missionmap::list
