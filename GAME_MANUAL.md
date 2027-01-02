# Manifold — Game Manual

## Controls

| Key | Action |
|---|---|
| W / S | Walk forward / backward, at 2 m/s (a brisk walk) |
| Shift (left or right) + W | Run forward, at 4 m/s, while the party has the stamina for it, see [Party](#party). Only the forward part of the movement is faster: walking backward and stepping aside stay at walking speed. Running into a wall, a block or a door at more than 30° from along it slows down to walking speed, also when sliding along it; at a shallower angle, the party slides along it at running speed. Running works on the ground and with noclip, but not while Levitate is in effect, and it slows down in water, see Water below. In the air, the party keeps the speed it had when it left the ground, so a running jump goes farther |
| A / D | Step left / right |
| Left / Right arrow | Turn left / right |
| Up / Down arrow | Look up / down (at most 45° each way) |
| Page Up | Jump, while the party has the stamina for it, see [Party](#party) (0.5 m high under Earth gravity, higher where gravity is weaker). Press again for the next jump. In the air, after a jump or a step off a ledge, the party keeps the horizontal speed and direction it had when it left the ground: the keys don't change them, and turning only turns the view. A wall stops only the part of the movement into it. With noclip or Levitate: fly up. Swimming: swim up, no higher than afloat with the head above water, see Water below |
| Page Down | With noclip or Levitate: fly down. Swimming: swim down, see Water below |
| E | Strike the monster that the center of the view points at with the active character's weapon, up to 2 m away, see [Striking monsters](#striking-monsters). Otherwise, activate what the center of the view points at, up to 2 m away: open a closed door, open or close a door by aiming at one of its dark frames, or open a chest or a bag of items on the floor to see what it holds (see Inventory below). Press again for the next strike or activation |
| Mouse | With mouse look on: turn left / right and look up / down (at most 45° each way, as with the keys), see Mouse look below |
| Left mouse button | Strike the monster at the clicked point of the view, or activate what the point shows, as E does when aiming at it: from the eyes, up to 2 m away. The point can be anywhere in the view, also beyond the 45° that the view can be turned up or down. Each click strikes or activates once. A click on a character of the party, on the portrait or the bars below it, makes that character the active one instead, see [Party](#party). Clicks between the characters, on the spells in effect or between them, and on the bar of mana do nothing, nor do clicks while the console is open or while the debug overlay has the keyboard. While `camera` shows the view from elsewhere, clicks only choose characters. With mouse look on, a click strikes or activates at the center of the view, as E does |
| Tab / Shift+Tab | Make the next / previous character of the party who can act the active one, see [Party](#party). On the inventory, the spellbook and the party screen: select the next / previous tab |
| I | Open or close the inventory of the party and its characters, see Inventory below |
| M | Turn mouse look on or off, see Mouse look below |
| C | Open or close the spellbook, to cast spells, see Spells below |
| P | Open or close the party screen, with the characters' names, which can be changed there, hit points, stamina, armor class and attributes, the party's mana and the spells in effect, see Party below |
| F9 | Load the saved game as it was at the last autosave or exit (`save.json`), see Saving below |
| `/~ (left of 1) | Open or close the console, see [DEBUGGING.md](DEBUGGING.md#console) |
| F3 | Show or hide the debug overlay, see [DEBUGGING.md](DEBUGGING.md#debug-overlay) |
| Escape | Close the console if it is open, otherwise open the game menu, or close it to resume, see Menus below |
| Ctrl+Q | Quit at once, also from the console or a menu. Closing the window does the same |

## Menus

Escape opens the game menu over the darkened game, which is paused while the menu is open: torches, doors and the
portal stand still. It has these items:

- **Resume**: close the menu and go on playing, as Escape does.
- **Quick help**: show the main keys and how to reach the next level, see Quick help below.
- **New game**: start a new game with a random level, which replaces both saves. A layout given with `--layout` is
  used for its first level.
- **Load game**: load the game as it was at the last autosave or exit, as F9 does. It is greyed out if there is no
  `save.json`.
- **Restart last level**: start the saved level again from its start (`save_level_start.json`). `save.json` is
  replaced only by the next autosave or on exit, so until then, Load game undoes it. It is greyed out if there is no
  such save.
- **Exit game**: quit the game, which saves it.

The game starts with a menu on a black screen. When there is a save, it asks whether to **Continue** the saved game
where it was left, to **Restart last level** from its start, to start a **New game**, which replaces both saves once it
is chosen, to see the **Quick help**, or to **Exit game**, which keeps the saves. Without a save, it offers **New
game**, **Quick help** and **Exit game**; the new game is saved only once it is chosen. Escape doesn't leave this menu.
Closing it otherwise, with the `menu` command, also starts the new game and replaces the saves. A save that can't be
read, e.g. one of an older version of the game, isn't offered: its item is greyed out, and if neither save can be read,
the menu is the one without a save, and a new game replaces them.

The **Quick help** lists the main keys: walking, running, stepping aside, turning and looking, jumping, swimming or
levitating up and down, striking monsters and activating things, choosing the next or previous character, the inventory,
the spellbook, the party screen, mouse look and the game menu, and asks to look for the portal of each level, which
leads to the next. Its **Back** button and Escape go back to the menu it was opened from.

Menus are used with the keys or the mouse:

| Key | Action |
|---|---|
| Up / Down | Move to the previous / next item, skipping greyed out ones |
| Enter or Space | Choose the highlighted item |
| Mouse | Pointing at an item highlights it, and clicking it with the left button chooses it |

Once all characters of the party are dead (see Party below), the **Game over** menu pauses the darkened game. It offers
to **Restart last level** from its start, as the game menu does, to start a **New game**, or to **Exit game**. Escape
doesn't leave it. When the game is over, `save.json` is deleted and neither save is written while the party is dead, so
there is no going back to just before the death: F9 and Load game fail, and after Exit game, the start menu greys out
Continue.

The console can be opened over a menu; while it is open, the menu gets no keys or clicks. The `load` command closes
the menus, as Load game does. The debug overlay (F3) can't be used while a menu is open, and isn't shown over the
start menu.

## Screen

A thin white crosshair with a black outline marks the center of the view, where E strikes monsters and activates things.
The mouse pointer shows where a click does; with mouse look on, it is hidden, and a click acts at the crosshair. The
`crosshair` command hides or shows the crosshair.

The spells in effect are listed in the top-right corner, each name in a white box, in the order they were first cast.
A box blinks in the last 10 seconds of its spell. The blue bar in the bottom-right corner shows the party's mana.
Clicks on them, or between the boxes, don't activate what is behind.

Messages to the player are in the top-left corner, the newest at the bottom, each for 10 seconds: why the party can't
run or jump, that a character is too tired to strike or has no weapon equipped, and, in red, that a character died. A
message that comes again while it is still there moves to the bottom. Below them, as long as the party's eyes are under
water and it can't breathe there, another tells how many seconds of breath are left. Clicks go through the messages.

## Mouse look

With mouse look on, the mouse turns the view, as the arrow keys do: moving it left or right turns, and moving it up or
down looks up or down, at most 45° each way. The mouse pointer is hidden and kept in the window, and a left click
strikes or activates what the crosshair points at, as E does. The arrow keys still turn the view too. The click that
gives the game's window the focus back does neither.

M turns mouse look on or off while playing. It starts as the `mouse_look` setting says (on by default, see Settings
below), and M doesn't change the setting, so the next start is as the setting says again. Runs with `--exec` or
`--screenshot` (see the Console section of [DEBUGGING.md](DEBUGGING.md#console)) start with mouse look off, so they
don't take the mouse; M still turns it on.

While a menu, the inventory, the spellbook, the party screen, the console or the debug overlay (F3) is open, mouse look
pauses: the pointer comes back, to be used with them, and the mouse doesn't turn the view. Mouse look goes on again once
they are closed. It also lets the pointer go while the game's window doesn't have the focus.

## Settings

The game reads its settings from two JSON files, if they exist:

1. The game's own `settings.json`, next to the executable in a copy of the game, otherwise in the source tree.
2. The player's `settings.json`, in the same directory as the save (see Saving below): `$XDG_DATA_HOME/manifold/` on
   Linux, by default `~/.local/share/manifold/`, and `%APPDATA%\manifold\` on Windows. A setting given here replaces
   the game's own; settings it doesn't give stay as the game's file has them.

```json
{
  "fullscreen": true,
  "mouse_look": true,
  "mouse_sensitivity": 0.1,
  "autosave": true,
  "autosave_interval": 10
}
```

- `fullscreen`: `true` fills the screen at its current resolution, `false` opens a window of 1600 x 900. The picture
  keeps its aspect ratio of 16:9 and is scaled to the screen, with black bars above and below, or on the sides,
  where the screen's aspect ratio differs. The game's own file sets `true`; without any file, the game runs in a
  window. Runs with `--exec` or `--screenshot` (see the Console section of [DEBUGGING.md](DEBUGGING.md#console))
  always open a window.
- `mouse_look`: `true` starts the game with mouse look on, as without any file, `false` with it off. M turns it on
  or off while playing, see Mouse look above.
- `mouse_sensitivity`: how far mouse look turns the view, in degrees per unit of mouse motion, a number greater than
  0. By default 0.1, so moving the mouse by 900 units turns the view by 90°. The units are those of the mouse, often
  its counts, so the same setting turns more with a mouse of a higher resolution.
- `autosave`: `true` saves the game to `save.json` every `autosave_interval` while playing, `false` only when a
  level starts and when the game quits, see Saving below. By default `true`.
- `autosave_interval`: seconds of play between autosaves, a number greater than 0, by default 10. Time in a menu or
  another screen that pauses the game doesn't count.

Unknown settings are ignored with a warning in the log. A file that isn't valid JSON or has a setting of a wrong
type or value is skipped as a whole, with an error in the log. The settings are read only when the game starts.

## Party

The player leads a party of three characters, who move together. Their portraits are in the bottom-left corner of the
screen, with a thin red bar below each that shows how many of the character's hit points are left, and a green one below
that for its stamina. Each new game chooses the portraits at random, all different, and each character's gender goes
with the portrait. If the game has fewer portraits than characters, the last characters have an empty dark place
instead.

One character is always the active one, who acts for the party. The actions are casting a spell and striking with a
weapon. A white frame around the portrait and its bars shows who it is; at the start of a game, it is the first
character. Tab makes the next character the active one, from left to right and then from the first again, and Shift+Tab
the previous one, so while Shift is held to run, Tab chooses the previous one. With mouse look off, a click on a
character makes that one active. After an action, a character is on cooldown, for 2 seconds of game time after a spell
and for 1 to 2 seconds after a strike, depending on the weapon: the portrait is dimmed, here and on the tabs of the
screens below, and the character can't act. Tab and Shift+Tab pass over characters who are dead or on cooldown, and
clicks don't choose them. An action makes the next character after the one who acted active, as Tab does, or if all
others are dead or on cooldown, the one whose cooldown ends first. The same happens when the active character dies. The
active character and the cooldowns stay as they are in the next level, and are saved.

A character has 100 hit points, those of an ordinary person, and only falls, drowning (see Water below) and monsters
take them away so far. The spell Mass Heal gives some back to the living characters, see [Spells](#spells). Landing
at more than 8.5 m/s, after a fall of more than about 3.7 m, hurts, so dropping from one layer of rooms to the next
(3.3 m) doesn't: the faster the landing, the more, in proportion to its energy beyond that speed. A fall of 6.6 m takes
about 23 hit points, one of 10 m about 50, and one of 16.5 m about 100. Each character gets its own share, up to 30%
more or less than that, so a fall may kill one and spare another. Only the vertical speed counts, so a running jump
hurts no more than a standing one (though a jump lands faster than a step off the same ledge), and weaker gravity
makes the same fall gentler. Flying down with Levitate doesn't hurt, but a fall after it ends in the air does. The
screen turns red for a moment when a landing hurts, the more the worse the damage, counted in full also when it is
more than the hit points left.

A character has 100 stamina, which comes back at 1 per second while the game isn't paused. Running uses up 2 per second,
so the party loses 1 per second and can run for 100 seconds at a stretch. A jump takes 3 at once, but the time in the
air nothing, also after a run. Swimming uses up 1 per second, so the stamina stays as it is, and floating in the water
without moving 0.5. With the eyes under water, holding the breath uses up 1 more, unless the spell Waterbreathing is in
effect, so the party loses 1 per second swimming there and 0.5 floating, and drowning takes as much stamina as hit
points on top of that. All characters move together, so all who are alive lose the same. Once a living character has no
stamina left, the party stops running and walks on, and it can't start to run while a living character has less than 10;
with the keys still held, it runs again as soon as each has that much. A message in the top-left corner of the screen
says so for 10 seconds, each time the party fails to run. The party can't jump either while a living character has less
than 10, even in the middle of a run, and a similar message says so. Striking with a weapon takes 1.25 to 2.5 at once,
only from the character who strikes, who can't strike with less, see [Striking monsters](#striking-monsters). Walking,
and flying with noclip or, above water, with Levitate cost no stamina.

Monsters, thirty in a room level in groups of one to three, likelier near chests and the exit and none within 20 m of
the start, are skeletons and headless zombies: the monsters of a group are all of one type, and about half of the groups
are zombies. They stand dormant where they are until they notice the party: they hear it within 12 m, if the way to it
isn't more than twice as long, e.g. around a wall, and only half as far through a closed door, and they see it within
40 m, unless a wall or a closed door is in the way. A monster that notices the party, or that the party hurts, wakes
those within 6 m of it, which wake others in turn. Awake monsters walk up to the party, and become dormant again where
they are once the party has been more than 60 m away for 30 seconds. Each one that is close enough to touch the party,
at the same height, attacks it, taking hit points from a random living character: a skeleton 5 to 10 once every
2 seconds, with the sound of a strike, and a zombie 5 to 8 once every 2.5 seconds, with a growl, less what the
character's armor takes of it, see [Inventory](#inventory). The screen turns red for a moment then too, unless the armor
took it all. Walking away is faster than zombies walk, at 1.4 m/s, but only as fast as skeletons, at 2 m/s:
running gets the party away from them. A monster doesn't reach a party that stands on its head or flies above it, but it
walks on the floor under water, so it reaches a party that swims in shallow water. Water slows monsters down in the
proportion that it slows the party's walking: from their speed on dry ground to 60% of it where the water reaches their
shoulders, e.g. from 2 m/s to 1.2 m/s for a skeleton, and no further in deeper water. A monster that the party kills,
with weapons (see below) or Burning Hands (see [Spells](#spells)), is gone, also from the saves made later. Restart last
level brings it back, since it loads the save of the start of the level.

### Striking monsters

E or a left click strikes the monster that the party points at with the weapon that the active character has equipped.
The crosshair, or with mouse look off the clicked point, must be on the monster as it is drawn, unlike for Burning
Hands, which needn't be aimed exactly: a strike between its legs or beside its arm goes past it, but one on its sword
hits it. The monster must be within touch, up to 2 m from the eyes, and nothing, such as a wall, a closed door or a bag
within reach, in front of it there; ramps don't stop a strike, as they don't stop activating things. A strike at a
monster never misses, sounds like that of a skeleton's sword, and makes the monster flash white and roar or groan, as
Burning Hands does.

Each strike deals a random whole number of hit points between the least and the most damage of the weapon. Then the
character is on cooldown, the longer the larger the weapon is, and the next character becomes active, so pressing E
again and again lets the characters strike in turn:

| Weapon | Damage | Cooldown | Damage per second | Stamina |
|---|---|---|---|---|
| Steel dagger | 2 to 6 | 1 s | 4 | 1.25 |
| Steel shortsword | 4 to 8 | 1.2 s | 5 | 1.5 |
| Steel longsword | 6 to 12 | 1.5 s | 6 | 1.875 |
| Steel greatsword | 10 to 18 | 2 s | 7 | 2.5 |

Each strike takes stamina from the character who strikes: 1.25 for each second of the cooldown. A character with less
than that can't strike, and a message in the top-left corner says so. The character stays the active one, so Tab lets
another strike. Since the party runs and jumps only if every living character has the stamina for it, see above, the
strikes of one can keep all from running and jumping.

While the party points at a monster within touch, E and clicks don't open a door or a chest behind it, and do nothing
while no character can act. Only if the active character has no weapon equipped do they open things as if the monster
weren't there, and a message in the top-left corner says why the character can't strike.
What is beside the monster can be opened as usual.

### Death

A character without hit points left is dead: a red message says so, its portrait turns gray, and its stamina falls to 0
and stays there. Nothing brings it back to life yet. Once all characters are dead, the game is over, see the Game over
menu above.

P opens the party screen over the darkened game, which is paused while it is open. On the left is a column of tabs: one
for each character, with its portrait, larger than at the bottom of the screen, gray if the character is dead and dimmed
if it is on cooldown, and below them the Party tab. On the right is what the selected tab tells: the party's mana,
rounded down to whole points as in the spellbook, and a list of the spells in effect with the seconds that they still
last, rounded up, or a character's name, hit points, stamina, armor class (see [Inventory](#inventory)) and attributes.
Each character gets a random name when the party is made. The tab of the active character is selected when the screen
opens. Selecting a tab doesn't change the active character.

The attributes are Strength (STR), Dexterity (DEX), Endurance (END), Intelligence (INT), Personality (PER) and Willpower
(WIL). In a new party, each is from 2 to 6, chosen at random, and they add up to 24 for every character. They have no
effect on the game yet.

On the party screen:

- A click on a tab selects it. Tab selects the next one below, going on at the top after the Party tab, and Shift+Tab
  the previous one.
- The Rename character button, left of the Exit button, opens a dialog to type a new name for the character of the
  selected tab. It is gray for the Party tab.
- I shows the inventory instead, with the same tab selected, see [Inventory](#inventory), and C the spellbook, see
  [Spells](#spells), with the same character selected, or the active one if the Party tab was selected.
- Escape, P or the Exit button closes the party screen.

The dialog starts with the character's name. A name has at most 24 characters, of those on a US keyboard, since the font
has no others, but for ` and ~, whose key opens the console; with a keyboard layout without Latin letters, the keys type
those of a US keyboard, as in the console. Spaces at the ends are left out, and several in a row become one. Left,
Right, Home and End move the cursor, and Backspace and Delete delete the character before and after it. Enter or the
Rename button renames the character, and Escape, the Cancel button or a click outside the dialog keeps the old name.
Restart last level brings back the names that the characters had at the start of the level. A name can't be empty: the
Rename button is gray then.

## Spells

The numbers of this section and of the chests below are those of the game's data files, which can change them, see
[data/README.md](data/README.md).

Each character has a spellbook of their own, with the spells that this character knows and can cast. In a new party,
every character knows Candlelight and Burning Hands. Each of the other spells of the table below, Levitate,
Waterbreathing and Mass Heal, is known by one character, chosen at random, so that each of the three knows one of them.
So far, characters learn others only with the `learn` command of the console.

The party shares its mana: 100 at the start of a game, which is also the most it can have. It regains 1 mana per second,
also while spells are in effect, but not while the game is paused. Each spell costs mana when it is cast. Most spells
then last for a while of game time: 2 minutes for Waterbreathing, 1 minute for the others. Casting a spell that is in
effect starts that time again; the time that was left is not added. Mass Heal and Burning Hands instead take effect at
once, and are never in effect. Casting a spell plays its sound. If the party has less mana than a spell costs, nothing
happens, without a sound.

C opens the spellbook over the darkened game, which is paused while it is open. On the left are the tabs of the
characters, as on the party screen but without the Party tab, with that of the active character selected. The character
of the selected tab, whose name is at the top, casts the spells. Next to the tabs it lists the spells that this
character knows, the simpler ones first (Burning Hands and Candlelight, then the others) and otherwise by name, greyed
out where the party has less mana than they cost; the list scrolls with the mouse wheel when it has more spells than
fit. On the right it tells what the selected spell does, its cost and duration (none for Mass Heal and Burning Hands),
and how long it is still in effect, if it is; text that doesn't fit scrolls with the mouse wheel. Below are the party's
mana, rounded down to whole points, and the Cast and Exit buttons.

- A click on a tab, or Tab and Shift+Tab, selects the character who casts, also one who can't cast now. This doesn't
  change the active character by itself. The selected spell stays selected if that character knows it too.
- A click on a spell, or Up and Down, selects it.
- A double click on a spell, Enter or Space, or the Cast button casts the selected spell and closes the spellbook. The
  caster is then on cooldown, and the next character after the caster becomes active, see [Party](#party).
- The Cast button is greyed out, and nothing is cast, while the party has less mana than the spell costs, or the
  character of the selected tab is dead, on cooldown or knows no spells. In the last three cases, a message below the
  spells says so, with the time left of the cooldown. That time passes only while the game goes on, with the spellbook
  closed.
- I shows the inventory instead, and P the party screen, both with the same character's tab selected.
- Escape, C or the Exit button closes the spellbook without casting.

| Spell | Cost | Effect |
|---|---|---|
| Burning Hands | 10 | At once, deals 35 damage to a monster in front of the party, within touch: up to 2 m from the eyes, as for opening doors, near the center of the view (up to 15° from it, so the spell needn't be aimed exactly), and not behind a wall or a closed door (ramps don't stop it, as they don't stop activating things). Of several such monsters, it hurts the closest. A skeleton has 100 hit points, so three casts kill it; a zombie has 150 and needs five. A hurt monster turns all white for 0.2 seconds, and a skeleton roars, a zombie groans. So does a killed one, which then disappears; while it flashes, it no longer moves, attacks or stands in the way. Without a monster within touch, the spell is cast all the same, and only spends the mana |
| Candlelight | 5 | A warm light at the party's eyes. Without it the party has no light of its own, and sees only by the torches, the portal and the level's ambient light, if any |
| Levitate | 10 | No gravity: Page Up and Page Down fly up and down, and the party floats where it is. Walls, floors, ceilings and closed doors still stop it, unlike noclip. It makes no footsteps. Items can be dropped only with the feet on the floor: fly down onto it first. When the spell ends in the air, the party falls |
| Mass Heal | 20 | At once, each living character of the party gets 5 hit points back, up to its maximum. Dead characters stay dead. It can be cast also when no one is hurt, which only spends the mana |
| Waterbreathing | 10 | The party breathes under water and doesn't drown. It holds no breath there either, which saves the stamina for that, but not for swimming, see [Party](#party), and when the spell ends under water, drowning starts at once. Above water, the breath comes back as usual |

A new game starts without Candlelight. So that the party can see where it is, it starts the first level right beside a
wall, facing along it, with a torch on that wall, either a step ahead or directly to the left or right. The room where
it starts has no ramps and no holes in its floor. The debug layout (`--layout debug`) has no rooms, so the party starts
there as in any other level.

Mana, the spells in effect and the spells that each character knows stay as they are in the next level. The `cast`,
`learn` and `mana` commands of the console cast spells, teach them to characters and set the mana, see the Console
section of [DEBUGGING.md](DEBUGGING.md#console).

## Inventory

The party shares one inventory, and each character has one of their own. All of them are parts of one dimensional
storage, which holds at most 500 kg; what characters have equipped is out of it. Dead characters keep their items, which
can still be moved. I opens the inventory over the darkened game, which is paused while it is open, as with a menu. On
the left are the same tabs as on the party screen, with that of the active character selected when it opens: the tab of
a character shows the character's items, with the party's in a narrower grid on the right, and the Party tab shows the
party's items in one wide grid. At the bottom are weights with their limits: on a character's tab, those of the items
that the character has equipped, of the character's other items, and of the whole storage, and on the Party tab, those
of the party's items and of the whole storage. Weights are in kilograms, shown without the unit. Items of the same kind
are stacked: they share a cell, which shows their number in orange at its bottom right if there are more than one (above
9999 shortened, e.g. 12k for 12345; the line at the bottom has the exact number).

These are the items so far:

- Gems: small and large diamonds, rubies, emeralds, sapphires and amethysts, which chests hold.
- Clothes, breeches, sandals and fingerless gloves; leather armor; and steel armor of chain and of plate, each with a
  piece for the head, chest, arms, legs and feet.
- Steel weapons: a dagger, a shortsword, a longsword and a greatsword.

Each character of a new party has clothes, breeches, sandals and a steel dagger, all equipped. Chests sometimes hold
clothes, leather armor, a steel shortsword or, less often, steel chain armor: about one chest in six has such an item.
Steel plate armor, longswords and greatswords aren't found in levels of rooms yet.

A character can equip clothes, armor and weapons, one item in each of six slots: weapon, head, chest, arms, legs and
feet. Gems can't be equipped. On the character's tab, each item that can be equipped has a checkbox in the upper left
part of its cell, with a green check mark if it is equipped, and a click on it switches it, with the sound of moving an
item. Equipping an item takes off the one in the same slot. Of a stack, one item is equipped. Equipped items stay in the
character's inventory, but don't count towards the weight of the storage; one that is moved away or dropped is no longer
equipped. The equipped items of a character can weigh at most 50 kg: an item that would make them heavier isn't
equipped, and a message at the bottom tells so. An item that is taken off goes back into the storage, so it stays
equipped, again with a message, if the storage has no room for it. This also holds for replacing it with a lighter one,
and for moving it to the party or another character, but it can always be dropped.

Armor protects who has it equipped. Each piece of leather, chain and plate armor has an armor class (AC), which the line
of the selected item shows after its name, e.g. "Leather cuirass, AC 2, weight 4.0"; clothes have none. The armor class
of a character, which the party screen (P) shows as "Armor Class (AC)", is the sum of those of the equipped pieces: 6
for all five pieces of leather, 13 for steel chain and 19 for steel plate. The armor takes a random whole number of hit
points from 0 to that armor class off each attack of a monster on the character, which does nothing if no damage is
left. Armor doesn't help against falls and drowning.

A character strikes monsters with the weapon that is equipped, see [Striking monsters](#striking-monsters). For a
selected weapon, a second line tells the least and the most damage of a strike and the average damage per second of a
character who strikes as often as the weapon allows, e.g. "damage: 2-6 (per second: 4.0)" for a steel dagger.

Items can't be taken from a chest or a bag if the storage would then hold more than 500 kg: a message at the bottom
tells so, the dialog that asks how many items of a stack to move offers only as many as fit, and Take all takes what
fits and leaves the rest. Moving items between the party and its characters doesn't change the weight of the storage, so
it is never refused, but for equipped items.

To give items to a character, move them from the party's grid to the character's on the character's tab, in one of the
ways below. Or select a stack on any tab and click with the right mouse button on another tab, which moves the stack
there, also from one character straight to another; the selected tab stays. While the pointer is over such a tab, the
line of the selected stack says "Right click to move here". A selected stack of the party stays selected when another
tab is selected.

Activating a chest opens its items in a grid on the left, with the party's on the right, each narrower, without tabs:
what is taken goes to the party. What a chest holds is chosen when the level is generated: a wooden chest holds at most
three items, usually one or two, and a golden one at most five, usually two to four, and more valuable ones. Items can
be moved between the two grids, and they stay where they were put while the party is in the level. A level that starts
again, e.g. after loading, has its chests full again. Items moved to the other grid join the stack of their kind there,
or start a new stack at its end. Each move to the other grid makes a sound, and Take all makes one for all items.

The Drop items button, below the items of the selected tab, drops them on the floor, the party's on the Party tab and
the character's on the tab of a character: it shows these items next to those of a bag on the floor, titled "Items on
the floor", and items are moved into the bag as into a chest. The stored weight below a character's items leaves out
what is equipped. The bag lies 0.4 m in front of the party, where they look, so they see it when looking down. It works
only while the party's feet touch the ground, also while levitating or swimming, but not in the air, afloat in water or
with noclip, and only if there is a floor there about as high as the party's: up or down a ramp, but not over the edge
of a hole or a ledge. A bag lies in a small circle of 0.2 m: if that circle overlaps the circle of a bag already there,
the items join the bag whose circle it overlaps most, so that the floor doesn't fill with bags. A bag that gets no
items, or loses all of them, is gone. It has one of four sizes by the weight of its items: a pouch of 0.3 m below 5 kg,
0.45 m from 5 kg, 0.6 m from 20 kg and a sack of 0.8 m from 60 kg. It is drawn as blocky as the walls, and it doesn't
block the way. Activating it, with E or a click, makes a sound and shows what it holds next to the party's items, as for
a chest. E reaches a bag up to 2 m away horizontally, also when looking down at it from farther along the view, and when
a bag lies in front of the party's feet, where a drop would put it, E opens it if the view points at nothing else, since
it is below the center of the view. Bags stay where they are while the party is in the level, and are saved; a level
that starts again from its start has none of the bags dropped there. Only a level of the debug layout (`--layout debug`)
starts with a bag, also each time it starts again: it lies right in front of the party and holds one item of each kind,
and E opens it.

On the screen that a character's Drop items button opens, items taken back out of the bag, also with Take all, go to
that character. A bag opened in the level shows the party's items instead, so what is taken goes to the party.

Moving a stack of more than one item to the other grid or to a tab, in any of the ways below, first asks how many of
them to move, all by default: Left and Right, the - and + buttons or the mouse wheel change the number by one, Up and
Down by ten, and clicking or dragging the slider chooses it. If the storage can't hold all of them, the most that fits
is the default, and a line tells it. Enter or Move moves them, Escape, Cancel or a click outside the dialog moves
nothing. The rest of the stack stays where it was. Stacks can't be split within one grid. Take all moves everything that
fits without asking.

| Key | Action |
|---|---|
| Left mouse button | On a stack: select it, which shows its name, number of items and weight at the bottom. On an empty cell: move the selected stack to that grid; in its own grid it goes to the end, and the stacks after its old place move up |
| Left mouse button on a checkbox | On the tab of a character: equip the item, or take it off |
| Left mouse button on a tab | Select the tab |
| Tab / Shift+Tab | On the tabs: select the next / previous tab |
| Right mouse button on a tab | Move the selected stack to the items of that tab, the party's or a character's |
| Arrow keys | Move the selection, from one grid to the other at their edges. Without a selection, select the first stack |
| Double click | With two grids, i.e. on the tab of a character or with a chest open: move the stack to the other grid. On the Party tab, it only selects the stack |
| Enter or Space | With two grids: move the selected stack to the other grid, and select the stack that comes into its place, or keep the rest selected if only some of its items moved |
| T, or the Take all button | With a chest open: move all items of the chest (or the bag) that fit to the other grid, in their order |
| Drop items button | On the tabs: show the items of the selected tab, the party's or the character's, next to those of the bag on the floor that they would be dropped into, see above |
| P | On the tabs: show the party screen instead, with the same tab selected |
| C | On the tabs: show the spellbook instead, with the same character's tab selected, or that of the active character from the Party tab |
| Mouse wheel | Scroll the grid under the pointer. Each grid has an empty cell after its stacks, so that a stack can always be put there |
| Escape or I | Close the inventory. While the dialog that asks how many items to move is open, Escape only closes the dialog |

## Levels

Each level has an exit: a spinning blue portal cube floating above the floor, whose pulsing light shows
the way to it. In room levels it is on another layer than the start. Touching it, also with noclip, starts
the next level, with the sound of the portal. Each level's portal has its own sound, picked from the level seed.

Walking on the ground makes a footstep about every metre, and running about every 1.5 metres. Landing from a fall of
more than about 0.2 m, such as a jump onto the same floor, makes a footstep too. The steps sound like what
the level's texture shows: grass, wood, metal or stone (also bricks, tiles, plaster and dirt). In water above the
ankles, they splash instead, see Water below.

In room levels, some openings between rooms (10% to 100% of them, random for each level) have doors: two
halves between two dark frames. All doors of a level are wooden or all are metal, each with a chance of 50%.
A closed door blocks the way. E on the door opens it: the halves slide into the walls within a second, and
only then can the player pass. To close an open door, aim at one of its frames and press E. Clicking the door or
a frame does the same. A door that is moving ignores E and clicks, and a door doesn't close while the player stands
in it.
A door makes a sound when it starts to open and when it starts to close, also with the `door` command. Each door
has its own two sounds, picked when the level is generated.

### Water

A level is flooded with a chance of 30%: the water surface is somewhere from the bottom of the level up to 1 m below the
player's eyes at the start, so the party may start in water, but never with the head under it. The surface is never
level with a floor or a ceiling, and the water is at least 10 cm deep on every floor that it covers. From above, the
water is clear, with a blue tint that grows with the depth; under water, everything fades into its blue with the
distance, by two thirds at 7 m, and the surface above is a rippling blue ceiling. While the eyes are under water, a
quiet sound of bubbles plays, also while the inventory or a menu is open, until the party is defeated. Coming up out of
the water after at least half a second under it makes a splash. Steps in water above the ankles splash instead of
sounding like the floor, and swimming with the head above water splashes every 1.2 m, about once a second.

Torches whose flame is under water go out, unless their fire burns under water in that level: an orange fire does in one
level of ten, a blue flame in half of the levels, and a green one in two of five. All torches of a level have the same
flame, so in a flooded level either all of its torches under water burn or none does.

Walking slows down with the depth of the water, from 2 m/s on dry ground to 1.2 m/s, the speed of swimming, where the
water reaches the shoulders, and running slows down faster, down to walking where the water reaches the waist (half of
the party's height), and from there on, running is walking. Where the water reaches the shoulders (80% of the height,
1.36 m), the party swims: it doesn't fall, moves at 1.2 m/s in every direction, Page Up and Page Down swim up and down
as with Levitate, and it floats with the head above water, no higher. Swimming has no momentum sideways: a running jump
into deep water stops there at once and swims on at the keys' speed. A fall or a jump into deep water slows down within
about a second, so deep water saves the party from a fall that would hurt, unless it is too shallow to stop it before
the floor. A swimmer who reaches a floor or a ramp where the water is shallower walks out of the water. To climb onto a
ledge, such as a block or the edge of a floor, whose top is at most 0.5 m above the water, swim towards it while holding
Page Up: the party rises along it, at the speed of swimming, until it is up there and steps onto it; letting go before
drops it back into the water. While swimming, items can be dropped only with the feet on the floor: swim down onto
it first. Swimming makes no footsteps, but splashes, see above. Noclip and Levitate fly as without water.

While the eyes are under water, the party holds its breath for 60 seconds, which a message in the top-left corner counts
down. Then it drowns, as the message says too: each character loses a hit point every second, and after 72 seconds ever
faster, so that an ordinary person of 100 hit points is dead about 96 seconds later, after about 2.6 minutes under water
in all, and a character with more hit points lasts longer. It loses as much stamina as hit points, see [Party](#party).
The screen turns slightly red while the party drowns, redder as it goes on. Back above water, drowning stops at once,
and the breath comes back within 6 seconds. Each level starts with a full breath. Noclip needs no air, and the spell
Waterbreathing lets the party breathe under water, see [Spells](#spells).

### Chests

Small chests stand at walls. In room levels, each room at least 2 tiles wide and deep, except the one where the player
starts, has a chest with a chance of 20%. In the debug layout, chests stand below every third torch, unless something is in the way. A chest is wooden,
or golden with a chance of 20%. Chests don't block the way. Activating one, by looking down at it with E or by clicking
it, plays the sound of opening it and shows what it holds next to the party's items, see Inventory above. A golden
chest holds more items than a wooden one on average, and more valuable ones.

## Saving

The game keeps two saves, both in the game's data directory: `$XDG_DATA_HOME/manifold/` on Linux, by default
`~/.local/share/manifold/`, and `%APPDATA%\manifold\` on Windows. Its log, `manifold.log`, and the log of the previous
run, `manifold.old.log`, are there too, and on Windows `manifold.dmp` after a crash: a bug report needs these files.

- `save.json` holds the game as it was when it was last saved: when a level starts, every 10 seconds of play (see
  `autosave` and `autosave_interval` in Settings above) and when the game quits, by Exit game, Ctrl+Q or closing the
  window. F9, Load game and Continue load it. It is deleted when the game is over, see Menus above.
- `save_level_start.json` holds the start of the level the player is in, and is written only when a level starts.
  Restart last level, in each menu that has it, loads it. It doesn't replace `save.json` at once: the next autosave
  does, one autosave interval of play later, or quitting the game does, and until then, F9 or Load game goes back to
  where the player was before. With `autosave` off, `save.json` stays until the game quits or the next level starts.

A level that is left can't be returned to, and there are no saves made by hand. When the game starts and there is a
save, it asks which one to continue or whether to start a new game, which replaces both; without a save, it offers New
game, which is saved only once it is chosen, see Menus above. New game in the game menu also replaces them. A game that
stops without quitting, e.g. when it crashes, loses at most the play since the last autosave. Each save is written to a
temporary file next to it first, which then replaces it, so a game that stops while saving keeps the old save.

Both saves hold the seed of the level, how many levels came before it, the game time at its start, the party as it was
then (each character's name, portrait, as its key and index in the asset mapping, see
[DEBUGGING.md](DEBUGGING.md#assets), gender, hit points, stamina, cooldown and attributes, which one was active, the
party's mana and the spells in effect with the time left of each, and the keys of the items that it and each of its
characters carried with the number of each stack and whether a character had it equipped, see
[DEBUGGING.md](DEBUGGING.md#items)), and the layout if it was given with `--layout`. `save.json` also holds the progress
in the level: the game time, the party, its mana, spells and items, and those of its characters, when it was saved,
where the player was, where they looked and how they moved, how far each door was open and where it moved, what each
chest held, the bags of items on the floor and the party's breath. Noclip isn't saved. Levels are generated again from
their seed, so a save of an older version of the game may give another level, or be refused if the save format changed;
a `save.json` whose level has other numbers of doors or chests than the level generated again can't be loaded.

A run with `--exec` or `--screenshot` (see the Console section of [DEBUGGING.md](DEBUGGING.md#console)) never saves,
not even the levels reached after its commands or when it quits, so that test runs don't replace the player's saves.
They can still load them. They also don't show the start menu, but start a new game at once.
