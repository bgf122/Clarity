# Changelog

Each release's section here becomes its notes on GitHub and in AoForge.

## 0.1.43

### Item Search
- **Start typing right away.** The search field has the keyboard as soon as the window opens, with **Alt+S** or `/items`.

### Damage Meter
- **The session's timer runs all the time,** not just in combat. It starts at the first hit and stops only while you're logged out. DPM still counts only the time spent fighting, so it doesn't drop between fights.
- **A player's damage is posted with their name,** such as "Doc's session damage" instead of "One player's session damage".

## 0.1.42

### Item Search (new)
- **Find any item in the game by its name.** Press **Alt+S** or type `/items`, and type a part of the name or the item's id. Each item shows its icon, its rarity's colour and the quality levels it comes in.
- **Click an item** to see it in the game's own item window.
- You can change the key in `Clarity.ini`, under `[Interface]` (`ItemSearchKey`).

### Quality level slider (new)
- **See an item at any quality level.** The game's item window has a slider for items that come in more than one, whether you opened it from the search, your inventory or a link in chat. Drag it, use **−** / **+**, or turn the mouse wheel over it.
- **Items that change their name are one item on the slider.** The NCU memories go from "2 - 3 NCU Memory" at QL 1 to "64 NCU Memory" at QL 200, with marks where the name changes.

### Minimap
- **Smoother ways to the lifts.** The dashed lines are a little thicker, with round ends and soft bends instead of hard corners.
- **They keep off the walls.** Where there's room, the lines run a little way out from the walls instead of right on top of them, and go through the middle of doors and narrow passages.

## 0.1.41

### Floating Combat Text
- **"Resisted" and "Countered"** show over your target when it resists or counters your nano. "Countered" shows over you when you counter one.
- **Nano someone gives you shows once.** It used to show the same number twice.

### Windows
- **Clarity's windows open where you left them.** If you had put another window, such as your inventory, in the damage meter's window as a tab, the meter kept opening in there even after you dragged it out. The same goes for Friends, Missing Buff Alert, Mission Reward and `/clarity`.
- **Closing one of them no longer closes the windows tabbed with it.**

### Minimap
- The walls worked out from the rooms' shapes are gone, as they didn't work well. Rooms are outlined by their floor, all in the same brightness, and the dashed ways follow the same outlines.

## 0.1.40

### Raid Frames (new)
- **Your whole raid at a glance.** While you're in a raid, everyone is shown in a column per team, with their profession, health and nano. The leader's name is in gold, and anyone too far away for the game to know their health is grey.
- **Click someone to target them.**
- **Make the box the size you like.** Drag it to move it, or drag its corner to set the width. The teams fill the width, and the rest go on in rows below.
- **For the raid leader:** drag someone to another team, or right-click them to make them leader or kick them.
- On by default. **Alt+R** hides and shows them, and size and lock are in Options > Clarity > Raid Frames. Type `/raidframes test` for a made-up raid to place them with.

### Minimap
- **A new look: only lines.** It's square, with no frame and no background, so you see the world through it.
- **It only shows indoors**, and it no longer replaces anything: the game's own map, map button and compass stay as they are.
- **Rooms always have their full outline**, also around parts you can't reach. Those are a little dimmer.
- A gold pointer at the edge shows the way to your mission.
- The zoom buttons only show while the mouse is over the map.

### Hotkeys (new)
- **Alt+M** minimap, **Alt+R** raid frames, **Alt+D** damage meter, **Alt+F** friends. You can change them in `Clarity.ini`, under `[Interface]`.
- **What you turn on or off is remembered** for each character. The damage meter and friends windows open again at login if you left them open.

### Nameplates
- **Drawn 3 to 5 times faster**, so there's no more hitch when a group comes into view or you switch targets. They look the same as before.
- Modern plates show a character's new level as soon as they level up.

### Buff Frame
- A buff in its last second no longer jumps to the front of the row. It stays last until it's gone.

## 0.1.39

### Friends (new)
- **One friends list for all your characters.** Type `/friends` to open it, and again to close it.
- **See level, profession and zone.** Friends who are online come first, and their zone updates as they move around. Offline friends show their level and profession.
- **Add friends from your other characters.** Those missing on the character you're playing are at the bottom, with the name of the character who has them and an **Add** button. Clarity never adds anyone by itself.
- Log in once on each character with Clarity to get its friends into the list.

