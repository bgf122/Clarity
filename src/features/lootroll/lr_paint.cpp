#include "lr_paint.h"

#include "../../core/frame_paint.h"
#include "../../core/text_raster.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <utility>

namespace prk::lootroll::paint {

namespace {

using Pts = std::vector<std::pair<float, float>>;

constexpr float kFrameScale = 0.75f; // the frame's ring and cut (the bars' frame at 75%)
constexpr int kPad = 12;             // the frame's edge -> the content
constexpr int kTextX = kPad + kIcon + 12;
constexpr int kLine1Y = 12, kLine1H = 22;
constexpr int kLine2Y = 44, kLine2H = 24;
constexpr int kButtonW = 66, kButtonGap = 5; // a word's button
constexpr int kIconW = 38, kIconGap = 5;     // a bare icon's room
// A bare icon's box: clear of the frame's ring and its teal line along the bottom (at kH - 5.5).
constexpr int kIconTop = 38, kIconBottom = 70, kIconMaxH = 30;
constexpr int kBarH = 10;
constexpr uint32_t kNameRgb = 0xE6E9EC, kQlRgb = 0x9FC8FF, kTagRgb = 0xFF7A6B;
constexpr uint32_t kNeedRgb = 0xE8C547, kPassRgb = 0xE0503C;

enum { kFontName, kFontButton, kFontSmall, kFontText, kFontCount };
raster::Font g_fonts[kFontCount];
bool g_fontsTried = false, g_fontsOk = false;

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

// Text in a line from y to y + h (vertically centred), left at x; a dark shadow under it if asked. Its width.
float Text(gfx::Canvas& c, int font, const std::wstring& s, int x, int y, int h, uint32_t rgb, bool shadow = false)
{
    if (s.empty() || !g_fontsOk)
        return 0.0f;
    const raster::Font& f = g_fonts[font];
    const float tw = f.TextWidth(s.c_str(), static_cast<int>(s.size()));
    const int w = static_cast<int>(std::ceil(tw)) + 2, fh = static_cast<int>(std::ceil(f.Height())) + 2;
    const int top = y + static_cast<int>(std::lround((h - f.Height()) * 0.5f));
    const raster::Mask m = raster::Rasterize(f, s.c_str(), static_cast<int>(s.size()), 1, 1, w, fh);
    if (shadow)
        c.Mask(x, top, m, 0x000000, 0.85f);
    c.Mask(x - 1, top - 1, m, rgb, 1.0f);
    return tw;
}

void Clear(gfx::Canvas& c, const RECT& r)
{
    for (int y = std::max(0, static_cast<int>(r.top)); y < std::min(c.h, static_cast<int>(r.bottom)); ++y)
        for (int x = std::max(0, static_cast<int>(r.left)); x < std::min(c.w, static_cast<int>(r.right)); ++x)
            std::fill_n(&c.px[(static_cast<size_t>(y) * c.w + x) * 4], 4, 0.0f);
}

// Every pixel fully opaque or fully clear (half-clear pixels blend with whatever the GUI drew before them and
// still block what comes after).
void Harden(gfx::Canvas& c, const RECT& r)
{
    for (int y = std::max(0, static_cast<int>(r.top)); y < std::min(c.h, static_cast<int>(r.bottom)); ++y)
        for (int x = std::max(0, static_cast<int>(r.left)); x < std::min(c.w, static_cast<int>(r.right)); ++x) {
            float* p = &c.px[(static_cast<size_t>(y) * c.w + x) * 4];
            if (p[3] >= 0.5f) {
                for (int i = 0; i < 3; ++i)
                    p[i] = std::min(1.0f, p[i] / p[3]);
                p[3] = 1.0f;
            } else {
                std::fill_n(p, 4, 0.0f);
            }
        }
}

// An ellipse filled, antialiased, its colour from top to bottom.
void Ellipse(gfx::Canvas& c, float cx, float cy, float rx, float ry, uint32_t top, uint32_t bottom, float alpha = 1.0f)
{
    for (int y = static_cast<int>(std::floor(cy - ry - 1)); y <= static_cast<int>(std::ceil(cy + ry + 1)); ++y)
        for (int x = static_cast<int>(std::floor(cx - rx - 1)); x <= static_cast<int>(std::ceil(cx + rx + 1)); ++x) {
            const float dx = (x + 0.5f - cx) / rx, dy = (y + 0.5f - cy) / ry;
            const float d = (std::sqrt(dx * dx + dy * dy) - 1.0f) * std::min(rx, ry);
            const float t = std::clamp((y + 0.5f - (cy - ry)) / (2 * ry), 0.0f, 1.0f);
            c.Blend(x, y, gfx::Canvas::Mix(top, bottom, t), alpha * std::clamp(0.5f - d, 0.0f, 1.0f));
        }
}

// Under an icon: the game's own item slot is drawn there (the active GUI's GFX_GUI_MULTILISTVIEW_SLOT_48_CLOSED, a
// game image: lootroll attaches it), 54 x 54 round the 48 px icon. This is what shows with no icon, and in the preview:
// a stand-in in ndGUI's look (black, a 1 px teal edge; the game's Default skin has a blue-grey one instead).
void Slot(gfx::Canvas& c, const RECT& icon)
{
    const int x0 = icon.left - 3, y0 = icon.top - 3, x1 = icon.right + 3, y1 = icon.bottom + 3;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
            c.Blend(x, y, (x == x0 || y == y0 || x == x1 - 1 || y == y1 - 1) ? 0x4D8C92 : 0x000000, 1.0f);
}

// --- the icons -----------------------------------------------------------------------------------------------

struct V3 {
    float x, y, z;
};

// A die in 3D (orthographic), turned by yaw round the upright and tilted by pitch toward you: a dark outline round
// the whole die only (none between its faces - at icon sizes those made it a mess), each face you see a flat shade
// by which way it faces (up white, the left side light grey, the right greyer), black pips. top / right / front: the
// numbers on its +Y, +X and +Z faces (opposite faces add up to 7).
void Die(gfx::Canvas& c, float cx, float cy, float size, float yaw, float pitch, int top, int right, int front, bool hot)
{
    auto turn = [&](V3 p) {
        const float x = p.x * std::cos(yaw) + p.z * std::sin(yaw), z = -p.x * std::sin(yaw) + p.z * std::cos(yaw);
        const float y = p.y * std::cos(pitch) - z * std::sin(pitch), z2 = p.y * std::sin(pitch) + z * std::cos(pitch);
        return V3{x, y, z2};
    };
    const float k = size * 0.5f / 1.75f;
    auto screen = [&](V3 p) { return std::make_pair(cx + p.x * k, cy - p.y * k); };
    struct Face {
        V3 n, u, v;
        int pips;
    };
    const Face faces[6] = {{{0, 1, 0}, {1, 0, 0}, {0, 0, -1}, top},   {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}, 7 - top},
                           {{1, 0, 0}, {0, 0, -1}, {0, -1, 0}, right}, {{-1, 0, 0}, {0, 0, 1}, {0, -1, 0}, 7 - right},
                           {{0, 0, 1}, {1, 0, 0}, {0, -1, 0}, front},  {{0, 0, -1}, {-1, 0, 0}, {0, -1, 0}, 7 - front}};
    auto on = [&](const Face& f, float a, float b) {
        return turn(V3{f.n.x + f.u.x * a + f.v.x * b, f.n.y + f.u.y * a + f.v.y * b, f.n.z + f.u.z * a + f.v.z * b});
    };
    // The face with its corners cut (rounded, at this size), `grow` out from the die's centre (the outline).
    auto shape = [&](const Face& f, float grow) {
        constexpr float h = 1.0f, cut = 0.24f;
        Pts pts;
        for (auto [a, b] : Pts{{-h + cut, -h}, {h - cut, -h}, {h, -h + cut}, {h, h - cut}, {h - cut, h}, {-h + cut, h}, {-h, h - cut}, {-h, -h + cut}}) {
            auto q = screen(on(f, a, b));
            q.first += (q.first - cx) * grow;
            q.second += (q.second - cy) * grow;
            pts.push_back(q);
        }
        return pts;
    };
    const float grow = 1.4f / (k * 1.6f);
    for (const Face& f : faces)
        if (turn(f.n).z > 0.02f)
            c.Polygon(shape(f, grow), 0x15171A, 1.0f);
    static const float kPos[7][6][2] = {{},
                                       {{0, 0}},
                                       {{-0.5f, -0.5f}, {0.5f, 0.5f}},
                                       {{-0.5f, -0.5f}, {0, 0}, {0.5f, 0.5f}},
                                       {{-0.5f, -0.5f}, {0.5f, -0.5f}, {-0.5f, 0.5f}, {0.5f, 0.5f}},
                                       {{-0.5f, -0.5f}, {0.5f, -0.5f}, {0, 0}, {-0.5f, 0.5f}, {0.5f, 0.5f}},
                                       {{-0.5f, -0.55f}, {0.5f, -0.55f}, {-0.5f, 0}, {0.5f, 0}, {-0.5f, 0.55f}, {0.5f, 0.55f}}};
    for (const Face& f : faces) {
        const V3 n = turn(f.n);
        if (n.z <= 0.02f)
            continue;
        const float shade = n.y > 0.5f ? 1.0f : n.x < 0 ? 0.86f : 0.72f;
        c.Polygon(shape(f, 0.0f), gfx::Canvas::Mix(0x6A7078, hot ? 0xFFFFFF : 0xF6F7F8, shade), 1.0f);
        const float pr = f.pips == 1 ? 0.3f : 0.22f;
        for (int i = 0; i < f.pips; ++i) {
            Pts disc;
            for (int s = 0; s < 14; ++s) {
                const float t = s * 6.2831853f / 14;
                disc.push_back(screen(on(f, kPos[f.pips][i][0] + pr * std::cos(t), kPos[f.pips][i][1] + pr * std::sin(t))));
            }
            c.Polygon(disc, 0x0E0F10, 1.0f);
        }
    }
}

// Need: two dice, one behind the other (as WoW's).
void Dice(gfx::Canvas& c, float cx, float cy, float size, bool hot)
{
    Die(c, cx + size * 0.17f, cy - size * 0.15f, size * 0.62f, -0.55f, 0.6f, 4, 2, 1, hot);
    Die(c, cx - size * 0.13f, cy + size * 0.1f, size * 0.72f, 0.45f, 0.55f, 5, 3, 1, hot);
}

// Greed: a stack of credits - flat notes, tilted, the ones below showing as edges; the top note with a printed
// border, an oval at each end and a medallion in the middle (no currency sign); in Clarity's teal. The whole stack
// (the notes below too) is centred on (cx, cy).
void Bills(gfx::Canvas& c, float cx, float cy, float size, bool hot)
{
    const float k = size * 0.5f;
    const float ax = 0.78f * k, ay = -0.36f * k; // along a note (u)
    const float bx = 0.30f * k, by = 0.30f * k;  // across it (v)
    constexpr int layers = 4;
    const float step = std::max(1.6f, size * 0.07f); // how much of each note below shows
    const float top = cy - layers * step * 0.5f;
    auto at = [&](float u, float v, float drop) { return std::make_pair(cx + u * ax + v * bx, top + u * ay + v * by + drop); };
    auto note = [&](float u0, float v0, float u1, float v1, float drop) { return Pts{at(u0, v0, drop), at(u1, v0, drop), at(u1, v1, drop), at(u0, v1, drop)}; };
    const uint32_t face = hot ? 0x5FE8D2 : frame::kTealRgb, deep = 0x13695C, ink = 0x061A17;
    for (int i = layers; i >= 1; --i) { // the notes below, bottom first: a dark edge and a light paper line each
        c.Polygon(note(-1.06f, -1.1f, 1.06f, 1.1f, i * step), ink, 1.0f);
        c.Polygon(note(-1.0f, -1.0f, 1.0f, 1.0f, i * step), gfx::Canvas::Mix(face, 0xFFFFFF, 0.25f), 1.0f);
    }
    c.Polygon(note(-1.06f, -1.1f, 1.06f, 1.1f, 0.0f), ink, 1.0f);
    c.Polygon(note(-1.0f, -1.0f, 1.0f, 1.0f, 0.0f), face, 1.0f);
    const float lw = std::max(0.9f, size * 0.03f);
    const Pts border = note(-0.84f, -0.7f, 0.84f, 0.7f, 0.0f);
    for (size_t i = 0; i < border.size(); ++i)
        c.Line(border[i].first, border[i].second, border[(i + 1) % 4].first, border[(i + 1) % 4].second, lw, deep, 1.0f);
    auto oval = [&](float u, float ru, float rv, uint32_t rgb) {
        Pts pts;
        for (int i = 0; i < 18; ++i) {
            const float t = i * 6.2831853f / 18;
            pts.push_back(at(u + ru * std::cos(t), rv * std::sin(t), 0.0f));
        }
        c.Polygon(pts, rgb, 1.0f);
    };
    oval(-0.58f, 0.2f, 0.42f, deep);
    oval(0.58f, 0.2f, 0.42f, deep);
    oval(0.0f, 0.3f, 0.6f, deep);
    oval(0.0f, 0.22f, 0.45f, gfx::Canvas::Mix(face, 0xFFFFFF, 0.3f));
}

// Pass: the red "no" sign (a ring with a slash), as WoW's; a ring and a bar, nothing under it cleared.
void NoSign(gfx::Canvas& c, float cx, float cy, float size, bool hot)
{
    const float r = size * 0.42f, t = std::max(2.4f, size * 0.13f);
    const uint32_t top = hot ? 0xFF6A50 : 0xE8432C, bottom = hot ? 0xD02A18 : 0xA81C10;
    for (int y = static_cast<int>(std::floor(cy - r - 2)); y <= static_cast<int>(std::ceil(cy + r + 2)); ++y)
        for (int x = static_cast<int>(std::floor(cx - r - 2)); x <= static_cast<int>(std::ceil(cx + r + 2)); ++x) {
            const float dx = x + 0.5f - cx, dy = y + 0.5f - cy, d = std::sqrt(dx * dx + dy * dy);
            const float ringD = std::fabs(d - (r - t * 0.5f)) - t * 0.5f;
            const float slashD = std::max(std::fabs(dx - dy) * 0.70710678f - t * 0.5f, d - (r - t * 0.5f));
            const float sd = std::min(ringD, slashD);
            const float edge = std::clamp(1.5f - sd, 0.0f, 1.0f), body = std::clamp(0.5f - sd, 0.0f, 1.0f);
            c.Blend(x, y, 0x1A0504, edge);
            c.Blend(x, y, gfx::Canvas::Mix(top, bottom, std::clamp((y + 0.5f - (cy - r)) / (2 * r), 0.0f, 1.0f)), body);
            if (dy < 0 && ringD < 0)
                c.Blend(x, y, 0xFFFFFF, 0.22f * body * std::clamp(-dy / r, 0.0f, 1.0f)); // light along the top
        }
}

Kind KindOfLabel(const std::wstring& label)
{
    std::wstring l;
    for (wchar_t ch : label)
        l += static_cast<wchar_t>(towlower(ch));
    return l == L"need" ? kNeed : l == L"greed" ? kGreed : l == L"pass" ? kPass : kOther;
}

uint32_t KindRgb(Kind k)
{
    return k == kNeed ? kNeedRgb : k == kGreed ? frame::kTealRgb : kPassRgb;
}

// A word's button colour, by its label (the server's words); teal for any other.
uint32_t Accent(const std::wstring& label)
{
    std::wstring l;
    for (wchar_t ch : label)
        l += static_cast<wchar_t>(towlower(ch));
    if (l == L"take")
        return 0x7ED67E;
    if (l == L"release")
        return 0x8FC1FF;
    if (l == L"forfeit")
        return 0xFF7A6B;
    return frame::kTealRgb;
}

int ButtonWidth(const std::wstring& label)
{
    return KindOfLabel(label) != kOther ? kIconW : kButtonW;
}

int ButtonGap(const std::wstring& label)
{
    return KindOfLabel(label) != kOther ? kIconGap : kButtonGap;
}

int ButtonsLeft(const std::vector<std::wstring>& buttons)
{
    const int n = std::min(static_cast<int>(buttons.size()), kMaxButtons);
    int w = 0;
    for (int i = 0; i < n; ++i)
        w += ButtonWidth(buttons[static_cast<size_t>(i)]) + (i ? ButtonGap(buttons[static_cast<size_t>(i)]) : 0);
    return kW - kPad - w;
}

} // namespace

