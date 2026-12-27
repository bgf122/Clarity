#include "n3.h"

#include "log.h"

#include <windows.h>

#include <cstring>

namespace prk::n3 {

namespace {

// std::string as laid out by the game's MSVC 2010 runtime (release): 16-byte small buffer or
// heap pointer, then size and capacity. Heap memory belongs to msvcr100.
struct GameString {
    union {
        char buf[16];
        char* ptr;
    } bx;
    uint32_t size;
    uint32_t res;

    const char* c_str() const { return res >= 16 ? bx.ptr : bx.buf; }
};
static_assert(sizeof(GameString) == 24, "VS2010 std::string layout");

using InstanceFn = void*(__cdecl*)();
using GetSkillFn = int(__thiscall*)(void* self, const game::Identity& id, int stat, int mode, const game::Identity& other);
using GetNameFn = const char*(__thiscall*)(void* self, const game::Identity& id, const game::Identity& other);
using GetTitleFn = GameString*(__thiscall*)(void* self, GameString* ret, const game::Identity& id);
using GetClanFn = const GameString*(__thiscall*)(void* self, const game::Identity& id);
using IsNpcFn = bool(__thiscall*)(void* self, const game::Identity& id);
using CrtDeleteFn = void(__cdecl*)(void*);
using ConsiderFn = int(__thiscall*)(void* self, const game::Identity& id, float& fraction);
using FontSystemFn = void*(__cdecl*)();
using GetColorFn = int(__thiscall*)(void* self, int code);
using GetPosFn = bool(__thiscall*)(void* self, const game::Identity& id, game::Vec3& out);
using GetAttackingFn = bool(__thiscall*)(void* self, game::Identity& out);
using CurrentTargetFn = game::Identity*(__thiscall*)(void* self, game::Identity* ret);
using TargetTargetFn = game::Identity*(__thiscall*)(void* self, game::Identity* ret, game::Identity& target);
TargetTargetFn g_targetTarget;
void(__thiscall* g_clientPet)(const void* self, game::Identity* ret, int index);
struct TeamList { // std::vector<TeamEntry_t*>
    uint8_t** first;
    uint8_t** last;
};
constexpr int kEntryName = 0x00, kEntryId = 0x1C, kEntryLevel = 0x2A, kEntryProfession = 0x2C; // TeamEntry_t: a std::string, an Identity, a uint16, an int (GUI 0x10102610)
constexpr int kRaidTeams = 6;
const TeamList*(__thiscall* g_teamList)(void* self, int team); // one of the raid's teams; without a raid, yours; null: no team
bool(__thiscall* g_inRaid)(void* self);
bool(__thiscall* g_isLeader)(void* self, const game::Identity& id);
bool(__thiscall* g_inTree)(const void* self, const game::Identity& id);
void(__thiscall* g_moveMember)(void* self, const game::Identity& id, int team);
void(__thiscall* g_makeLeader)(void* self, const game::Identity& id);
void(__thiscall* g_kick)(void* self, const game::Identity& id);
constexpr int kInputConfigSelf = 0xD8; // InputConfig_t: your character's Identity
using VicinityListFn = void(__thiscall*)(const void* playfield, void* vector, const game::Vec3& pos, float radius, uint32_t type);
VicinityListFn g_vicinityList;
GetPosFn g_getPos;
GetAttackingFn g_getAttacking;
InstanceFn g_inputConfig;
CurrentTargetFn g_currentTarget;
ConsiderFn g_consider;
FontSystemFn g_fontSystem;
GetColorFn g_getColor;

InstanceFn g_instance;
using GetPfNameFn = const char*(__thiscall*)(const void* self, uint32_t playfield);
GetPfNameFn g_getPfName;
GetSkillFn g_getSkill;
GetNameFn g_getName;
GetNameFn g_getRarityColor; // (the same signature)
using ParseHtmlColorFn = uint32_t(__cdecl*)(const GameString& name);
ParseHtmlColorFn g_parseHtmlColor;
GetTitleFn g_getTitle;
GetClanFn g_getClan;
IsNpcFn g_isNpc;
CrtDeleteFn g_crtDelete;

template <typename T>
bool Resolve(T& fn, const char* module, const char* name)
{
    HMODULE m = GetModuleHandleA(module);
    fn = m ? reinterpret_cast<T>(GetProcAddress(m, name)) : nullptr;
    if (!fn)
        Log("[n3] missing export %s!%s", module, name);
    return fn != nullptr;
}

void* Module()
{
    return g_instance ? g_instance() : nullptr;
}

} // namespace

bool Init()
{
    bool ok = true;
    ok &= Resolve(g_instance, "Interfaces.dll", "?GetInstance@N3InterfaceModule_t@@SAPAV1@XZ");
    ok &= Resolve(g_getSkill, "Interfaces.dll", "?N3Msg_GetSkill@N3InterfaceModule_t@@QBEHABVIdentity_t@@W4Stat_e@GameData@@H0@Z");
    ok &= Resolve(g_getName, "Interfaces.dll", "?N3Msg_GetName@N3InterfaceModule_t@@QBEPBDABVIdentity_t@@0@Z");
    ok &= Resolve(g_getTitle, "Interfaces.dll",
                  "?N3Msg_GetTitleName@N3InterfaceModule_t@@QBE?AV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@ABVIdentity_t@@@Z");
    ok &= Resolve(g_getClan, "Interfaces.dll",
                  "?N3Msg_GetClanString@N3InterfaceModule_t@@QBEPBV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@ABVIdentity_t@@@Z");
    ok &= Resolve(g_isNpc, "Interfaces.dll", "?N3Msg_IsNpc@N3InterfaceModule_t@@QBE_NABVIdentity_t@@@Z");
    ok &= Resolve(g_crtDelete, "msvcr100.dll", "??3@YAXPAX@Z");
    ok &= Resolve(g_getPos, "Interfaces.dll", "?N3Msg_GetPos@N3InterfaceModule_t@@QBE_NABVIdentity_t@@AAVVector3_t@@@Z");
    ok &= Resolve(g_consider,"Interfaces.dll", "?N3Msg_Consider@N3InterfaceModule_t@@QBE?AW4Consider_e@@ABVIdentity_t@@AAM@Z");
    ok &= Resolve(g_fontSystem, "GUI.dll", "?GetInstance@FontSystem_t@@SAPAV1@XZ");
    ok &= Resolve(g_getColor, "GUI.dll", "?GetColor@FontSystem_t@@QBEHW4ColorCode_e@@@Z");
    // Rarity colours: optional, RarityRgb says 0 without them.
    Resolve(g_getRarityColor, "Interfaces.dll", "?N3Msg_GetRarityColor@N3InterfaceModule_t@@QBEPBDABVIdentity_t@@0@Z");
    Resolve(g_parseHtmlColor, "GUI.dll", "?ParseHTMLColor@HTMLParser_c@@SAIABV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@@Z");
    Resolve(g_getPfName, "Interfaces.dll", "?N3Msg_GetPFName@N3InterfaceModule_t@@QBEPBDI@Z"); // optional (friends)
    // Targets (the bars): optional, FightTarget / SelectedTarget report none without them.
    Resolve(g_getAttacking, "Interfaces.dll", "?N3Msg_GetAttackingID@N3InterfaceModule_t@@QBE_NAAVIdentity_t@@@Z");
    Resolve(g_inputConfig, "GUI.dll", "?GetInstance@InputConfig_t@@SAPAV1@XZ");
    Resolve(g_currentTarget, "GUI.dll", "?GetCurrentTarget@InputConfig_t@@QBE?AVIdentity_t@@XZ");
    Resolve(g_clientPet, "Interfaces.dll", "?N3Msg_GetClientPetID@N3InterfaceModule_t@@QBE?AVIdentity_t@@H@Z");
    Resolve(g_teamList, "Interfaces.dll",
            "?N3Msg_GetTeamMemberList@N3InterfaceModule_t@@QAEPAV?$vector@PAVTeamEntry_t@@V?$allocator@PAVTeamEntry_t@@@std@@@std@@H@Z");
    Resolve(g_inRaid, "Interfaces.dll", "?N3Msg_IsInRaidTeam@N3InterfaceModule_t@@QAE_NXZ");
    Resolve(g_isLeader, "Interfaces.dll", "?N3Msg_IsTeamLeader@N3InterfaceModule_t@@QAE_NABVIdentity_t@@@Z");
    Resolve(g_moveMember, "Interfaces.dll", "?N3Msg_MoveRaidMember@N3InterfaceModule_t@@QAEXABVIdentity_t@@H@Z");
    Resolve(g_makeLeader, "Interfaces.dll", "?N3Msg_TransferTeamLeadership@N3InterfaceModule_t@@QAEXABVIdentity_t@@@Z");
    Resolve(g_kick, "Interfaces.dll", "?N3Msg_KickTeamMember@N3InterfaceModule_t@@QAEXABVIdentity_t@@@Z");
    Resolve(g_inTree, "Interfaces.dll", "?N3Msg_isDynelInTree@N3InterfaceModule_t@@QBE_NABVIdentity_t@@@Z");
    Resolve(g_targetTarget, "Interfaces.dll", "?N3Msg_GetTargetTarget@N3InterfaceModule_t@@QAE?AVIdentity_t@@AAV2@@Z");
    Resolve(g_vicinityList, "N3.dll",
            "?GetVicinityDynelList@n3Playfield_t@@QBEXAAV?$vector@PAVn3Dynel_t@@V?$allocator@PAVn3Dynel_t@@@std@@@std@@ABVVector3_t@@MW4TypeID_e@@@Z");
    return ok;
}

int GetSkill(const game::Identity& id, int stat)
{
    void* m = Module();
    const game::Identity none{0, 0};
    return m ? g_getSkill(m, id, stat, 2, none) : kNoValue;
}

std::string Name(const game::Identity& id)
{
    void* m = Module();
    const game::Identity none{0, 0};
    const char* s = m ? g_getName(m, id, none) : nullptr;
    return s ? s : "";
}

std::string PlayfieldName(uint32_t playfield)
{
    void* m = Module();
    const char* s = m && g_getPfName ? g_getPfName(m, playfield) : nullptr;
    return s ? s : "";
}

uint32_t RarityRgb(const game::Identity& item)
{
    void* m = Module();
    if (!m || !g_getRarityColor || !g_parseHtmlColor)
        return 0;
    const game::Identity none{0, 0};
    const char* name = g_getRarityColor(m, item, none);
    const size_t len = name ? std::strlen(name) : 0;
    if (!len || len > 15)
        return 0;
    GameString s{}; // (short: kept in the string itself, nothing to free)
    std::memcpy(s.bx.buf, name, len + 1);
    s.size = static_cast<uint32_t>(len);
    s.res = 15;
    return g_parseHtmlColor(s) & 0xFFFFFF;
}

std::string Title(const game::Identity& id)
{
    void* m = Module();
    if (!m)
        return {};
    GameString ret{};
    g_getTitle(m, &ret, id);
    std::string out(ret.c_str(), ret.size);
    if (ret.res >= 16 && ret.bx.ptr)
        g_crtDelete(ret.bx.ptr); // allocated by the game's runtime
    return out;
}

std::string Org(const game::Identity& id)
{
    void* m = Module();
    const GameString* s = m ? g_getClan(m, id) : nullptr;
    return s ? std::string(s->c_str(), s->size) : std::string();
}

bool IsNpc(const game::Identity& id)
{
    void* m = Module();
    return m && g_isNpc(m, id);
}

bool Position(const game::Identity& id, game::Vec3* out)
{
    void* m = Module();
    return m && g_getPos(m, id, *out);
}

int Consider(const game::Identity& id, float* fraction)
{
    void* m = Module();
    float f = 0.0f;
    const int c = m ? g_consider(m, id, f) : 0;
    *fraction = f;
    return c;
}

bool FightTarget(game::Identity* out)
{
    void* m = Module();
    game::Identity id{0, 0};
    if (!m || !g_getAttacking || !g_getAttacking(m, id) || (id.type == 0 && id.instance == 0))
        return false;
    *out = id;
    return true;
}

namespace {

constexpr uint32_t kTypeCharacter = 50000;
constexpr uintptr_t kCharFight = 0x1D4, kFightState = 0x44, kFightTarget = 0x4C;
constexpr int kNotFighting = 1;

// A character's fight block, if it's fighting (else null).
const uint8_t* Fighting(const void* character)
{
    const uint8_t* fight = *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(character) + kCharFight);
    return fight && *reinterpret_cast<const int*>(fight + kFightState) != kNotFighting ? fight : nullptr;
}

} // namespace

