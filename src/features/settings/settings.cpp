#include "settings.h"

#include "../../core/config.h"
#include "../../core/hooks.h"
#include "../../core/log.h"
#include "../../core/wndproc.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace prk::settings {

namespace {

// --- the settings shown on the page -------------------------------------------------------

// The Clarity tab's pages.
constexpr int kPageFct = 0, kPageNameplates = 1, kPageBars = 2, kPageMisc = 3, kPageMinimap = 4, kPageActionBars = 5, kPageBuffs = 6, kPageRaid = 7, kPageCount = 8;

struct Item {
    const char* var;       // DValue name
    const wchar_t* key;    // key in Clarity.ini
    const char* label;
    bool isBool;
    bool FctConfig::*boolField;
    float FctConfig::*floatField;
    bool NameplateConfig::*npBool;
    float NameplateConfig::*npFloat;
    double min, max;
    const char* fmt;       // printf for the slider label (value * scale), XML-escaped
    double scale;
    const char* section;   // heading printed before this item, or nullptr
    int group = -1;        // combat-log category index (kCombatGroups), instead of a field
    const char* const* choices = nullptr; // radio buttons (values 0, 1, ...), null-terminated labels ...
    int NameplateConfig::*npInt = nullptr; // ... for this field
    bool BarsConfig::*brBool = nullptr;    // Frames page
    float BarsConfig::*brFloat = nullptr;
    bool modern = false;   // Nameplates: Modern style only (greyed out in Classic, and reset to its default)
    bool EffectsConfig::*efBool = nullptr; // Misc page
    bool MinimapConfig::*mmBool = nullptr; // Minimap page
    float MinimapConfig::*mmFloat = nullptr;
    bool ActionBarsConfig::*abBool = nullptr; // Action Bars page
    int ActionBarsConfig::*abInt = nullptr;   // (a slider, rounded)
    bool BuffsConfig::*bfBool = nullptr;      // Buffs page
    float BuffsConfig::*bfFloat = nullptr;
    bool RaidFramesConfig::*rfBool = nullptr; // Raid Frames page
    float RaidFramesConfig::*rfFloat = nullptr;