bool EnsureFonts()
{
    if (g_fontsTried)
        return g_fontsOk;
    g_fontsTried = true;
    g_fontsOk = g_fonts[kFontName].Create(L"Bahnschrift", 15, 600) && g_fonts[kFontButton].Create(L"Bahnschrift", 13, 600) &&
                g_fonts[kFontSmall].Create(L"Bahnschrift", 11, 600) && g_fonts[kFontText].Create(L"Bahnschrift", 13, 400);
    return g_fontsOk;
}

void PaintChoiceIcon(gfx::Canvas& c, Kind kind, float cx, float cy, float size, bool hot)
{
    if (kind == kNeed)
        Dice(c, cx, cy, size, hot);
    else if (kind == kGreed)
        Bills(c, cx, cy, size * 0.9f, hot);
    else if (kind == kPass)
        NoSign(c, cx, cy, size * 0.9f, hot);
}

namespace {

// An icon drawn into `box`: painted aside, measured (what it covers), made smaller if it doesn't fit maxW x maxH,
// and pasted centred in the box - so no icon reaches past it whatever its shape. With an edge colour (hovered), a
// rim of it round the icon's own outline, under the icon.
// Each state is drawn once and kept (pasting it is cheap; drawing it with its rim took most of a row's repaint).
constexpr int kFitPad = 8; // room round the box for the rim
std::map<std::string, gfx::Canvas> g_fitted; // the icon and its rim, the box at (kFitPad, kFitPad)

void DrawIconFit(gfx::Canvas& c, Kind kind, const RECT& box, float size, float maxW, float maxH, bool hot, float dy, uint32_t edgeRgb);

void PaintIconFit(gfx::Canvas& c, Kind kind, const RECT& box, float size, float maxW, float maxH, bool hot, float dy, uint32_t edgeRgb = 0)
{
    const int bw = box.right - box.left, bh = box.bottom - box.top;
    char key[160];
    sprintf_s(key, "%d|%.2f|%.2f|%.2f|%d|%.1f|%08X|%d|%d", static_cast<int>(kind), size, maxW, maxH, hot ? 1 : 0, dy, edgeRgb, bw, bh);
    auto it = g_fitted.find(key);
    if (it == g_fitted.end()) {
        gfx::Canvas f;
        f.Reset(bw + 2 * kFitPad, bh + 2 * kFitPad);
        DrawIconFit(f, kind, RECT{kFitPad, kFitPad, kFitPad + bw, kFitPad + bh}, size, maxW, maxH, hot, dy, edgeRgb);
        it = g_fitted.emplace(key, std::move(f)).first;
    }
    c.Paste(it->second, box.left - kFitPad, box.top - kFitPad);
}

void DrawIconFit(gfx::Canvas& c, Kind kind, const RECT& box, float size, float maxW, float maxH, bool hot, float dy, uint32_t edgeRgb)
{
    for (int pass = 0; pass < 2; ++pass) {
        gfx::Canvas t;
        t.Reset(96, 96);
        PaintChoiceIcon(t, kind, 48.0f, 48.0f, size, hot);
        int x0 = t.w, y0 = t.h, x1 = -1, y1 = -1;
        for (int y = 0; y < t.h; ++y)
            for (int x = 0; x < t.w; ++x)
                if (t.px[(static_cast<size_t>(y) * t.w + x) * 4 + 3] > 0.02f) {
                    x0 = std::min(x0, x), x1 = std::max(x1, x);
                    y0 = std::min(y0, y), y1 = std::max(y1, y);
                }
        if (x1 < 0)
            return;
        const float bw = static_cast<float>(x1 - x0 + 1), bh = static_cast<float>(y1 - y0 + 1);
        const float fit = std::min(maxW / bw, maxH / bh);
        if (fit < 1.0f && pass == 0) {
            size *= fit;
            continue;
        }
        const int ox = static_cast<int>(std::lround((box.left + box.right) * 0.5f - (x0 + bw * 0.5f)));
        const int oy = static_cast<int>(std::lround((box.top + box.bottom) * 0.5f - (y0 + bh * 0.5f) + dy));
        if (edgeRgb) {
            // The outline only: the icon with its holes filled (the "no" sign's insides), i.e. everything the
            // outside can't reach.
            raster::Mask m(t.w, t.h);
            std::vector<uint8_t> outside(m.a.size(), 0);
            std::vector<int> todo;
            for (int x = 0; x < t.w; ++x)
                todo.insert(todo.end(), {x, (t.h - 1) * t.w + x});
            for (int y = 0; y < t.h; ++y)
                todo.insert(todo.end(), {y * t.w, y * t.w + t.w - 1});
            while (!todo.empty()) {
                const int i = todo.back();
                todo.pop_back();
                if (outside[static_cast<size_t>(i)] || t.px[static_cast<size_t>(i) * 4 + 3] > 0.5f)
                    continue;
                outside[static_cast<size_t>(i)] = 1;
                const int x = i % t.w, y = i / t.w;
                if (x > 0)
                    todo.push_back(i - 1);
                if (x + 1 < t.w)
                    todo.push_back(i + 1);
                if (y > 0)
                    todo.push_back(i - t.w);
                if (y + 1 < t.h)
                    todo.push_back(i + t.w);
            }
            for (size_t i = 0; i < m.a.size(); ++i)
                m.a[i] = outside[i] ? t.px[i * 4 + 3] : 1.0f;
            // The rim: the filled icon grown, outside it only (never in its holes).
            auto rim = [&](int radius) {
                raster::Mask d = raster::Dilate(m, radius);
                for (size_t i = 0; i < d.a.size(); ++i)
                    if (!outside[i])
                        d.a[i] = 0.0f;
                return d;
            };
            c.Mask(ox, oy, rim(3), edgeRgb, 0.35f); // a soft outer edge...
            c.Mask(ox, oy, rim(2), edgeRgb, 0.9f);  // ...round a bright rim
        }
        c.Paste(t, ox, oy);
        return;
    }
}

} // namespace

