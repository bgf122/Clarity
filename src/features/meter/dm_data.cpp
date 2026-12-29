#include "dm_data.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cwchar>

namespace prk::meter {

double Segment::Dpm(long long damage) const
{
    return static_cast<double>(damage) * 60000.0 / std::max<uint32_t>(ms, 1000);
}

std::vector<const Dealer*> Segment::Ranked() const
{
    std::vector<const Dealer*> out;
    for (const auto& [key, d] : dealers)
        out.push_back(&d);
    std::sort(out.begin(), out.end(), [](const Dealer* a, const Dealer* b) { return a->total != b->total ? a->total > b->total : a->key < b->key; });
    return out;
}

std::wstring Segment::Against() const
{
    const Target* most = nullptr;
    for (const auto& [key, t] : targets)
        if (!most || t.total > most->total)
            most = &t;
    return most ? most->name : std::wstring();
}

std::vector<const Segment*> Data::Fights() const
{
    std::vector<const Segment*> out;
    if (any_)
        out.push_back(&fight);
    for (const Segment& f : past)
        out.push_back(&f);
    return out;
}

const Segment* Data::Fight(unsigned id) const
{
    for (const Segment* f : Fights())
        if (f->id == id)
            return f;
    return nullptr;
}

void Data::Count(const Hit& hit, uint32_t now)
{
    const uint32_t gap = now - last_; // (GetTickCount wraps: the difference doesn't)
    if (!any_ || gap > kIdleMs) {
        if (any_)
            past.push_front(std::move(fight));
        if (past.size() > kPastMax)
            past.pop_back();
        fight = Segment{};
        fight.id = ++lastId_;
        fight.clock = hit.clock;
    } else {
        fight.ms += gap;
        session.ms += gap;
    }
    if (any_)
        Tick(now, true);
    any_ = true;
    tickedAt_ = now;
    last_ = now;
    const std::wstring name = session.dealers[hit.key].name;
    for (Segment* seg : {&fight, &session}) {
        Dealer& d = seg->dealers[hit.key];
        d.key = hit.key;
        d.who = hit.who;
        d.name = name;
        if (hit.profession)
            d.profession = hit.profession;
        d.total += hit.amount;
        seg->total += hit.amount;
        Source& s = d.sources[hit.source];
        s.total += hit.amount;
        ++s.hits;
        s.crits += hit.critical;
    }
    ++version;
}

void Data::Tick(uint32_t now, bool playing)
{
    if (any_ && playing)
        session.elapsed += now - tickedAt_;
    tickedAt_ = now;
}

void Data::Reset()
{
    fight = session = Segment{};
    past.clear();
    any_ = false;
    ++version;
}

bool IsRegularHit(int event)
{
    return event >= 0x1D && event <= 0x21;
}

std::wstring SourceOf(int event, const wchar_t* special)
{
    switch (event) {
    case 0x1F: // you hit someone
    case 0x20: // someone hit someone
    case 0x21: // (your pet is one of them)
        return L"Regular hits";
    case 0x1B: // someone hit by a nano (its caster not always known)
    case 0x1C: // (your pet)
    case 0x40: // someone hit by your nano
        return L"Nanos";
    case 0x26:
        return L"Damage shield";
    case 0x28:
        return L"Reflect shield";
    case 0x31: // as 0x20, 0x1F and 0x21, with a special attack
    case 0x32:
    case 0x33:
        return special && *special ? special : L"Special attacks";
    default: // on you, by the environment, healing, XP...
        return {};
    }
}

namespace {
// A name inside the markup: without the characters that would end the link or start a tag.
std::wstring Plain(std::wstring s)
{
    s.erase(std::remove_if(s.begin(), s.end(), [](wchar_t c) { return c == L'"' || c == L'<' || c == L'>' || c == L'&' || c < 32; }), s.end());
    return s;
}

// The time in words ("17m 11s"): in a chat line 17:11 reads as a time of day.
std::wstring Spell(uint32_t ms)
{
    const unsigned s = std::max(ms / 1000, 1u);
    std::wstring t = s >= 3600 ? std::to_wstring(s / 3600) + L"h " : L"";
    if (s >= 60)
        t += std::to_wstring(s / 60 % 60) + L"m ";
    return t + std::to_wstring(s % 60) + L"s";
}

// The table's look, in what the game's HTML knows: colours, face=large, centred lines (no tables).
constexpr wchar_t kPostTeal[] = L"#40E0D0", kPostGold[] = L"#FFC840", kPostDim[] = L"#8496A2";
constexpr int kPostIconW = 16;                         // pixels
constexpr int kPostGaps[] = {44, 36, 28, 22, 16, 9};   // between the columns: the widest there's room for
constexpr int kPostTableW = 340;                       // no wider (the info window was some 390 inside in the user's game)
// The widths of the letters in one of the GUI's fonts, as FontSystem_t::CreateTTFont makes them.
std::array<int, 256> LetterWidths(int height, bool italic)
{
    std::array<int, 256> w;
    w.fill(7);
    HDC dc = CreateCompatibleDC(nullptr);
    HFONT f = CreateFontA(height, 0, 0, 0, 400, italic, 0, 0, DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, 0, NONANTIALIASED_QUALITY, 0, "verdana");
    if (dc && f) {
        HGDIOBJ old = SelectObject(dc, f);
        for (int c = 32; c < 256; ++c) {
            const wchar_t ch = static_cast<wchar_t>(c);
            SIZE size{};
            if (GetTextExtentPoint32W(dc, &ch, 1, &size) && size.cx > 0)
                w[c] = size.cx;
        }
        SelectObject(dc, old);
    }
    if (f)
        DeleteObject(f);
    if (dc)
        DeleteDC(dc);
    return w;
}

// How wide a text is in the info window, in pixels: its font is the GUI's number 5 for everybody (GUI 0x100EED43).
int PostWidth(const std::wstring& s)
{
    static const std::array<int, 256> widths = LetterWidths(13, false);
    int w = 0;
    for (wchar_t c : s)
        w += widths[c < 256 ? c : L'x'];
    return w;
}

// The spaces that are `px` wide together: ordinary ones (4 px) and, for what those can't make up, some in <i> (font 11, 5 px;
// a space doesn't make its line higher). `exact`: whether they are; else the nearest.
std::wstring PostSpace(int px, bool* exact = nullptr)
{
    static const int space = PostWidth(L" "), wide = LetterWidths(16, true)[L' '];
    for (int n = 0; n < space && n * wide <= px; ++n) {
        if ((px - n * wide) % space)
            continue;
        if (exact)
            *exact = true;
        return std::wstring(static_cast<size_t>((px - n * wide) / space), L' ') + (n ? L"<i>" + std::wstring(static_cast<size_t>(n), L' ') + L"</i>" : L"");
    }
    if (exact)
        *exact = false;
    return std::wstring(static_cast<size_t>(std::max(0, (px + space / 2) / space)), L' ');
}

// A line of the table being put together: it knows how far it has come, so that every column starts from its own place.
struct PostLineText {
    std::wstring s;
    int x = 0;

