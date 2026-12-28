# Clarity

Clarity is a UI mod for the Anarchy Online client. It's one DLL (`dinput.dll`) that you drop into the client folder.

## Features
- **Floating combat text.**
  - Large, outlined damage and heal numbers that stay the same size on screen at any distance.
  - Crits pop and shake, and glancing hits are drawn smaller. Special attack, perk and taunt names ("Fling Shot!") are small, about the game's own size.
  - Heals in green, nano in blue; "Miss" when your attack misses and "Evade" when an attack on you misses.
  - "Resisted" and "Countered" over your target when it resists or counters your nano, and "Countered" over you when you counter one.
  - Things the game only puts in chat get numbers too: nano you gain, heals and nano you give, health and nano drains.
  - Numbers on you are signed: -damage taken, +heals and gains.
  - Several hits on one target start side by side and rise straight up from where they happened.
  - Per category, you choose whose numbers you see (yours, your pet's, other players'). Other players' special attack and perk names are hidden, and nano damage with no known source is never shown.
- **Nameplates.**
  - Readable plates over players, NPCs and pets: the name (with its title) in a frame like the bars', and the org under it. Your nano and fight targets' plates also have a health bar, in the game's colours by level.
  - Your selected (nano) target and your fight target get a coloured frame (white, orange, gold when they are the same character), are drawn a little bigger than other plates (adjustable), and stay visible beyond the 30 m tag range, up to 80 m.
  - Characters attacking you get a slowly blinking red border.
  - Two styles: **Classic** (the framed plates above) and **Modern** (the earlier look: the level beside the name, a health bar with the percentage on every plate, corner brackets on your targets, in the game's Verdana). Modern has its own options: background opacity, click to select, level, title and organization, health bar, a plate over your own character, bar colour by level or by health, and brightness.
  - Ctrl+Shift+U hides the game's interface (windows, chat, bars) and keeps the nameplates and combat text, e.g. for screenshots. The key is set in Clarity.ini (`[Interface] HideUiKey`).
  - Overlapping plates are moved apart calmly and keep their order, they don't bob with walking, and you can click a plate to select that character.
  - Like the game's own tags, plates are hidden behind walls and terrain, but not behind other characters.
  - Switch players, NPCs or pets off to get the game's own tags for them.
  - Works with ao-vk: plates are drawn after its shadows and effects.

  ![Nameplates: normal plates, your nano target (white), a fight target attacking you (orange, red border), and a character that is both (gold)](docs/images/nameplates.png)

- **Frames** in place of the game's health, nano and target bars (off by default: Options > Clarity > Frames).
  - Metal frames for you, your fight target and your nano target, each with the name above it in full, readable on bright and dark ground.
  - Your health over your nano, in your interface skin's colours (health a deeper red), with the amounts (e.g. 9,350 / 12,950).
  - Target health bars are coloured by how the target's level compares to yours, in the game's colours, and have as many sections as the game's target bar for that much health. No numbers.
  - Your fight target's frame has a slowly pulsing orange ring. Your nano target's frame is a little smaller while you have a fight target, and takes the fight target's place when you don't.
  - A small frame with the name of whoever your nano target is targeting (which can be you).
  - Drag a frame to move it. Once the frames are locked, click one to make that character your nano target.
  - While the frames are on, the game's own bars are hidden and its Show Nano Target / Show Fight Target / Show Target's Target options are greyed out. Turn the frames off to get them back.
  - Settings: Enabled, Locked and Size.

  ![Frames: your health and nano, the fight target (orange ring), target bars in level colours with more sections for more health, and the nano target's target, on bright and dark ground](docs/images/frames.png)

  The pictures are drawn by Clarity's own code; the names and values in them are examples.

- **Minimap** (off by default: Alt+M, or Options > Clarity > Minimap): the rooms around you as lines over the world, without a frame, a floor or a background. Only indoors; the game's own map and compass stay as they are.
  - The outline of every room on your floor, been in or not, open at the doors.
  - The same markers and arrows as on the game's local map, and a gold pointer at the edge towards your mission.
  - In missions with several floors, badges for the lifts (up, down, boss) and the way out, and the shortest way as dashed lines: teal onward (the lift going the way the first floor's does, or the boss's), amber back (the other lift, or out).
  - **+ / −** zoom from 75% to 150%; they show while the mouse is over the map.
  - Drag it to move it. Once it's locked, dragging inside it looks around, and a click centres it on you again.
  - Settings: Enabled, Locked, Size and Opacity.

- **Raid frames** (on by default: Alt+R, or Options > Clarity > Raid Frames): while you're in a raid, everyone in it, a column a team.
  - Each member's profession, name, health and nano. The leader is in gold, your target has a gold edge, and those too far away for the game to know their health are grey.
  - Click someone to target them. Drag the frames to move them, or the box's corner to set its width: the teams fill it side by side and go on in rows below. Lock them in Options when they're where you want them. `/raidframes test` shows a made-up raid, to place them without one.
  - If you lead the raid: drag someone to another team, or right-click them to make them leader (those in team 1) or kick them, as in the game's raid window. The box then moves by its team headings and edges.

- **Keys**: Alt+M minimap, Alt+R raid frames, Alt+D damage meter, Alt+F friends, Alt+S item search. What you switch on or off stays that way for the character, also after logging out. The keys are set in Clarity.ini (`[Interface]`).

- **Action bars** (off by default: Options > Clarity > Action Bars): the game's shortcut bars in Clarity's look.
  - The game's options still decide how many bars there are, and every slot works as before: drag and drop, use, cooldowns, tooltips.
  - The first bars (Bars in the frame: 1 to 4) sit side by side in one frame, with your XP and alien XP bars across its top. The other bars float on their own.
  - Each slot shows its hotkey. Each bar in the frame has its own page control: the up arrow (or mouse wheel up) goes to the next row.
  - The XP bar and the alien XP bar can each be turned off. The game's own bar of each kind is hidden while the action bars show theirs.
  - Settings: Enabled, Locked, Bars in the frame, Hide Empty Slots, Show Keys, Show XP Bar and Show Alien XP Bar.

- **Buff frame** (off by default: Options > Clarity > Buffs): your running nanos as icons in place of the game's NCU window.
  - Buffs first, then debuffs on a new row, each sorted by time left with the next to end last. The time left is under each icon, and the icon empties as the game's NCU window shows it. Under 10 seconds left a nano pulses.
  - The frame grows down when it needs more rows, so no nano is left out.
  - Each icon's border has the colour the game gives its kind: self, team, friendly or hostile.
  - Hover for the same text as the NCU window, counting down. Right-click a buff to cancel it, shift-click to open its description.
  - Unlocked, drag it to move it and drag its corner to resize it. The game's NCU button shows and hides it.
  - Settings: Enabled, Locked, Opacity and Fill From the Right.
- **Missing buff alert** (on by default: Options > Clarity > Buffs): an icon pops up when a buff you want isn't running on you or on your target.
  - Type `/auras` to pick the nano lines to watch, by school, on you (**Me**) and on your target (**Target**). Any nano of the line counts.
  - Each watched buff has its own box: its icon with **You**, **Target** or **Both** under it, gently pulsing while it's missing.
  - Unlocked (or untick **Lock Alert** in the `/auras` window's **i** menu), every watched buff's box shows so you can drag it into place.
  - What you watch, where the boxes are, and Enabled, Locked and Size are kept per character, in the character's own prefs folder.

- **Movable timer bars** (off by default: untick **Timer Bars Locked** in Options > Clarity > Frames): drag the game's timer bars (attack, nano, perk, item...) where you want them. While they're unlocked, a gold bar shows where they start, so there's always something to drag. Lock them again once they're placed.

- **Hide alien smoke** (Options > Clarity > Misc, on by default): the glowing smoke clouds under the alien ships (ICC Shuttleport, ICC Assembly Hall, Serenity Islands, the Superior Organization HQs and more) are very heavy on the graphics card and none of the game's options remove them. Switching it takes effect at once.

- **Advanced mission terminal layout** (Options > Clarity > Misc, on by default): the mission terminal's window is laid out anew. The offered missions are a list of cards (the mission type's icon, the title, each reward with its icon and name, the cash and XP); click a card to select that mission, shift-click it for the mission's info, or shift-click a reward for the item's. On the right, a planet map shows the missions as round badges numbered 1 to 5, in the list's order (the minimap's buttons' look). The selected mission's badge has a gold outline; clicking a badge selects that mission. Selecting a mission centres the map on it. The **−** / **+** buttons in its corner step through the map's levels; the mouse wheel zooms in and out on the level shown; dragging the map moves it. It uses the planet map you picked in the game's planet map window. Under the list, the **chosen reward** (Project Rubi-Ka's `.mishroll`): the item you've chosen, its QL and the cost a roll, with **Choose…** (a Mission Reward window: type the item's id and, if you like, the QL) and **Clear** (back to random rewards).

- **Loot options in the team window** (Options > Clarity > Misc, on by default): under the members, the team's loot rule (Project Rubi-Ka's `.team loot`): **FFA** (everyone may loot), **Leader**, **Alpha** or **Roll**, and a drop-down with what it rolls for: All, or items of a rarity and every higher one. Only the team's leader can set these; they're greyed out for everyone else. It follows the server's "... set team loot to ..." messages, so everyone in the team sees the rule in use; for that, one of your chat windows has to show the Team Loot Messages channel. Until a rule is set, it shows the server's default: Roll for Exotic items (green) and better. Below them, an **Auto-pass** drop-down (off until you pick something): Clarity passes for you on rolls for items of the rarity you pick and every lower one, without showing them in the Team Loot Popup, which has to be on. An item whose rarity the game doesn't say, such as many quest and social items, still shows for you to choose. The rarities have the game's own names, lowest first: Trash, Normal, Exotic, Quest, Social (`.team loot roll` calls them white, green, blue and purple from Normal up). The two drop-downs show only while the rule is Roll. Point at one to see what it does.

- **Damage meter**: type `/dd` to open it, and again to close it.
  - You and your team or raid, most damage first: each one's damage, DPM (damage per minute) and share. **Fight** shows the current or last fight (a fight ends after 8 seconds without damage), **Session** everything since you logged in. **History** lists your last 100 fights, newest first: when each started, its main target, damage, DPM and how long it lasted. Click one to see who did what in it.
  - Click a name to see what they did it with: regular hits (and how many were critical), each special attack, nanos, damage and reflect shields. **Reset**, or `/dd reset`, empties it.
  - **Post** sends what the window shows to **Vicinity**, **Team** or **Raid** chat as one short line: the total DPM, the total damage and the time. Its first words are a link anyone can click for the whole table with everyone's DPM, damage and share, or what one player did it with. A table too long for one line, such as a raid's, goes on in further lines, a page each. A channel you're not in is greyed out.
  - Pets' damage is their owner's. A teammate's pet is left out if the server doesn't say whose it is.
  - Hits the server sends without saying who dealt them are left out, so another player's damage can show lower than it is. Your own is always complete.
  - It counts while the window is closed too, and doesn't depend on what your chat windows show. The window remembers its size and place per character.

- **Friends**: type `/friends` to open one list with the friends of all your characters, and again to close it.
  - Friends who are online come first, with their level, profession and the zone they're in, which updates as they move. Offline friends show their level and profession.
  - Friends that only your other characters have are at the bottom, with the character who has them. **Add** puts one on the list of the character you're playing. Clarity never adds anyone by itself.
  - A character's friends are known once you've logged in on it with Clarity. They're kept in `ClarityFriends.ini` in the client folder.

- **Item search**: press Alt+S or type `/items` to find any item in the game by its name.
  - Type a part of the name, or several words in any order; an item's id works too. Each item shows its icon, its name in its rarity's colour and the quality levels it comes in.
  - Click an item to see it in the game's own item window.
- **Quality level slider**: the game's item window gets a slider for items that come in more than one quality level, whether you opened it from the search, your inventory or a link in chat.
  - Drag it, use **−** / **+**, or turn the mouse wheel over it for one level at a time. The game's text follows.
  - An item that changes its name with its quality level is one item on the slider: the NCU memories go from "2 - 3 NCU Memory" at QL 1 to "64 NCU Memory" at QL 200. The marks show where the name changes.

- **Show alien mission layout** (Options > Clarity > Misc, off by default): in the alien mission zones the game draws the map's rooms black on the black map. Clarity draws them in green, with or without ao-vk.

- **Settings tab.** The game's Options window gets a **Clarity** tab, and changes apply immediately. Everything is also in `Clarity.ini`: fonts, colours and the finer settings.

## Install
**With [AoForge](https://github.com/bgf122/AoForge) (recommended):** install Clarity from the addon list. AoForge also handles updates and uninstalling.

**By hand:**
1. Download `Clarity-<version>.zip` from [Releases](../../releases).
2. Close the game.
3. Copy `dinput.dll` into the client folder, the one that contains `AnarchyOnline.exe`.
4. Start the game. Clarity creates `Clarity.ini` and `Clarity.log` next to the DLL.

If the folder already has a `dinput.dll` from another mod, don't overwrite it. Clarity and that mod can't both use the name.

## Uninstall
Close the game and delete `dinput.dll`. You can also delete `Clarity.ini` (your settings) and `Clarity.log`.

## Compatibility
- **Works alongside** [AOReloaded](https://github.com/wannabuh/AOReloaded) (`version.dll`) and [ao-vk](https://github.com/wannabuh/ao-vk) (`randy31.dll`).
- **Client updates.** Clarity finds some game functions by their byte patterns. If a client update changes them, the affected features switch themselves off and say so in `Clarity.log`, and the game keeps running normally. A Clarity update fixes that.
- It only loads into `AnarchyOnline.exe`.

## Settings
Open **Options → Clarity** in game, or edit `Clarity.ini` while the game runs: the file is reloaded automatically. The sections are:
- `[FloatingText]`: sizes, timing, outline, which categories are shown, font;
- `[Colors]`: per-colour overrides;
- `[Nameplates]`: on/off, style, sizes, opacity, overlapping, which plates (players, NPCs, pets), and the Modern style's options;
- `[Bars]`: the frames: on/off, locked, size, and where each frame is; the timer bars: locked and where they are;
- `[Effects]`: hiding the alien smoke, other scenery effects by id, the alien mission map's green rooms, and the advanced mission terminal layout;
- `[Interface]`: the keys;
- `[RaidFrames]`: on/off, locked, size, and where they are;
- `[Minimap]`: on/off, locked, size, opacity, zoom, where it is, and the way through the last mission;
- `[ActionBars]`: on/off, locked, how many bars sit in the frame, hiding empty slots, hotkeys, XP bars, and where the frame is;
- `[Buffs]`: on/off, locked, shown, opacity, direction, and where the frame is and how big; the missing buff alert: on/off, locked, size (each character keeps its own, with what it watches and where the boxes are, in `Prefs/<account>/Char<id>/Clarity.ini`).

If something looks wrong, set `Debug=1` under `[FloatingText]` and include `Clarity.log` in your report.

## Building from source
Requirements: Visual Studio 2022 with the C++ workload. The DLL is 32-bit.
```
cmake -S . -B build -G "Visual Studio 17 2022" -A Win32 -DDEPLOY_DIR=<test client folder>
cmake --build build --config Release
```
- `DEPLOY_DIR` is optional. When it's set, the built `dinput.dll` is copied there.
- `python tools/verify_sigs.py <client folder>` checks the byte signatures against a client. It needs `pip install pefile`.
- Pushing a `v*` tag builds a release on GitHub Actions.

## Licence
MIT, see [LICENSE](LICENSE). Clarity includes MinHook; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Clarity is a fan project. It is not affiliated with or endorsed by Funcom. Anarchy Online is a trademark of Funcom.