// --- a roll's row ---

RECT SlotRect(const RECT& icon)
{
    return RECT{icon.left - 3, icon.top - 3, icon.right + 3, icon.bottom + 3};
}

RECT IconRect()
{
    const int y = (kH - kIcon) / 2;
    return RECT{kPad, y, kPad + kIcon, y + kIcon};
}

RECT ButtonRect(int i, const std::vector<std::wstring>& buttons)
{
    int x = ButtonsLeft(buttons);
    for (int j = 0; j < i; ++j)
        x += ButtonWidth(buttons[static_cast<size_t>(j)]) + ButtonGap(buttons[static_cast<size_t>(j + 1)]);
    if (KindOfLabel(buttons[static_cast<size_t>(i)]) != kOther)
        return RECT{x, kIconTop, x + kIconW, kIconBottom};
    return RECT{x, kLine2Y, x + kButtonW, kLine2Y + kLine2H};
}

RECT BarRect(const std::vector<std::wstring>& buttons)
{
    const int bezel = frame::Bezel(kFrameScale) + 1;
    const int right = (buttons.empty() ? kW - kPad : ButtonsLeft(buttons) - 10) - bezel;
    const int y = kLine2Y + (kLine2H - kBarH) / 2;
    return RECT{kTextX + bezel, y, right, y + kBarH};
}

