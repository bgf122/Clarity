#include "is_paint.h"

#include "../../core/frame_paint.h"
#include "../../core/text_raster.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace prk::itemsearch::paint {

namespace {

// (the damage meter's and the friends list's colours)
constexpr uint32_t kPanel = 0x0E1318, kEdge = 0x2B3540, kTrackRgb = 0x141B23, kLit = 0x1C2A33, kButton = 0x1C242D, kButtonHover = 0x17766B;
constexpr uint32_t kText = 0xF0F2F4, kDim = 0x8A96A2, kOff = 0x5A6672;
constexpr int kPad = 6, kColsH = 20, kRowH = 28, kFootH = 6, kScrollW = 4, kIcon = 24;
constexpr int kQlW = 76, kStepW = 18, kStepTop = 6, kBarY = 15; // the slider's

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
    const float px[4] = {((rgb >> 16) & 0xFF) / 255.0f, ((rgb >> 8) & 0xFF) / 255.0f, (rgb & 0xFF) / 255.0f, 1.0f};
    for (int y = std::max(0, y0); y < std::min(c.h, y1); ++y)
        for (int x = std::max(0, x0); x < std::min(c.w, x1); ++x)
            std::copy(px, px + 4, &c.px[(static_cast<size_t>(y) * c.w + x) * 4]);
}

int Right(int w, int h, int count)
{
    return w - kPad - (count > RowsIn(h) ? kScrollW + 3 : 0);
}

// The slider's track, from its first pixel to past its last.
int TrackFrom()
{
    return kPad + kQlW + kStepW + 12;
}
int TrackTo(int w)
{
    return w - kPad - kStepW - 12;
}

int XOf(int ql, int w, int lo, int hi)
{
    return TrackFrom() + (hi > lo ? (TrackTo(w) - 1 - TrackFrom()) * (ql - lo) / (hi - lo) : 0);
}

void StepButton(gfx::Canvas& c, int x, bool more, bool can, bool hover)
{
    hover &= can;
    Fill(c, x, kStepTop, x + kStepW, kStepTop + kStepW, hover ? frame::kTealRgb : kEdge);
    Fill(c, x + 1, kStepTop + 1, x + kStepW - 1, kStepTop + kStepW - 1, hover ? kButtonHover : kButton);
    const uint32_t rgb = can ? kText : kOff;
    const int mid = kStepW / 2;
    Fill(c, x + mid - 4, kStepTop + mid - 1, x + mid + 4, kStepTop + mid + 1, rgb);
    if (more)
        Fill(c, x + mid - 1, kStepTop + mid - 4, x + mid + 1, kStepTop + mid + 4, rgb);
}

} // namespace

bool EnsureFonts()
{
    if (g_tried)
        return g_ok;
    g_tried = true;
    g_ok = g_fonts[kFontBold].Create(L"Bahnschrift", 15, 600) && g_fonts[kFontText].Create(L"Bahnschrift", 13, 400) &&
           g_fonts[kFontSmall].Create(L"Bahnschrift", 11, 400);
    return g_ok;
}

int Height(int rows)
{
    return kColsH + rows * kRowH + kFootH;
}

int RowsIn(int h)
{
    return std::max(0, (h - Height(0)) / kRowH);
}

int RowAt(int x, int y, int w, int h, int count, int first)
{
    if (y < kColsH || x < kPad || x >= Right(w, h, count))
        return kNone;
    const int place = (y - kColsH) / kRowH;
    return place < RowsIn(h) && first + place < count ? first + place : kNone;
}

RECT IconRect(int place)
{
    const int x = kPad + 4, y = kColsH + place * kRowH + (kRowH - 2 - kIcon) / 2;
    return RECT{x, y, x + kIcon, y + kIcon};
}