    void Tag(const std::wstring& t, int width = 0) { s += t, x += width; }
    void Text(const std::wstring& t) { s += t, x += PostWidth(t); }
    void To(int at) { s += PostSpace(at - x), x = std::max(x, at); }
};

// The profession's icon (16 x 16), as the game's team window names it. By name: the numbers the game knows its images by are
// given out as it starts, so they aren't the same for everyone.
std::wstring ProfessionIcon(int profession)
{
    if (profession < 1 || profession > 15 || profession == 13) // (there's no 13)
        return {};
    return L"<img src=tdb://id:GFX_GUI_ICON_PROFESSION_" + std::to_wstring(profession) + L">";
}
} // namespace

std::vector<std::wstring> PostLines(const Segment& seg, bool session, const Dealer* who)
{
    const long long all = who ? who->total : seg.total;
    if (all <= 0)
        return {};
    // Fonts are mostly left open: the next one takes over, and a closing tag is seven characters a row.
    auto font = [](const wchar_t* rgb) { return std::wstring(L"<font color=") + rgb + L">"; };
    auto number = [](long long n) { return Short(static_cast<double>(n)); };
    auto percent = [all](long long part) { return std::to_wstring(std::llround(part * 100.0 / all)) + L"%"; };
    const std::wstring dpm = Short(seg.Dpm(all)), time = Spell(seg.Time());
    const std::wstring title = session ? L"Session damage" : L"Fight damage";

    struct Row {
        std::wstring icon, name;
        std::vector<std::wstring> cells; // the numbers, one a column
        long long total;
    };
    // What matters most first (the user's order): DPM, the amount, the share.
    auto cells = [&](long long part) { return std::vector<std::wstring>{Short(seg.Dpm(part)), number(part), percent(part)}; };
    std::vector<std::wstring> heads{L"DPM", L"Damage", L"%"};
    std::vector<Row> rows; // most first
    if (who) {
        heads.insert(heads.end(), {L"Hits", L"Crits"});
        for (const auto& [name, s] : who->sources) {
            rows.push_back({{}, Plain(name), cells(s.total), s.total});
            rows.back().cells.push_back(std::to_wstring(s.hits));
            rows.back().cells.push_back(s.crits ? std::to_wstring(s.crits) : L"-");
        }
        std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.total > b.total; });
    } else {
        for (const Dealer* d : seg.Ranked())
            rows.push_back({ProfessionIcon(d->profession), Plain(d->name), cells(d->total), d->total});
    }

    const std::wstring link = who ? Plain(who->name) + (session ? L"'s session damage" : L"'s fight damage") : title;

    // The table: the names from the left, the numbers to the right of their columns. The columns are the same on every page.
    // Every line is as wide as the others, so centred they stay in their columns.
    const int nameX = who ? 0 : kPostIconW + PostWidth(L" ");
    int nameW = 0;
    for (const Row& r : rows)
        nameW = std::max(nameW, PostWidth(r.name));
    std::vector<int> ends; // the columns' right edges
    auto setGap = [&](int gap) {
        ends.clear();
        for (size_t c = 0; c < heads.size(); ++c) {
            // Each text from where the one before it ends; a few pixels more where that takes fewer characters.
            auto from = [&](const Row* r) { return c ? ends[c - 1] : r ? nameX + PostWidth(r->name) : 0; };
            int w = PostWidth(heads[c]);
            for (const Row& r : rows)
                w = std::max(w, PostWidth(r.cells[c]));
            const int least = (c ? ends[c - 1] : nameX + nameW) + gap + w;
            int best = least;
            size_t bestCost = SIZE_MAX;
            for (int end = least; end < least + 8; ++end) {
                bool exact = false;
                size_t cost = PostSpace(end - PostWidth(heads[c]) - from(nullptr), &exact).size();
                for (const Row& r : rows) {
                    bool e = false;
                    cost += PostSpace(end - PostWidth(r.cells[c]) - from(&r), &e).size();
                    exact = exact && e;
                }
                if (exact && cost < bestCost)
                    best = end, bestCost = cost;
            }
            ends.push_back(best);
        }
        return ends.back();
    };
    auto put = [&](PostLineText& l, const std::vector<std::wstring>& texts) {
        for (size_t c = 0; c < texts.size(); ++c) {
            l.To(ends[c] - PostWidth(texts[c]));
            l.Text(texts[c]);
        }
    };
    auto row = [&](size_t i, bool colour) {
        const Row& r = rows[i];
        const bool coloured = colour || i == 0;
        PostLineText l;
        l.Tag(L"<br>");
        if (!r.icon.empty())
            l.Tag(r.icon, kPostIconW);
        l.To(nameX);
        l.Text(r.name);
        if (coloured)
            l.Tag(font(i == 0 ? kPostGold : kPostTeal));
        put(l, r.cells);
        if (coloured)
            l.Tag(L"</font>");
        return l.s;
    };

    // A page is a chat line: the first with the totals after its link too, the others the table only.
    auto line = [&](const std::wstring& table, size_t page, size_t pages) {
        const std::wstring of = pages > 1 ? L" " + std::to_wstring(page + 1) + L"/" + std::to_wstring(pages) : L"";
        PostLineText headings;
        headings.Tag(L"<br><br>");
        put(headings, heads);
        std::wstring s = L"<a href=\"text://<center>" + (who ? ProfessionIcon(who->profession) + L" " : L"") + font(kPostTeal) + (who ? Plain(who->name) + L": " : L"") + title + of;
        if (page == 0)
            s += L"<br><font face=large color=white>" + dpm + L" DPM</font><br>" + font(kPostDim) + number(all) + L" in " + time;
        else
            s += font(kPostDim);
        s += headings.s + font(L"white") + table + L"</center>\">" + link + of + L"</a>";
        if (page == 0)
            s += L" " + dpm + L" DPM, " + number(all) + L" in " + time;
        return s;
    };
    auto fill = [&](bool colour) {
        std::vector<std::wstring> tables(1);
        for (size_t i = 0; i < rows.size(); ++i) {
            const std::wstring r = row(i, colour);
            // (measured as one of several pages unless everything is on the first)
            const size_t pages = tables.size() == 1 && i + 1 == rows.size() ? 1 : 9;
            if (!tables.back().empty() && line(tables.back() + r, tables.size() - 1, pages).size() > kPostMax)
                tables.emplace_back();
            tables.back() += r;
        }
        return tables;
    };
    // As few pages as there can be; then the columns as far apart as fits, then the numbers in teal (the first row's gold).
    setGap(kPostGaps[std::size(kPostGaps) - 1]);
    std::vector<std::wstring> tables = fill(false);
    const size_t fewest = tables.size();
    for (int gap : kPostGaps) {
        if (setGap(gap) > kPostTableW && gap != kPostGaps[std::size(kPostGaps) - 1])
            continue;
        tables = fill(false);
        if (tables.size() <= fewest)
            break;
    }
    if (std::vector<std::wstring> teal = fill(true); teal.size() <= fewest)
        tables = std::move(teal);
    std::vector<std::wstring> lines;
    for (size_t i = 0; i < tables.size(); ++i)
        lines.push_back(line(tables[i], i, tables.size()));
    return lines;
}

std::wstring Short(double n)
{
    wchar_t b[32];
    const long long v = std::llround(n);
    if (v < 1000)
        swprintf(b, 32, L"%lld", v);
    else if (v < 10000)
        swprintf(b, 32, L"%lld,%03lld", v / 1000, v % 1000);
    else if (v < 99950)
        swprintf(b, 32, L"%.1fk", v / 1e3);
    else if (v < 999500)
        swprintf(b, 32, L"%.0fk", v / 1e3);
    else if (v < 99995000)
        swprintf(b, 32, L"%.2fM", v / 1e6);
    else
        swprintf(b, 32, L"%.0fM", v / 1e6);
    return b;
}

std::wstring Duration(uint32_t ms)
{
    wchar_t b[32];
    const unsigned s = ms / 1000;
    if (s >= 3600)
        swprintf(b, 32, L"%u:%02u:%02u", s / 3600, s / 60 % 60, s % 60);
    else
        swprintf(b, 32, L"%u:%02u", s / 60, s % 60);
    return b;
}

} // namespace prk::meter
