#pragma once

// Byte signatures for non-exported client functions. "??" = wildcard byte.
// Each must match exactly once in its module; tools/verify_sigs.py checks this
// against the DLLs in client/. Format of each line is parsed by that script:
//   #define SIG_<NAME> "<module>", "<pattern>"

// Gamecode.dll: void __stdcall CreateFloatingText(n3Dynel_t*, const char* text, int colorIdx)
// CreateEffect2(0x2F5A, dynel) -> SetColor(colorTable[idx]) -> SetText(text).
// Client VA 0x10011108.
#define SIG_FCT_CREATE "Gamecode.dll", "55 8B EC 56 57 E8 ?? ?? ?? ?? 6A 00 FF 75 08 8B F0 68 5A 2F 00 00 8B CE E8"

// Gamecode.dll: void __thiscall _GfxControlFont_t::Process() (vtable slot 1)
// Client VA 0x100DEB04.
#define SIG_FONT_PROCESS "Gamecode.dll", "55 8B EC 83 EC 28 56 8B F1 E8 ?? ?? ?? ?? 80 7E 14 00 75 72 83 7E 44 00 74 6C D9 EE 8B 4E 34"

// Gamecode.dll: void __thiscall _GfxControlFont_t::SetText(const char*) (vtable slot 18, ret 4)
// Client VA 0x100DEE29.
#define SIG_FONT_SETTEXT "Gamecode.dll", "B8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 83 EC 24 D9 EE 53 56 57 8B D9 51 8D 4B 74 D9 1C 24 E8"

// Gamecode.dll: inside the combat-message switch (client 0x10014D21):
//   if (dynel->isClientChar && !g_3rdPersonCamera) SendDamageText2D(...)   // GUI path, draws at y=-20
//   else CreateFloatingText(dynel, buf, colorIdx)
// The "75 18" (jne over the 2D call) at offset +16 is patched to "EB 18" so damage on yourself
// in first person also gets floating text.
#define SIG_SELF_DAMAGE_ROUTE "Gamecode.dll", "80 BF 40 01 00 00 00 74 21 80 3D ?? ?? ?? ?? 00 75 18 A1 ?? ?? ?? ?? FF 75 F0"

// Gamecode.dll: the combat-message function, void __thiscall (int event, n3Dynel_t* target, void* info,
// n3Dynel_t* attacker, int special, int damageType, int hitType, int) (ret 0x20). Sends the combat
// chat line and, for a non-zero amount, the floating text. Event 0x3B = missed attack.
// Client VA 0x10012BD5.
#define SIG_COMBAT_MESSAGE "Gamecode.dll", "B8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 81 EC 4C 0A 00 00 53 56 89 4D D4 57 8D 4D B8 FF 15 ?? ?? ?? ?? 33 F6 68 ?? ?? ?? ?? 8D 4D DC 89 75 FC FF 15 ?? ?? ?? ?? 8B 5D 10"

// Gamecode.dll: void __thiscall CharacterAction handler(int action, int* p20, int chatGroup, int* p28,
// std::string*) (ret 0x14), called by CharacterActionIIR_t::Apply. Action 0xD0 = drain: prints
// "You drained %d points of health/nano from the target." when p20[1] is the client's instance,
// p20[0] = amount, p28[0] = stat (0x1B health), then sets the stat directly - so no floating heal.
// Client VA 0x1005D0D8.
#define SIG_CHAR_ACTION "Gamecode.dll", "B8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 81 EC 90 04 00 00 53 56 57 8B D9 68 ?? ?? ?? ?? 8D 4D B4 FF 15 ?? ?? ?? ??"

// Gamecode.dll: void __thiscall (int chatGroup, const char* text, int style) (ret 0xC): sends a finished line to
// the chat (GlobalSignals_c +0x17C). Everything the client prints itself goes through it, the texts the server
// names by text.mdb category and id (FeedbackIIR_t, FormatFeedbackIIR_t: "Target resisted.") too.
// Client VA 0x10012B05.
#define SIG_CHAT_LINE "Gamecode.dll", "B8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 83 EC 28 53 56 FF 15 ?? ?? ?? ?? FF 75 0C 33 DB 8D 4D CC 8B F0 C7 45 E0 0F 00 00 00 89 5D DC 88 5D CC E8 ?? ?? ?? ?? 8D 86 7C 01 00 00"

// GUI.dll: nametag Indicator builder, void __thiscall (Indicator* ecx), no args. Renders the
// name/org text into a SpriteInfo_t and makes the VisualSprite_t at Indicator+0x18.
// Client VA 0x10024E14.
#define SIG_NAMETAG_BUILD "GUI.dll", "B8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 81 EC E0 00 00 00 53 56 57 8B F9 8B 77 18"

