#include "tl_parse.h"

#include "tl_paint.h"

#include <cctype>

namespace prk::teamloot {

bool ParseRule(const std::string& line, int* rule, int* level)
{
    std::string s = line;
    for (char& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    static const std::string kSet = " set team loot to ";
    const size_t at = s.find(kSet);
    if (at == std::string::npos)
        return false;
    s = s.substr(at + kSet.size()); // (what's before is a player's name)
    auto has = [&](const char* what) { return s.find(what) != std::string::npos; };
    *rule = paint::kRuleUnknown;
    *level = -1;
    if (has("need") || has("greed") || has("roll")) {
        *rule = paint::kRuleRoll;
        *level = has("purple") ? 4 : has("blue") ? 3 : has("green") ? 2 : has("white") ? 1 : 0;
    } else if (has("alpha")) {
        *rule = paint::kRuleAlpha;
    } else if (has("leader")) {
        *rule = paint::kRuleLeader;
    } else if (has("all") || has("every") || has("any") || has("free")) {
        *rule = paint::kRuleFfa;
    }
    return true;
}

} // namespace prk::teamloot