    const wchar_t* IniSection() const
    {
        if (group >= 0)
            return L"CombatLog";
        static const wchar_t* const kSections[kPageCount] = {L"FloatingText", L"Nameplates", L"Bars", L"Effects", L"Minimap", L"ActionBars", L"Buffs", L"RaidFrames"};
        return kSections[Page()];
    }
    int Page() const
    {
        return (rfBool || rfFloat) ? kPageRaid : (bfBool || bfFloat) ? kPageBuffs : (abBool || abInt) ? kPageActionBars : (mmBool || mmFloat) ? kPageMinimap : efBool ? kPageMisc : (brBool || brFloat) ? kPageBars : (npBool || npFloat || npInt) ? kPageNameplates : kPageFct;
    }
    double Current() const { return Value(Cfg()); }
    double Default() const
    {
        static const Config d{};
        if (group >= 0)
            return kCombatGroups[group].show ? 1.0 : 0.0;
        return Value(d);
    }
    double Value(const Config& c) const
    {
        if (group >= 0)
            return c.fct.showGroup[group] ? 1.0 : 0.0;
        if (boolField)
            return c.fct.*boolField ? 1.0 : 0.0;
        if (floatField)
            return c.fct.*floatField;
        if (npBool)
            return c.np.*npBool ? 1.0 : 0.0;
        if (npInt)
            return c.np.*npInt;
        if (npFloat)
            return c.np.*npFloat;
        if (brBool)
            return c.bars.*brBool ? 1.0 : 0.0;
        if (efBool)
            return c.effects.*efBool ? 1.0 : 0.0;
        if (mmBool)
            return c.minimap.*mmBool ? 1.0 : 0.0;
        if (mmFloat)
            return c.minimap.*mmFloat;
        if (abBool)
            return c.actionBars.*abBool ? 1.0 : 0.0;
        if (abInt)
            return c.actionBars.*abInt;
        if (bfBool)
            return c.buffs.*bfBool ? 1.0 : 0.0;
        if (bfFloat)
            return c.buffs.*bfFloat;
        if (rfBool)
            return c.raidFrames.*rfBool ? 1.0 : 0.0;
        if (rfFloat)
            return c.raidFrames.*rfFloat;
        return c.bars.*brFloat;
    }
};

#define B(field) true, &FctConfig::field, nullptr, nullptr, nullptr, 0, 1, nullptr, 1
#define F(field, lo, hi, fmt, scale) false, nullptr, &FctConfig::field, nullptr, nullptr, lo, hi, fmt, scale
#define NB(field) true, nullptr, nullptr, &NameplateConfig::field, nullptr, 0, 1, nullptr, 1
#define NF(field, lo, hi, fmt, scale) false, nullptr, nullptr, nullptr, &NameplateConfig::field, lo, hi, fmt, scale
#define G true, nullptr, nullptr, nullptr, nullptr, 0, 1, nullptr, 1
#define NR false, nullptr, nullptr, nullptr, nullptr, 0, 0, nullptr, 1 // radio buttons: section, group, choices, npInt follow
// Nameplates, Modern style only: after the field, its section.
#define MODERN(section) section, -1, nullptr, nullptr, nullptr, nullptr, true
// Frames page: the field goes last, after section, group, choices and npInt.
#define BB(field) true, nullptr, nullptr, nullptr, nullptr, 0, 1, nullptr, 1, nullptr, -1, nullptr, nullptr, &BarsConfig::field
#define BF(field, lo, hi, fmt, scale) false, nullptr, nullptr, nullptr, nullptr, lo, hi, fmt, scale, nullptr, -1, nullptr, nullptr, nullptr, &BarsConfig::field
// Misc page: the field goes last.
#define EB(field) true, nullptr, nullptr, nullptr, nullptr, 0, 1, nullptr, 1, nullptr, -1, nullptr, nullptr, nullptr, nullptr, false, &EffectsConfig::field
// Minimap page: the field goes last.
#define MB(field) true, nullptr, nullptr, nullptr, nullptr, 0, 1, nullptr, 1, nullptr, -1, nullptr, nullptr, nullptr, nullptr, false, nullptr, &MinimapConfig::field
#define MF(field, lo, hi, fmt, scale) false, nullptr, nullptr, nullptr, nullptr, lo, hi, fmt, scale, nullptr, -1, nullptr, nullptr, nullptr, nullptr, false, nullptr, nullptr, &MinimapConfig::field
// Action Bars page: the field goes last.
#define AB(field) true, nullptr, nullptr, nullptr, nullptr, 0, 1, nullptr, 1, nullptr, -1, nullptr, nullptr, nullptr, nullptr, false, nullptr, nullptr, nullptr, &ActionBarsConfig::field
#define AI(field, lo, hi, fmt) false, nullptr, nullptr, nullptr, nullptr, lo, hi, fmt, 1, nullptr, -1, nullptr, nullptr, nullptr, nullptr, false, nullptr, nullptr, nullptr, nullptr, &ActionBarsConfig::field
// Buffs page: the field goes last.
#define FB(field) true, nullptr, nullptr, nullptr, nullptr, 0, 1, nullptr, 1, nullptr, -1, nullptr, nullptr, nullptr, nullptr, false, nullptr, nullptr, nullptr, nullptr, nullptr, &BuffsConfig::field
// (a heading before it)
#define FBS(field, heading) true, nullptr, nullptr, nullptr, nullptr, 0, 1, nullptr, 1, heading, -1, nullptr, nullptr, nullptr, nullptr, false, nullptr, nullptr, nullptr, nullptr, nullptr, &BuffsConfig::field
#define FF(field, lo, hi, fmt, scale) false, nullptr, nullptr, nullptr, nullptr, lo, hi, fmt, scale, nullptr, -1, nullptr, nullptr, nullptr, nullptr, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &BuffsConfig::field
// Raid Frames page: the field goes last.
#define RB(field) true, nullptr, nullptr, nullptr, nullptr, 0, 1, nullptr, 1, nullptr, -1, nullptr, nullptr, nullptr, nullptr, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &RaidFramesConfig::field
#define RF(field, lo, hi, fmt, scale) false, nullptr, nullptr, nullptr, nullptr, lo, hi, fmt, scale, nullptr, -1, nullptr, nullptr, nullptr, nullptr, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &RaidFramesConfig::field

const char* const kNpStyles[] = {"Classic", "Modern", nullptr};
const char* const kBarStyles[] = {"Level", "Health", nullptr};

const Item kItems[] = {
    {"CLR_FctEnable", L"Enable", "Enabled", B(enable), "Floating combat text"},
    {"CLR_FctSizePx", L"SizePx", "Text size:", F(sizePx, 10, 60, "%.0f px", 1), nullptr},
    {"CLR_FctLifetime", L"LifetimeSec", "Time on screen:", F(lifetimeSec, 0.5, 4, "%.1f s", 1), nullptr},
    {"CLR_FctRisePx", L"RisePx", "Upward drift:", F(risePx, 0, 150, "%.0f px", 1), nullptr},
    {"CLR_FctFadeStart", L"FadeStart", "Start fading at:", F(fadeStart, 0.1, 0.95, "%.0f%% of the time", 100), nullptr},
    {"CLR_FctSpreadPx", L"SpreadPx", "Sideways spacing between hits on one target:", F(spreadPx, 0, 80, "%.0f px", 1), nullptr},
    {"CLR_FctDriftPx", L"DriftPx", "Sideways drift:", F(driftPx, 0, 60, "%.0f px", 1), nullptr},
    {"CLR_FctAnchorTop", L"AnchorTop", "Never start higher than (from the top of the screen):", F(anchorTop, 0.05, 0.9, "%.0f%%", 100), nullptr},
    {"CLR_FctOnTop", L"OnTop", "Draw numbers on top of everything", B(onTop), nullptr},

    {"CLR_FctCritScale", L"CritScale", "Critical hit size:", F(critScale, 1, 2.5, "%.2fx", 1), "Critical and glancing hits"},
    {"CLR_FctCritShake", L"CritShakePx", "Critical hit shake:", F(critShakePx, 0, 12, "%.0f px", 1), nullptr},
    {"CLR_FctGlanceScale", L"GlanceScale", "Glancing hit size:", F(glanceScale, 0.5, 1, "%.2fx", 1), nullptr},
    {"CLR_FctActionScale", L"ActionScale", "Special attack / perk name size:", F(actionScale, 0.4, 1, "%.2fx", 1), nullptr},

    {"CLR_LogYouHitOther", L"ShowYouHitOther", "You hit other", G, "Combat log categories", 0x07},
    {"CLR_LogYouHitOtherWithNano", L"ShowYouHitOtherWithNano", "You hit other with nano", G, nullptr, 0x04},
    {"CLR_LogMeHitByMonster", L"ShowMeHitByMonster", "Me hit by monster", G, nullptr, 0x05},
    {"CLR_LogMeHitByPlayer", L"ShowMeHitByPlayer", "Me hit by player", G, nullptr, 0x06},
    {"CLR_LogMeHitByNano", L"ShowMeHitByNano", "Me hit by nano", G, nullptr, 0x01},
    {"CLR_LogMeHitByEnvironment", L"ShowMeHitByEnvironment", "Me hit by environment", G, nullptr, 0x00},
    {"CLR_LogYourPetHitByOther", L"ShowYourPetHitByOther", "Your pet hit by other", G, nullptr, 0x08},
    {"CLR_LogYourPetHitByMonster", L"ShowYourPetHitByMonster", "Your pet hit by monster", G, nullptr, 0x10},
    {"CLR_LogYourPetHitByNano", L"ShowYourPetHitByNano", "Your pet hit by nano", G, nullptr, 0x02},
    {"CLR_LogOtherHitByOther", L"ShowOtherHitByOther", "Other hit by other", G, nullptr, 0x09},
    {"CLR_LogOtherHitByNano", L"ShowOtherHitByNano", "Other hit by nano (anyone's: the game doesn't say whose)", G, nullptr, 0x03},
    {"CLR_LogYourMisses", L"ShowYourMisses", "Your misses", G, nullptr, 0x11},
    {"CLR_LogOtherMisses", L"ShowOtherMisses", "Other misses", G, nullptr, 0x12},
    {"CLR_LogYouGaveHealth", L"ShowYouGaveHealth", "You gave health", G, nullptr, 0x13},
    {"CLR_LogMeGotHealth", L"ShowMeGotHealth", "Me got health", G, nullptr, 0x14},
    {"CLR_LogYouGaveNano", L"ShowYouGaveNano", "You gave nano", G, nullptr, 0x16},
    {"CLR_LogMeGotNano", L"ShowMeGotNano", "Me got nano", G, nullptr, 0x15},
    {"CLR_LogMeGotXP", L"ShowMeGotXP", "Me got XP", G, nullptr, 0x0A},
    {"CLR_LogMeGotSK", L"ShowMeGotSK", "Me got SK", G, nullptr, 0x0B},
    {"CLR_LogMeCastNano", L"ShowMeCastNano", "Me cast nano", G, nullptr, 0x17},
    {"CLR_FctOthersSpecials", L"OthersSpecials", "Show other players' special attacks and perks", B(othersSpecials), "Other"},
    {"CLR_FctSelfFirstPerson", L"SelfFirstPerson", "Show damage you take in first person", B(selfFirstPerson), nullptr},
    {"CLR_FctDrainHeals", L"DrainHeals", "Show health drains as heals on you", B(drainHeals), nullptr},
    {"CLR_FctSelfSigns", L"SelfSigns", "Show - before damage you take and + before gains", B(selfSigns), nullptr},
    {"CLR_FctFollowTarget", L"FollowTarget", "Numbers follow their target as it moves", B(followTarget), nullptr},

    {"CLR_NpEnable", L"Enable", "Enabled", NB(enable), nullptr},
    {"CLR_NpStyle", L"Style", "Style:", NR, nullptr, -1, kNpStyles, &NameplateConfig::style},
    {"CLR_NpNaturalSize", L"NaturalSize", "Size:", NF(naturalSize, 0.05, 0.4, "%.2f m", 1), nullptr},
    {"CLR_NpMinPx", L"MinPx", "Minimum Size:", NF(minPx, 6, 30, "%.0f px", 1), nullptr},
    {"CLR_NpMaxPx", L"MaxPx", "Maximum Size:", NF(maxPx, 8, 48, "%.0f px", 1), nullptr},
    {"CLR_NpOtherOpacity", L"OtherOpacity", "Opacity:", NF(otherOpacity, 0.1, 1, "%.0f%%", 100), nullptr},
    {"CLR_NpTargetScale", L"TargetScale", "Target Nameplate Size:", NF(targetScale, 1, 2, "%.0f%%", 100), nullptr},
    {"CLR_NpStack", L"Stack", "Overlapping nameplates", NB(stack), nullptr},
    {"CLR_NpBackgroundOpacity", L"BackgroundOpacity", "Background Opacity:", NF(backgroundOpacity, 0, 1, "%.0f%%", 100), MODERN(nullptr)},
    {"CLR_NpClickToTarget", L"ClickToTarget", "Enable Targeting", NB(clickToTarget), MODERN(nullptr)},
    {"CLR_NpShowLevel", L"ShowLevel", "Show Level", NB(showLevel), MODERN(nullptr)},
    {"CLR_NpShowOrg", L"ShowOrg", "Show Title and Organization", NB(showOrg), MODERN(nullptr)},
    {"CLR_NpShowHealth", L"ShowHealth", "Show Health Bar", NB(showHealth), MODERN(nullptr)},
    {"CLR_NpShowSelf", L"ShowSelf", "Show Own Nameplate", NB(showSelf), MODERN(nullptr)},
    {"CLR_NpBarColor", L"BarColor", "Healthbar Style:", NR, nullptr, -1, kBarStyles, &NameplateConfig::barColor, nullptr, nullptr, true},
    {"CLR_NpBarBrightness", L"BarBrightness", "Brightness:", NF(barBrightness, 0.3, 1, "%.0f%%", 100), MODERN(nullptr)},
    {"CLR_NpShowPlayers", L"ShowPlayers", "Players", NB(showPlayers), "Nameplates:"},
    {"CLR_NpShowNpcs", L"ShowNpcs", "NPCs and Monsters", NB(showNpcs), nullptr},
    {"CLR_NpShowPets", L"ShowPets", "Pets", NB(showPets), nullptr},

    {"CLR_BarsEnable", L"Enable", "Enabled", BB(enable)},
    {"CLR_BarsLocked", L"Locked", "Locked", BB(locked)},
    {"CLR_BarsScale", L"Scale", "Size:", BF(scale, 0.6, 2, "%.0f%%", 100)},
    {"CLR_TimersLocked", L"TimersLocked", "Timer Bars Locked", BB(timersLocked)},

    {"CLR_HideShipSmoke", L"HideShipSmoke", "Hide Alien Smoke Particles", EB(hideShipSmoke)},
    {"CLR_AlienMap", L"AlienMap", "Show Alien Mission Layout", EB(alienMap)},
    {"CLR_MissionMap", L"MissionMap", "Advanced Mission Terminal Layout", EB(missionMap)},
    {"CLR_LootPopup", L"LootPopup", "Team Loot Popup", EB(lootPopup)},
    {"CLR_TeamLoot", L"TeamLoot", "Loot Options in Team Window", EB(teamLoot)},

    {"CLR_MmEnable", L"Enable", "Enabled", MB(enable)},
    {"CLR_MmLocked", L"Locked", "Locked", MB(locked)},
    {"CLR_MmSize", L"Size", "Size:", MF(size, 120, 400, "%.0f px", 1)},
    {"CLR_MmOpacity", L"Opacity", "Opacity:", MF(opacity, 0.2, 1, "%.0f%%", 100)},

    {"CLR_RfEnable", L"Enable", "Enabled", RB(enable)},
    {"CLR_RfLocked", L"Locked", "Locked", RB(locked)},
    {"CLR_RfScale", L"Scale", "Size:", RF(scale, 0.7, 1.5, "%.0f%%", 100)},

    {"CLR_AbEnable", L"Enable", "Enabled", AB(enable)},
    {"CLR_AbLocked", L"Locked", "Locked", AB(locked)},
    {"CLR_AbDocked", L"Docked", "Bars in the frame:", AI(docked, 1, 4, "%.0f")},
    {"CLR_AbHideEmpty", L"HideEmpty", "Hide Empty Slots", AB(hideEmpty)},
    {"CLR_AbShowKeys", L"ShowKeys", "Show Keys", AB(showKeys)},
    {"CLR_AbShowXp", L"ShowXP", "Show XP Bar", AB(showXp)},
    {"CLR_AbShowAlienXp", L"ShowAlienXP", "Show Alien XP Bar", AB(showAlienXp)},

    {"CLR_BfEnable", L"Enable", "Enabled", FB(enable)},
    {"CLR_BfLocked", L"Locked", "Locked", FB(locked)},
    {"CLR_BfOpacity", L"Opacity", "Opacity:", FF(opacity, 0.2, 1, "%.0f%%", 100)},
    {"CLR_BfRightToLeft", L"RightToLeft", "Fill From the Right", FB(rightToLeft)},
    {"CLR_BfAlertEnable", L"AlertEnable", "Enabled", FBS(alertEnable, "Missing Buff Alert (type /auras)")},
    {"CLR_BfAlertLocked", L"AlertLocked", "Locked", FB(alertLocked)},
    {"CLR_BfAlertSize", L"AlertSize", "Size:", FF(alertSize, 0.5, 2.5, "%.0f%%", 100)},
};
constexpr int kItemCount = sizeof(kItems) / sizeof(kItems[0]);

#undef B
#undef F
#undef NB
#undef NF
#undef G
#undef NR
#undef MODERN
#undef BB
#undef BF
#undef EB
#undef MB
#undef MF
#undef AB
#undef AI
#undef FB
#undef FF
#undef RB
#undef RF

// Latest value per item from the GUI, written to the INI by Flush() on the init thread.
std::atomic<bool> g_dirty[kItemCount];
std::atomic<double> g_value[kItemCount];
// What each item's DValue holds (registered, changed, or set to the settings loaded): another character's settings
// loaded, the items whose value differs are set to it.
std::atomic<double> g_held[kItemCount]; // (the observer runs on whichever thread set the DValue)
int g_heldPreset[kPageCount];
int g_syncedGeneration = 0;
thread_local bool t_syncing = false; // Flush() is showing the settings loaded (nothing to save)

// "Settings: Default / Custom" at the top of each page (kPage*). Choosing Default
// puts the page's settings back to their defaults; changing any of them switches it to Custom.
constexpr int kPresetDefault = 0, kPresetCustom = 1;
// (Only the Floating Combat Text page has one.)
const char* const kPresetVars[kPageCount] = {"CLR_PresetFct", nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
const char* const kPageNames[kPageCount] = {"floating text", "nameplates", "frames", "misc", "minimap", "action bars", "buffs", "raid frames"};
const char* const kPresetChoices[] = {"Default", "Custom", nullptr};
std::atomic<bool> g_resetPage[kPageCount];  // Default chosen: Flush() resets the page
std::atomic<bool> g_customPage[kPageCount]; // a setting changed: Flush() shows Custom
thread_local bool t_resetting = false; // Flush() is setting the defaults (not a user change)

// The game's own target bars are in use: false while Clarity's frames replace them ([Bars] Enable). The game's "Show Nano Target", "Show Fight Target" and "Show Target's Target" options
// (cc_friendly_health_bar, cc_hostile_health_bar, Targetstarget - the target's target is drawn in
// those bars' windows, CCTargetControl_c) are greyed out with it: the Root.xml overlay adds it to
// their view_enable_expression, which the options window re-evaluates when it changes.
constexpr char kGameTargetBarsVar[] = "CLR_GameTargetBars";
bool g_gameTargetBars = true;

bool GameTargetBars()
{
    const BarsConfig& b = Cfg().bars;
    return !b.enable;
}

// The Modern nameplate style is picked: its options (Item::modern) are enabled with it, through their
// view_enable_expression. Picking Classic also puts them back to their defaults.
constexpr char kNpModernVar[] = "CLR_NpModern";
bool g_npModern = false;

bool NpModern()
{
    return Cfg().np.style == 1;
}

// --- Utils.dll (DistributedValue) -----------------------------------------------------------

using StringCtorFn = void*(__thiscall*)(void* self, const char* s);
using StringDtorFn = void(__thiscall*)(void* self);
using StringCStrFn = const char*(__thiscall*)(const void* self);
using VariantDoubleFn = void*(__thiscall*)(void* self, double v);
using VariantIntFn = void*(__thiscall*)(void* self, int v);
using VariantBoolFn = void*(__thiscall*)(void* self, bool v);
using VariantDtorFn = void(__thiscall*)(void* self);
using VariantGetTypeFn = int(__thiscall*)(const void* self);
using VariantAsDoubleFn = double(__thiscall*)(const void* self);
using VariantAsBoolFn = bool(__thiscall*)(const void* self);
using AddVariableNodeFn = void(__cdecl*)(const void* node, bool overwrite, bool keepDefault);
using DValueCtorFn = void*(__thiscall*)(void* self, const void* name);
using ObserveFn = void(__thiscall*)(void* self, const void* name);
using CrtNewFn = void*(__cdecl*)(size_t);
using SetDValueFn = void(__cdecl*)(const void* name, const void* value);

StringCtorFn StringCtor;
StringDtorFn StringDtor;
StringCStrFn StringCStr;
VariantDoubleFn VariantDouble;
VariantIntFn VariantInt;
VariantBoolFn VariantBool;
VariantDtorFn VariantDtor;
VariantGetTypeFn VariantGetType;
VariantAsDoubleFn VariantAsDouble;
VariantAsBoolFn VariantAsBool;
AddVariableNodeFn AddVariableNode;
DValueCtorFn DValueCtor;
ObserveFn Observe;
CrtNewFn CrtNew;
SetDValueFn SetDValue;

// ValueNode_c (0x70 bytes): String name +0, Variant value +0x20, persist +0x30, hasMin +0x31,
// hasMax +0x32, Variant min +0x38, max +0x48, category +0x58, observer vector +0x5C.
constexpr size_t kValueNodeSize = 0x70;
constexpr size_t kStringSize = 0x20;
constexpr size_t kDistributedValueSize = 0x50;
constexpr int kVariantBool = 6;

template <typename T>
bool Resolve(T& fn, const char* module, const char* name)
{
    HMODULE m = GetModuleHandleA(module);
    fn = m ? reinterpret_cast<T>(GetProcAddress(m, name)) : nullptr;
    if (!fn)
        Log("[settings] missing export %s!%s", module, name);
    return fn != nullptr;
}

bool ResolveAll()
{
    bool ok = true;
    ok &= Resolve(StringCtor, "Utils.dll", "??0String@@QAE@PBD@Z");
    ok &= Resolve(StringDtor, "Utils.dll", "??1String@@QAE@XZ");
    ok &= Resolve(StringCStr, "Utils.dll", "?c_str@String@@QBEPBDXZ");
    ok &= Resolve(VariantDouble, "Utils.dll", "??0Variant@@QAE@N@Z");
    ok &= Resolve(VariantInt, "Utils.dll", "??0Variant@@QAE@H@Z");
    ok &= Resolve(VariantBool, "Utils.dll", "??0Variant@@QAE@_N@Z");
    ok &= Resolve(VariantDtor, "Utils.dll", "??1Variant@@QAE@XZ");
    ok &= Resolve(VariantGetType, "Utils.dll", "?GetType@Variant@@QBE?AW4type_code@@XZ");
    ok &= Resolve(VariantAsDouble, "Utils.dll", "?AsDouble@Variant@@QBENXZ");
    ok &= Resolve(VariantAsBool, "Utils.dll", "?AsBool@Variant@@QBE_NXZ");
    ok &= Resolve(AddVariableNode, "Utils.dll", "?AddVariable@DistributedValue_c@@SAXABVValueNode_c@1@_N1@Z");
    ok &= Resolve(DValueCtor, "Utils.dll", "??0DistributedValue_c@@QAE@ABVString@@@Z");
    ok &= Resolve(Observe, "Utils.dll", "?Observe@DistributedValue_c@@QAEXABVString@@@Z");
    ok &= Resolve(CrtNew, "msvcr100.dll", "??2@YAPAXI@Z");
    ok &= Resolve(SetDValue, "Utils.dll", "?SetDValue@DistributedValue_c@@SAXABVString@@ABVVariant@@@Z");
    return ok;
}

void Register(const Item& item, double value)
{
    alignas(8) uint8_t node[kValueNodeSize] = {};
    StringCtor(node, item.var);
    const bool ranged = !item.isBool && !item.choices;
    if (item.isBool) {
        VariantBool(node + 0x20, value != 0.0);
    } else if (item.choices) {
        VariantInt(node + 0x20, static_cast<int>(value)); // radio buttons hold ints
    } else {
        VariantDouble(node + 0x20, value);
        VariantDouble(node + 0x38, item.min);
        VariantDouble(node + 0x48, item.max);
        node[0x31] = 1; // hasMin
        node[0x32] = 1; // hasMax
    }
    node[0x30] = 0; // persist: Clarity.ini is the store
    AddVariableNode(node, true, true);
    if (ranged) {
        VariantDtor(node + 0x48);
        VariantDtor(node + 0x38);
    }
    VariantDtor(node + 0x20);
    StringDtor(node);
}

// Whether every setting on the page is at its default (ini values are saved with 3 significant digits).
bool PageAtDefaults(int page)
{
    for (const Item& item : kItems) {
        if (item.Page() != page)
            continue;
        const double d = item.Default();
        if (std::fabs(item.Current() - d) > 1e-3 * std::max(1.0, std::fabs(d)))
            return false;
    }
    return true;
}

void RegisterPreset(const char* var, int value)
{
    alignas(8) uint8_t node[kValueNodeSize] = {};
    StringCtor(node, var);
    VariantInt(node + 0x20, value);
    node[0x30] = 0; // not saved: worked out from the settings at start
    AddVariableNode(node, true, true);
    VariantDtor(node + 0x20);
    StringDtor(node);
}

void RegisterFlag(const char* var, bool value)
{
    alignas(8) uint8_t node[kValueNodeSize] = {};
    StringCtor(node, var);
    VariantBool(node + 0x20, value);
    node[0x30] = 0; // not saved: worked out from the settings
    AddVariableNode(node, true, true);
    VariantDtor(node + 0x20);
    StringDtor(node);
}

// Sets a DValue as the options window would (its controls and our observer follow).
void SetValue(const char* var, double value, bool isBool, bool isInt)
{
    alignas(8) uint8_t name[kStringSize] = {};
    alignas(8) uint8_t variant[0x10] = {};
    StringCtor(name, var);
    if (isBool)
        VariantBool(variant, value != 0.0);
    else if (isInt)
        VariantInt(variant, static_cast<int>(value + 0.5));
    else
        VariantDouble(variant, value);
    SetDValue(name, variant);
    VariantDtor(variant);
    StringDtor(name);
}

// --- the character's file ---------------------------------------------------------------------------------

// The character's prefs folder, as the game makes it (Preferences_t::GetCharacterPath, GUI 0x101245F9: "%s%s/%s%u" of
// AnarchyPath_t::GetPrefsPath(), Client_t::s_cPlayerName - the account - "Char" and the CharacterID DValue), with
// Clarity.ini in it. Not that function itself: it keeps the first path it makes. Read on the game thread (the account
// name is the game's std::string, set at login), every second.
struct GameString { // VS2010 std::string
    union {
        char buf[16];
        char* ptr;
    };
    uint32_t size, cap;
};
using PrefsPathFn = const GameString*(__cdecl*)();
using GetDValueFn = void*(__cdecl*)(void* ret, const void* name, bool);
using VariantAsIntFn = int(__thiscall*)(const void* self);
PrefsPathFn PrefsPath;
const GameString* PlayerName; // Client_t::s_cPlayerName (data)
GetDValueFn GetDValue;
VariantAsIntFn VariantAsInt;

std::string Text(const GameString* s)
{
    if (!s || s->size > 4096)
        return {};
    return std::string(s->cap >= 16 ? s->ptr : s->buf, s->size);
}

std::wstring CharacterFile()
{
    if (!PrefsPath || !PlayerName || !GetDValue || !VariantAsInt)
        return {};
    const std::string prefs = Text(PrefsPath()), account = Text(PlayerName);
    alignas(8) uint8_t name[kStringSize] = {}, value[0x40] = {};
    StringCtor(name, "CharacterID");
    GetDValue(value, name, false);
    const int id = VariantAsInt(value);
    VariantDtor(value);
    StringDtor(name);
    if (prefs.empty() || account.empty() || id <= 0)
        return {};
    const std::string path = prefs + account + "/Char" + std::to_string(static_cast<unsigned>(id)) + "/Clarity.ini";
    wchar_t wide[MAX_PATH * 2] = {};
    if (!MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, wide, MAX_PATH * 2))
        return {};
    return wide;
}

constexpr UINT_PTR kCharTimerId = 0xC1B3; // (0xC1B2 is the menu's: its handler, first, took every tick)
bool g_charTimerSet = false;

bool OnMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM, LRESULT* result)
{
    if (!g_charTimerSet)
        g_charTimerSet = SetTimer(hwnd, kCharTimerId, 1000, nullptr) != 0;
    if (msg != WM_TIMER || wp != kCharTimerId)
        return false;
    const std::wstring file = CharacterFile();
    if (!file.empty()) // (logged out: the last character's stay)
        SetCharacterConfigPath(file);
    *result = 0;
    return true;
}

