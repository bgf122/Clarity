#pragma once

// The damage meter's numbers (no game calls, so they can be tested on their own): who dealt how much, with what, in
// the fight and in the whole session.
//
// A fight goes on until nobody has dealt any damage for kIdleMs; the next hit starts a new one. The session is every
// fight since the game started (or the last reset); its time is the fights' time, not the time between them, so its
// DPM compares with a fight's.
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace prk::meter {

constexpr uint32_t kIdleMs = 8000;

enum class Who { You, Player };

struct Hit {
    uint64_t key = 0; // the dealer (its Identity)
    Who who = Who::Player;
    std::wstring source; // what it was done with
    int amount = 0;
    bool critical = false;
};

struct Source {
    long long total = 0;
    int hits = 0, crits = 0;
};

struct Dealer {
    uint64_t key = 0;
    Who who = Who::Player;
    std::wstring name;
    long long total = 0;
    std::map<std::wstring, Source> sources;
};

struct Segment {
    std::map<uint64_t, Dealer> dealers;
    long long total = 0;
    uint32_t ms = 0; // from each fight's first hit to its last

    double Dpm(long long damage) const; // damage a minute (the user's choice, not a second), over at least a second
    std::vector<const Dealer*> Ranked() const; // most damage first
};

struct Data {
    Segment fight, session;
    unsigned version = 0; // counts up with every change

    // `name` is asked only for a dealer the session doesn't have yet (or has without a name).
    template <typename Name>
    void Add(const Hit& hit, uint32_t now, Name&& name)
    {
        Dealer& s = session.dealers[hit.key];
        if (s.name.empty())
            s.name = name();
        Count(hit, now);
    }
    void Reset();

private:
    void Count(const Hit& hit, uint32_t now);
    uint32_t last_ = 0;
    bool any_ = false;
};

// What a combat event (the combat-message function's) did its damage with; empty: not damage on somebody else.
// `special`: the special attack's name, for those events.
std::wstring SourceOf(int event, const wchar_t* special);
bool IsRegularHit(int event); // (only these say whether they were critical)

// The numbers for the chat: a short line with the total, its DPM and the time, no names in it, its start a text:// link to the
// whole table - everyone, or with `who` what that one did it with -, a row each, which the game opens in its info
// window. As many rows as fit in kPostMax; the rest are counted ("+2 more"). Empty if there's nothing to say.
constexpr size_t kPostMax = 1000; // characters, markup too (the game sends no vicinity line over 1,024)
// It ends with a joke about a weapon maker ("Brought to you by MTI"): kLiners[liner] with kSponsors[sponsor] for its
// '@', the caller's picks.
constexpr int kLinerCount = 10;
extern const wchar_t* const kLiners[kLinerCount];
constexpr int kSponsorCount = 18;
extern const wchar_t* const kSponsors[kSponsorCount];
std::wstring PostLine(const Segment& seg, bool session, const Dealer* who, int liner, int sponsor);

std::wstring Short(double n);          // 9,350 / 12.3k / 1.24M
std::wstring Duration(uint32_t ms);    // 1:23 / 1:02:03

} // namespace prk::meter