RECT TickRect(const std::vector<std::wstring>& buttons)
{
    return BarRect(buttons);
}

RECT ChoicesRect(const std::vector<std::wstring>& buttons)
{
    RECT u{kW, kH, 0, 0};
    for (int i = 0; i < std::min(static_cast<int>(buttons.size()), kMaxButtons); ++i) {
        const RECT r = ButtonRect(i, buttons);
        u.left = std::min(u.left, r.left), u.top = std::min(u.top, r.top);
        u.right = std::max(u.right, r.right), u.bottom = std::max(u.bottom, r.bottom);
    }
    return u.right > u.left ? u : RECT{0, 0, 0, 0};
}

int ButtonAt(int x, int y, const std::vector<std::wstring>& buttons)
{
    for (int i = 0; i < std::min(static_cast<int>(buttons.size()), kMaxButtons); ++i) {
        const RECT r = ButtonRect(i, buttons);
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom)
            return i;
    }
    return -1;
}

void PaintRowBase(gfx::Canvas& c, const RowView& v)
{
    EnsureFonts();
    frame::PaintFrame(c, kFrameScale);

    // The icon in an inventory slot (a "?" in it with no icon).
    const RECT ir = IconRect();
    Slot(c, ir);
    if (!v.hasIcon) {
        const float qw = Width(kFontName, L"?");
        Text(c, kFontName, L"?", ir.left + static_cast<int>((kIcon - qw) * 0.5f), ir.top, kIcon, 0x4D8C92);
    }

    // The name line: the name in its colour, its QL, a tag on the right.
    const int right = kW - kPad;
    float tagW = 0.0f;
    if (!v.tag.empty()) {
        tagW = Width(kFontSmall, v.tag);
        Text(c, kFontSmall, v.tag, right - static_cast<int>(std::ceil(tagW)), kLine1Y, kLine1H, kTagRgb);
        tagW += 10.0f;
    }
    const std::wstring ql = v.ql > 0 ? L"  QL " + std::to_wstring(v.ql) : L"";
    const float qlW = Width(kFontButton, ql);
    const float room = static_cast<float>(right - kTextX) - tagW - qlW;
    const float nameW = Text(c, kFontName, Fit(kFontName, v.name, room), kTextX, kLine1Y, kLine1H, v.nameRgb ? v.nameRgb & 0xFFFFFF : kNameRgb);
    Text(c, kFontButton, ql, kTextX + static_cast<int>(std::ceil(nameW)), kLine1Y + 1, kLine1H, kQlRgb);

    // The timer bar's bezel (its inside: PaintBar).
    const RECT br = BarRect(v.buttons);
    frame::BarBezel(c, br.left, br.top, br.right - br.left, br.bottom - br.top, kFrameScale);
    Harden(c, RECT{0, 0, c.w, c.h});
}