bool InCombat(const game::Identity& who, float range)
{
    void* me = who.type == kTypeCharacter && who.instance ? game::DynelById(who) : nullptr;
    if (!me)
        return false;
    if (Fighting(me))
        return true;
    void* m = Module();
    const void* playfield = game::CurrentPlayfield();
    game::Vec3 pos{};
    if (!m || !playfield || !g_vicinityList || !g_getPos || !g_getPos(m, who, pos))
        return false;
    struct { void** first; void** last; void** end; } list{}; // VS2010 std::vector<n3Dynel_t*> (msvcr100's memory)
    g_vicinityList(playfield, &list, pos, range, kTypeCharacter);
    bool attacked = false;
    for (void** p = list.first; p && p != list.last && !attacked; ++p)
        if (*p && *p != me)
            if (const uint8_t* fight = Fighting(*p)) {
                const auto* target = reinterpret_cast<const game::Identity*>(fight + kFightTarget);
                attacked = target->type == who.type && target->instance == who.instance;
            }
    if (list.first && g_crtDelete)
        g_crtDelete(list.first);
    return attacked;
}

bool SelectedTarget(game::Identity* out)
{
    void* ic = g_inputConfig ? g_inputConfig() : nullptr;
    if (!ic || !g_currentTarget)
        return false;
    game::Identity id{0, 0};
    g_currentTarget(ic, &id);
    if (id.type == 0 && id.instance == 0)
        return false;
    *out = id;
    return true;
}

