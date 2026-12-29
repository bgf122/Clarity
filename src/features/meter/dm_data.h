#pragma once

// The damage meter's numbers (no game calls, so they can be tested on their own): who dealt how much, with what, in
// the fight and in the whole session.
//
// A fight goes on until nobody has dealt any damage for kIdleMs; the next hit starts a new one. The session is every
// fight since the game started (or the last reset); its time is the fights' time, not the time between them, so its
// DPM compares with a fight's. The fights before the last one are kept too (kPastMax of them), until a reset.
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace prk::meter {

constexpr uint32_t kIdleMs = 8000;
constexpr size_t kPastMax = 100;

enum class Who { You, Player };

struct Hit {
    uint64_t key = 0; // the dealer (its Identity)
    Who who = Who::Player;
    std::wstring source; // what it was done with
    int amount = 0;
    bool critical = false;
    int profession = 0; // the dealer's (for its icon); 0 not known
    uint64_t target = 0; // whom it hit (its Identity)
    int clock = 0;       // the time of day, in minutes
};

struct Source {
    long long total = 0;
    int hits = 0, crits = 0;
};

struct Dealer {
    uint64_t key = 0;
    Who who = Who::Player;
    std::wstring name;
    int profession = 0;
    long long total = 0;
    std::map<std::wstring, Source> sources;
};

struct Target {
    std::wstring name;
    long long total = 0;
};

struct Segment {
    std::map<uint64_t, Dealer> dealers;
    long long total = 0;
    uint32_t ms = 0;      // in combat: from each fight's first hit to its last (what the DPM is over)
    uint32_t elapsed = 0; // the session's only: all the time since its first hit (Data::Tick)
    // A fight's only:
    unsigned id = 0; // 1, 2, ... in the order they were fought
    int clock = 0;   // when it began, in minutes of the day
    std::map<uint64_t, Target> targets;

    uint32_t Time() const { return elapsed > ms ? elapsed : ms; } // the time shown
    double Dpm(long long damage) const; // damage a minute (the user's choice, not a second), over at least a second
    std::vector<const Dealer*> Ranked() const; // most damage first
    std::wstring Against() const; // the one that took the most damage
};

struct Data {
    Segment fight, session;
    std::deque<Segment> past; // the fights before `fight`, newest first
    unsigned version = 0; // counts up with every change

    std::vector<const Segment*> Fights() const; // every fight, the last (or going on) one first
    const Segment* Fight(unsigned id) const;    // null: not kept any more

    // `name` is asked only for a dealer the session doesn't have yet (or has without a name), `targetName` for a target the
    // fight doesn't.
    template <typename Name, typename TargetName>
    void Add(const Hit& hit, uint32_t now, Name&& name, TargetName&& targetName)
    {
        Dealer& s = session.dealers[hit.key];
        if (s.name.empty())
            s.name = name();
        Count(hit, now);
        const auto [t, fresh] = fight.targets.try_emplace(hit.target);
        if (fresh)
            t->second.name = targetName();
        t->second.total += hit.amount;
    }
    // The session's time shown goes on, in a fight or not, but its DPM doesn't fall between fights (the user's choices);
    // not while logged out (`playing` false).
    void Tick(uint32_t now, bool playing);
    void Reset();

private:
    void Count(const Hit& hit, uint32_t now);
    uint32_t last_ = 0, tickedAt_ = 0;
    unsigned lastId_ = 0;
    bool any_ = false;
};

// What a combat event (the combat-message function's) did its damage with; empty: not damage on somebody else.
// `special`: the special attack's name, for those events.
std::wstring SourceOf(int event, const wchar_t* special);
bool IsRegularHit(int event); // (only these say whether they were critical)

// The numbers for the chat: a short line with the DPM, the damage and the time (DPM first everywhere, then amount, then
// share: the user's order), no names in it but `who`'s ("Doc's session damage"), its start a text:// link to the
// whole table - everyone, or with `who` what that one did it with -, which the game opens in its info window: a
// title, the totals and a row each in columns: the profession's icon, the name, DPM, damage, share (and hits, crits), the
// first row gold. What doesn't fit in kPostMax goes on in further lines ("Session damage 2/3"), a page of the table each.
// The table is centred, its columns as far apart as they can be without another page. Empty if there's nothing to say.
constexpr size_t kPostMax = 1020; // characters, markup too (the game drops a line over 1,024 in any channel, GUI 0x10089494)
std::vector<std::wstring> PostLines(const Segment& seg, bool session, const Dealer* who);

std::wstring Short(double n);          // 9,350 / 12.3k / 1.24M
std::wstring Duration(uint32_t ms);    // 1:23 / 1:02:03

} // namespace prk::meter