void PaintChoices(gfx::Canvas& c, const RowView& v)
{
    EnsureFonts();
    // Need / Greed / Pass bare icons (hovered: lit, a rim round its outline), any other a word in a button.
    const int n = std::min(static_cast<int>(v.buttons.size()), kMaxButtons);
    for (int i = 0; i < n; ++i) {
        const std::wstring& label = v.buttons[static_cast<size_t>(i)];
        const RECT r = ButtonRect(i, v.buttons);
        const bool hover = v.hover == i, pressed = v.pressed == i;
        const Kind kind = KindOfLabel(label);
        if (kind != kOther) {
            // Hovered: lit, with a rim round its outline - the same size and place (it grew 8% and moved).
            PaintIconFit(c, kind, r, 36.0f, kIconW - 6.0f, (kIconMaxH - 4) * 0.94f, hover, pressed ? 1.0f : 0.0f,
                         hover || pressed ? gfx::Canvas::Mix(KindRgb(kind), 0xFFFFFF, 0.45f) : 0);
            continue;
        }
        const uint32_t accent = Accent(label);
        const float x0 = static_cast<float>(r.left), y0 = static_cast<float>(r.top), x1 = static_cast<float>(r.right),
                    y1 = static_cast<float>(r.bottom);
        const float lift = pressed ? 0.42f : hover ? 0.30f : 0.16f;
        c.Chamfer(x0, y0, x1, y1, 5.0f, 1.0f, [](float, int) { return 0x050607u; });
        c.Chamfer(x0 + 1.0f, y0 + 1.0f, x1 - 1.0f, y1 - 1.0f, 4.6f, 1.0f, [&](float t, int) {
            const uint32_t top = gfx::Canvas::Mix(0x22262A, accent, lift), bottom = gfx::Canvas::Mix(0x15171A, accent, lift * 0.6f);
            return pressed ? gfx::Canvas::Mix(bottom, top, t) : gfx::Canvas::Mix(top, bottom, t);
        });
        c.ChamferStroke(x0 + 1.0f, y0 + 1.0f, x1 - 1.0f, y1 - 1.0f, 4.6f, 1.0f, accent, hover || pressed ? 1.0f : 0.7f,
                        [](float, float) { return true; });
        const std::wstring text = Fit(kFontButton, label, static_cast<float>(kButtonW - 8));
        const float lw = Width(kFontButton, text);
        Text(c, kFontButton, text, r.left + static_cast<int>(std::lround((kButtonW - lw) * 0.5f)), r.top + (pressed ? 1 : 0), kLine2H,
             gfx::Canvas::Mix(accent, 0xFFFFFF, hover ? 0.55f : 0.35f), true);
    }
    Harden(c, ChoicesRect(v.buttons));
}

