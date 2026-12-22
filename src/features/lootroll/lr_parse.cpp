#include "lr_parse.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

namespace prk::lootroll {

namespace {

bool StartsWithNoCase(const std::string& s, size_t at, const char* prefix)
{
    const size_t n = std::strlen(prefix);
    if (at + n > s.size())
        return false;
    for (size_t i = 0; i < n; ++i)
        if (std::tolower(static_cast<unsigned char>(s[at + i])) != std::tolower(static_cast<unsigned char>(prefix[i])))
            return false;
    return true;
}

size_t FindNoCase(const std::string& s, const char* what, size_t from = 0)
{
    for (size_t i = from; i < s.size(); ++i)
        if (StartsWithNoCase(s, i, what))
            return i;
    return std::string::npos;
}

std::string Trim(const std::string& s)
{
    const char* ws = " \t\r\n";
    const size_t a = s.find_first_not_of(ws);
    if (a == std::string::npos)
        return {};
    return s.substr(a, s.find_last_not_of(ws) - a + 1);
}

std::string DecodeEntities(const std::string& s)
{
    static const struct {
        const char* from;
        char to;
    } kEntities[] = {{"&quot;", '"'}, {"&#34;", '"'}, {"&#39;", '\''}, {"&apos;", '\''}, {"&lt;", '<'},
                     {"&gt;", '>'},   {"&nbsp;", ' '}, {"&amp;", '&'}};
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        bool hit = false;
        if (s[i] == '&')
            for (const auto& e : kEntities)
                if (s.compare(i, std::strlen(e.from), e.from) == 0) {
                    out += e.to;
                    i += std::strlen(e.from);
                    hit = true;
                    break;
                }
        if (!hit)
            out += s[i++];
    }
    return out;
}

std::vector<std::string> Lines(const std::string& text)
{
    std::vector<std::string> out;
    size_t start = 0;
    for (;;) {
        const size_t nl = text.find('\n', start);
        out.push_back(Trim(text.substr(start, nl == std::string::npos ? std::string::npos : nl - start)));
        if (nl == std::string::npos)
            break;
        start = nl + 1;
    }
    return out;
}

std::string FirstLine(const std::string& text) // the text before the first new line
{
    return Trim(text.substr(0, text.find('\n')));
}

std::string LastNonEmptyLine(const std::string& text)
{
    const std::vector<std::string> lines = Lines(text);
    for (auto it = lines.rbegin(); it != lines.rend(); ++it)
        if (!it->empty())
            return *it;
    return {};
}

std::string FirstNonEmptyLine(const std::string& text)
{
    for (const std::string& l : Lines(text))
        if (!l.empty())
            return l;
    return {};
}

// A digit run at `at` -> its value (end past it); -1 if none.
long Number(const std::string& s, size_t at, size_t* end = nullptr)
{
    size_t i = at;
    long v = 0;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9' && v < 100000000)
        v = v * 10 + (s[i++] - '0');
    if (end)
        *end = i;
    return i == at ? -1 : v;
}

// "(180s)" or "within 180 seconds" in the text; 0 if neither.
int Seconds(const std::string& text)
{
    for (size_t p = FindNoCase(text, "within "); p != std::string::npos; p = FindNoCase(text, "within ", p + 1)) {
        size_t end = 0;
        const long v = Number(text, p + 7, &end);
        if (v > 0 && StartsWithNoCase(text, end, " sec"))
            return static_cast<int>(v);
    }
    for (size_t p = text.find('('); p != std::string::npos; p = text.find('(', p + 1)) {
        size_t end = 0;
        const long v = Number(text, p + 1, &end);
        if (v > 0 && text.compare(end, 2, "s)") == 0)
            return static_cast<int>(v);
    }
    return 0;
}

// An attribute's value in a tag ("href=", "color="): quoted with ' or ", or up to a space or '>'.
std::string Attribute(const std::string& tag, const char* name)
{
    const size_t p = FindNoCase(tag, name);
    if (p == std::string::npos)
        return {};
    size_t i = p + std::strlen(name);
    while (i < tag.size() && tag[i] == ' ')
        ++i;
    if (i < tag.size() && (tag[i] == '"' || tag[i] == '\'')) {
        const char q = tag[i];
        const size_t end = tag.find(q, i + 1);
        return tag.substr(i + 1, end == std::string::npos ? std::string::npos : end - i - 1);
    }
    size_t end = i;
    while (end < tag.size() && tag[end] != ' ' && tag[end] != '>')
        ++end;
    return tag.substr(i, end - i);
}

// The end of a tag that starts at `at` (past its '>'), quotes respected.
size_t TagEnd(const std::string& s, size_t at)
{
    char q = 0;
    for (size_t i = at; i < s.size(); ++i) {
        if (q) {
            if (s[i] == q)
                q = 0;
        } else if (s[i] == '"' || s[i] == '\'') {
            q = s[i];
        } else if (s[i] == '>') {
            return i + 1;
        }
    }
    return s.size();
}

// The text:// page of the first such link in the line, entities decoded (the page is HTML of its own); the whole
// line if it has none.
std::string Page(const std::string& html)
{
    const size_t p = FindNoCase(html, "text://");
    if (p == std::string::npos)
        return DecodeEntities(html);
    size_t end = std::string::npos;
    if (p > 0 && (html[p - 1] == '"' || html[p - 1] == '\''))
        end = html.find(html[p - 1], p + 7);
    std::string page = html.substr(p + 7, end == std::string::npos ? std::string::npos : end - p - 7);
    for (int pass = 0; pass < 3; ++pass) { // (encoded once per level it was put in)
        const std::string decoded = DecodeEntities(page);
        if (decoded == page)
            break;
        page = decoded;
        if (page.find("&lt;") == std::string::npos && page.find("&quot;") == std::string::npos)
            break;
    }
    return page;
}

// A chatcmd link's server command: "chatcmd:///say .need 3" -> ".need 3". Empty if it isn't a '.' command said
// in chat (anything else isn't for the popup to say).
std::string Command(const std::string& href)
{
    if (!StartsWithNoCase(href, 0, "chatcmd://"))
        return {};
    std::string c = href.substr(10);
    while (!c.empty() && c[0] == '/')
        c.erase(0, 1);
    c = Trim(c);
    for (const char* say : {"say ", "s "})
        if (StartsWithNoCase(c, 0, say)) {
            c = Trim(c.substr(std::strlen(say)));
            break;
        }
    if (c.size() < 2 || c[0] != '.' || c.find_first_of("\r\n") != std::string::npos)
        return {};
    return c;
}

std::string LastWord(const std::string& command)
{
    const size_t sp = command.find_last_of(' ');
    return sp == std::string::npos ? std::string() : command.substr(sp + 1);
}

uint32_t ParseColour(const std::string& value)
{
    std::string v = value;
    if (!v.empty() && v[0] == '#')
        v.erase(0, 1);
    if (v.size() != 6 || v.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
        return 0;
    return static_cast<uint32_t>(std::strtoul(v.c_str(), nullptr, 16)) | 0xFF000000u;
}

void SplitName(Item& item)
{
    item.name = item.text;
    if (StartsWithNoCase(item.text, 0, "QL ")) {
        size_t end = 0;
        const long ql = Number(item.text, 3, &end);
        if (ql > 0 && end < item.text.size() && item.text[end] == ' ') {
            item.ql = static_cast<int>(ql);
            item.name = Trim(item.text.substr(end + 1));
        }
    }
}

} // namespace

std::string PlainText(const std::string& html)
{
    std::string out;
    for (size_t i = 0; i < html.size();) {
        if (html[i] == '<') {
            const size_t end = TagEnd(html, i);
            if (StartsWithNoCase(html, i, "<br") || StartsWithNoCase(html, i, "</p") || StartsWithNoCase(html, i, "<p") ||
                StartsWithNoCase(html, i, "</div") || StartsWithNoCase(html, i, "<div"))
                out += '\n';
            i = end;
        } else {
            out += html[i++];
        }
    }
    return DecodeEntities(out);
}

bool ParseOffer(const std::string& html, Offer* out)
{
    const std::string page = Page(html);
    Offer offer;
    std::string pending; // the page's HTML since the last choice link
    uint32_t refLow = 0, refHigh = 0, refQl = 0, colour = 0;
    bool first = true;
    auto takeHint = [&](const std::string& text) {
        if (offer.items.empty() || offer.items.back().choices.empty())
            return;
        Choice& c = offer.items.back().choices.back();
        if (c.hint.empty())
            c.hint = FirstLine(text);
    };
    size_t i = 0;
    while (i < page.size()) {
        const size_t a = FindNoCase(page, "<a", i);
        if (a == std::string::npos || (a + 2 < page.size() && page[a + 2] != ' ' && page[a + 2] != '>')) {
            if (a == std::string::npos) {
                pending += page.substr(i);
                break;
            }
            pending += page.substr(i, a + 2 - i);
            i = a + 2;
            continue;
        }
        pending += page.substr(i, a - i);
        const size_t tagEnd = TagEnd(page, a);
        const std::string tag = page.substr(a, tagEnd - a);
        const size_t close = FindNoCase(page, "</a>", tagEnd);
        const std::string inner = page.substr(tagEnd, close == std::string::npos ? std::string::npos : close - tagEnd);
        i = close == std::string::npos ? page.size() : close + 4;
        const std::string href = Attribute(tag, "href=");
        const std::string command = Command(href);
        if (command.empty()) {
            if (StartsWithNoCase(href, 0, "itemref://")) { // itemref://low/high/ql
                size_t end = 10;
                const long lo = Number(href, end, &end);
                const long hi = end < href.size() && href[end] == '/' ? Number(href, end + 1, &end) : -1;
                const long ql = end < href.size() && href[end] == '/' ? Number(href, end + 1, &end) : -1;
                if (lo > 0) {
                    refLow = static_cast<uint32_t>(lo);
                    refHigh = hi > 0 ? static_cast<uint32_t>(hi) : refLow;
                    refQl = ql > 0 ? static_cast<uint32_t>(ql) : 0;
                }
            }
            if (const uint32_t c = ParseColour(Attribute(inner, "color="))) // <a ...><font color=...>name</font></a>
                colour = c;
            pending += inner; // its text is part of the line
            continue;
        }
        // A choice.
        for (size_t f = FindNoCase(pending, "color="); f != std::string::npos; f = FindNoCase(pending, "color=", f + 1))
            if (const uint32_t c = ParseColour(Attribute(pending.substr(f), "color=")))
                colour = c;
        const std::string before = PlainText(pending);
        Choice choice;
        choice.command = command;
        choice.label = Trim(PlainText(inner));
        if (choice.label.size() >= 2 && choice.label.front() == '[' && choice.label.back() == ']')
            choice.label = Trim(choice.label.substr(1, choice.label.size() - 2));
        const std::string slot = LastWord(command);
        bool same = !offer.items.empty() && offer.items.back().slot == slot;
        if (same)
            for (const Choice& c : offer.items.back().choices)
                if (c.label == choice.label)
                    same = false;
        if (same) {
            takeHint(before);
        } else {
            takeHint(before);
            Item item;
            item.text = LastNonEmptyLine(before);
            if (first) {
                const std::string title = FirstNonEmptyLine(before);
                if (title != item.text)
                    offer.title = title;
                first = false;
            }
            item.slot = slot;
            item.lowId = refLow;
            item.highId = refHigh;
            item.rgb = colour;
            SplitName(item);
            if (!item.ql && refQl)
                item.ql = static_cast<int>(refQl);
            offer.items.push_back(item);
            refLow = refHigh = refQl = colour = 0;
        }
        offer.items.back().choices.push_back(choice);
        pending.clear();
    }
    takeHint(PlainText(pending));
    offer.items.erase(std::remove_if(offer.items.begin(), offer.items.end(), [](const Item& it) { return it.choices.empty(); }),
                      offer.items.end());
    if (offer.items.empty())
        return false;
    offer.seconds = Seconds(PlainText(page));
    if (!offer.seconds)
        offer.seconds = Seconds(PlainText(html));
    offer.nodrop = FindNoCase(offer.title, "NODROP") != std::string::npos || FindNoCase(PlainText(html), "is NODROP") != std::string::npos;
    *out = std::move(offer);
    return true;
}

RollKind KindOf(const std::string& label)
{
    std::string l;
    for (char c : label)
        l += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return l == "need" ? kNeed : l == "greed" ? kGreed : l == "pass" ? kPass : kOther;
}

int AutoPassChoice(const Item& item, int rarity, int upTo)
{
    if (rarity < 1 || rarity > kRarities || rarity > upTo)
        return -1;
    for (size_t i = 0; i < item.choices.size(); ++i)
        if (KindOf(item.choices[i].label) == kPass)
            return static_cast<int>(i);
    return -1;
}

bool ParseResult(const std::string& text, Result* out)
{
    const std::string t = Trim(text);
    const size_t w = t.find(" won ");
    if (w == std::string::npos || w == 0)
        return false;
    size_t end = t.find(" with a", w + 5);
    if (end == std::string::npos)
        end = t.find(". ", w + 5);
    if (end == std::string::npos)
        end = t.size() - (t.back() == '.' ? 1 : 0);
    Result r;
    r.winner = Trim(t.substr(0, w));
    if (const size_t b = r.winner.rfind("] "); b != std::string::npos) // ("[Team Loot Messages] Megavoltz")
        r.winner = Trim(r.winner.substr(b + 2));
    if (r.winner.empty() || r.winner.find(' ') != std::string::npos) // (a character's name is one word)
        return false;
    r.item = Trim(t.substr(w + 5, end - w - 5));
    if (r.item.empty())
        return false;
    // "with a Need roll of 73"
    if (StartsWithNoCase(t, end, " with a")) {
        size_t k = end + 7;
        if (k + 1 < t.size() && t[k] == 'n' && t[k + 1] == ' ') // ("with an")
            ++k;
        while (k < t.size() && t[k] == ' ')
            ++k;
        const size_t sp = t.find(' ', k);
        if (sp != std::string::npos) {
            r.kind = KindOf(t.substr(k, sp - k));
            if (const size_t of = FindNoCase(t, "roll of ", sp); of != std::string::npos && of < sp + 12)
                r.value = std::max(0L, Number(t, of + 8));
        }
    }
    // The lists: "Need: You 73, Sarky 1." "Greed: Virtuelle 81." "Pass: Goldbeam."
    for (const char* list : {"Need:", "Greed:", "Pass:"}) {
        const size_t p = t.find(list, end);
        if (p == std::string::npos)
            continue;
        const RollKind kind = KindOf(std::string(list, std::strlen(list) - 1));
        size_t i = p + std::strlen(list);
        size_t stop = t.size();
        for (const char* other : {" Need:", " Greed:", " Pass:"})
            if (const size_t o = t.find(other, i); o != std::string::npos)
                stop = std::min(stop, o);
        std::string body = Trim(t.substr(i, stop - i));
        if (!body.empty() && body.back() == '.')
            body.pop_back();
        size_t from = 0;
        while (from <= body.size()) {
            size_t comma = body.find(',', from);
            if (comma == std::string::npos)
                comma = body.size();
            const std::string entry = Trim(body.substr(from, comma - from));
            from = comma + 1;
            if (entry.empty())
                continue;
            RollEntry e;
            e.kind = kind;
            const size_t sp = entry.rfind(' ');
            if (sp != std::string::npos && sp + 1 < entry.size() && entry.find_first_not_of("0123456789", sp + 1) == std::string::npos) {
                e.who = Trim(entry.substr(0, sp));
                e.value = static_cast<int>(Number(entry, sp + 1));
            } else {
                e.who = entry; // (a pass: no number)
            }
            if (!e.who.empty())
                r.rolls.push_back(e);
        }
    }
    std::stable_sort(r.rolls.begin(), r.rolls.end(), [&](const RollEntry& a, const RollEntry& b) {
        const bool aw = a.who == r.winner && (r.kind == kOther || a.kind == r.kind), bw = b.who == r.winner && (r.kind == kOther || b.kind == r.kind);
        if (aw != bw)
            return aw;
        if (a.kind != b.kind)
            return a.kind < b.kind;
        return a.value > b.value;
    });
    *out = std::move(r);
    return true;
}

} // namespace prk::lootroll