bool TargetOf(const game::Identity& target, game::Identity* out)
{
    void* m = Module();
    if (!m || !g_targetTarget)
        return false;
    game::Identity in = target, id{0, 0};
    g_targetTarget(m, &id, in);
    if (id.type == 0 && id.instance == 0)
        return false;
    *out = id;
    return true;
}

bool ClientPet(int index, game::Identity* out)
{
    void* m = Module();
    if (!m || !g_clientPet)
        return false;
    game::Identity id{0, 0};
    g_clientPet(m, &id, index);
    if (id.type == 0 || id.instance == 0)
        return false;
    *out = id;
    return true;
}

uint32_t PetOwner(const game::Identity& id)
{
    const int owner = GetSkill(id, kStatPetMaster);
    return owner == kNoValue ? 0 : static_cast<uint32_t>(owner);
}

bool InMyTeam(uint32_t instance, std::string* name, int* profession)
{
    void* m = Module();
    if (!m || !g_teamList || !instance)
        return false;
    const int teams = g_inRaid && g_inRaid(m) ? kRaidTeams : 1;
    for (int i = 0; i < teams; ++i) {
        const TeamList* list = g_teamList(m, i);
        for (uint8_t** p = list ? list->first : nullptr; p && p != list->last; ++p) {
            if (!*p || reinterpret_cast<const game::Identity*>(*p + kEntryId)->instance != instance)
                continue;
            const auto* s = reinterpret_cast<const GameString*>(*p + kEntryName);
            name->assign(s->c_str(), s->size);
            *profession = *reinterpret_cast<const int*>(*p + kEntryProfession);
            return true;
        }
    }
    return false;
}