void WarmUp()
{
    RowView v;
    v.buttons = {L"Need", L"Greed", L"Pass"};
    gfx::Canvas c;
    c.Reset(kW, kH);
    for (int i = -1; i < 3; ++i) {
        v.hover = i;
        v.pressed = -1;
        PaintChoices(c, v);
        v.pressed = i;
        PaintChoices(c, v);
    }
}

void PaintRow(gfx::Canvas& c, const RowView& v)
{
    PaintRowBase(c, v);
    PaintChoices(c, v);
}

void PaintBar(gfx::Canvas& c, const std::vector<std::wstring>& buttons, float fraction)
{
    EnsureFonts();
    const RECT br = BarRect(buttons);
    const int w = br.right - br.left, h = br.bottom - br.top;
    if (w <= 0 || h <= 0)
        return;
    const float f = std::clamp(fraction, 0.0f, 1.0f);
    // Gold, going orange and then red as the time runs out.
    const uint32_t rgb = f > 0.5f ? 0xE8C547 : f > 0.2f ? gfx::Canvas::Mix(0xF08C3C, 0xE8C547, (f - 0.2f) / 0.3f)
                                                        : gfx::Canvas::Mix(0xE0503C, 0xF08C3C, f / 0.2f);
    c.Paste(frame::BarBody(w, h, f, rgb), br.left, br.top); // (opaque: all of the bar's inside, whatever was there)
    Harden(c, br);
}

