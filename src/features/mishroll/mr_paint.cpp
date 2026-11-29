#include "mr_paint.h"

#include "../../core/text_raster.h"

#include <algorithm>
#include <cmath>

namespace prk::mishroll::paint {

namespace {

constexpr uint32_t kPanel = 0x0E1318, kEdge = 0x2B3540;
constexpr uint32_t kNameRgb = 0xFFB347, kQlRgb = 0x9FC8FF;

enum { kFontText, kFontBold, kFontSmall, kFontCount };
raster::Font g_fonts[kFontCount];
bool g_fontsTried = false, g_fontsOk = false;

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

float Width(int font, const std::wstring& s)
{
    return g_fontsOk ? g_fonts[font].TextWidth(s.c_str(), static_cast<int>(s.size())) : 0.0f;
}

std::wstring Fit(int font, const std::wstring& s, float maxW)
{
    if (Width(font, s) <= maxW)
        return s;
    std::wstring t = s;
    while (!t.empty()) {
        t.pop_back();
        while (!t.empty() && t.back() == L' ')
            t.pop_back();
        if (Width(font, t + L"...") <= maxW)
            return t + L"...";
    }
    return L"...";
}

// Text in a line from y to y + h (vertically centred), left at x; returns its width.
float Text(gfx::Canvas& c, int font, const std::wstring& s, int x, int y, int h, uint32_t rgb)
{
    if (s.empty() || !g_fontsOk)
        return 0.0f;
    const raster::Font& f = g_fonts[font];
    const float tw = f.TextWidth(s.c_str(), static_cast<int>(s.size()));
    const int w = static_cast<int>(std::ceil(tw)) + 2, fh = static_cast<int>(std::ceil(f.Height())) + 2;
    const int top = y + static_cast<int>(std::lround((h - f.Height()) * 0.5f));
    const raster::Mask m = raster::Rasterize(f, s.c_str(), static_cast<int>(s.size()), 1, 1, w, fh);
    c.Mask(x - 1, top - 1, m, rgb, 1.0f);
    return tw;
}

} // namespace

bool EnsureFonts()
{
    if (g_fontsTried)
        return g_fontsOk;
    g_fontsTried = true;
    g_fontsOk = g_fonts[kFontText].Create(L"Bahnschrift", 13, 400) && g_fonts[kFontBold].Create(L"Bahnschrift", 13, 600) &&
                g_fonts[kFontSmall].Create(L"Bahnschrift", 12, 400);
    return g_fontsOk;
}

std::wstring Grouped(int v)
{
    std::wstring g = std::to_wstring(v < 0 ? -v : v);
    for (int i = static_cast<int>(g.size()) - 3; i > 0; i -= 3)
        g.insert(static_cast<size_t>(i), L",");
    return v < 0 ? L"-" + g : g;
}

// --- the row ---

RECT RowIconRect(int /*w*/, int h)
{
    const int y = (h - kRowIcon) / 2;
    return RECT{8, y, 8 + kRowIcon, y + kRowIcon};
}

RECT RowButtonRect(int i, int w, int h)
{
    const int right = w - kRowButtonInset - (i == 0 ? kRowButtonW + kRowButtonGap : 0);
    const int top = h - kRowButtonInset + 2 - kRowButtonH;
    return RECT{right - kRowButtonW, top, right, top + kRowButtonH};
}

void PaintRow(gfx::Canvas& c, const RowState& s)
{
    EnsureFonts();
    Panel(c, 0, 0, c.w, c.h, kEdge, kPanel);
    const int textX = 8 + kRowIcon + 8;
    const float wide = static_cast<float>(c.w - 8 - textX);                               // line 1: the whole width
    const float note = static_cast<float>(RowButtonRect(0, c.w, c.h).left - 6 - textX); // line 2: left of the buttons
    const RECT b = RowButtonRect(0, c.w, c.h);
    const int line1 = 2, line1H = b.top - 2, line2 = b.top, line2H = b.bottom - b.top;
    switch (s.kind) {
    case RowState::kChecking:
        Text(c, kFontText, Fit(kFontText, L"Chosen reward: checking...", wide), textX, line1, line1H, kDimRgb);
        break;
    case RowState::kNone:
        Text(c, kFontText, Fit(kFontText, L"No chosen reward", wide), textX, line1, line1H, kTextRgb);
        Text(c, kFontSmall, Fit(kFontSmall, L"Random rewards", note), textX, line2, line2H, kDimRgb);
        break;
    case RowState::kChosen: {
        const std::wstring ql = L"  QL " + std::to_wstring(s.ql);
        const float qlW = Width(kFontText, ql);
        const float nameW = Text(c, kFontBold, Fit(kFontBold, s.name, wide - qlW), textX, line1, line1H, kNameRgb);
        Text(c, kFontText, ql, textX + static_cast<int>(std::ceil(nameW)), line1, line1H, kQlRgb);
        const std::wstring second = s.cost > 0 ? Grouped(s.cost) + L" cr a roll" : L"3-mission chain";
        Text(c, kFontSmall, Fit(kFontSmall, second, note), textX, line2, line2H, kGoldRgb);
        break;
    }
    }
    Clear(c, RowIconRect(c.w, c.h)); // the item's icon (the game's)
    for (int i = 0; i < 2; ++i)      // the game's buttons
        Clear(c, RowButtonRect(i, c.w, c.h));
}

void PaintBackground(gfx::Canvas& c)
{
    Fill(c, 0, 0, c.w, c.h, kPanel);
}

void PaintLine(gfx::Canvas& c, const std::wstring& text, uint32_t rgb)
{
    EnsureFonts();
    Fill(c, 0, 0, c.w, c.h, kPanel);
    Text(c, kFontText, Fit(kFontText, text, static_cast<float>(c.w - 12)), 6, 0, c.h, rgb);
}

} // namespace prk::mishroll::paint