void PaintList(gfx::Canvas& c, const List& l)
{
    EnsureFonts();
    const int w = c.w, h = c.h, places = RowsIn(h), right = Right(w, h, l.count);
    Fill(c, 0, 0, w, h, kEdge);
    Fill(c, 1, 1, w - 1, h - 1, kPanel);
    const int nameX = kPad + kIcon + 12, qlX = right - 6;
    if (!l.note.empty()) {
        Text(c, kFontText, l.note, 0, w, kColsH, std::min(places, 6) * kRowH, 2, kDim);
        return;
    }
    Text(c, kFontSmall, std::to_wstring(l.count) + (l.count == 1 ? L" item" : L" items"), nameX, w, 1, kColsH, 0, kDim);
    Text(c, kFontSmall, L"QL", 0, qlX, 1, kColsH, 1, kDim);
    for (int i = 0; i < places && i < static_cast<int>(l.rows.size()); ++i) {
        const Row& r = l.rows[static_cast<size_t>(i)];
        const int y = kColsH + i * kRowH, th = kRowH - 2;
        Fill(c, kPad, y, right, y + th, l.hover == l.first + i ? kLit : kTrackRgb);
        if (r.shown)
            Fill(c, kPad, y, kPad + 2, y + th, frame::kTealRgb);
        const std::wstring ql = r.lo == r.hi ? std::to_wstring(r.hi) : std::to_wstring(r.lo) + L" – " + std::to_wstring(r.hi);
        Text(c, kFontText, ql, 0, qlX, y, th, 1, r.lo == r.hi ? kDim : kText);
        Text(c, kFontText, Fit(kFontText, r.name, qlX - static_cast<int>(Width(kFontText, ql)) - 12 - nameX), nameX, w, y, th, 0, r.rgb);
    }
    if (l.count > places) {
        const int track = places * kRowH - 2, bar = std::max(12, static_cast<int>(static_cast<long long>(track) * places / l.count));
        const int y = kColsH + static_cast<int>(static_cast<long long>(track - bar) * std::clamp(l.first, 0, l.count - places) / (l.count - places));
        Fill(c, w - kPad - kScrollW, kColsH, w - kPad, kColsH + track, kTrackRgb);
        Fill(c, w - kPad - kScrollW, y, w - kPad, y + bar, frame::kTealRgb);
    }
}

void PaintLabel(gfx::Canvas& c)
{
    EnsureFonts();
    // (over the window's own background: every pixel of a letter full or clear, or the world shows through its edges)
    gfx::Canvas t;
    t.Reset(c.w, c.h);
    Text(t, kFontText, L"Search", 4, c.w, 0, c.h, 0, kText);
    for (int y = 0; y < c.h; ++y)
        for (int x = 0; x < c.w; ++x)
            if (t.px[(static_cast<size_t>(y) * c.w + x) * 4 + 3] >= 0.45f)
                c.Blend(x, y, kText, 1.0f);
}

Part SliderAt(int x, int y, int w)
{
    if (y < 0 || y >= kSliderH || x < 0 || x >= w)
        return kNothing;
    const bool row = y >= kStepTop && y < kStepTop + kStepW;
    const int less = kPad + kQlW, more = w - kPad - kStepW;
    if (row && x >= less && x < less + kStepW)
        return kLess;
    if (row && x >= more && x < more + kStepW)
        return kMore;
    return y < 28 && x >= TrackFrom() - 6 && x < TrackTo(w) + 6 ? kTrack : kNothing;
}

int QlAt(int x, int w, int lo, int hi)
{
    const int from = TrackFrom(), length = std::max(1, TrackTo(w) - 1 - from);
    return lo + static_cast<int>(std::lround(static_cast<float>(std::clamp(x - from, 0, length)) * (hi - lo) / length));
}

void PaintSlider(gfx::Canvas& c, const Slider& s)
{
    EnsureFonts();
    const int w = c.w, h = c.h, from = TrackFrom(), to = TrackTo(w);
    Fill(c, 0, 0, w, h, kEdge);
    Fill(c, 1, 1, w - 1, h - 1, kPanel);
    Text(c, kFontSmall, L"QL", kPad + 6, w, kStepTop + 1, kStepW, 0, kDim);
    Text(c, kFontBold, std::to_wstring(s.ql), kPad + 26, w, kStepTop, kStepW, 0, kText);
    StepButton(c, kPad + kQlW, false, s.ql > s.lo, s.hover == kLess);
    StepButton(c, w - kPad - kStepW, true, s.ql < s.hi, s.hover == kMore);
    const int x = XOf(s.ql, w, s.lo, s.hi);
    Fill(c, from - 1, kBarY - 3, to + 1, kBarY + 3, kEdge);
    Fill(c, from, kBarY - 2, to, kBarY + 2, kTrackRgb);
    Fill(c, from, kBarY - 2, x, kBarY + 2, frame::kTealRgb);
    for (const int m : s.marks) { // the item's name changes here
        const int mx = XOf(m, w, s.lo, s.hi);
        Fill(c, mx, kBarY - 5, mx + 1, kBarY + 6, kDim);
    }
    const bool lit = s.dragging || s.hover == kTrack;
    c.RoundRect(x - 4.5f, kBarY - 8.0f, x + 5.5f, kBarY + 8.0f, 2.5f, 0x05080A, 0x05080A, 1.0f);
    c.RoundRect(x - 3.5f, kBarY - 7.0f, x + 4.5f, kBarY + 7.0f, 2.0f, lit ? 0xFFFFFF : 0xD6DCE2, lit ? 0xB9F2E8 : 0x8E99A4, 1.0f);
    // The two ends.
    Text(c, kFontSmall, std::to_wstring(s.lo), from, w, 24, 14, 0, kDim);
    Text(c, kFontSmall, std::to_wstring(s.hi), 0, to, 24, 14, 1, kDim);
}

} // namespace prk::itemsearch::paint
