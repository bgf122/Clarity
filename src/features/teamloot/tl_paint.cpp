#include "tl_paint.h"

#include "../../core/frame_paint.h"
#include "../../core/text_raster.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace prk::teamloot::paint {

namespace {

constexpr uint32_t kPanel = 0x0E1318, kEdge = 0x2B3540, kListPanel = 0x141B22, kListHover = 0x24303B, kListOn = 0x16423C;
constexpr uint32_t kText = 0xE6E9EC, kDim = 0x8A96A2, kOff = 0x59626B;
constexpr int kPad = 6, kGap = 3, kLabelW = 63;
constexpr int kHeadY = 4, kHeadH = 16, kRuleY = 22, kRuleH = 20, kLevelY = 46, kBoxH = 20, kPassY = 70;

enum { kFontBold, kFontSmall, kFontCount };
raster::Font g_fonts[kFontCount];
bool g_tried = false, g_ok = false;

struct TextMask {
    raster::Mask mask;
    float width = 0.0f;
};
std::map<std::pair<int, std::wstring>, TextMask> g_texts; // (a few fixed words: each made once)

const TextMask* MaskOf(int font, const std::wstring& s)
{
    if (s.empty() || !g_ok)
        return nullptr;
    auto it = g_texts.find({font, s});
    if (it == g_texts.end()) {
        const raster::Font& f = g_fonts[font];
        TextMask t;
        t.width = f.TextWidth(s.c_str(), static_cast<int>(s.size()));
        t.mask = raster::Rasterize(f, s.c_str(), static_cast<int>(s.size()), 1, 1, static_cast<int>(std::ceil(t.width)) + 2,
                                   static_cast<int>(std::ceil(f.Height())) + 2);
        it = g_texts.emplace(std::make_pair(font, s), std::move(t)).first;
    }
    return &it->second;
}

// align: 0 = from x0, 1 = in the middle of x0..x1, 2 = up to x1.
void Text(gfx::Canvas& c, int font, const std::wstring& s, int x0, int x1, int y, int h, int align, uint32_t rgb)
{
    const TextMask* t = MaskOf(font, s);
    if (!t)
        return;
    const float room = x1 - x0 - t->width;
    const int x = x0 + static_cast<int>(std::lround(align == 0 ? 0.0f : align == 1 ? room * 0.5f : room));
    c.Mask(x - 1, y + static_cast<int>(std::lround((h - g_fonts[font].Height()) * 0.5f)) - 1, t->mask, rgb, 1.0f);
}

void Fill(gfx::Canvas& c, int x0, int y0, int x1, int y1, uint32_t rgb)
{
    for (int y = std::max(0, y0); y < std::min(c.h, y1); ++y)
        for (int x = std::max(0, x0); x < std::min(c.w, x1); ++x)
            c.Blend(x, y, rgb, 1.0f);
}

void Box(gfx::Canvas& c, const RECT& r, uint32_t edge, uint32_t top, uint32_t bottom)
{
    const float x0 = static_cast<float>(r.left), y0 = static_cast<float>(r.top), x1 = static_cast<float>(r.right), y1 = static_cast<float>(r.bottom);
    c.Chamfer(x0, y0, x1, y1, 3.0f, 1.0f, [&](float t, int) { return gfx::Canvas::Mix(top, bottom, t); });
    c.ChamferStroke(x0, y0, x1, y1, 3.0f, 1.0f, edge, 1.0f, [](float, float) { return true; });
}

// The game's own words for the rarities (text.mdb: an item's "Rarity:"), lowest first; just the word, the user's choice.
const wchar_t* const kNames[kPasses - 1] = {L"Trash", L"Normal", L"Exotic", L"Quest", L"Social"};

const wchar_t* LevelText(int level)
{
    return level > 0 && level < kLevels ? kNames[level] : L"All";
}

const wchar_t* PassText(int pass)
{
    return pass > 0 && pass < kPasses ? kNames[pass - 1] : L"None";
}

// A drop-down closed: a box with an arrow on its right.
void Field(gfx::Canvas& c, const RECT& r, bool live, bool hover, bool open)
{
    Box(c, r, open ? frame::kTealRgb : hover ? 0x7D8791 : live ? 0x4A535C : 0x2C343C, live ? (hover ? 0x2A3037 : 0x1D2227) : 0x12171C,
        live ? (hover ? 0x24292F : 0x181D22) : 0x12171C);
    const float mx = r.right - 10.0f, my = (r.top + r.bottom) * 0.5f;
    c.Polygon({{mx - 4.0f, my - 2.0f}, {mx + 4.0f, my - 2.0f}, {mx, my + 2.5f}}, !live ? kOff : open ? frame::kTealRgb : kText, 1.0f);
}

} // namespace

