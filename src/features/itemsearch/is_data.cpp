#include "is_data.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <climits>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <unordered_map>
#include <utility>

namespace prk::itemsearch {

namespace {

// --- the file (Windows' own SQLite, winsqlite3.dll: __stdcall) ----------------------------------------------------

struct Sqlite {
    using OpenFn = int(__stdcall*)(const char* file, void** db, int flags, const char* vfs);
    using CloseFn = int(__stdcall*)(void* db);
    using PrepareFn = int(__stdcall*)(void* db, const char* sql, int length, void** statement, const char** tail);
    using StatementFn = int(__stdcall*)(void* statement);
    using IntFn = int(__stdcall*)(void* statement, int column);
    using BlobFn = const void*(__stdcall*)(void* statement, int column);
    OpenFn open = nullptr;
    CloseFn close = nullptr;
    PrepareFn prepare = nullptr;
    StatementFn step = nullptr, finalize = nullptr;
    IntFn columnInt = nullptr, columnBytes = nullptr;
    BlobFn columnBlob = nullptr;

    bool Load()
    {
        HMODULE m = LoadLibraryExW(L"winsqlite3.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); // (kept loaded)
        const auto get = [m](auto& fn, const char* name) {
            fn = m ? reinterpret_cast<std::remove_reference_t<decltype(fn)>>(GetProcAddress(m, name)) : nullptr;
            return fn != nullptr;
        };
        return get(open, "sqlite3_open_v2") && get(close, "sqlite3_close") && get(prepare, "sqlite3_prepare_v2") && get(step, "sqlite3_step") &&
               get(finalize, "sqlite3_finalize") && get(columnInt, "sqlite3_column_int") && get(columnBytes, "sqlite3_column_bytes") &&
               get(columnBlob, "sqlite3_column_blob");
    }
};
constexpr int kReadOnly = 1, kUri = 0x40, kNoMutex = 0x8000, kRow = 100, kDone = 101;

// --- a record -----------------------------------------------------------------------------------------------------
// Five dwords (the item's type first, 1009 * (stats + 1) last), the stats (id, value), two dwords, the lengths of the
// name and the description (16 bits each), the two texts; then what the item does.

constexpr int kNone = INT_MIN;
constexpr int kStatQl = 54, kStatIcon = 79, kStatRarity = 688, kStatChain = 436;
constexpr std::array<int, 6> kSame = {76, 298, kStatChain, 209, 420, 211}; // alike in every record of one item

struct Record {
    int item = 0; // its place in Index::items
    std::array<int, 1 + kSame.size()> kind{}; // the type, then kSame's stats
    std::string name;                         // small letters, single spaces
    size_t description = 0;                   // a hash; 0: none
    int ql = 0, icon = 0;
    uint32_t id = 0;
};

bool Parse(const uint8_t* d, int size, Item* item, Record* r)
{
    const auto dword = [d](int at) {
        int v;
        std::memcpy(&v, d + at, 4);
        return v;
    };
    if (!d || size < 32)
        return false;
    const int stats = dword(16) / 1009 - 1, texts = 20 + 8 * stats + 8;
    if (stats < 0 || stats > 4096 || texts + 4 > size)
        return false;
    r->kind.fill(kNone);
    r->kind[0] = dword(0);
    for (int i = 0; i < stats; ++i) {
        const int stat = dword(20 + 8 * i), value = dword(24 + 8 * i);
        if (stat == kStatQl)
            item->ql = value;
        else if (stat == kStatIcon)
            item->icon = value;
        else if (stat == kStatRarity)
            item->rarity = value;
        for (size_t k = 0; k < kSame.size(); ++k)
            if (kSame[k] == stat)
                r->kind[k + 1] = value;
    }
    const int nameLength = d[texts] | d[texts + 1] << 8, descriptionLength = d[texts + 2] | d[texts + 3] << 8;
    if (texts + 4 + nameLength + descriptionLength > size)
        return false;
    const char* text = reinterpret_cast<const char*>(d) + texts + 4;
    // (single spaces, none at the ends: the names that belong together aren't all typed alike)
    for (int i = 0; i < nameLength && text[i]; ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        const bool space = c <= ' ' || c == 0xA0;
        if (!space)
            item->name += static_cast<char>(c);
        else if (!item->name.empty() && item->name.back() != ' ')
            item->name += ' ';
    }
    if (!item->name.empty() && item->name.back() == ' ')
        item->name.pop_back();
    if (descriptionLength)
        r->description = std::hash<std::string>{}(std::string(text + nameLength, static_cast<size_t>(descriptionLength))) | 1;
    return true;
}

// --- families -----------------------------------------------------------------------------------------------------

using Family = std::vector<const Record*>;

bool WordChar(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (c && std::strchr("'&%+#.-", c));
}

std::vector<std::string> Words(const std::string& name)
{
    std::vector<std::string> words;
    std::string word;
    for (const char c : name + " ") {
        if (WordChar(c))
            word += c;
        else if (!word.empty())
            words.push_back(std::exchange(word, {}));
    }
    return words;
}

// The name without what tells one grade of it from another.
std::string Core(const std::string& name)
{
    static const std::set<std::string> grades = {
        "battered", "enhanced", "inferior", "flawless", "basic", "augmented", "worn", "high-quality", "ill-treated", "cast-off", "over-tuned",
        "flawed", "second-hand", "sparkling", "refined", "poor", "low-quality", "quality", "superior", "excellent", "perfect", "crude", "fine",
        "cheap", "standard", "improved", "advanced", "damaged", "broken", "old", "new", "rusty", "patched", "customized", "modified", "polished",
        "senpai", "hanshi", "recruit-issue", "assault-issue", "high", "hq", "superb"};
    std::string core;
    for (const std::string& w : Words(name)) {
        const bool number = std::any_of(w.begin(), w.end(), [](char c) { return c >= '0' && c <= '9'; });
        const bool hands = w == "1h" || w == "2h"; // (one-handed, two-handed: not a grade)
        if (w != "-" && (!number || hands) && !grades.count(w))
            core += (core.empty() ? "" : " ") + w;
    }
    return core;
}

// What a name has in brackets or quotes: which one of several it is ("Unmake (MatMet)", "Abhan Pattern 'Quondam'").
std::string Which(const std::string& name)
{
    std::string which;
    const auto letter = [&name](size_t i) { return i < name.size() && std::isalnum(static_cast<unsigned char>(name[i])); };
    for (size_t i = 0; i < name.size(); ++i) {
        size_t end = std::string::npos;
        if (name[i] == '(')
            end = std::min(name.find(')', i), name.size() - 1);
        else if (name[i] == '\'' && (i == 0 || !letter(i - 1)))
            for (size_t e = i + 2; e < name.size() && end == std::string::npos; ++e)
                if (name[e] == '\'' && !letter(e + 1))
                    end = e;
        if (end == std::string::npos)
            continue;
        which += name.substr(i, end - i + 1) + " ";
        i = end;
    }
    return which;
}

// Symbiants and spirits: next to each other by id and QL, but each its own.
bool OwnKind(const std::string& name)
{
    return name.find("symbiant") != std::string::npos || name.find("spirit") != std::string::npos;
}

struct Span {
    int lo = INT_MAX, hi = INT_MIN;     // QL
    uint32_t first = UINT_MAX, last = 0; // id
    const Record* bottom = nullptr;      // its record of the lowest QL, the highest
    const Record* top = nullptr;
};

Span SpanOf(const Family& f)
{
    Span s;
    for (const Record* r : f) {
        if (r->ql < s.lo)
            s.lo = r->ql, s.bottom = r;
        if (r->ql > s.hi)
            s.hi = r->ql, s.top = r;
        s.first = std::min(s.first, r->id);
        s.last = std::max(s.last, r->id);
    }
    return s;
}

// b goes on where a ends: the next id, the next QL.
bool GoesOn(const Family& a, const Family& b)
{
    const Span l = SpanOf(a), h = SpanOf(b);
    if (h.lo <= l.hi || h.first <= l.last || h.first - l.last > 2)
        return false;
    const Record &top = *l.top, &bottom = *h.bottom;
    if (top.icon != bottom.icon || Which(top.name) != Which(bottom.name) || OwnKind(top.name) || OwnKind(bottom.name))
        return false;
    static const std::set<std::string> little = {"of", "the", "a", "an", "and", "with", "for", "in", "to"};
    std::set<std::string> words, shared;
    for (const std::string& w : Words(top.name))
        if (!little.count(w))
            words.insert(w);
    for (const std::string& w : Words(bottom.name))
        if (words.count(w))
            shared.insert(w);
    const bool next = h.first - l.last == 1;
    if (h.lo == l.hi + 1) {
        const bool chain = top.kind[3] != kNone; // (stat 436)
        return !shared.empty() || chain || (next && top.description && top.description == bottom.description);
    }
    return h.lo - l.hi <= 10 && next && shared.size() >= 2;
}

void Join(Family& to, const Family& from)
{
    to.insert(to.end(), from.begin(), from.end());
}

bool Apart(std::vector<std::pair<int, int>> ranges)
{
    std::sort(ranges.begin(), ranges.end());
    for (size_t i = 1; i < ranges.size(); ++i)
        if (ranges[i - 1].second >= ranges[i].first)
            return false;
    return true;
}

// Families of one name but for the grade: one item while their QLs don't overlap, else those next to each other by id.
void JoinGrades(std::vector<Family>& fs, std::vector<Family>& out)
{
    std::vector<std::pair<int, int>> ranges;
    for (const Family& f : fs) {
        const Span s = SpanOf(f);
        ranges.emplace_back(s.lo, s.hi);
    }
    const bool all = Apart(ranges);
    const size_t from = out.size();
    for (Family& f : fs) {
        if (out.size() > from) {
            const Span a = SpanOf(out.back()), b = SpanOf(f);
            const bool beside = b.first <= a.last + 3 && Apart({{a.lo, a.hi}, {b.lo, b.hi}});
            if (all || beside) {
                Join(out.back(), f);
                continue;
            }
        }
        out.push_back(std::move(f));
    }
}

std::vector<Family> Families(const std::vector<Record>& records)
{
    // Records of one kind and one name, split where a QL comes again (`records` are by id).
    std::map<std::array<int, 1 + kSame.size()>, std::map<std::string, std::vector<Family>>> kinds;
    for (const Record& r : records) {
        std::vector<Family>& fs = kinds[r.kind][r.name];
        fs.resize(std::max<size_t>(fs.size(), 1));
        fs[0].push_back(&r);
    }
    std::vector<Family> all;
    for (auto& [kind, names] : kinds) {
        std::vector<Family> fs;
        for (auto& [name, one] : names) {
            std::set<int> seen;
            Family f;
            for (const Record* r : one[0]) {
                if (!seen.insert(r->ql).second) {
                    fs.push_back(std::exchange(f, {}));
                    seen = {r->ql};
                }
                f.push_back(r);
            }
            fs.push_back(std::move(f));
        }
        const auto byId = [](const Family& a, const Family& b) { return a[0]->id < b[0]->id; }; // (each is by id so far)
        std::sort(fs.begin(), fs.end(), byId);
        std::vector<Family> chains;
        for (Family& f : fs) {
            if (!chains.empty() && GoesOn(chains.back(), f))
                Join(chains.back(), f);
            else
                chains.push_back(std::move(f));
        }
        std::map<std::string, std::vector<Family>> grades;
        for (Family& f : chains) {
            const std::string core = Core(f[0]->name), which = Which(f[0]->name);
            const bool one = std::all_of(f.begin(), f.end(), [&](const Record* r) { return Core(r->name) == core && Which(r->name) == which; });
            if (one && !core.empty() && !OwnKind(f[0]->name))
                grades[core + "\n" + which].push_back(std::move(f));
            else
                all.push_back(std::move(f));
        }
        for (auto& [core, same] : grades)
            JoinGrades(same, all);
    }
    return all;
}

bool Digits(const std::string& s)
{
    return !s.empty() && s.size() < 10 && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
}

} // namespace

std::string Lower(std::string s)
{
    if (!s.empty()) {
        // (1252's capitals: A-Z, À-Þ but ×; the few outside those ranges aren't in any item's name)
        for (char& c : s) {
            const unsigned char u = static_cast<unsigned char>(c);
            if ((u >= 'A' && u <= 'Z') || (u >= 0xC0 && u <= 0xDE && u != 0xD7))
                c = static_cast<char>(u + 32);
        }
    }
    return s;
}

std::string Index::Load(const std::wstring& rdb)
{
    items.clear();
    families.clear();
    Sqlite sql;
    if (!sql.Load())
        return "Windows' winsqlite3.dll is missing";
    char path[MAX_PATH * 3] = {};
    if (!WideCharToMultiByte(CP_UTF8, 0, rdb.c_str(), -1, path, sizeof path, nullptr, nullptr))
        return "the path is too long";
    // "immutable": read without a lock, so it neither waits for the game, which has the file open, nor keeps it waiting
    // (nothing writes in it while the game runs).
    std::string uri = "file:///";
    for (const char* c = path; *c; ++c) {
        char hex[4];
        if (std::isalnum(static_cast<unsigned char>(*c)) || std::strchr("/:.-_", *c))
            uri += *c;
        else if (*c == '\\')
            uri += '/';
        else if (sprintf_s(hex, "%%%02X", static_cast<unsigned char>(*c)) > 0)
            uri += hex;
    }
    void* db = nullptr;
    void* statement = nullptr;
    int status = sql.open((uri + "?immutable=1").c_str(), &db, kReadOnly | kUri | kNoMutex, nullptr);
    if (status == 0)
        status = sql.prepare(db, "SELECT id, data FROM rdb_1000020 ORDER BY id", -1, &statement, nullptr);
    std::vector<Record> records;
    while (status == 0 || status == kRow) {
        status = sql.step(statement);
        if (status != kRow)
            break;
        Item item;
        Record r;
        item.id = r.id = static_cast<uint32_t>(sql.columnInt(statement, 0));
        const auto* data = static_cast<const uint8_t*>(sql.columnBlob(statement, 1));
        if (!Parse(data, sql.columnBytes(statement, 1), &item, &r) || item.name.empty() || item.ql <= 0)
            continue;
        if (item.name.find('_') != std::string::npos) // (the game's own: what monsters fight with, "corporate_2_001")
            continue;
        item.lower = r.name = Lower(item.name);
        r.ql = item.ql;
        r.icon = item.icon;
        r.item = static_cast<int>(items.size());
        items.push_back(std::move(item));
        records.push_back(std::move(r));
    }
    if (statement)
        sql.finalize(statement);
    if (db)
        sql.close(db);
    if (status != kDone || items.empty()) {
        items.clear();
        return "rdb.db couldn't be read (SQLite error " + std::to_string(status) + ")";
    }

    for (Family& f : Families(records)) {
        std::sort(f.begin(), f.end(), [](const Record* a, const Record* b) { return a->ql < b->ql; });
        std::vector<int> family;
        for (const Record* r : f)
            family.push_back(r->item);
        families.push_back(std::move(family));
    }
    // By name (its highest QL's), so what's found is in that order without sorting.
    std::sort(families.begin(), families.end(), [this](const std::vector<int>& a, const std::vector<int>& b) {
        const Item &x = items[static_cast<size_t>(a.back())], &y = items[static_cast<size_t>(b.back())];
        const int c = x.lower.compare(y.lower);
        return c ? c < 0 : x.ql != y.ql ? x.ql < y.ql : x.id < y.id;
    });
    for (size_t f = 0; f < families.size(); ++f)
        for (const int i : families[f])
            items[static_cast<size_t>(i)].family = static_cast<int>(f);
    return {};
}

int Index::Find(uint32_t id) const
{
    const auto it = std::lower_bound(items.begin(), items.end(), id, [](const Item& i, uint32_t v) { return i.id < v; });
    return it != items.end() && it->id == id ? static_cast<int>(it - items.begin()) : -1;
}

std::vector<Hit> Index::Search(const std::string& text) const
{
    // The words, split at hyphens too ("32-63" finds "32 - 63 NCU Memory").
    std::vector<std::string> words;
    std::string whole, word;
    for (const char c : Lower(text) + " ") {
        if (c != ' ' && c != '-') {
            word += c;
        } else if (!word.empty()) {
            words.push_back(std::exchange(word, {}));
        }
        if (c != ' ' || (!whole.empty() && whole.back() != ' '))
            whole += c;
    }
    if (!whole.empty() && whole.back() == ' ')
        whole.pop_back();
    std::vector<Hit> found[5];
    int byId = -1;
    if (words.size() == 1 && Digits(words[0]) && (byId = Find(static_cast<uint32_t>(std::stoul(words[0])))) >= 0)
        found[0].push_back({byId});
    size_t letters = 0;
    for (const std::string& w : words)
        letters += w.size();
    if (letters >= static_cast<size_t>(kMinQuery)) {
        // How well a name fits: 1 it is the text, 2 it starts with it, 3 every word starts one of its, 4 it holds them.
        const auto rank = [&](const std::string& name) {
            bool starts = true;
            for (const std::string& w : words) {
                size_t at = name.find(w);
                if (at == std::string::npos)
                    return 5;
                bool start = false;
                for (; at != std::string::npos && !start; at = name.find(w, at + 1))
                    start = at == 0 || !std::isalnum(static_cast<unsigned char>(name[at - 1]));
                starts &= start;
            }
            return name == whole ? 1 : name.compare(0, whole.size(), whole) == 0 ? 2 : starts ? 3 : 4;
        };
        for (const std::vector<int>& f : families) {
            int best = 5, item = -1;
            for (const int i : f) { // (the highest QL of those that fit as well)
                const int r = rank(items[static_cast<size_t>(i)].lower);
                if (r < 5 && r <= best)
                    best = r, item = i;
            }
            if (item >= 0 && !(byId >= 0 && items[static_cast<size_t>(byId)].family == items[static_cast<size_t>(item)].family))
                found[best].push_back({item});
        }
    }
    std::vector<Hit> all;
    for (const std::vector<Hit>& f : found)
        all.insert(all.end(), f.begin(), f.end());
    return all;
}

int Index::Lowest(int family) const
{
    return items[static_cast<size_t>(families[static_cast<size_t>(family)].front())].ql;
}

int Index::Highest(int family) const
{
    return items[static_cast<size_t>(families[static_cast<size_t>(family)].back())].ql;
}

namespace {

// Different names five QLs apart or less are items of their own, with nothing between (armour that gets a new name every
// 5 QLs); further apart ("32 - 63 NCU Memory" at 120, "64 NCU Memory" at 200), or with one name, every QL between is made.
bool Stepped(const Item& a, const Item& b)
{
    return a.lower != b.lower && b.ql - a.ql <= 5;
}

} // namespace

int Index::Snap(int family, int ql, int towards) const
{
    const std::vector<int>& f = families[static_cast<size_t>(family)];
    ql = std::clamp(ql, Lowest(family), Highest(family));
    for (size_t i = 0; i + 1 < f.size(); ++i) {
        const Item &a = items[static_cast<size_t>(f[i])], &b = items[static_cast<size_t>(f[i + 1])];
        if (ql <= a.ql || ql >= b.ql)
            continue;
        if (!Stepped(a, b))
            return ql;
        return towards > 0 ? b.ql : towards < 0 ? a.ql : ql - a.ql < b.ql - ql ? a.ql : b.ql;
    }
    return ql;
}

Step Index::At(int family, int ql) const
{
    const std::vector<int>& f = families[static_cast<size_t>(family)];
    ql = Snap(family, ql);
    for (size_t i = 0; i < f.size(); ++i) {
        const Item& a = items[static_cast<size_t>(f[i])];
        if (ql == a.ql)
            return {a.id, a.id, ql};
        if (i + 1 < f.size() && ql > a.ql && ql < items[static_cast<size_t>(f[i + 1])].ql)
            return {a.id, items[static_cast<size_t>(f[i + 1])].id, ql};
    }
    return {};
}

} // namespace prk::itemsearch
