#pragma once

// In-game "Clarity" tab in the options window, next to AOReloaded's.
// - Each setting is a DistributedValue ("CLR_..."), registered with a range so OptionSlider works.
// - The options window reads OptionPanel/Root.xml through msvcr100's CreateFileA every time it
//   opens; we chain on that import slot (after AOReloaded's own patch) and append our tab.
// - Changes arrive through a DistributedValue_c observer and are written to Clarity.ini, which the
//   config poll then reloads.
namespace prk::settings {

bool Install();

// Called periodically from the init thread: writes changed values to Clarity.ini.
void Flush();

// Sets one of the options (a CLR_* DValue) as the options window would, e.g. from a window's menu: applied by the
// next Flush, which also writes it to Clarity.ini. Any thread.
void SetOption(const char* var, double value);

// Told of each option changed in this game (the options window, SetOption) as Flush saves it - not of Clarity.ini
// changed by another game running at the same time. From the init thread. Up to four.
using ChangeListener = void (*)(const char* var, double value);
void AddChangeListener(ChangeListener listener);

} // namespace prk::settings