bool EnsureFonts()
{
    if (g_tried)
        return g_ok;
    g_tried = true;
    g_ok = g_fonts[kFontBold].Create(L"Bahnschrift", 12, 600) && g_fonts[kFontSmall].Create(L"Bahnschrift", 12, 400);
    return g_ok;
}

RECT HitRect(int hit, int w)
{
    const bool rule = hit < kLevelField;
    const int x0 = rule ? kPad : kPad + kLabelW, room = w - kPad - x0 + kGap;
    if (!rule)
        return RECT{x0, hit == kLevelField ? kLevelY : kPassY, w - kPad, (hit == kLevelField ? kLevelY : kPassY) + kBoxH};
    static constexpr int kRuleAt[kRuleCount + 1] = {0, 19, 48, 75, 100}; // per cent: as wide as their words need
    return RECT{x0 + room * kRuleAt[hit] / 100, kRuleY, x0 + room * kRuleAt[hit + 1] / 100 - kGap, kRuleY + kRuleH};
}

int Height(int rule)
{
    return rule == kRuleRoll ? kFullH : kRuleOnlyH;
}

int HitAt(int x, int y, int w, int rule)
{
    const int hits = rule == kRuleRoll ? kHits : kLevelField;
    for (int i = 0; i < hits; ++i) {
        const RECT r = HitRect(i, w);
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom)
            return i;
    }
    return -1;
}

void Paint(gfx::Canvas& c, const State& s)
{
    EnsureFonts();
    Fill(c, 0, 0, c.w, c.h, kEdge);
    Fill(c, 1, 1, c.w - 1, c.h - 1, kPanel);

    Text(c, kFontBold, L"Team loot", kPad, c.w - kPad, kHeadY, kHeadH, 0, frame::kTealRgb);
    Text(c, kFontSmall, s.note, kPad, c.w - kPad, kHeadY, kHeadH, 2, kDim);

    static const wchar_t* const kRules[kRuleCount] = {L"FFA", L"Leader", L"Alpha", L"Roll"};
    for (int i = 0; i < kRuleCount; ++i) {
        const RECT r = HitRect(kFirstRule + i, c.w);
        const bool on = s.rule == i, hover = s.canSet && s.hover == kFirstRule + i;
        if (on)
            Box(c, r, hover ? 0x9AF2E4 : frame::kTealRgb, 0x1D6B60, 0x124740);
        else
            Box(c, r, hover ? 0x7D8791 : s.canSet ? 0x4A535C : 0x2C343C, s.canSet ? (hover ? 0x3A424A : 0x2A3037) : 0x161C22,
                s.canSet ? (hover ? 0x2A3037 : 0x1D2227) : 0x12171C);
        Text(c, kFontBold, kRules[i], r.left, r.right, r.top, kRuleH, 1, s.canSet ? kText : kOff);
    }

    if (s.rule != kRuleRoll)
        return;

    // The drop-downs: the level it rolls from, and what you pass on.
    auto field = [&](int hit, const wchar_t* label, const wchar_t* text, bool live) {
        const RECT r = HitRect(hit, c.w);
        Text(c, kFontSmall, label, kPad, c.w, r.top, kBoxH, 0, live ? kText : kOff);
        Field(c, r, live, live && s.hover == hit, s.open == hit);
        Text(c, kFontSmall, text, r.left + 7, r.right, r.top, kBoxH, 0, live ? kText : kOff);
    };
    field(kLevelField, L"Roll for", LevelText(s.level), s.canSet);
    field(kPassField, L"Auto-pass", PassText(s.pass), s.passOn);
}

int ListH(int open)
{
    return (open == kPassField ? kPasses : kLevels) * kItemH + 4;
}

int ItemAt(int x, int y, int open)
{
    return x >= 0 && x < kListW && y >= 2 && y < ListH(open) - 2 ? (y - 2) / kItemH : -1;
}

void PaintList(gfx::Canvas& c, const State& s, int hover)
{
    EnsureFonts();
    Fill(c, 0, 0, c.w, c.h, frame::kTealRgb);
    Fill(c, 1, 1, c.w - 1, c.h - 1, kListPanel);
    const bool passes = s.open == kPassField;
    for (int i = 0; i < (passes ? kPasses : kLevels); ++i) {
        const int y = 2 + i * kItemH;
        if (hover == i || i == (passes ? s.pass : s.level))
            Fill(c, 2, y, c.w - 2, y + kItemH, hover == i ? kListHover : kListOn);
        Text(c, kFontSmall, passes ? PassText(i) : LevelText(i), 8, c.w, y, kItemH, 0, kText);
    }
}

} // namespace prk::teamloot::paint
