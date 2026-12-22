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

std::wstring PostLine(const Segment& seg, bool session, const Dealer* who)
{
    const long long all = who ? who->total : seg.total;
    if (all <= 0)
        return {};
    std::vector<std::wstring> rows;
    auto percent = [](long long part, long long of) { return std::to_wstring(std::llround(part * 100.0 / of)) + L"%"; };
    if (who) {
        std::vector<std::pair<std::wstring, Source>> sources(who->sources.begin(), who->sources.end());
        std::stable_sort(sources.begin(), sources.end(), [](const auto& a, const auto& b) { return a.second.total > b.second.total; });
        for (const auto& [name, s] : sources)
            rows.push_back(name + L" " + Short(static_cast<double>(s.total)) + L" (" + percent(s.total, all) + L")");
    } else {
        for (const Dealer* d : seg.Ranked())
            rows.push_back(std::to_wstring(rows.size() + 1) + L". " + d->name + L" " + Short(static_cast<double>(d->total)) + L" (" +
                           Short(seg.Dpm(d->total)) + L" DPM, " + percent(d->total, all) + L")");
    }
    std::wstring line = (who ? who->name + L", " : std::wstring()) + (session ? L"Session " : L"Fight ") + Duration(seg.ms) + L", " +
                        Short(static_cast<double>(all)) + L" damage, " + Short(seg.Dpm(all)) + L" DPM: ";
    size_t n = 0;
    for (; n < rows.size() && n < kPostRows && (n == 0 || line.size() + rows[n].size() + 14 <= kPostMax); ++n)
        line += (n ? L", " : L"") + rows[n];
    if (n < rows.size())
        line += L", +" + std::to_wstring(rows.size() - n) + L" more";
    return line;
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