// --- change observer --------------------------------------------------------------------------

// DistributedValue_c vtable slot 1: DValueChanged(String const& name, DValueCategory_e, Variant const&),
// called by SetDValue (with the DValue lock held) whenever an observed value changes.
void __fastcall OnDValueChanged(void* /*self*/, void* /*edx*/, const void* name, int /*category*/, const void* value)
{
    const char* n = StringCStr(name);
    if (t_syncing || !n || strncmp(n, "CLR_", 4) != 0)
        return;
    for (int page = 0; page < kPageCount; ++page) {
        if (kPresetVars[page] && strcmp(n, kPresetVars[page]) == 0) {
            if (!t_resetting && static_cast<int>(VariantAsDouble(value) + 0.5) == kPresetDefault)
                g_resetPage[page].store(true); // handled by Flush(), outside the DValue lock
            return;
        }
    }
    for (int i = 0; i < kItemCount; ++i) {
        if (strcmp(n, kItems[i].var) == 0) {
            const double v = VariantGetType(value) == kVariantBool ? (VariantAsBool(value) ? 1.0 : 0.0) : VariantAsDouble(value);
            g_held[i].store(v);
            g_value[i].store(v);
            g_dirty[i].store(true);
            if (!t_resetting)
                g_customPage[kItems[i].Page()].store(true);
            return;
        }
    }
}