// --- the results list ---

namespace {

constexpr int kResScrollX = 10, kResScrollW = 4; // the scrollbar: kResScrollX in from the right edge
constexpr int kResFoot = 6;                      // under the results, above the frame's bottom
constexpr int kResItemH = 56, kResLineH = 22, kResGap = 8, kResIcon = 48;

// One result, its top at y.
void PaintResult(gfx::Canvas& c, const ResultView& r, int y, int bandRight)
{
    const RECT ir = ResultIconRect(y);
    Slot(c, ir);
    const int nameX = ir.right + 10;
    const std::wstring ql = r.ql > 0 ? L"  QL " + std::to_wstring(r.ql) : L"";
    const float room = static_cast<float>(kResW - 14 - nameX) - Width(kFontButton, ql);
    const float nw = Text(c, kFontName, Fit(kFontName, r.name, room), nameX, y + 4, kResIcon, r.nameRgb ? r.nameRgb & 0xFFFFFF : 0x8FC1FF);
    Text(c, kFontButton, ql, nameX + static_cast<int>(std::ceil(nw)), y + 5, kResIcon, kQlRgb);
    y += kResItemH;
    const int lines = std::min(static_cast<int>(r.lines.size()), kResMaxLines);
    for (int n = 0; n < lines; ++n) {
        const ResultLine& l = r.lines[static_cast<size_t>(n)];
        if (n % 2 == 0)
            for (int yy = y; yy < y + kResLineH; ++yy)
                for (int xx = 10; xx < bandRight; ++xx)
                    c.Blend(xx, yy, 0xFFFFFF, 0.035f);
        if (l.won) { // a gold tick
            c.Line(16.0f, y + 11.5f, 20.0f, y + 15.5f, 2.2f, 0xE8C547, 1.0f);
            c.Line(20.0f, y + 15.5f, 27.0f, y + 6.5f, 2.2f, 0xE8C547, 1.0f);
        }
        Text(c, kFontText, Fit(kFontText, l.who, kResW - 34.0f - 90.0f), 34, y, kResLineH, l.won ? 0xFFD95A : l.you ? frame::kTealRgb : 0xE6E9EC);
        if (l.kind != kOther)
            PaintChoiceIcon(c, l.kind, kResW - 62.0f, y + kResLineH * 0.5f, 24.0f, false);
        if (l.kind == kNeed || l.kind == kGreed) {
            const std::wstring val = std::to_wstring(l.value);
            const float vw = Width(kFontButton, val);
            Text(c, kFontButton, val, kResW - 16 - static_cast<int>(std::ceil(vw)), y, kResLineH, KindRgb(l.kind));
        }
        y += kResLineH;
    }
}

} // namespace

