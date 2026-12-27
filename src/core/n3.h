#pragma once

#include "game.h"

#include <cstdint>
#include <string>
#include <vector>

// Queries through Interfaces.dll's N3InterfaceModule_t (the GUI's own route to game data).
namespace prk::n3 {

constexpr int kNoValue = 1234567890; // N3Msg_GetSkill's "no such stat" sentinel

// Stat ids (GameData::Stat_e) used by the GUI's nametag builder.
constexpr int kStatLife = 1;      // max health
constexpr int kStatHealth = 27;
constexpr int kStatNano = 214;      // current nano
constexpr int kStatMaxNano = 221;
constexpr int kStatSide = 33;
constexpr int kStatLevel = 54;
constexpr int kStatProfession = 60; // 1 soldier .. 12 meta-physicist, 14 keeper, 15 shade
constexpr int kStatPetMaster = 196;
constexpr int kStatOwnerInstance = 433;
constexpr int kStatNpcFamily = 455;
constexpr int kStatPetType = 512;
constexpr int kStatPetState = 671;
// What the game's Stats window (StatView_c, Ctrl+9) shows: the attack rating (GUI 0x1007FA7A) and the
// armour classes (0x1007FAD8, in the window's order).
constexpr int kStatAttackRating = 22;
constexpr int kStatMeleeAC = 91;      // "Melee/ma AC"
constexpr int kStatProjectileAC = 90; // "Imp/Proj AC"
constexpr int kStatEnergyAC = 92;
constexpr int kStatPoisonAC = 96;     // "Disease AC"
constexpr int kStatChemicalAC = 93;
constexpr int kStatRadiationAC = 94;
constexpr int kStatColdAC = 95;
constexpr int kStatFireAC = 97;

bool Init();

int GetSkill(const game::Identity& id, int stat);
std::string Name(const game::Identity& id);
std::string PlayfieldName(uint32_t playfield); // the game's name of a zone (N3Msg_GetPFName), empty if it has none
// An item's name colour (0xRRGGBB) by its rarity, as the game's windows show it: N3Msg_GetRarityColor's name ("CCItemNormal")
// looked up in the active GUI's TextColors.xml. An item without a rarity has a colour too (CCItemUnknown). 0 if it can't be read.
uint32_t RarityRgb(const game::Identity& item);
std::string Title(const game::Identity& id); // e.g. "Supreme Commander", may be empty
std::string Org(const game::Identity& id);   // N3Msg_GetClanString, may be empty
bool IsNpc(const game::Identity& id);

// N3Msg_GetPos: world position of a dynel.
bool Position(const game::Identity& id, game::Vec3* out);

// N3Msg_Consider: level comparison with the player. Returns the Consider_e value (0 = can't
// consider) and the 0..1 fraction the GUI turns into the health-bar colour.
int Consider(const game::Identity& id, float* fraction);

// The fight target: N3Msg_GetAttackingID, whoever the client character is attacking. False if none.
bool FightTarget(game::Identity* out);

// In combat, as the game decides it for the combat music (Gamecode 0x10059736, each character's Run): `who` (a
// character) is fighting, or a character within `range` metres of it is fighting it. Read from each character's fight block
// (SimpleChar_t +0x1D4: +0x44 the fight state, 1 = not fighting; +0x4C the Identity it fights - what
// N3Msg_IsAttacking / N3Msg_GetTargetTarget read); the characters by n3Playfield_t::GetVicinityDynelList.
bool InCombat(const game::Identity& who, float range);

// The selected (nano) target: GUI InputConfig_t::GetCurrentTarget, where TargetingModule_t::SetTarget
// puts every selection. False if none.
bool SelectedTarget(game::Identity* out);

// Whom `target` is targeting: N3Msg_GetTargetTarget, as the game's target control shows it
// (CCTargetControl_c, GUI 0x10073B9E). False if none.
bool TargetOf(const game::Identity& target, game::Identity* out);

// Your pets, one at a time (N3Msg_GetClientPetID: the client character's own pet list): false past the last.
bool ClientPet(int index, game::Identity* out);

// Whose pet a character is: stat PetMaster, the owner's instance (its type is always a character's), as the game reads it
// for its nearest-target key (N3Msg_GetCloseTarget, Gamecode 0x1001C5D8). It can come with the character (its full
// update), for anyone's pets; the server may leave it out (nameplates' Classify). 0: nobody's, or not given.
uint32_t PetOwner(const game::Identity& id);

// Whether a character (its instance) is in your team, or anywhere in your raid (N3Msg_GetTeamMemberList); its name and its
// profession, too.
bool InMyTeam(uint32_t instance, std::string* name, int* profession);

// Everyone in your raid, you too, team by team (0-5), as the game's raid window has them; empty when you aren't in one.
struct RaidMember {
    game::Identity id{};
    std::string name;
    int team = 0, level = 0, profession = 0;
    bool leader = false; // the leader, as the client knows it (one)
    bool inRange = false;   // the client has the character: its stats can be read (N3Msg_isDynelInTree)
};
std::vector<RaidMember> Raid();
// What the leader does in the game's raid window (GUI 0x10102192, 0x101028C9): you're the leader; someone to another team
// (0-5; the server decides); its menu's "Make X leader" and "Kick X".
bool LeadsRaid();
void MoveRaidMember(const game::Identity& id, int team);
void MakeLeader(const game::Identity& id);
void KickMember(const game::Identity& id);

// GUI FontSystem_t::GetColor(ColorCode_e): the RGB the text renderer uses for a colour code.
uint32_t ColorOf(int colorCode);

constexpr int kStatFlags = 0;            // bits 22/23: name colour index
constexpr int kStatHasAlwaysLootable = 345;

} // namespace prk::n3