std::vector<RaidMember> Raid()
{
    std::vector<RaidMember> out;
    void* m = Module();
    if (!m || !g_teamList || !g_inRaid || !g_inTree || !g_inRaid(m))
        return out;
    for (int i = 0; i < kRaidTeams; ++i) {
        const TeamList* list = g_teamList(m, i);
        for (uint8_t** p = list ? list->first : nullptr; p && p != list->last; ++p) {
            if (!*p)
                continue;
            RaidMember r;
            r.id = *reinterpret_cast<const game::Identity*>(*p + kEntryId);
            const auto* s = reinterpret_cast<const GameString*>(*p + kEntryName);
            r.name.assign(s->c_str(), s->size);
            r.team = i;
            r.level = *reinterpret_cast<const uint16_t*>(*p + kEntryLevel);
            r.profession = *reinterpret_cast<const int*>(*p + kEntryProfession);
            r.leader = g_isLeader && g_isLeader(m, r.id);
            r.inRange = g_inTree(m, r.id);
            out.push_back(std::move(r));
        }
    }
    return out;
}

bool LeadsRaid()
{
    void* m = Module();
    const auto* ic = g_inputConfig ? static_cast<const uint8_t*>(g_inputConfig()) : nullptr;
    return m && ic && g_inRaid && g_isLeader && g_inRaid(m) && g_isLeader(m, *reinterpret_cast<const game::Identity*>(ic + kInputConfigSelf));
}

void MoveRaidMember(const game::Identity& id, int team)
{
    if (void* m = Module(); m && g_moveMember && team >= 0 && team < kRaidTeams)
        g_moveMember(m, id, team);
}

void MakeLeader(const game::Identity& id)
{
    if (void* m = Module(); m && g_makeLeader)
        g_makeLeader(m, id);
}

void KickMember(const game::Identity& id)
{
    if (void* m = Module(); m && g_kick)
        g_kick(m, id);
}

uint32_t ColorOf(int colorCode)
{
    void* fs = g_fontSystem ? g_fontSystem() : nullptr;
    return fs ? static_cast<uint32_t>(g_getColor(fs, colorCode)) & 0xFFFFFF : 0xFFFFFF;
}

} // namespace prk::n3
