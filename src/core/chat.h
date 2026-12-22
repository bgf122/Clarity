#pragma once

// The game's chat (GUI.dll), nothing patched but two print functions hooked: say a line in vicinity, as if
// typed in a chat window, and see each line a chat window prints. Server commands such as PRK's ".mishroll"
// are ordinary chat text the server picks up, whatever channel they're said in.
namespace prk::chat {

// Resolves the chat functions and hooks the printers. Returns false (and logs) if anything is missing.
bool Init();

// Says `text` in vicinity. Game thread only (a window-procedure handler). False if vicinity isn't there yet.
bool Say(const char* text);

// Says `text` in a channel. Game thread only. False if the channel isn't there (no team, no raid).
enum class Channel { Vicinity, Team, Raid };
bool CanSay(Channel channel);
bool SayIn(Channel channel, const char* text);

// A line a chat window is about to print: `text` is its HTML with the tags taken out; `group` is the chat
// group's name for a group message ("Vicinity", "System", an org...), empty for an info line; `sender` likewise.
// Return true to keep it out of that window. (A line goes to each window that shows its group: once per window.)
using Listener = bool (*)(const char* text, const char* group, const char* sender);
void SetListener(Listener listener);

// Every line a chat window is about to print, as it came: its HTML, links included (a text:// link's page is in
// it). Only looks; any number of them (up to 4), asked before the Listener.
using RawListener = void (*)(const char* html, const char* group, const char* sender);
void AddRawListener(RawListener listener);

// A slash command typed in a chat window ("/auras", as typed): true = Clarity's (the game doesn't see it). Each
// handler is asked in turn, before the game looks the command up.
using CommandHandler = bool (*)(const char* line);
void AddCommandHandler(CommandHandler handler);

} // namespace prk::chat