int ResultItemHeight(const ResultView& r)
{
    return kResItemH + std::min(static_cast<int>(r.lines.size()), kResMaxLines) * kResLineH + kResGap;
}

int ResultsHeight(const std::vector<ResultView>& v)
{
    int h = kResHead + kResFoot;
    for (const ResultView& r : v)
        h += ResultItemHeight(r);
    return h;
}

RECT ResultsBody(int h)
{
    return RECT{0, kResHead, kResW, h - kResFoot};
}

RECT ResultIconRect(int y)
{
    return RECT{14, y + 4, 14 + kResIcon, y + 4 + kResIcon};
}

RECT ResultsCloseRect()
{
    return RECT{kResW - 34, 8, kResW - 12, 30};
}

void PaintClose(gfx::Canvas& c, bool hover)
{
    const RECT x = ResultsCloseRect();
    const float xc = (x.left + x.right) * 0.5f, yc = (x.top + x.bottom) * 0.5f, xr = 5.0f;
    const uint32_t xrgb = hover ? 0xFFFFFF : 0x8A96A2;
    c.Line(xc - xr, yc - xr, xc + xr, yc + xr, 2.0f, xrgb, 1.0f);
    c.Line(xc - xr, yc + xr, xc + xr, yc - xr, 2.0f, xrgb, 1.0f);
    Harden(c, x);
}

void PaintResults(gfx::Canvas& c, const std::vector<ResultView>& v, bool closeHover, int offset)
{
    EnsureFonts();
    frame::PaintFrame(c, kFrameScale);
    Text(c, kFontName, L"Loot Rolls", 14, 9, 24, frame::kTealRgb);
    PaintClose(c, closeHover);

    // The results on a canvas of the body's size, `offset` pixels scrolled: what overflows it isn't painted.
    const RECT body = ResultsBody(c.h);
    const int bodyH = body.bottom - body.top, content = ResultsHeight(v) - kResHead - kResFoot;
    const bool scroll = content > bodyH;
    gfx::Canvas b;
    b.Reset(kResW, std::max(1, bodyH));
    int y = -offset;
    for (const ResultView& r : v) {
        const int rh = ResultItemHeight(r);
        if (y + rh > 0 && y < bodyH)
            PaintResult(b, r, y, scroll ? kResW - kResScrollX - 2 : kResW - 10);
        y += rh;
    }
    c.Paste(b, body.left, body.top);
    if (scroll) { // the track, and the thumb over the part shown (as the /auras picker's)
        const int x0 = kResW - kResScrollX, x1 = x0 + kResScrollW;
        const int top = body.top + 2, h = c.h - top - static_cast<int>(frame::Cut(kFrameScale)) - 2;
        const int barH = std::clamp(h * bodyH / content, 12, h);
        const int barY = top + (h - barH) * offset / std::max(1, content - bodyH);
        for (int yy = top; yy < top + h; ++yy)
            for (int xx = x0; xx < x1; ++xx)
                c.Blend(xx, yy, yy >= barY && yy < barY + barH ? 0x4A5563 : 0x161C24, 1.0f);
    }
    Harden(c, RECT{0, 0, c.w, c.h});
}

} // namespace prk::lootroll::paint
