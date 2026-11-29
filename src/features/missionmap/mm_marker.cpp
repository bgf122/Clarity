#include "mm_marker.h"

#include "../../core/text_raster.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace prk::missionmap::marker {

namespace {

// The minimap's badge and glyph colours (minimap.cpp PaintBadge / MakeCompass / ZoomButtons).
constexpr uint32_t kEdge = 0x0B0C0E, kRingDark = 0x2C3136, kRingLight = 0x58606A, kInside = 0x15181B;
constexpr uint32_t kTeal = 0x28D2BE, kGlyphEdge = 0x0C0C0C, kGold = 0xFFC83C, kGoldDark = 0xA87A12;

struct Premul {
    float r = 0, g = 0, b = 0, a = 0;
};

void Over(Premul& d, uint32_t rgb, float a)
{
    if (a <= 0.0f)
        return;
    a = std::min(a, 1.0f);
    d.r = ((rgb >> 16) & 0xFF) / 255.0f * a + d.r * (1.0f - a);
    d.g = ((rgb >> 8) & 0xFF) / 255.0f * a + d.g * (1.0f - a);
    d.b = (rgb & 0xFF) / 255.0f * a + d.b * (1.0f - a);
    d.a = a + d.a * (1.0f - a);
}

uint32_t Mix(uint32_t a, uint32_t b, float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    uint32_t out = 0;
    for (int sh = 0; sh < 24; sh += 8)
        out |= static_cast<uint32_t>(std::lround(((a >> sh) & 0xFF) * (1.0f - t) + ((b >> sh) & 0xFF) * t)) << sh;
    return out;
}

// How much of the pixel at distance d lies between radii r0 and r1.
float RingCover(float d, float r0, float r1)
{
    return std::clamp(d - r0 + 0.5f, 0.0f, 1.0f) * std::clamp(r1 - d + 0.5f, 0.0f, 1.0f);
}

raster::Font g_font;
bool g_fontTried = false;

// The ink's extent along one axis, to a fraction of a pixel: the first and last rows / columns with ink, less
// the part of them the ink doesn't cover (their strongest coverage). False if there's no ink.
bool InkExtent(const raster::Mask& m, bool columns, float* lo, float* hi)
{
    const int n = columns ? m.w : m.h, across = columns ? m.h : m.w;
    int first = -1, last = -1;
    float firstCover = 0.0f, lastCover = 0.0f;
    for (int i = 0; i < n; ++i) {
        float cover = 0.0f;
        for (int j = 0; j < across; ++j)
            cover = std::max(cover, columns ? m.At(i, j) : m.At(j, i));
        if (cover > 0.02f) {
            if (first < 0) {
                first = i;
                firstCover = cover;
            }
            last = i;
            lastCover = cover;
        }
    }
    if (first < 0)
        return false;
    *lo = first + (1.0f - std::min(firstCover, 1.0f));
    *hi = last + std::min(lastCover, 1.0f);
    return true;
}

// The mask moved by (dx, dy) pixels, fractions too (bilinear).
raster::Mask Shift(const raster::Mask& m, float dx, float dy)
{
    raster::Mask out(m.w, m.h);
    const int ix = static_cast<int>(std::floor(dx)), iy = static_cast<int>(std::floor(dy));
    const float fx = dx - ix, fy = dy - iy;
    for (int y = 0; y < m.h; ++y)
        for (int x = 0; x < m.w; ++x) {
            const int sx = x - ix, sy = y - iy; // out(x, y) takes from (x - dx, y - dy)
            const float v = m.At(sx, sy) * (1 - fx) * (1 - fy) + m.At(sx - 1, sy) * fx * (1 - fy) + m.At(sx, sy - 1) * (1 - fx) * fy +
                            m.At(sx - 1, sy - 1) * fx * fy;
            out.a[static_cast<size_t>(y) * m.w + x] = v;
        }
    return out;
}

// The number's coverage in a kCanvas cell, its ink's box centred on the cell's middle.
raster::Mask Glyph(int number)
{
    const std::wstring s = std::to_wstring(number);
    const int n = static_cast<int>(s.size());
    const float tw = g_font.TextWidth(s.c_str(), n);
    const int x = static_cast<int>(std::lround((kCanvas - tw) * 0.5f));
    const int y = static_cast<int>(std::lround((kCanvas - g_font.Height()) * 0.5f));
    raster::Mask m = raster::Rasterize(g_font, s.c_str(), n, x, y, kCanvas, kCanvas);
    float x0, x1, y0, y1;
    if (InkExtent(m, true, &x0, &x1) && InkExtent(m, false, &y0, &y1))
        m = Shift(m, kCanvas * 0.5f - (x0 + x1) * 0.5f, kCanvas * 0.5f - (y0 + y1) * 0.5f);
    return m;
}

} // namespace

std::vector<uint32_t> Paint(int number, bool selected, int texW, int texH)
{
    if (!g_fontTried) {
        g_fontTried = true;
        if (!g_font.Create(L"Bahnschrift", 14, FW_BOLD))
            g_font.Create(L"Segoe UI", 14, FW_BOLD);
    }
    raster::Mask glyph, edge;
    if (g_font.dc) {
        glyph = Glyph(number);
        edge = raster::Dilate(glyph, 1);
    }
    const float c = kCanvas * 0.5f;
    std::vector<uint32_t> px(static_cast<size_t>(texW) * texH, 0);
    for (int y = 0; y < std::min(kCanvas, texH); ++y)
        for (int x = 0; x < std::min(kCanvas, texW); ++x) {
            const float dx = x + 0.5f - c, dy = y + 0.5f - c;
            const float d = std::sqrt(dx * dx + dy * dy);
            const float light = d > 0.0f ? (-dx * 0.45f - dy * 0.9f) / d : 0.0f; // -1..1, the top lighter
            Premul p;
            Over(p, kEdge, RingCover(d, -1.0f, kBadgeR)); // a dark edge
            // The ring: gunmetal, or on the selected one gold (lit from the top the same way).
            const uint32_t ring = selected ? Mix(kGoldDark, kGold, light * 0.5f + 0.5f) : Mix(kRingDark, kRingLight, light * 0.5f + 0.5f);
            Over(p, ring, RingCover(d, -1.0f, kBadgeR - 1.0f));
            Over(p, kInside, RingCover(d, -1.0f, kBadgeR - 3.0f));                               // the inside
            if (g_font.dc) { // the number in teal over its dark outline
                Over(p, kGlyphEdge, edge.At(x, y));
                Over(p, kTeal, glyph.At(x, y));
            }
            if (p.a <= 0.0f)
                continue;
            auto ch = [&](float v) { return static_cast<uint32_t>(std::lround(std::clamp(v / p.a, 0.0f, 1.0f) * 255.0f)); };
            px[static_cast<size_t>(y) * texW + x] =
                (static_cast<uint32_t>(std::lround(std::clamp(p.a, 0.0f, 1.0f) * 255.0f)) << 24) | (ch(p.r) << 16) | (ch(p.g) << 8) | ch(p.b);
        }
    return px;
}

} // namespace prk::missionmap::marker
