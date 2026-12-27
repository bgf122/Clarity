#pragma once

namespace prk {
struct Config;
}

// In-game "Clarity" tab in the options window, next to AOReloaded's.
// - Each setting is a DistributedValue ("CLR_..."), registered with a range so OptionSlider works.
// - The options window reads OptionPanel/Root.xml through msvcr100's CreateFileA every time it
//   opens; we chain on that import slot (after AOReloaded's own patch) and append our tab.
// - Changes arrive through a DistributedValue_c observer and are written to the character's Clarity.ini
//   (core/config: per character), which the config poll then reloads.
// - Another character's settings loaded (or a Clarity.ini edited by hand): the options show them.
namespace prk::settings {

bool Install();

// Called periodically from the init thread, after the config poll: shows newly loaded settings in the options and
// writes changed values to the character's Clarity.ini.
void Flush();

// Sets one of the options (a CLR_* DValue) as the options window would, e.g. from a window's menu: applied by the
// next Flush, which also writes it to Clarity.ini. Any thread.
void SetOption(const char* var, double value);

// An on / off option Clarity switches itself (a window's switch, a hotkey): the new state counts at once, before the
// next Flush has saved it and Cfg() has it. Game thread.
struct Switch {
    const char* var;
    bool (*get)(const Config&);
    int pending = -1; // the new state until the settings have it (-1: none)
    unsigned long at = 0;

    bool On();
    void Set(bool on);
};

// Told of each option changed in this game (the options window, SetOption) as Flush saves it - not of Clarity.ini
// changed by another game running at the same time, nor of another character's settings loaded. From the init thread. Up to four.
using ChangeListener = void (*)(const char* var, double value);
void AddChangeListener(ChangeListener listener);

} // namespace prk::settings
