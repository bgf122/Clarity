#include "cm_paint.h"

#include "../../core/frame_paint.h"
#include "../../core/text_raster.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <map>
#include <utility>

namespace prk::menu::paint {

namespace {

constexpr uint32_t kPanel = 0x0E1318, kEdge = 0x2B3540, kRowAlt = 0x131922, kRowHover = 0x1A2330;
constexpr uint32_t kText = 0xE6E9EC, kOffText = 0xA4ACB4, kDim = 0x8A96A2, kGold = 0xE8C547, kBody = 0xC8CDD2;
constexpr int kPad = 16, kHeadH = 46, kSectionH = 28, kRowH = 34, kLineH = 24, kGapH = 14;
constexpr int kSwitchW = 30, kSwitchH = 16, kNameX = kPad + kSwitchW + 14, kCmdTextX = 130;

enum { kFontTitle, kFontBold, kFontText, kFontSmall, kFontKey, kFontCount };
raster::Font g_fonts[kFontCount];
bool g_tried = false, g_ok = false;

struct Command {
    const wchar_t* cmd;
    const wchar_t* what;
};
const Command kCommands[] = {
    {L"/clarity", L"this window"},
    {L"/auras", L"pick the nano lines the missing buff alert watches"},
    {L"/dd", L"damage meter: who dealt how much  (/dd reset: empty it)"},
    {L"/friends", L"the friends of all your characters: level, profession, zone"},
    {L"/items", L"find any item by its name"},
    {L"/lootroll", L"the last loot rolls  (/lootroll test: samples)"},
};
struct Key {
    std::vector<const wchar_t*> keys;
    const wchar_t* what;
};
const Key kKeys[] = {
    {{L"Alt", L"M"}, L"minimap on / off"},
    {{L"Alt", L"R"}, L"raid frames on / off"},
    {{L"Alt", L"D"}, L"damage meter"},
    {{L"Alt", L"F"}, L"friends"},
    {{L"Alt", L"S"}, L"item search"},
    {{L"Ctrl", L"Shift", L"U"}, L"hide the interface (nameplates and numbers stay)"},
};
constexpr int kKeyCount = static_cast<int>(sizeof kKeys / sizeof kKeys[0]);
constexpr int kCommandCount = static_cast<int>(sizeof kCommands / sizeof kCommands[0]);

float Width(int font, const std::wstring& s)
{
    return g_ok ? g_fonts[font].TextWidth(s.c_str(), static_cast<int>(s.size())) : 0.0f;
}

// Each text's mask is made once and kept (rasterizing every line again on each hover took ~28 ms).
struct TextMask {
    raster::Mask mask;
    float width = 0.0f;
};
std::map<std::pair<int, std::wstring>, TextMask> g_textCache;

float Text(gfx::Canvas& c, int font, const std::wstring& s, int x, int y, int h, uint32_t rgb)
{
    if (s.empty() || !g_ok)
        return 0.0f;
    const raster::Font& f = g_fonts[font];
    auto it = g_textCache.find({font, s});
    if (it == g_textCache.end()) {
        TextMask t;
        t.width = f.TextWidth(s.c_str(), static_cast<int>(s.size()));
        const int w = static_cast<int>(std::ceil(t.width)) + 2, fh = static_cast<int>(std::ceil(f.Height())) + 2;
        t.mask = raster::Rasterize(f, s.c_str(), static_cast<int>(s.size()), 1, 1, w, fh);
        it = g_textCache.emplace(std::make_pair(font, s), std::move(t)).first;
    }
    const int top = y + static_cast<int>(std::lround((h - f.Height()) * 0.5f));
    c.Mask(x - 1, top - 1, it->second.mask, rgb, 1.0f);
    return it->second.width;
}

void Fill(gfx::Canvas& c, int x0, int y0, int x1, int y1, uint32_t rgb)
{
    for (int y = std::max(0, y0); y < std::min(c.h, y1); ++y)
        for (int x = std::max(0, x0); x < std::min(c.w, x1); ++x)
            c.Blend(x, y, rgb, 1.0f);
}

// A section's heading: teal, a thin teal line after it.
void Section(gfx::Canvas& c, const wchar_t* s, int y)
{
    const float tw = Text(c, kFontBold, s, kPad, y, kSectionH - 6, frame::kTealRgb);
    for (int x = kPad + static_cast<int>(tw) + 8; x < c.w - kPad; ++x)
        c.Blend(x, y + (kSectionH - 6) / 2, frame::kTealRgb, 0.35f);
}

// A switch: a pill, teal with its knob right when on, grey with its knob left when off.
void Switch(gfx::Canvas& c, int x, int y, bool on, bool hover)
{
    const float w = kSwitchW, h = kSwitchH, r = h / 2;
    c.RoundRect(x - 1.0f, y - 1.0f, x + w + 1, y + h + 1, r + 1, 0x050607, 0x050607, 1.0f);
    const uint32_t track = on ? (hover ? 0x45E0C8 : frame::kTealRgb) : (hover ? 0x4A5058 : 0x353A40);
    c.RoundRect(static_cast<float>(x), static_cast<float>(y), x + w, y + h, r, gfx::Canvas::Mix(track, 0xFFFFFF, 0.12f), gfx::Darker(track, 0.8f), 1.0f);
    const float kx = on ? x + w - r : x + r, ky = y + r;
    for (int yy = y - 1; yy <= y + kSwitchH + 1; ++yy)
        for (int xx = static_cast<int>(kx - r - 1); xx <= static_cast<int>(kx + r + 1); ++xx) {
            const float dx = xx + 0.5f - kx, dy = yy + 0.5f - ky, d = std::sqrt(dx * dx + dy * dy);
            c.Blend(xx, yy, 0x0A0B0D, std::clamp(r - 0.5f - d, 0.0f, 1.0f));
            c.Blend(xx, yy, gfx::Canvas::Mix(0xF4F6F8, 0xB8BEC4, std::clamp((dy + r) / (2 * r), 0.0f, 1.0f)), std::clamp(r - 1.7f - d, 0.0f, 1.0f));
        }
}

int FeaturesTop()
{
    return kHeadH + kSectionH;
}

// Every pixel opaque (the window's own background is under it anyway; half-clear pixels would blend wrongly).
void Opaque(gfx::Canvas& c)
{
    for (size_t i = 0; i < c.px.size(); i += 4) {
        float* p = &c.px[i];
        if (p[3] > 0.0f && p[3] < 1.0f) {
            for (int k = 0; k < 3; ++k)
                p[k] = std::min(1.0f, p[k] / p[3]);
            p[3] = 1.0f;
        }
    }
}

} // namespace

bool EnsureFonts()
{
    if (g_tried)
        return g_ok;
    g_tried = true;
    g_ok = g_fonts[kFontTitle].Create(L"Bahnschrift", 22, 700) && g_fonts[kFontBold].Create(L"Bahnschrift", 13, 600) &&
           g_fonts[kFontText].Create(L"Bahnschrift", 13, 400) && g_fonts[kFontSmall].Create(L"Bahnschrift", 12, 400) &&
           g_fonts[kFontKey].Create(L"Bahnschrift", 12, 600);
    return g_ok;
}

int Height(int features)
{
    return FeaturesTop() + features * kRowH + kGapH + kSectionH + kCommandCount * kLineH + kGapH + kSectionH + kKeyCount * kLineH + kGapH + 20 + kPad;
}

RECT FeatureRect(int i)
{
    const int y = FeaturesTop() + i * kRowH;
    return RECT{kPad - 4, y, kW - kPad + 4, y + kRowH};
}

void PaintFeature(gfx::Canvas& c, int i, const Feature& f, bool hover)
{
    EnsureFonts();
    const RECT r = FeatureRect(i);
    Fill(c, r.left, r.top, r.right, r.bottom, hover ? kRowHover : i % 2 == 0 ? kRowAlt : kPanel);
    Switch(c, kPad, r.top + (kRowH - kSwitchH) / 2, f.on, hover);
    Text(c, kFontBold, f.name, kNameX, r.top + 2, 16, f.on ? kText : kOffText);
    Text(c, kFontSmall, f.what, kNameX, r.top + 16, 16, kDim);
}

void Paint(gfx::Canvas& c, const std::wstring& version, const std::vector<Feature>& features, int hover)
{
    EnsureFonts();
    Fill(c, 0, 0, c.w, c.h, kEdge);
    Fill(c, 1, 1, c.w - 1, c.h - 1, kPanel);

    // The name.
    const float tw = Text(c, kFontTitle, L"CLARITY", kPad, 8, 30, frame::kTealRgb);
    Text(c, kFontBold, version, kPad + static_cast<int>(tw) + 10, 12, 26, kDim);

    // The features.
    int y = kHeadH;
    Section(c, L"Features", y);
    for (size_t i = 0; i < features.size(); ++i)
        PaintFeature(c, static_cast<int>(i), features[i], hover == static_cast<int>(i));
    y = FeaturesTop() + static_cast<int>(features.size()) * kRowH + kGapH;

    // The chat commands.
    Section(c, L"Chat commands", y);
    y += kSectionH;
    for (const Command& cmd : kCommands) {
        Text(c, kFontKey, cmd.cmd, kPad + 4, y, kLineH, kGold);
        Text(c, kFontText, cmd.what, kCmdTextX, y, kLineH, kBody);
        y += kLineH;
    }
    y += kGapH;

    // The keys.
    Section(c, L"Keys", y);
    y += kSectionH;
    for (const Key& key : kKeys) {
        int x = kPad + 4;
        for (const wchar_t* k : key.keys) {
            const float kw = Width(kFontKey, k) + 12;
            c.Chamfer(static_cast<float>(x), y + 2.0f, x + kw, y + kLineH - 2.0f, 3.0f, 1.0f,
                      [](float t, int) { return gfx::Canvas::Mix(0x3A3F45, 0x24282C, t); });
            c.ChamferStroke(static_cast<float>(x), y + 2.0f, x + kw, y + kLineH - 2.0f, 3.0f, 1.0f, 0x6A6F74, 1.0f, [](float, float) { return true; });
            Text(c, kFontKey, k, x + 6, y + 1, kLineH - 2, kText);
            x += static_cast<int>(kw) + 4;
        }
        Text(c, kFontText, key.what, kCmdTextX, y, kLineH, kBody);
        y += kLineH;
    }
    y += kGapH;
    Text(c, kFontSmall, L"More settings: the game's Options window, Clarity tab.", kPad, y, 20, kDim);
    Opaque(c);
}

} // namespace prk::menu::paint