void* g_observerVtable[8];

bool CreateObserver()
{
    void* obj = CrtNew(kDistributedValueSize);
    if (!obj)
        return false;
    memset(obj, 0, kDistributedValueSize);
    alignas(8) uint8_t empty[kStringSize] = {};
    StringCtor(empty, "");
    DValueCtor(obj, empty);
    StringDtor(empty);

    // Same object, our DValueChanged: copy its vtable and replace slot 1.
    void** vtable = *static_cast<void***>(obj);
    for (int i = 0; i < 8; ++i)
        g_observerVtable[i] = vtable[i];
    g_observerVtable[1] = reinterpret_cast<void*>(&OnDValueChanged);
    *static_cast<void***>(obj) = g_observerVtable;

    for (const Item& item : kItems) {
        alignas(8) uint8_t name[kStringSize] = {};
        StringCtor(name, item.var);
        Observe(obj, name);
        StringDtor(name);
    }
    for (const char* var : kPresetVars) {
        if (!var)
            continue;
        alignas(8) uint8_t name[kStringSize] = {};
        StringCtor(name, var);
        Observe(obj, name);
        StringDtor(name);
    }
    return true;
}

// --- the options tab XML ------------------------------------------------------------------

// One page of the options tab: the window turns "Clarity/<page>" labels into a Clarity folder
// with a page per label (OptionWindow loader splits labels on '/').
void AppendPage(std::string& x, const char* page, const char* scrollName, int pageIndex)
{
    x += "\r\n  <ScrollView h_alignment=\"LEFT\" label=\"Clarity/";
    x += page;
    x += "\" v_scrollbar_mode=\"auto\" scroll_client=\"";
    x += scrollName;
    x += "\" max_size=\"Point(16000,-1)\">\r\n    <ScrollViewChild name=\"";
    x += scrollName;
    x += "\">\r\n"
         "      <View h_alignment=\"LEFT\" view_layout=\"vertical\" max_size=\"Point(16000,-1)\" layout_borders=\"Rect(0,0,10,0)\">\r\n"
         "        <TextView value=\"";
    x += page;
    x += "\" font=\"HUGE\" layout_borders=\"Rect(0,0,0,10)\" />\r\n";
    if (kPresetVars[pageIndex]) {
        x += "        <OptionRadioButtonGroup label=\"Settings:\" layout_borders=\"Rect(10,0,0,5)\" opt_type=\"variant\" opt_variable=\"";
        x += kPresetVars[pageIndex];
        x += "\">\r\n";
        for (int c = 0; kPresetChoices[c]; ++c) {
            char value[16];
            sprintf_s(value, "%d", c);
            x += "          <RadioButton label=\"";
            x += kPresetChoices[c];
            x += "\" value=\"";
            x += value;
            x += "\"/>\r\n";
        }
        x += "        </OptionRadioButtonGroup>\r\n";
    }
    for (const Item& item : kItems) {
        if (item.Page() != pageIndex)
            continue;
        if (item.section && pageIndex == kPageFct) {
            x += "        <TextView value=\"";
            x += item.section;
            x += "\" font=\"LARGE\" layout_borders=\"Rect(0,10,0,3)\" />\r\n";
        } else if (item.section) { // a group's heading ("Nameplates:")
            x += "        <TextView value=\"";
            x += item.section;
            x += "\" layout_borders=\"Rect(10,6,0,2)\" />\r\n";
        }
        // Modern-only options are greyed out while Classic is picked.
        const std::string enable = item.modern ? std::string(" view_enable_expression=\"dvalue:") + kNpModernVar + "\"" : "";
        if (item.choices) {
            x += "        <OptionRadioButtonGroup label=\"";
            x += item.label;
            x += "\" layout_borders=\"Rect(10,3,0,3)\" opt_type=\"variant\" opt_variable=\"";
            x += item.var;
            x += "\"" + enable + ">\r\n";
            for (int c = 0; item.choices[c]; ++c) {
                char value[16];
                sprintf_s(value, "%d", c);
                x += "          <RadioButton label=\"";
                x += item.choices[c];
                x += "\" value=\"";
                x += value;
                x += "\"/>\r\n";
            }
            x += "        </OptionRadioButtonGroup>\r\n";
        } else if (item.isBool) {
            x += "        <OptionCheckBox label=\"";
            x += item.label;
            x += "\" layout_borders=\"Rect(10,0,0,0)\" opt_type=\"variant\" opt_variable=\"";
            x += item.var;
            x += "\"" + enable + "/>\r\n";
        } else {
            char scale[32];
            sprintf_s(scale, "%g", item.scale);
            x += "        <OptionSlider label=\"";
            x += item.label;
            x += "\" layout_borders=\"Rect(10,0,0,3)\" opt_type=\"variant\" opt_variable=\"";
            x += item.var;
            x += "\" value_fmt=\"&lt;font color=#70C4D0&gt;";
            x += item.fmt;
            x += "&lt;/font&gt;\" value_scale=\"";
            x += scale;
            x += "\"" + enable + "/>\r\n";
        }
    }
    x += "        <VLayoutSpacer/>\r\n"
         "      </View>\r\n"
         "    </ScrollViewChild>\r\n"
         "  </ScrollView>\r\n";
}