### Other
- With two or more games running from the same folder, each one now has its own log file (`Clarity.log`, `Clarity-2.log` and so on) instead of writing over each other's.

## 0.1.38

### Damage Meter
- **History**: a new tab with your last 100 fights, newest first. Each shows when it started, its main target, damage, DPM and how long it lasted. Click a fight to see who did what in it, and **Post** it like any other. **Reset** clears the list too.
- **A new look for posted reports.** The table behind the link has straight columns, each player's profession icon, and the top player in gold. DPM comes first, then damage, then share.
- **Everyone is listed.** A big raid's report goes on over several lines in chat, a page each, instead of leaving people out.
- The weapon makers' adverts at the end of posts are gone.

## 0.1.37

### Minimap
- **Every room on your floor is outlined**, also the ones you haven't been in yet.
- **Closed-off areas no longer look like floor.** The inside of rock and thick walls is left out, and thin walls inside a room are drawn too. A wall only shows where there's no way through: anything you can get over, such as a statue or a rock, is floor.
- The dashed lines go by the same walls.
- **Smaller lift badges**, and the boss lift has the crosshair from its button instead of a crown.
- **Your arrow has a black outline**, so it's easier to see.

## 0.1.36

### Minimap
- **Rooms have walls.** Indoors, every room on the minimap is outlined, with gaps where the doors are.
- **Lifts are marked in missions**: a badge with an arrow for up or down, and a red crown for a boss lift.
- **The shortest way is drawn as dashed lines.** Teal leads onward: the lift that goes the same way as the one on the first floor, or the boss lift if there isn't one. Amber leads back: the other lift, or on the first floor the way out.
- Clarity remembers which way is onward if you relog inside a mission.
- Missions with only one floor have no lifts, so no lines are drawn there.

## 0.1.35

### Damage Meter
- **Post is now one short line** instead of a wall of numbers: the total damage, the total DPM and the time spent fighting.
- **Click the start of the line for the whole table**: everyone's share and damage, or what one player did it with. It opens in the game's own info window, so your team doesn't need Clarity to read it.
- **Every post ends with a word from a random Rubi-Ka weapon maker.** BigBurger Inc. accepts no liability for the above.

## 0.1.34

### Damage Meter (new)
- **Type `/dd`** to see who deals how much: you and everyone in your team or raid, with their damage, damage per minute (DPM) and share. Type it again to close the window.
  - **Fight** shows the current or last fight, **Session** everything since you logged in. **Reset**, or `/dd reset`, starts over.
  - **Click a name** to see what they did it with: regular hits and how many were critical, special attacks, nanos and shields.
  - **Post** sends what the window shows to Vicinity, Team or Raid chat as one line.
  - **Pets count for their owner.** A teammate's pet is left out if the server doesn't say whose it is.
- **Some hits are missing for other players.** The server sends some attacks without saying who dealt them, so a teammate's damage can show lower than it is. Your own is complete.

### Loot options in the team window (new)
- **The team's loot rule is in the team window**, under the members: FFA, Leader, Alpha or Roll, and which rarities to roll for. Only the leader can set them; everyone in the team sees the rule in use if one of their chat windows shows Team Loot Messages.
- **Auto-pass**: pick a rarity, and Clarity passes for you on items of that rarity and every lower one. It's off until you pick one.
- On by default: Options > Clarity > Misc, or `/clarity`.

### Team Loot Popup
- **Item names are in the game's own rarity colour**, in the popup and in Loot Rolls.

## 0.1.33

### Loot Rolls
- **Keeps every roll since you started the game**, not just the last 10, even after switching characters. Scroll back through them with the mouse wheel.
- **Smaller**: the list is shorter, and the part that doesn't fit is hidden and scrolls smoothly, instead of the list growing to fit whole results.

## 0.1.32

### Loot Rolls
- **No longer opens by itself** when a roll ends. Type `/lootroll` to open it, and `/lootroll` again or its X to close it.
- **No longer grows taller than the screen**: it stops at a set height, and when your last 10 rolls don't fit, scroll them with the mouse wheel. A bar on its right shows where you are.

