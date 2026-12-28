#include "hotkeys.h"

#include "../../core/gui.h"
#include "../../core/log.h"
#include "../../core/wndproc.h"
#include "../friends/friends.h"
#include "../itemsearch/itemsearch.h"
#include "../meter/meter.h"
#include "../minimap/minimap.h"
#include "../raidframes/raidframes.h"

namespace prk::hotkeys {

namespace {

struct Key {
    Hotkey InterfaceConfig::*key;
    void (*run)();
    const char* what;
};
const Key kKeys[] = {
    {&InterfaceConfig::minimap, &minimap::Toggle, "minimap"},
    {&InterfaceConfig::raidFrames, &raidframes::Toggle, "raid frames"},
    {&InterfaceConfig::meter, &meter::Toggle, "damage meter"},
    {&InterfaceConfig::friends, &friends::Toggle, "friends"},
    {&InterfaceConfig::items, &itemsearch::Toggle, "item search"},
};
bool g_swallowChar = false; // the character of a key just taken (Windows beeps at an Alt+letter nobody handles)

bool OnMessage(HWND /*hwnd*/, UINT msg, WPARAM wp, LPARAM lp, LRESULT* result)
{
    if (msg == WM_SYSCHAR || msg == WM_CHAR) {
        if (!g_swallowChar)
            return false;
        g_swallowChar = false;
        *result = 0;
        return true;
    }
    if (msg != WM_KEYDOWN && msg != WM_SYSKEYDOWN)
        return false;
    g_swallowChar = false;
    if (!gui::InGame())
        return false;
    for (const Key& k : kKeys) {
        if (!Matches(Cfg().ui.*k.key, msg, wp))
            continue;
        if (!(lp & (1 << 30))) { // (bit 30: the key is held down)
            Log("[keys] %s", k.what);
            k.run();
        }
        g_swallowChar = true;
        *result = 0;
        return true;
    }
    return false;
}

} // namespace

bool Matches(const Hotkey& k, UINT msg, WPARAM wp)
{
    if (!k.vk || (msg != WM_KEYDOWN && msg != WM_SYSKEYDOWN) || wp != k.vk)
        return false;
    const bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0, alt = GetKeyState(VK_MENU) < 0;
    return ctrl == k.ctrl && shift == k.shift && alt == k.alt;
}

bool Install()
{
    if (!gui::Init("gui")) {
        Log("[keys] disabled");
        return false;
    }
    wndproc::Add(&OnMessage, "hotkeys");
    Log("[keys] ready");
    return true;
}

} // namespace prk::hotkeys