// The game's "Show Nano Target", "Show Fight Target" and "Show Target's Target" checkboxes also need
// kGameTargetBarsVar: their view_enable_expression gets "&& dvalue:CLR_GameTargetBars" (or one is added).
void GreyGameTargetOptions(std::string& content)
{
    for (const char* var : {"opt_variable=\"cc_friendly_health_bar\"", "opt_variable=\"cc_hostile_health_bar\"",
                            "opt_variable=\"Targetstarget\""}) {
        const size_t at = content.find(var);
        if (at == std::string::npos)
            continue;
        const size_t open = content.rfind('<', at), close = content.find("/>", at);
        if (open == std::string::npos || close == std::string::npos)
            continue;
        static const char kAttr[] = "view_enable_expression=\"";
        const size_t attr = content.find(kAttr, open);
        if (attr != std::string::npos && attr < close) {
            const size_t end = content.find('"', attr + sizeof(kAttr) - 1);
            if (end != std::string::npos && end < close)
                content.insert(end, std::string(" &amp;&amp; dvalue:") + kGameTargetBarsVar);
        } else {
            content.insert(close, std::string(" ") + kAttr + "dvalue:" + kGameTargetBarsVar + "\"");
        }
    }
}

std::string TabXml()
{
    std::string x;
    AppendPage(x, "Floating Combat Text", "clarity_fct_scroll", kPageFct);
    AppendPage(x, "Nameplates", "clarity_np_scroll", kPageNameplates);
    AppendPage(x, "Frames", "clarity_bars_scroll", kPageBars);
    AppendPage(x, "Raid Frames", "clarity_raidframes_scroll", kPageRaid);
    AppendPage(x, "Minimap", "clarity_minimap_scroll", kPageMinimap);
    AppendPage(x, "Action Bars", "clarity_actionbars_scroll", kPageActionBars);
    AppendPage(x, "Buffs", "clarity_buffs_scroll", kPageBuffs);
    AppendPage(x, "Misc", "clarity_misc_scroll", kPageMisc);
    return x;
}

