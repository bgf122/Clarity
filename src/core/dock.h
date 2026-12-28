#pragma once

// A real game window of Clarity's own, as the game makes its own windows: a DockableView_c (identity, the tab's
// title) put in a dock area of its own name. The dock area is the window - its frame, title bar, pin (fade) and close
// button - and the game saves it per character (Prefs/<account>/Char<id>/DockAreas/<name>.xml) and opens it where it
// was left. The game deletes the view when its window is closed: an ObjectMonitor_c (a weak pointer, as the game's own
// modules keep their views) says when, through its own count (+0x10) - never IsObjectMonitored(object), which reads
// the object (freed by then: pressing the X crashed the game).
//
// The view is laid out by a VLayoutNode: add its content with AddChild (the game's text fields, buttons, LayoutSpacers
// Clarity paints with gui::AttachPainted). Game thread only.
#include <cstdint>
#include <string>

namespace prk::dock {

bool Init(const char* who); // logs what's missing under `who`

struct Window {
    void* view = nullptr;    // the DockableView_c, while it's there
    void* monitor = nullptr; // its ObjectMonitor_c (made once, kept)
    const char* identity = nullptr;
    std::string place; // the dock area it's in, as last saved
};

// Makes the view (not shown yet): add the content, then Open.
void* MakeView(Window& w, const char* identity, const char* title);
// Puts the view in the dock area the player last had it in ([Windows] <identity> in the character's Clarity.ini, kept
// up to date by Alive; as the game's own windows do with DockableViewDockName) - at first one named `dockName` (made,
// and placed in the middle) - and watches it. The player can put windows together as tabs and pull them apart: the
// dock area `dockName` may hold another window by now.
bool Open(Window& w, const char* dockName);
// Where the game's saved dock areas (a DockAreas folder) have a view, for one with no place of its own saved yet:
// `dockName`, another area that lists it, or "" (a new one) when `dockName` holds only other windows.
std::string PlaceIn(const std::wstring& folder, const std::string& identity, const std::string& dockName);
// Watches a view the game made (no dock area kept for it): Alive says when the game has deleted it, even if another one
// has come at the same address since.
bool Watch(Window& w, void* view);
// The view is still there (false, and forgotten, once the game deleted it with its window).
bool Alive(Window& w);
void* GameWindow(Window& w); // the window it's in (null if none)
void Front(Window& w);       // shown and in front
void Close(Window& w);       // only it: windows in tabs beside it stay

// A window left open is open again the next time that character is in: [section] Shown in the character's Clarity.ini,
// written when it's opened or closed by the player (its command, its key, its X), not when the game takes every window
// away (logging out).
struct Kept {
    const wchar_t* section;
    bool (*alive)();
    void (*open)();
    void (*close)();
    int epoch = -1;         // the character `want` is for (CharacterEpoch)
    bool want = false;
    unsigned long inAt = 0; // in game since (0: not in game)
    unsigned long goneAt = 0; // it should be there but isn't, since
};
void Toggle(Kept& k); // opens / closes it, and saves that
void Tick(Kept& k);   // on the feature's timer

// A tick entry in the window's "i" menu (its title bar's icon), after the game's own (Autofade, Close): shown ticked
// when get() is true; choosing it calls set(!get()). Up to four. The game builds that menu each time it opens
// (WndBorder::SlotIconMenuOpening) and deletes its entries when it closes (SlotIconMenuClosed): Clarity adds its
// entry after the game's and deletes it before them; a choice is seen in PopupMenu_c::ActivateHighlightedItem.
void AddMenuToggle(Window& w, const char* label, bool (*get)(), void (*set)(bool));

// Building the content.
void AddChild(void* parent, void* child); // View's virtual AddChild(View*, bool)
void* MakeSpacer(const char* name, float w, float h); // a LayoutSpacer of that size (GUI units), to paint on
// A LayoutSpacer the window can be resized within (GUI units): it takes the room the player gives the window.
void* MakeSpacer(const char* name, float minW, float minH, float maxW, float maxH);
void* MakeRow();    // a plain View laid out by an HLayoutNode
void* MakeColumn(); // a plain View laid out by a VLayoutNode
// The game's own text field (TextInputView_c), `width` GUI units wide; its text (code page 1252), to be read on a timer.
bool InitInput(const char* who); // before the first one: false if the game's functions are missing
void* MakeInput(float width);
std::string InputText(void* input);
void FocusInput(void* input); // the keyboard goes to it

} // namespace prk::dock