## 0.1.31

### Fixes
- **Settings are per character again.** Since 0.1.28 every character used the client folder's Clarity.ini, so a change on one character showed up on all of them. Each character now has its own settings back, as they were before 0.1.28; anything you changed since then may need setting again on that character.

## 0.1.30

### Team Loot Popup
- **Item icons sit in your GUI's own inventory slot**, so the game no longer shows through around them.
- **The time left is no longer written next to the bar**; the bar is longer instead.
- **No more stutter** when you move the mouse over Need, Greed or Pass, or over the Loot Rolls list's X.

### Minimap
- **The planet map is gone from the minimap**: no more layers button, and + / − always zoom the local map. The Advanced Mission Terminal's planet map is unchanged.

## 0.1.29

### Fixes
- **The Team Loot Popup and the Loot Rolls list now keep each character's own spot.** After switching characters without restarting the game, they used to stay where the first character had them.

## 0.1.28

### Team Loot Popup (new)
- **Need, Greed or Pass in a popup** when your team rolls for loot (Project Rubi-Ka's `.team loot roll`), as in WoW. On by default: Options > Clarity > Misc.
  - **Each item gets its own row**: the item and its QL, a bar counting down the time left, and the choices: two dice for **Need**, a stack of credits for **Greed** and a red "no" sign for **Pass**. Click one and it's sent, and the row goes away.
  - **NODROP items you win** come up the same way, with **Take**, **Release** and **Forfeit**.
  - **Drag a row's frame** to move the popup. It remembers where you put it.
- **Loot Rolls**: who won each item and everyone's rolls, newest first, with the winner ticked.
  - It opens when a roll ends and closes by itself 20 seconds later, unless your mouse is over it.
  - **Type `/lootroll`** to see your last 10 rolls. Drag it where you like, and close it with its X.

### Clarity window (new)
- **Type `/clarity`** for a window listing every Clarity feature, each with a switch to turn it on or off, plus Clarity's chat commands and keys. The switches are the same settings as Options > Clarity.

## 0.1.27

### Settings per character
- **Every Clarity setting is now kept for each character**: the options, where you've put your frames, the minimap, the action bars, the buff frame and the timer bars, whether the minimap and buff frame are shown, and the mission map's layer and window size. Log in on another character and its own settings come back, and the Clarity options show them.
  - **Nothing to redo:** each character starts from the settings you have now, and only changes when you change something on that character.
  - Each character's settings are in its own `Clarity.ini` in the game's prefs folder (`Prefs/<account>/Char<id>/`). The `Clarity.ini` in the client folder gives the settings a character hasn't changed yet.
  - **Playing two characters at once** no longer mixes up their settings.
- **Editing `Clarity.ini` by hand** while the game runs now also updates the Clarity options window.

## 0.1.26

### Fixes
- **Fixed a crash when logging back in** after logging out to the character list.
- **Clarity.log from the last session is kept** as `Clarity.log.old`, so after a crash the log isn't lost when you start the game again.

## 0.1.25

### Missing Buff Alert
- **Combat only:** each buff in the `/auras` window now has a **Combat** box next to **Me** and **Target**. Tick it and that buff's alert only shows while you're in combat, so you aren't nagged about fight buffs while you're out of combat.
  - You're in combat while you're fighting, or while something near you is fighting you.
  - **You** boxes stay up a few seconds after a fight ends, so they don't flash up between one kill and the next pull. **Target** boxes go as soon as the fight ends.

## 0.1.24

### Missing Buff Alert (new)
- **An icon pops up when a buff you want isn't running** on you or on your target, as WeakAuras does. On by default; set it up in Options > Clarity > Buffs.
  - **Type `/auras`** to pick what to watch: the nano lines of the nanos you know, by school, each with a **Me** and a **Target** box.
  - **Any nano of the line counts**, so a different level of the same buff, or Composite Attribute Boost for the General ... Buff lines, clears the alert.
  - **Each buff has its own box**: its icon with **You**, **Target** or **Both** under it. A box gently pulses while its buff is missing.
  - **Place each box yourself**: unlock the alert (Options > Clarity > Buffs, or **Lock Alert** in the `/auras` window's **i** menu) and every watched buff's box shows so you can drag it. Lock it again when you're done.
  - **Size** sets how big the boxes are.
  - **Per character:** what you watch, where the boxes are and the alert's settings are kept for each character, so each one has its own.
- **The `/auras` window** is a normal game window: it remembers where you put it and its size, and you can resize it to show more lines.

## 0.1.23

### Advanced Mission Terminal Layout (new)
- **The mission terminal's window laid out anew**, on by default: Options > Clarity > Misc.
  - **Mission cards** in place of the icon grid: the mission type's icon, the title, each reward with its icon and name, and the cash and XP. Click a card to select the mission. **Shift-click** it for the mission's info, or shift-click a reward for the item's.
  - **A planet map** on the right with the offered missions as numbered badges, 1 to 5 in the list's order. The selected one has a gold outline, and clicking a badge selects that mission.
    - Selecting a mission centres the map on it. New missions are fitted so you see them all.
    - **− / +** step through the map's levels and the **mouse wheel** zooms. Drag to move the map. The level you pick is kept.
  - **The window keeps the size you give it** the next time you open it.
- **Chosen reward** (Project Rubi-Ka's `.mishroll`): a row under the mission list shows the item you've chosen, its QL and the cost a roll.
  - **Choose…** opens the Mission Reward window: type the item's id and, if you like, the QL, then **Choose reward**. The server's answer shows right there, and the window remembers where you put it.
  - **Clear** goes back to random rewards.

### Action Bars
- **Show XP Bar** and **Show Alien XP Bar** are now separate options, so you can show either one, both or neither in the frame.

### Fixes
- **Hiding the interface** (Ctrl+Shift+U) no longer crashes the game without ao-vk.
- **Closing the game with Alt+F4** no longer ends with the game saying it crashed.

## 0.1.22

### Buff Frame
- **The next nano to end is now last.** Nanos are sorted with the longest time left first, so the one about to run out sits at the end of its row. Nanos with no end come first.
- **Ending nanos pulse.** With under 10 seconds left, a nano slowly fades down and back up, like the blink in the game's NCU window, but gentler.
- **No nano is left out any more.** When your buffs filled the frame, debuffs below them could go missing; the frame now grows down to fit every row.

## 0.1.21

### Fixes
- **Action Bars:** a vertical bar is shown whole again; its slots and hotkeys stopped after the sixth slot.
- **Buff Frame:** debuffs with the game's default nano icon showed it twice side by side; they now show it once, with the time left, like every other nano.

## 0.1.20

### Action Bars (new)
- **The game's shortcut bars in Clarity's look**, off by default: Options > Clarity > Action Bars.
  - The first bars sit side by side in one frame, with your **XP and alien XP bars** across its top; the rest float on their own. The game's own XP bars are hidden while these are on.
  - **Hotkeys** show on every slot.
  - **Page controls** beside each bar in the frame: up goes to the next row. The **mouse wheel** works the same way over any bar.
  - **Hide Empty Slots** keeps the bar tidy; every slot shows again while you drag something, so there's somewhere to drop it.
  - Everything a slot does still works as in the game: drag and drop, use, cooldowns, tooltips.

### Buff Frame (new)
- **Your running nanos as icons** in place of the game's NCU window, off by default: Options > Clarity > Buffs.
  - Buffs first, then debuffs on their own row, each sorted by time left, with the **time left** under every icon.
  - **Borders in the game's colours** for each kind: self, team, friendly or hostile.
  - **Hover** for the same text as the NCU window, and it counts down while you hover.
  - **Right-click** a buff to cancel it. **Shift-click** any nano to open its description.
  - Unlocked, drag it to move it and drag its corner to resize it. **Fill From the Right** and **Opacity** are on the Buffs page. The game's NCU button shows and hides it.

### Smoother
- **Less stutter when you change targets.** Nameplates are no longer drawn again from scratch each time the game rebuilds them, and the target frames only redraw the health bar when health changes.

### Fixes
- **Tooltips under hidden windows:** the game's compass (hidden by the minimap) and the game's own bars (hidden by Clarity's frames) kept every tooltip from showing where they would be. They no longer get in the way.
- **Minimap:** no longer drawn over other windows.

## 0.1.19

### Frames
- **Your level** shows in teal before your name.
- **Attack rating and Melee/ma AC** under your nano bar, in the colours of the game's Stats window.
  - **All your armour classes:** rest the mouse on the Melee/ma AC line and a small box lists all eight.
- **Your health and nano bars** have the same shading as the bars in the game's Stats window.
- **A cleaner look:** the silver outer border is gone from every frame, there is less empty space inside them, and the fine stripes in the bars are gone.
- **Targets with no health** (objects, corpses) get a slim frame under their name instead of an empty bar.

### Floating Combat Text
- **Fixed:** nano that other players gained showed up as floating text, as if you had gained it.

### Minimap
- **New frame:** the silver rim is gone. The ring is thicker, and the compass letters, buttons and markers sit on it.
- **The game's compass** is hidden while the minimap is on, and comes back when you turn the minimap off.
- **Dungeons on your planet map:** some planet maps draw dungeons too (Saavick's map has Temple of Three Winds, Smugglers Den, Camelot Castle and more). In those, the minimap switches to the planet layer by itself. The layers button switches back for that visit.

## 0.1.18

### Minimap
- **Turret cones:** turrets show the red cone of what they cover, as on the game's own map, instead of a small arrow.
- **Your selected target's arrow** now shows on every floor of a dungeon, as on the game's map.

## 0.1.17

### Minimap (new, off by default)
- **A round minimap** in place of the game's local map: Options → Clarity → **Minimap**.
  - It shows what the game's local map shows, at the same scale: dungeon rooms, the ground outdoors, and the game's own markers and arrows, updated as often as the game's.
  - **Compass:** N, E, S and W on the frame, a light marker on the outer rim pointing the way you face, and a gold marker on the inner ring pointing at your mission when it's in the same playfield.
  - **+ / −** zoom from 75% to 150%.
  - **The layers button** switches to the planet map you picked in the game's planet map window. There, + and − step through its levels like the planet map's own zoom. Inside a building or dungeon it shows where you went in.
  - **Moving it:** drag it anywhere. Once it's locked, dragging inside it looks around the map, and a click centres it on you again.
  - **The game's map button and key** show and hide it, the same for all your characters. The game's own local map window stays closed while the minimap is on. The planet map still opens as before.
  - Settings: Enabled, Locked, Size and Opacity.

### Frames
- **Movable timer bars (off by default):** untick **Timer Bars Locked** to drag the game's timer bars (attack, nano, perk, item...) anywhere. While they're unlocked, a gold bar shows where they start, so you can move them without an action running. Lock them again once they're placed.

### Misc
- **Show Alien Mission Layout (off by default):** in alien mission zones the game draws the map's rooms black on the black map. Clarity draws them in a dark green, with or without ao-vk.

## 0.1.16

### Nameplates
- **Styles:** pick **Classic** (the framed plates, default) or **Modern** (the 0.1.14 look: the level beside the name, a health bar with the percentage on every plate, corner brackets on your targets, in Verdana).
- **Modern options:** Background Opacity, Enable Targeting, Show Level, Show Title and Organization, Show Health Bar, Show Own Nameplate, Healthbar Style (Level or Health) and Brightness.
  - They are greyed out while Classic is picked, and go back to their defaults when you pick Classic.
  - **Show Own Nameplate** puts a plate over your own character (not in first person), even with Players switched off.

### Misc
- **New page** in Options → Clarity.
- **Hide Alien Smoke Particles** (on by default): hides the glowing smoke clouds under the alien ships at the ICC Shuttleport, ICC Assembly Hall, Serenity Islands, the Superior Organization HQs and elsewhere. They are very heavy on the graphics card, and none of the game's options remove them. Switching it takes effect at once.

## 0.1.15

### Frames (the bars)
- **New look:** your bars and your targets' bars are now in metal frames, and the options page is called **Frames**.
  - Each name is shown in full above its frame, with a dark outline so it reads on bright ground too.
  - Your health and nano show their amounts, like 9,350 / 12,950. The percentages are gone.
  - Target bars show health only, coloured by the target's level in the game's colours, with as many sections as the game's own target bar for that much health. Target levels are no longer shown.
  - The fight target's frame has a pulsing orange ring.
- **Your nano target's target** is back: a small frame with the name of whoever your nano target is targeting.
- **Smoother:** the light piece that showed health just lost is gone, and health changes no longer redraw the whole frame, which made them lag.
- **Game options:** while the frames are on, the game's Show Nano Target, Show Fight Target and Show Target's Target options are greyed out.
- **Fewer options:** the Frames page has just Enabled, Locked and Size. The size now defaults to 80%. The target frames, the target's-target frame and the amounts are always on.

### Nameplates
- **New look:** the name in a frame like the bars', with the org line under it.
  - Only your nano target's and fight target's plates have a health bar.
  - Your nano target gets a white frame, your fight target an orange one, and gold when it's both.
  - A character attacking you gets a blinking red border.
  - The level is no longer shown.
- **Removed:**
  - The Classic style.
  - The plate over your own character. Targeting yourself still shows one.
  - The health bar colour choices. Bars always use the game's colours by level.
  - The background and font settings.
- **Always on now:** clicking a plate to select that character, and showing titles and orgs.
- **Simpler options:** Enabled; Size, Minimum Size, Maximum Size, Opacity and Target Nameplate Size; Overlapping nameplates; and a Nameplates group with Players, NPCs and Monsters, and Pets.

### Options
- Each Clarity page now shows just its name at the top, and the on/off switches are called **Enabled**.
- Only the Floating Combat Text page keeps the Default / Custom choice.

## 0.1.14

### Bars
- **Click to target:** while the bars are locked, click any bar to make that character your nano target. Clicking your own bar targets you.
  - While the bars are unlocked, clicking and dragging still moves them.
- **Your fight target's target:** the small target's-target bar now follows your fight target instead of your nano target. It's hidden while you have no fight target.

### Nameplates
- **Target plates up to 80 m:** the nameplates of your nano target and fight target are hidden once they're more than 80 m away.

## 0.1.13

### Bars
- **Your target's target:** a small bar for whoever your nano target is targeting, which can be you.
  - It shows its level, name and health like the other target bars.
  - You can drag it anywhere.
  - Turn it on or off with "Bar for your nano target's target" in Options > Clarity > Bars.

### Nameplates
- **Smoother in raids:** each nameplate's health bar is updated at most ten times a second, so many characters losing health at once no longer costs frames.

## 0.1.12

### New: health, nano and target bars
Clarity can now show its own bars in place of the game's. They're off until you turn them on in **Options > Clarity > Bars**.
- **Your bars:** health over nano, in your interface skin's colours, with health in a deeper red.
  - Health you just lost shows as a lighter piece that holds a moment, then shrinks away.
- **Fight target:** its own bar, with a slowly pulsing orange outline so you always know who you're fighting.
- **Nano target:** a bar of its own.
  - While you have a fight target, it's a little smaller and sits apart.
  - When you don't, it takes the fight target's place at full size.
- **Names and levels:** above each target bar, coloured by how its level compares to yours, as the game rates it.
- **Numbers:** each bar shows the amount, the percent, or both. Very large amounts are shortened, for example 1.0B.
- **Moving them:** drag any bar where you want it. It stays there next time.
- **The game's bars:** they're hidden while Clarity's are on, and come back when you turn Clarity's off.
- **Settings:** a new **Bars** page in Options > Clarity. You can turn the bars on or off, pick the numbers, show or hide the target bars, lock the bars in place, turn the lost-health effect on or off, and set the size.

### Nameplates
- **Smoother in big fights:**
  - Health changes on nameplates update much more cheaply than before.
  - The blinking brackets on characters attacking you do too.

## 0.1.11

### Nameplates
- **Classic style** (Options > Clarity > Nameplates > Style): the game's own name tags, drawn sharp at any size.
  - They show the name only, in bold.
  - Your nano target gets teal corners at the top and your fight target red corners at the bottom; one character can have both.
  - Target plates get a thin health bar.
  - They sit and move exactly like the game's tags. Only their size and sharpness differ.
- Names now look as the game shows them:
  - Colours written into a name (for example a pet named in colours) show.
  - PvP-flagged players get `** Name **`. Players the game marks get `= Name =`.
  - The title comes first, on the name line. The second line holds only the org.

## 0.1.10

### Nameplates
- Your nano target's and fight target's plates show through walls, buildings and terrain.
- In front of the camera, they also stay inside the window. A target off the side, top or bottom of the screen keeps its plate at the edge, brackets included.

## 0.1.9

### Combat text
- **Other hit by nano** is back as an option (ShowOtherHitByNano), off by default.
  - It covers nano damage the game sends without saying whose it is.
  - It includes everyone's, so it floods the screen in raids.

## 0.1.8

### Nameplates
- **Health bar colour** has three choices:
  - **Classic**: the game's level colours.
  - **Single colour**: pick the hue with a slider.
  - **By health**: green at full health, yellow at half, red near death.

  The level number follows the bar's colour. A brightness slider goes with it; the default is 90%.

### Options
- Each page of the Clarity tab starts with **Default / Custom**. Choosing Default puts the page's settings back, and changing any setting switches it to Custom.

### Interface
- **Ctrl+Shift+U** hides the game's interface but keeps the nameplates and combat text. Press it again to bring the interface back. The key is `HideUiKey` under `[Interface]` in Clarity.ini.

## 0.1.7

### Nameplates
- Your nano target's and fight target's corner brackets are longer and thicker, with a solid outline.
  - The fight target is orange, so it stands apart from the red "attacking you" brackets.
- Target plates are a little bigger than the others. The slider is "Size of your target's plate" (TargetScale); the default is 110%.
- A faint dark panel behind the level, name and health bar makes plates stand out on bright backgrounds. The slider is "Background behind the plate" (BackgroundOpacity); the default is 10%.
- **Show own nameplate** (ShowSelf, off by default) puts a plate over your own character. It hides in first person.

## 0.1.6

### Nameplates
- Steadier target switching: a plate that just disappeared, such as your old target's, no longer pushes a new plate aside.
- The Devileet vanity pet counts as a pet. `PetFamilies` in Clarity.ini now adds to the built-in list.

### Combat text
- Combat text starts above the target's nameplate instead of on it.

### Options
- The Clarity tab also shows when MerkUI is installed.

## 0.1.5

### Nameplates
- Calmer stacking:
  - Stacked plates stay stacked only while they are close to each other.
  - They move up at most two plate heights, so crowds don't build towers.
  - They settle back faster.

### Combat text
- Special attack, perk and taunt names ("Fling Shot!", "Thunder") are about the game's own size. The size slider is ActionScale; the default is 0.55.

## 0.1.4

### Nameplates
- **New layout:**
  - The full name sits centred over a health bar that stretches with it.
  - The level is in bold to the left, in the bar's colour.
- Plates hide behind walls and terrain, and are drawn over other characters instead of behind them.
- Characters attacking you get slowly blinking red brackets outside the target brackets. Every plate keeps room for both, so plates don't move when a character's role changes.
- Stacked plates stay stacked while close and briefly after parting, and settle back slowly, so moving groups don't make them jump.

### Combat text
- Nano damage from an unknown source is never shown. The `ProcWindowSec` setting is removed.

## 0.1.3

### Nameplates
- Plates hide behind walls like the game's name tags.
- The nameplate `OnTop` setting is removed. Floating combat text keeps its own.

## 0.1.2

### Fixes
- Fixed a crash at the character selection screen when Clarity ran next to other mods, such as MerkUI.

## 0.1.1

### Combat text
- **"Miss"** and **"Evade"** show for missed attacks.
- Heals show in green. Nano gains show in blue: nanopool increases, nano given to you, and nano drains.
- Heals and nano you give show over the person you gave them to.
- Numbers over your own character get -/+ signs (SelfSigns).
- Texts start side by side by their width and rise straight up from where they appeared (DriftPx 0; FollowTarget is off by default).
- Other players' special attack, perk and taunt names are hidden (OthersSpecials).

### Nameplates
- With ao-vk, plates are drawn after its shadows and effects.
- Plates no longer bob with walk and run animations, and overlapping plates keep their order.
- Types you switch off show the game's own tags.
- Your selected and fight targets' plates don't fade beyond the 30 m tag range.

## 0.1.0

The first release:
- floating combat text;
- nameplates;
- a Clarity tab in the game's Options window.