// --- Root.xml overlay (msvcr100 CreateFileA/W import slots) -------------------------------

using CreateFileAFn = HANDLE(WINAPI*)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
using CreateFileWFn = HANDLE(WINAPI*)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);

CreateFileAFn g_nextA = nullptr; // what the slot held before us (AOReloaded's hook or kernel32)
CreateFileWFn g_nextW = nullptr;
CreateFileWFn g_realCreateFileW = nullptr; // for our own temp file, bypassing every hook
thread_local bool t_inHook = false;
std::atomic<unsigned> g_tempCounter{0};

// The options window's root page: OptionPanel\Root.xml, or another root*.xml there - MerkUI with
// ao-vk points the game at its own OptionPanel\RootRenderer.xml (its Root.xml plus Renderer pages).
// Overlay only adds the tab to a complete page (one with </root>) that doesn't have it yet.
bool IsRootXml(std::string path)
{
    for (char& c : path)
        c = c == '/' ? '\\' : static_cast<char>(tolower(static_cast<unsigned char>(c)));
    static const char kFolder[] = "\\optionpanel\\";
    const size_t slash = path.rfind('\\');
    if (slash == std::string::npos || slash + 1 < sizeof(kFolder) - 1)
        return false;
    const std::string folder = path.substr(slash + 1 - (sizeof(kFolder) - 1), sizeof(kFolder) - 1);
    const std::string file = path.substr(slash + 1);
    return folder == kFolder && file.size() >= 8 && file.compare(0, 4, "root") == 0 &&
           file.compare(file.size() - 4, 4, ".xml") == 0;
}

