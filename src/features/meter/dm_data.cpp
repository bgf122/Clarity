#include "dm_data.h"

#include <algorithm>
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

void Data::Count(const Hit& hit, uint32_t now)
{
    const uint32_t gap = now - last_; // (GetTickCount wraps: the difference doesn't)
    if (!any_ || gap > kIdleMs) {
        fight = Segment{};
    } else {
        fight.ms += gap;
        session.ms += gap;
    }
    any_ = true;
    last_ = now;
    const std::wstring name = session.dealers[hit.key].name;
    for (Segment* seg : {&fight, &session}) {
        Dealer& d = seg->dealers[hit.key];
        d.key = hit.key;
        d.who = hit.who;
        d.name = name;
        d.total += hit.amount;
        seg->total += hit.amount;
        Source& s = d.sources[hit.source];
        s.total += hit.amount;
        ++s.hits;
        s.crits += hit.critical;
    }
    ++version;
}

void Data::Reset()
{
    fight = session = Segment{};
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
} // namespace

// The game's own weapon makers (from its items' names and descriptions).
const wchar_t* const kSponsors[kSponsorCount] = {
    L"BigBurger Inc.", L"Galahad Inc.",       L"Freedom Arms",          L"ICC Arms",            L"Knights Inc.",
    L"MTI",            L"Spring Inc.",        L"Kinetic Industries",    L"Sol Chironis Systems", L"Fabrique Des Arms",
    L"Kaen-Archibald", L"HSR Arms",           L"Yatamutchy Corporation", L"Ares Arms",           L"Krutt",
    L"BBI",            L"Manex",              L"The Star Steel Corporation",
};

const wchar_t* const kLiners[kLinerCount] = {
    L"Brought to you by @",
    L"Sponsored by @",
    L"@: tested on leets, approved by engineers",
    L"Another satisfied customer of @",
    L"@ accepts no liability for the above",
    L"No leets were harmed. @ apologizes for the rest",
    L"@ reminds you: reclaim is not a retirement plan",
    L"Approved by Omni-Tek, denied by the Clans, sold by @",
    L"Low on the list? Upgrade at @ today",
    L"@ thanks the tank for standing there",
};

std::wstring PostLine(const Segment& seg, bool session, const Dealer* who, int liner, int sponsor)
{
    const long long all = who ? who->total : seg.total;
    if (all <= 0)
        return {};
    auto percent = [all](long long part) { return std::to_wstring(std::llround(part * 100.0 / all)) + L"%"; };
    auto colour = [](const wchar_t* rgb, const std::wstring& t) { return std::wstring(L"<font color=") + rgb + L">" + t + L"</font>"; };
    const std::wstring sum = Short(static_cast<double>(all)) + L", " + Short(seg.Dpm(all)) + L" DPM in " + Spell(seg.ms);
    const std::wstring title = who ? Plain(who->name) + (session ? L", session damage" : L", fight damage") : session ? L"Session damage" : L"Fight damage";

    // The table's rows.
    std::vector<std::pair<std::wstring, std::wstring>> rows; // name, numbers
    if (who) {
        std::vector<std::pair<std::wstring, Source>> sources(who->sources.begin(), who->sources.end());
        std::stable_sort(sources.begin(), sources.end(), [](const auto& a, const auto& b) { return a.second.total > b.second.total; });
        for (const auto& [name, s] : sources)
            rows.emplace_back(Plain(name), percent(s.total) + L"  " + Short(static_cast<double>(s.total)) + L"  (" + std::to_wstring(s.hits) +
                                               (s.hits == 1 ? L" hit" : L" hits") + (s.crits ? L", " + std::to_wstring(s.crits) + L" critical" : L"") + L")");
    } else {
        for (const Dealer* d : seg.Ranked())
            rows.emplace_back(Plain(d->name), percent(d->total) + L"  " + Short(static_cast<double>(d->total)));
    }
    const std::wstring head = L"<a href=\"text://" + colour(L"#40E0D0", title) + L"<br>" + sum + L"<br>";
    std::wstring joke = kLiners[std::clamp(liner, 0, kLinerCount - 1)];
    joke.replace(joke.find(L'@'), 1, kSponsors[std::clamp(sponsor, 0, kSponsorCount - 1)]);
    const std::wstring tail = L"\">" + (who ? std::wstring(session ? L"One player's session damage" : L"One player's fight damage") : title) + L"</a> " + sum + L". " + joke;
    auto fits = [&](const std::wstring& page) { return head.size() + page.size() + tail.size() + 20 <= kPostMax; }; // (20: "+n more")
    std::wstring page;
    size_t n = 0;
    for (; n < rows.size(); ++n) {
        std::wstring row = L"<br>" + (who ? std::wstring() : std::to_wstring(n + 1) + L". ") + colour(L"#FFFFFF", rows[n].first) + L"  " + rows[n].second;
        if (!fits(page + row))
            break;
        page += row;
    }
    if (n < rows.size())
        page += L"<br>+" + std::to_wstring(rows.size() - n) + L" more";
    return head + page + tail;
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