// GUI.dll: in PFMapGroundRenderer_c's dungeon room loop (client 0x10046E28), the call that draws one
// room tile: mov ecx,ebx / ... / call 0x10046871 (the E8 at +8; __thiscall(viewport, RTexture_t*,
// uv rect*, screen rect*, ARGB), ret 0x14) / mov ecx,edi / call [RTexture_t::ReleaseRTexture].
// Client VA 0x10047167.
#define SIG_PFMAP_ROOM_TILE "GUI.dll", "8B CB D8 65 9C D9 5D 9C E8 ?? ?? ?? ?? 8B CF FF 15 ?? ?? ?? ?? 8D 4D 90 C6 45 FC 03"

// GUI.dll: MapData_c's getter (client 0x1002C8AA; the singleton is made by ControlCenterModule_c's
// InitialiseMessage): push ecx / mov eax,[g_mapData] / test eax,eax / jnz / push 0x130 (its size) / call new.
// The global's address is at +2. Client VA 0x1002C8B4.
#define SIG_MAPDATA_GET "GUI.dll", "51 A1 ?? ?? ?? ?? 85 C0 75 26 68 30 01 00 00 E8"

// GUI.dll: nametag Indicator per-frame update, int (Indicator* ecx); 0 = delete the tag.
// Positions the sprite at N3Msg_GetIndicatorPosition.
// Client VA 0x10024D5B.
#define SIG_NAMETAG_UPDATE "GUI.dll", "55 8B EC 83 EC 24 D9 EE 83 65 F4 00 83 65 F8 00 D9 55 E8 53 D9 55 EC 56"

// GUI.dll: the key-binding manager's getter (client 0x10018B7C; the KeyBindings DValue's owner, "Provider"
// hashes per input): mov eax,SEH / call / push ecx / mov eax,[g_bindings] / test eax,eax / jnz / push 0x28 (its
// size) / call new. The global's address is at +12. The manager: +0x14 the head of a std::map<int input,
// std::vector<uint32 provider>> (VS2010 tree nodes: left, parent, right, key +0x0C, vector +0x10/+0x14,
// colour +0x1C, isnil +0x1D). A provider is boost hash_combine of a command name ("SHORTCUT_BAR_<bar>_<slot>",
// "SHORTUCT_BAR_ACTIVE_<slot>"); an input is InputConfig_t's method id (0x6C..0x75 = 1..0) | 0x20000 shift,
// 0x40000 ctrl, 0x80000 alt.
#define SIG_KEYBIND_MANAGER "GUI.dll", "B8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 51 A1 ?? ?? ?? ?? 85 C0 75 23 6A 28 E8"

// GUI.dll: the Friends window's "Befriend", __thiscall(FriendListNode_c*): the chat connection's getter (the E8 at +7;
// 0x1002BAE5, its +0x30 = the ppj::Client_c, null without a connection), then 0x28 "ID" with one byte of 1 for the
// character at the node's +0x28, sent with the E8 at +0x29: void __thiscall(client, uint32_t instance, const uint8_t*
// data, int length), ret 0xC (0x1016C91A). Client VA 0x100A6940.
#define SIG_BEFRIEND "GUI.dll", "55 8B EC 51 56 8B F1 E8 ?? ?? ?? ?? 83 78 30 00 74 1C C6 45 FF 01 E8 ?? ?? ?? ?? 8B 40 30 6A 01 8D 4D FF 51 FF 76 28 8B C8 E8"

// GUI.dll: a chat group's send, void __thiscall(ChatGroup* ecx, int window, const std::string* text, int mode,
// const TextMacro_t* macro), ret 0x10 - what the chat window and /whisper, /shout, /me (0x1009CAF6) call.
// mode 0 say, 1 whisper, 2 shout, 3 /me. The group: +0x28 its name, +0x48 / +0x4C its id (0x40000002, 0 =
// vicinity), +0x54 available (else it prints "Chat group %s is currently not available." to `window`).
// TextMacro_t (0x40): two dwords, two std::strings (+0x08, +0x24). Client VA 0x10085538.
#define SIG_CHAT_SEND "GUI.dll", "B8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 81 EC 04 01 00 00 53 56 8B F1 33"

// GUI.dll: in the /whisper /shout /me handler (0x1009CAF6): call <chat group controller getter> / mov ecx,eax /
// call <its group lookup> / push ebx / push 1 / lea ecx,[ebp-0xBC]. The getter (the E8 at +0; 0x10083E10)
// returns the controller singleton: +0x1C a std::map<std::string, ChatGroup*> (head node +0x20; VS2010 nodes:
// left, parent, right, key +0x0C, group +0x28, isnil +0x2D). Client VA 0x1009CC2F.
#define SIG_CHAT_GROUPS "GUI.dll", "E8 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? 53 6A 01 8D 8D 44"