// Reads what the previous layer opened, appends our tab, and returns a temp-file handle with
// the result. On any problem the original handle is returned untouched.
HANDLE Overlay(HANDLE h)
{
    if (h == INVALID_HANDLE_VALUE || !g_realCreateFileW)
        return h;
    const DWORD size = GetFileSize(h, nullptr);
    if (size == INVALID_FILE_SIZE || size > 8u * 1024 * 1024)
        return h;
    std::string content(size, '\0');
    DWORD read = 0;
    SetFilePointer(h, 0, nullptr, FILE_BEGIN);
    if (!ReadFile(h, content.data(), size, &read, nullptr) || read != size) {
        SetFilePointer(h, 0, nullptr, FILE_BEGIN);
        return h;
    }
    const size_t root = content.find("</root>");
    if (root == std::string::npos || content.find("label=\"Clarity/") != std::string::npos) {
        SetFilePointer(h, 0, nullptr, FILE_BEGIN);
        return h;
    }
    content.insert(root, TabXml());
    GreyGameTargetOptions(content);

    wchar_t dir[MAX_PATH], path[MAX_PATH];
    GetTempPathW(MAX_PATH, dir);
    swprintf_s(path, L"%sClarity-%lu-%u.tmp", dir, GetCurrentProcessId(), g_tempCounter.fetch_add(1));
    HANDLE out = g_realCreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                   CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (out == INVALID_HANDLE_VALUE) {
        SetFilePointer(h, 0, nullptr, FILE_BEGIN);
        return h;
    }
    DWORD written = 0;
    if (!WriteFile(out, content.data(), static_cast<DWORD>(content.size()), &written, nullptr) ||
        written != content.size()) {
        CloseHandle(out);
        SetFilePointer(h, 0, nullptr, FILE_BEGIN);
        return h;
    }
    SetFilePointer(out, 0, nullptr, FILE_BEGIN);
    CloseHandle(h);
    Log("[settings] options tab added to Root.xml (%lu -> %u bytes)", size, static_cast<unsigned>(content.size()));
    return out;
}

HANDLE WINAPI Hook_CreateFileA(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp,
                               DWORD flags, HANDLE tmpl)
{
    HANDLE h = g_nextA(name, access, share, sa, disp, flags, tmpl);
    if (t_inHook || !name || !IsRootXml(name))
        return h;
    t_inHook = true;
    h = Overlay(h);
    t_inHook = false;
    return h;
}

HANDLE WINAPI Hook_CreateFileW(LPCWSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp,
                               DWORD flags, HANDLE tmpl)
{
    HANDLE h = g_nextW(name, access, share, sa, disp, flags, tmpl);
    if (t_inHook || !name)
        return h;
    char narrow[MAX_PATH * 2];
    if (!WideCharToMultiByte(CP_ACP, 0, name, -1, narrow, sizeof(narrow), nullptr, nullptr) || !IsRootXml(narrow))
        return h;
    t_inHook = true;
    h = Overlay(h);
    t_inHook = false;
    return h;
}

// Patches CreateFileA/W in one module's import table, remembering the previous slot values.
int PatchImports(HMODULE module)
{
    auto* base = reinterpret_cast<uint8_t*>(module);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress)
        return 0;
    int patched = 0;
    for (auto* desc = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); desc->Name; ++desc) {
        if (!desc->OriginalFirstThunk)
            continue;
        auto* names = reinterpret_cast<IMAGE_THUNK_DATA*>(base + desc->OriginalFirstThunk);
        auto* slots = reinterpret_cast<IMAGE_THUNK_DATA*>(base + desc->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++slots) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal))
                continue;
            const char* fn = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name;
            void* hook = nullptr;
            if (strcmp(fn, "CreateFileA") == 0 && !g_nextA) {
                g_nextA = reinterpret_cast<CreateFileAFn>(slots->u1.Function);
                hook = reinterpret_cast<void*>(&Hook_CreateFileA);
            } else if (strcmp(fn, "CreateFileW") == 0 && !g_nextW) {
                g_nextW = reinterpret_cast<CreateFileWFn>(slots->u1.Function);
                hook = reinterpret_cast<void*>(&Hook_CreateFileW);
            }
            if (!hook)
                continue;
            // msvcr100's import table shares a page with its code: keep that page executable.
            if (WritePointer(&slots->u1.Function, hook))
                ++patched;
        }
    }
    return patched;
}

} // namespace

