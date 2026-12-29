#include "dm_paint.h"

#include "../../core/frame_paint.h"
#include "../../core/text_raster.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <map>
#include <utility>

namespace prk::meter::paint {

namespace {

constexpr uint32_t kPanel = 0x0E1318, kEdge = 0x2B3540, kTrack = 0x141B23, kHover = 0x202B38, kButton = 0x1C242D, kButtonHover = 0x2A3541;
constexpr uint32_t kText = 0xF0F2F4, kDim = 0x8A96A2, kOff = 0x5A6672, kOnTeal = 0xFFFFFF;
constexpr uint32_t kYouRgb = 0x17766B, kPlayerRgb = 0x34506C;
constexpr int kPad = 6, kHeadH = 28, kColsH = 17, kRowH = 21, kFootH = 24, kButtonH = 20;
constexpr int kTabW[] = {42, 56, 54}, kTabGap = 3, kResetW = 48, kPostW = 42;
constexpr int kChannelW = 84, kChannelH = 21; // the Post button's list
constexpr const wchar_t* kChannelNames[kChannels] = {L"Vicinity", L"Team", L"Raid"};
constexpr int kScrollW = 4, kClockW = 33; // (kClockW: a fight's time of day)

enum { kFontBold, kFontText, kFontSmall, kFontCount };
raster::Font g_fonts[kFontCount];
bool g_tried = false, g_ok = false;

struct TextMask {
    raster::Mask mask;
    float width = 0.0f;
};
std::map<std::pair<int, std::wstring>, TextMask> g_textCache; // (the numbers keep changing: emptied when it's large)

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
    for (int y = std::max(0, y0); y < std::min(c.h, y1); ++y)
        for (int x = std::max(0, x0); x < std::min(c.w, x1); ++x)
            c.Blend(x, y, rgb, 1.0f);
}

RECT TabRect(int i)
{
    int x = kPad;
    for (int k = 0; k < i; ++k)
        x += kTabW[k] + kTabGap;
    return RECT{x, 5, x + kTabW[i], 5 + kButtonH};
}

RECT ResetRect(int w)
{
    return RECT{w - kPad - kResetW, 5, w - kPad, 5 + kButtonH};
}

RECT BackRect()
{
    return RECT{kPad, 5, kPad + 48, 5 + kButtonH};
}

// A page opened from a list: Back in place of the tabs, no Reset.
bool Opened(const View& v)
{
    return v.detail || (v.tab == Tab::History && v.fight);
}

bool FightList(const View& v)
{
    return v.tab == Tab::History && !v.fight;
}

RECT PostRect(int w, bool opened)
{
    const int right = opened ? w - kPad : static_cast<int>(ResetRect(w).left) - 4;
    return RECT{right - kPostW, 5, right, 5 + kButtonH};
}

RECT ChannelRect(int w, bool opened, int i)
{
    const RECT post = PostRect(w, opened);
    const int y = post.bottom + 3 + i * kChannelH;
    return RECT{post.right - kChannelW, y, post.right, y + kChannelH};
}

void Button(gfx::Canvas& c, const RECT& r, const wchar_t* s, bool on, bool hover)
{
    Fill(c, r.left, r.top, r.right, r.bottom, on ? frame::kTealRgb : kEdge);
    Fill(c, r.left + 1, r.top + 1, r.right - 1, r.bottom - 1, on ? kYouRgb : hover ? kButtonHover : kButton);
    Text(c, kFontText, s, r.left, r.right, r.top, kButtonH, 2, on ? kOnTeal : hover ? kText : kDim);
}

uint32_t RgbOf(Who who)
{
    return who == Who::You ? kYouRgb : kPlayerRgb;
}

const Dealer* DealerOf(const Data& d, const View& v)
{
    const Segment* seg = Shown(d, v);
    if (!seg)
        return nullptr;
    auto it = seg->dealers.find(v.key);
    return it != seg->dealers.end() ? &it->second : nullptr;
}

// A list's line: a bar as long as its share of the longest, the name and three numbers in columns.
struct Line {
    std::wstring name, a, b, c;
    float part = 0.0f; // 0..1
    uint32_t rgb = kPlayerRgb;
    std::wstring before; // small, before the name
};

std::wstring Clock(int minutes)
{
    const int m = minutes % 60;
    return std::to_wstring(minutes / 60) + (m < 10 ? L":0" : L":") + std::to_wstring(m);
}

std::wstring Percent(long long part, long long all)
{
    return all > 0 ? std::to_wstring(std::llround(part * 100.0 / all)) + L"%" : std::wstring();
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

int Height(int rows)
{
    return kHeadH + kColsH + rows * kRowH + kFootH;
}

int RowsIn(int h)
{
    return std::max(0, (h - Height(0)) / kRowH);
}

const Segment* Shown(const Data& d, const View& v)
{
    return v.tab == Tab::Fight ? &d.fight : v.tab == Tab::Session ? &d.session : v.fight ? d.Fight(v.fight) : nullptr;
}

int Count(const Data& d, const View& v)
{
    if (FightList(v))
        return static_cast<int>(d.Fights().size());
    if (!v.detail) {
        const Segment* seg = Shown(d, v);
        return seg ? static_cast<int>(seg->dealers.size()) : 0;
    }
    const Dealer* who = DealerOf(d, v);
    return who ? static_cast<int>(who->sources.size()) : 0;
}

int HitAt(int x, int y, int w, int h, const View& v, int count)
{
    auto in = [&](const RECT& r) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; };
    const bool opened = Opened(v), post = count > 0 && !FightList(v) && in(PostRect(w, opened));
    if (v.post) {
        for (int i = 0; i < kChannels; ++i)
            if (in(ChannelRect(w, opened, i)) && (v.channels >> i & 1))
                return kPostIn + i;
        return post ? kPost : kNone;
    }
    if (post)
        return kPost;
    if (opened) {
        if (in(BackRect()))
            return kBack;
    } else if (in(TabRect(0))) {
        return kTabFight;
    } else if (in(TabRect(1))) {
        return kTabSession;
    } else if (in(TabRect(2))) {
        return kTabHistory;
    } else if (in(ResetRect(w))) {
        return kReset;
    }
    const int top = kHeadH + kColsH;
    if (x < kPad || x >= w - kPad || y < top)
        return kNone;
    const int i = (y - top) / kRowH;
    return i < RowsIn(h) && v.first + i < count ? v.first + i : kNone;
}

void Paint(gfx::Canvas& c, const Data& d, const View& v, int hover)
{
    EnsureFonts();
    const int w = c.w, h = c.h;
    Fill(c, 0, 0, w, h, kEdge);
    Fill(c, 1, 1, w - 1, h - 1, kPanel);
    const bool fights = FightList(v), opened = Opened(v);
    const Segment* shown = Shown(d, v);
    const Segment& seg = shown ? *shown : d.session; // (under the fights: all of them together)
    const Dealer* who = v.detail ? DealerOf(d, v) : nullptr;

    // The top: which numbers, or whose.
    if (opened) {
        const RECT back = BackRect();
        Button(c, back, L"Back", false, hover == kBack);
        Text(c, kFontBold, Fit(kFontBold, who ? who->name : v.detail ? L"" : Clock(seg.clock) + L" " + seg.Against(), PostRect(w, true).left - back.right - 14), back.right + 8, w - kPad, 5, kButtonH, 0, kText);
    } else {
        Button(c, TabRect(0), L"Fight", v.tab == Tab::Fight, hover == kTabFight);
        Button(c, TabRect(1), L"Session", v.tab == Tab::Session, hover == kTabSession);
        Button(c, TabRect(2), L"History", v.tab == Tab::History, hover == kTabHistory);
        Button(c, ResetRect(w), L"Reset", false, hover == kReset);
    }

    if (Count(d, v) > 0 && !fights)
        Button(c, PostRect(w, opened), L"Post", v.post, hover == kPost);

    // The lines.
    std::vector<Line> lines;
    if (fights) { // (no bars: a longer one wouldn't say anything)
        for (const Segment* f : d.Fights())
            lines.push_back({f->Against(), Short(static_cast<double>(f->total)), Short(f->Dpm(f->total)), Duration(f->ms), 0.0f, kPlayerRgb, Clock(f->clock)});
    } else if (v.detail) {
        if (who) {
            std::vector<std::pair<std::wstring, Source>> sources(who->sources.begin(), who->sources.end());
            std::stable_sort(sources.begin(), sources.end(), [](const auto& a, const auto& b) { return a.second.total > b.second.total; });
            for (const auto& [name, s] : sources)
                lines.push_back({name, Short(static_cast<double>(s.total)), Short(s.hits), s.crits ? Percent(s.crits, s.hits) : L"",
                                 static_cast<float>(static_cast<double>(s.total) / std::max(1LL, sources.front().second.total)), RgbOf(who->who), {}});
        }
    } else {
        const std::vector<const Dealer*> ranked = seg.Ranked();
        for (size_t i = 0; i < ranked.size(); ++i) {
            const Dealer& p = *ranked[i];
            lines.push_back({std::to_wstring(i + 1) + L". " + p.name, Short(static_cast<double>(p.total)), Short(seg.Dpm(p.total)),
                             Percent(p.total, seg.total), static_cast<float>(static_cast<double>(p.total) / std::max(1LL, ranked.front()->total)),
                             RgbOf(p.who), {}});
        }
    }
    const int rows = RowsIn(h), count = static_cast<int>(lines.size());
    const bool scroll = count > rows;
    const int right = w - kPad - (scroll ? kScrollW + 3 : 0);
    const int xc = right - 6, xb = xc - (fights ? 46 : 38), xa = xb - 50, nameEnd = xa - 52; // the columns' right edges
    Text(c, kFontSmall, L"Damage", 0, xa, kHeadH, kColsH, 1, kDim);
    Text(c, kFontSmall, v.detail ? L"Hits" : L"DPM", 0, xb, kHeadH, kColsH, 1, kDim);
    Text(c, kFontSmall, fights ? L"Time" : v.detail ? L"Crit" : L"%", 0, xc, kHeadH, kColsH, 1, kDim);
    const int top = kHeadH + kColsH;
    for (int i = 0; i < rows && v.first + i < count; ++i) {
        const Line& l = lines[static_cast<size_t>(v.first + i)];
        const int y = top + i * kRowH, x1 = kPad + static_cast<int>(std::lround((right - kPad) * std::clamp(l.part, 0.0f, 1.0f)));
        const bool lit = !v.detail && hover == v.first + i;
        Fill(c, kPad, y, right, y + kRowH - 2, lit ? kHover : kTrack);
        for (int yy = y; l.part > 0.0f && yy < y + kRowH - 2; ++yy) {
            const uint32_t rgb = gfx::Canvas::Mix(gfx::Canvas::Mix(l.rgb, 0xFFFFFF, lit ? 0.16f : 0.08f), gfx::Darker(l.rgb, 0.82f),
                                                  static_cast<float>(yy - y) / (kRowH - 3));
            for (int x = kPad; x < std::max(x1, kPad + 1); ++x)
                c.Blend(x, yy, rgb, 1.0f);
        }
        const int th = kRowH - 2;
        Text(c, kFontSmall, l.before, kPad + 6, nameEnd, y, th, 0, kDim);
        const int nameX = kPad + 6 + (fights ? kClockW : 0);
        Text(c, kFontBold, Fit(kFontBold, l.name, nameEnd - nameX), nameX, nameEnd, y, th, 0, kText);
        Text(c, kFontText, l.a, 0, xa, y, th, 1, kText);
        Text(c, kFontText, l.b, 0, xb, y, th, 1, kText);
        Text(c, kFontText, l.c, 0, xc, y, th, 1, kText);
    }
    if (count == 0)
        Text(c, kFontText, fights ? L"No fights yet" : L"No damage yet", 0, w, top, rows * kRowH, 2, kDim);
    if (scroll) {
        const int track = rows * kRowH - 2, bar = std::max(12, track * rows / count);
        const int y = top + (track - bar) * std::clamp(v.first, 0, count - rows) / (count - rows);
        Fill(c, w - kPad - kScrollW, top, w - kPad, top + track, kTrack);
        Fill(c, w - kPad - kScrollW, y, w - kPad, y + bar, frame::kTealRgb);
    }

    // The bottom: everyone's (or the dealer's) damage, its DPM and the time.
    const long long all = v.detail ? (who ? who->total : 0) : seg.total;
    const int fy = h - kFootH;
    Fill(c, kPad, fy + 1, w - kPad, fy + 2, kEdge);
    const std::wstring left = fights ? std::to_wstring(count) + (count == 1 ? L" fight" : L" fights") : (v.detail ? L"" : L"Total ") + Short(static_cast<double>(all));
    Text(c, kFontText, left, kPad + 6, w, fy + 2, kFootH - 3, 0, kText);
    Text(c, kFontText, Short(seg.Dpm(all)) + L" DPM", 0, w, fy + 2, kFootH - 3, 2, kText);
    Text(c, kFontText, Duration(seg.Time()), 0, w - kPad - 6, fy + 2, kFootH - 3, 1, kDim);

    // The channels to post in, over the lines.
    if (v.post) {
        const RECT first = ChannelRect(w, opened, 0), last = ChannelRect(w, opened, kChannels - 1);
        Fill(c, first.left - 1, first.top - 1, last.right + 1, last.bottom + 1, frame::kTealRgb);
        for (int i = 0; i < kChannels; ++i) {
            const RECT r = ChannelRect(w, opened, i);
            const bool there = v.channels >> i & 1, lit = there && hover == kPostIn + i;
            Fill(c, r.left, r.top, r.right, r.bottom, lit ? kYouRgb : kButton);
            Text(c, kFontText, kChannelNames[i], r.left + 8, r.right, r.top, kChannelH, 0, lit ? kOnTeal : there ? kText : kOff);
        }
    }
}

} // namespace prk::meter::paint