// GUI.dll: a chat window's line printer, void __thiscall(ChatWindowNode*, const std::string* html, int colour),
// ret 8: system / info lines ("<div><font color=..>text</font></div>" into the window). Client VA 0x1009B37F.
#define SIG_CHAT_PRINT "GUI.dll", "B8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 83 EC 70 53 56 57 8B F1 68"

// GUI.dll: a chat window's group-message printer, void __thiscall(ChatWindowNode*, ChatGroup* group, int,
// const std::string* sender, const std::string* text, int mode, int colour, int flags), ret 0x1C.
// Client VA 0x1009B4CF.
#define SIG_CHAT_GROUP_PRINT "GUI.dll", "B8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 81 EC 04 03"

// GUI.dll: the chat window's command line, __thiscall(CommandInterpreter*, context, const std::string* line), ret 8:
// a line starting with '/' is looked up among the registered commands (else the game prints its "unknown command"
// text, LDB 0x2711) and run; returns 1 when the line was a command. Client VA 0x100A39E5.
#define SIG_CHAT_COMMAND "GUI.dll", "B8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 81 EC 84 00 00 00 53 56 33"

// GUI.dll: DockableView_c's constructor, __thiscall(View* self, const Rect*, const String* identity, const String* title,
// unsigned resizeMask, unsigned flags), ret 0x14: a View with the identity at +0x130, the title (its tab's) at +0x168,
// the dock area's name at +0x184. The game's windows are these (MissionSelectionView_c: "missionselection_window",
// "Missions", 5, 0). No pure virtuals: a plain one is a whole view. Client VA 0x10038B47.
#define SIG_DOCKABLE_VIEW_CTOR "GUI.dll", "B8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 51 56 57 FF 75 18 8B F1 FF 75 14 89 75 F0 FF 75 10 FF 75 08"

// GUI.dll: DockableView_c's dock, __thiscall(DockableView_c*, const Message* config, const std::string* dockName, bool
// place), ret 0xC: the dock area named (config's "DockableViewDockName" over dockName; empty: the first free
// "DockArea<n>") is found or made - a window, saved per character in Prefs/<account>/Char<id>/DockAreas/<name>.xml
// with its frame and pin (fade) state - and the view put in it. Client VA 0x10038C98.
#define SIG_DOCKABLE_VIEW_DOCK "GUI.dll", "B8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 83 EC 44 53 56 57 6A"

// GUI.dll: ShortcutBarView_c's row setter, void __thiscall(ShortcutBarView_c*, int row), ret 4: scrolls its
// MultiListView_c (+0x1D8) to the row and sets the row spinner (+0x1D4, row at +0x130). Client VA 0x100D85FB.
#define SIG_SHORTCUT_ROW "GUI.dll", "55 8B EC 83 EC 0C 53 56 57 8B F9 83 BF 2C 01 00 00 00 8B 8F D8 01 00 00 8B 99 A0 02 00 00"

// GUI.dll: inside InfoView_c's Back button handler (client 0x100ED627): the globals of the list of pages Back and
// Forward go through - the page shown (0x10276618), the list's end node (0x1027660C) - and GUI.dll's own
// std::string::assign(const std::string&, size_t, size_t). Client VA 0x100ED62D.
#define SIG_INFO_BACK "GUI.dll", "83 3D ?? ?? ?? ?? 00 57 8B F9 0F 84 ?? ?? ?? ?? A1 ?? ?? ?? ?? 8B 0D ?? ?? ?? ?? 3B 01 0F 84 ?? ?? ?? ?? 83 BF BC 01 00 00 00 53 56 74 ?? 3B C1 74 ?? 8B 8F BC 01 00 00 8B 99 C8 01 00 00 8D 70 08 8D 45 F8 50 8B CB E8 ?? ?? ?? ?? D9 40 04 51 D9 E0 51 D9 5C 24 04 8D 4D F0 D9 EE D9 1C 24 FF 15 ?? ?? ?? ?? 50 8B CB E8 ?? ?? ?? ?? 89 46 38 A1 ?? ?? ?? ?? 8B 40 04 6A FF A3 ?? ?? ?? ?? 6A 00 83 C0 08 50 8D 8F A0 01 00 00 E8 ?? ?? ?? ??"
constexpr int kInfoBackPage = 0x11, kInfoBackPages = 0x17, kInfoBackAssign = 0x8B;