bool Install()
{
    if (!ResolveAll())
        return false;

    HMODULE kb = GetModuleHandleA("kernelbase.dll");
    g_realCreateFileW = reinterpret_cast<CreateFileWFn>(GetProcAddress(kb ? kb : GetModuleHandleA("kernel32.dll"), "CreateFileW"));

    g_syncedGeneration = ConfigGeneration();
    for (int i = 0; i < kItemCount; ++i) {
        g_held[i].store(kItems[i].Current());
        Register(kItems[i], kItems[i].Current());
    }
    for (int page = 0; page < kPageCount; ++page) {
        g_heldPreset[page] = PageAtDefaults(page) ? kPresetDefault : kPresetCustom;
        if (kPresetVars[page])
            RegisterPreset(kPresetVars[page], g_heldPreset[page]);
    }
    g_gameTargetBars = GameTargetBars();
    RegisterFlag(kGameTargetBarsVar, g_gameTargetBars);
    g_npModern = NpModern();
    RegisterFlag(kNpModernVar, g_npModern);
    if (!CreateObserver()) {
        Log("[settings] observer creation failed - options tab disabled");
        return false;
    }

    // The options window loads OptionPanel/Root.xml with fopen, i.e. through msvcr100's
    // CreateFileA. AOReloaded patched that slot earlier; we take its value as "next".
    HMODULE crt = GetModuleHandleA("msvcr100.dll");
    const int patched = crt ? PatchImports(crt) : 0;

    // Each character's settings: its own file (the game thread finds it).
    const bool charOk = Resolve(PrefsPath, "BinaryIO.dll", "?GetPrefsPath@AnarchyPath_t@@SAABV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@XZ") &
                        Resolve(PlayerName, "Interfaces.dll", "?s_cPlayerName@Client_t@@0V?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@A") &
                        Resolve(GetDValue, "Utils.dll", "?GetDValue@DistributedValue_c@@SA?AVVariant@@ABVString@@_N@Z") &
                        Resolve(VariantAsInt, "Utils.dll", "?AsInt32@Variant@@QBEJXZ");
    if (charOk)
        wndproc::Add(&OnMessage, "settings");
    else
        Log("[settings] no per-character settings: every character uses Clarity.ini");
    Log("[settings] %d DValues registered, msvcr100 CreateFile slots patched: %d (next A=%p W=%p)", kItemCount,
        patched, g_nextA, g_nextW);
    return patched > 0;
}

// Another character's settings (or a Clarity.ini edited by hand) loaded: the options window shows them. Not saved -
// they're what's in the files.
void ShowLoaded()
{
    const int generation = ConfigGeneration();
    if (generation == g_syncedGeneration)
        return;
    g_syncedGeneration = generation;
    t_syncing = true;
    int shown = 0;
    for (int i = 0; i < kItemCount; ++i) {
        const Item& item = kItems[i];
        if (g_dirty[i].load()) // (changed since: saved below, and loaded after)
            continue;
        const double now = item.Current();
        // (saved with 3 significant digits)
        wchar_t text[32];
        double held = g_held[i].load();
        swprintf_s(text, L"%.3g", held);
        if (!item.isBool && !item.choices)
            held = wcstod(text, nullptr);
        if (std::fabs(now - held) <= 1e-6 * std::max(1.0, std::fabs(now)))
            continue;
        g_held[i].store(now);
        SetValue(item.var, now, item.isBool, item.choices != nullptr);
        ++shown;
    }
    for (int page = 0; page < kPageCount; ++page) {
        const int preset = PageAtDefaults(page) ? kPresetDefault : kPresetCustom;
        if (preset == g_heldPreset[page])
            continue;
        g_heldPreset[page] = preset;
        if (kPresetVars[page])
            SetValue(kPresetVars[page], preset, false, true);
    }
    t_syncing = false;
    if (shown)
        Log("[settings] %d options now as the settings loaded", shown);
}

std::mutex g_requestLock;
std::vector<std::pair<std::string, double>> g_requests; // SetOption's, for Flush

ChangeListener g_listeners[4] = {};
std::atomic<int> g_listenerCount{0};

void AddChangeListener(ChangeListener listener)
{
    const int i = g_listenerCount.load();
    if (listener && i < 4) {
        g_listeners[i] = listener;
        g_listenerCount.store(i + 1);
    }
}

void SetOption(const char* var, double value)
{
    std::lock_guard<std::mutex> lock(g_requestLock);
    g_requests.emplace_back(var, value);
}

bool Switch::On()
{
    const bool now = get(Cfg());
    if (pending >= 0 && ((pending != 0) == now || GetTickCount() - at > 3000))
        pending = -1;
    return pending >= 0 ? pending != 0 : now;
}

void Switch::Set(bool on)
{
    pending = on ? 1 : 0;
    at = GetTickCount();
    SetOption(var, on ? 1.0 : 0.0);
}

void Flush()
{
    ShowLoaded();

    // Options set elsewhere (a window's menu): through their DValues, so the options window shows them and the
    // observer queues them for Clarity.ini below.
    std::vector<std::pair<std::string, double>> requests;
    {
        std::lock_guard<std::mutex> lock(g_requestLock);
        requests.swap(g_requests);
    }
    for (const auto& [var, value] : requests)
        for (const Item& item : kItems)
            if (var == item.var)
                SetValue(item.var, value, item.isBool, item.choices != nullptr);

    // Default chosen: each setting on the page back to its default through its DValue, so the window
    // shows it and the observer queues it for Clarity.ini below.
    for (int page = 0; page < kPageCount; ++page) {
        if (!g_resetPage[page].exchange(false))
            continue;
        t_resetting = true;
        for (const Item& item : kItems) {
            if (item.Page() == page)
                SetValue(item.var, item.Default(), item.isBool, item.choices != nullptr);
        }
        t_resetting = false;
        g_customPage[page].store(false);
        Log("[settings] %s reset to defaults", kPageNames[page]);
    }
    // A setting changed by hand: the page is Custom now.
    for (int page = 0; page < kPageCount; ++page) {
        if (g_customPage[page].exchange(false) && kPresetVars[page]) {
            t_resetting = true; // (not a choice of Default either way)
            SetValue(kPresetVars[page], kPresetCustom, false, true);
            t_resetting = false;
        }
    }

    // Clarity's frames turned on or off (here or in Clarity.ini): the game's target options follow.
    if (GameTargetBars() != g_gameTargetBars) {
        g_gameTargetBars = !g_gameTargetBars;
        SetValue(kGameTargetBarsVar, g_gameTargetBars ? 1.0 : 0.0, true, false);
    }
    // The nameplate style changed: the Modern options follow; back to Classic, they're reset.
    if (NpModern() != g_npModern) {
        g_npModern = !g_npModern;
        SetValue(kNpModernVar, g_npModern ? 1.0 : 0.0, true, false);
        if (!g_npModern) {
            for (const Item& item : kItems) {
                if (item.modern && std::fabs(item.Current() - item.Default()) > 1e-6)
                    SetValue(item.var, item.Default(), item.isBool, item.choices != nullptr);
            }
            Log("[settings] Classic nameplates: Modern options back to their defaults");
        }
    }

    bool any = false;
    for (int i = 0; i < kItemCount; ++i) {
        if (!g_dirty[i].exchange(false))
            continue;
        const Item& item = kItems[i];
        const double v = g_value[i].load();
        wchar_t text[32];
        if (item.isBool)
            swprintf_s(text, L"%d", v != 0.0 ? 1 : 0);
        else if (item.choices)
            swprintf_s(text, L"%d", static_cast<int>(v + 0.5));
        else
            swprintf_s(text, L"%.3g", v);
        WritePrivateProfileStringW(item.IniSection(), item.key, text, ConfigPath().c_str());
        for (int l = 0; l < g_listenerCount.load(); ++l)
            g_listeners[l](item.var, v);
        any = true;
    }
    if (any)
        Log("[settings] saved changes to Clarity.ini");
}

} // namespace prk::settings
