# Manifold — Debugging

How to look into the game and change it without building it again: remapping its assets, the console with its
commands for inspecting and testing levels, and the debug overlay. Playing the game is described in
[GAME_MANUAL.md](GAME_MANUAL.md).

## Assets

`assets/asset_mapping.json` says which sound, texture, portrait and icon files the game uses for what, so they can be
changed without building the game again. Each of its keys has a path, relative to `assets/`, or a list of paths, and
one file can be listed under several keys:

| Key | Files |
|-----|-------|
| `DOOR_OPEN_SOUNDS`, `DOOR_CLOSE_SOUNDS` | OGG sounds of a door that starts to open or to close |
| `CHEST_OPEN_SOUNDS` | OGG sounds of a chest that is activated |
| `PILE_OPEN_SOUNDS` | OGG sounds of a bag of items on the floor that is activated; a random one plays each time, another than the one before if there are several |
| `EXIT_SOUNDS` | OGG sounds of entering the exit of a level |
| `ITEM_MOVE_SOUNDS` | OGG sounds of items that move between two inventories, those of the party, its characters, a chest or a bag on the floor, or that a character equips or takes off; a random one plays each time, another than the one before if there are several |
| `STRIKE_SOUNDS` | OGG sounds of a character who strikes a monster with a weapon, the same as that of a skeleton's attack; a random one plays each time, another than the one before if there are several. It plays along with the sound of the hurt monster |
| `UNDERWATER_SOUNDS` | OGG sound played over and over, quietly, while the player's eyes are under water; the first is used. Its end should join its start without a seam |
| `SURFACING_SOUNDS` | OGG sounds of the player's eyes coming up out of the water after at least 0.5 s under it; a random one plays each time, another than the one before if there are several |
| `SPLASH_SOUNDS` | OGG splashes of wading, in place of footsteps in water above the ankles, and of strokes of swimming with the head above water; a random one plays each time, another than the one before if there are several |
| `FOOTSTEP_SOUNDS_GRASS`, `_WOOD`, `_METAL`, `_STONE` | OGG footsteps in levels of each texture kind |
| `LEVEL_TEXTURES_GRASS`, `_WOOD`, `_METAL`, `_STONE` | PNG textures of levels, at most 128 × 128 pixels, by what they show; a level gets one of all of them |
| `PORTRAITS_MALE`, `PORTRAITS_FEMALE`, `PORTRAITS_ANY` | PNG portraits of men, women and anyone (e.g. a skeleton), whose gender is then random |
| `ITEM_PILE_SPRITES` | PNG pictures of the bag that shows items on the floor, with a transparent background, cropped so that the bottom of the bag is the bottom edge; the first is used. If it can't be used, bags are grey squares, after a warning in the log |
| `MONSTER_SPRITES` | Not a list but an object from each type of monsters (`skeleton`, `zombie`) to the JSON file of its animations. The sprites are the cells of one PNG file with a transparent background, the `sheet`, relative to the JSON file, a grid of `columns` × `rows` cells of the same size, each with the monster's axis in its middle and the floor at its bottom edge. The JSON file also tells `body_height`, how many pixels of a cell the standing monster is high, which are drawn as high as a monster's body of that type (`height` of its type in `data/constants.json`), and, under `animations`, `stand`, `walk` and `attack`, each with `loop` (whether it is played over and over), `rows`: the row of the sheet for each direction the monster is seen from, evenly around it, counterclockwise from its front, or a single one for all directions, and `frames`, each with its `column` of the sheet and its `duration` in seconds. If the file or its sheet can't be used, the sheet isn't a whole number of cells, or a type has no file, the monsters of that type are red squares, after a warning in the log |
| `MONSTER_ATTACK_SOUNDS` | Not a list but an object from each type of monsters (`skeleton`, `zombie`) to its OGG sounds, a path or a list of paths, of an attack of a monster of the type that hits a character of the party, also if the armor stops it; a random one plays for each attack, another than the one before for the same type if there are several. A type without sounds attacks silently, after a warning in the log |
| `MONSTER_HURT_SOUNDS` | The same for a monster of each type that is hurt, by Burning Hands or a strike with a weapon, also by the hurt that kills it. It plays along with the sound of the spell or the strike |
| `ITEM_ICONS` | Not a list but an object from the key of each item (see [Items](#items)) to its icon: a PNG file with a transparent background, e.g. `"small_ruby": "inventory/gems/.../ruby-small.png"`. An item without one is drawn without an icon, after a warning in the log |
| `SPELL_SOUNDS` | Not a list but an object from the key of each spell (`candlelight`, `levitate`, `waterbreathing`, `mass_heal`, `burning_hands`) to the OGG sound played when it is cast, e.g. `"levitate": "sounds/spells/.../529411-levitate.ogg"`. A spell without one is cast without a sound, after a warning in the log |

Doors, chests, exits, levels and characters keep the position of their file in the list of its key, which the level
or the new game chooses at random. A file that is missing or can't be used, e.g. a texture that is too large, gives
no sound, a plain grey level or an empty portrait, and a warning in the console; the files after it keep their
positions. The number of files of each key decides the random choices, so adding or removing files changes the sounds
and textures of seeds and the portraits of new parties. Saved parties keep the positions of their portraits, so
inserting, removing or reordering portraits before a saved one shows another portrait, while adding one at the end
changes nothing.

## Items

`data/items.json` lists all kinds of items, so they can be added and changed without building the game again. Like
`assets/`, the `data/` directory is found next to the executable in a copy of the game, otherwise in the source tree; it
holds what defines the game rather than how it looks and sounds, also the spells, the settings of the level layouts and
other constants, see [data/README.md](data/README.md). Each field of `items.json` is the key of an item, in lower case
with underscores like the keys of spells, such as `small_ruby`, which saves store and `ITEM_ICONS` of the asset mapping
gives the icon of, with an object of:

- `name`: what the player sees, e.g. `"Small ruby"`.
- `value`: what the item is worth, a positive integer. The player never sees it.
- `weight`: in grams, an integer of 0 or more. The game shows weights in kilograms, without the unit and without zeros
  at the end, but with at least one decimal, e.g. 1.25 or 3.0.
- `chance`: how often the item is chosen for a chest, relative to the others in the chest's range of values (see
  below), a number of 0 or more. The chances needn't add up to 1, and an item with 0 is never chosen.
- `slot`: where a character can equip the item: `"weapon"`, `"head"`, `"chest"`, `"arms"`, `"legs"` or `"feet"`. Only
  for items that can be equipped: others, such as gems, don't have the field.
- `armor_class`: the armor class (AC) that the item adds to that of a character who has it equipped, an integer from 1
  to 1000. Only for items with a `slot` that protect, such as leather armor: others, such as clothes, don't have the
  field. The inventory shows it after the name of the selected item, e.g. "Leather cuirass, AC 2, weight 4.0".
- `min_damage`, `max_damage` and `cooldown`: the least and the most hit points that a strike with the weapon takes from
  a monster, integers of 1 or more, and how long the character can't act after it, a number from 0.1 to 60 seconds.
  Items with the `slot` `"weapon"` must have all three, and others none. The inventory shows the damage and the average
  damage per second, (`min_damage` + `max_damage`) / 2 / `cooldown`, but not the cooldown. A strike also takes
  stamina, `strike_cost` of `stamina` in `data/constants.json` per second of the cooldown.

An item that lacks any field that it needs, or has a wrong one, is left out, with a warning in the log.
The order of the file is the order in which `items` lists them. The items that a chest can hold, those with a chance
above 0 and a value in its range, decide its random choices, also by their order and number: changing them changes what
the chests of seeds hold, while other items don't matter.

Level generation fills each chest, with random numbers of its own, so the rest of the level doesn't change. It chooses
how many items to draw, each number in the chest's range with the same chance, and then draws the items one by one, each
by its chance among the items whose values are in the chest's range. A drawn item that would make the chest's items
worth more than its total is left out, and the filling stops there, so a chest often gets fewer items than draws. In a
simulation of many chests, a wooden chest got 1 item 38% of the time, 2 items 44% and 3 items 18%, and a golden one 1
item 13%, 2 items 25%, 3 items 36%, 4 items 19% and 5 items 7%:

| Chest | Draws | Value of each item | Total value |
|---|---|---|---|
| Wooden | 1 to 3 | 5 to 2000 | At most 2000 |
| Golden | 3 to 5 | 5 to 5000 | At most 6000 |

The limits are `wooden_chest` and `golden_chest` under `level_objects` in `data/constants.json`, see
[data/README.md](data/README.md), and a chest is golden with the `golden_chest_chance` there. The game refuses limits
whose smallest is above their largest, and warns at the start about a total below the largest value of an item, with
which a dear first draw leaves a chest empty.
The gems are worth 5000 (diamond), 4000 (ruby), 3000 (emerald), 2500 (sapphire) and 500 (amethyst) when large, a quarter
of that when small, and weigh 4 grams when large and 1 gram when small. All have the same chance. Large gems other than
amethysts are worth more than 2000, so they are found only in golden chests.

Clothes, leather armor, steel chain armor and the steel shortsword have small chances (0.05, 0.04 and 0.02 a piece, and
0.05), so about one chest in six holds such an item, and about one in 65 a shortsword. Steel plate armor and the other
weapons have a chance of 0, so chests never hold them. The values of all of them are only a first guess. Each character
of a new party gets the `starting_items` of `party` in `data/constants.json`, equipped. To see all items in the game,
start it with `--layout debug`: with `start_pile` in `data/level_layouts.json`, the debug level starts with a bag of one
item of each kind in front of the player, which E opens, as does the command `open pile 0`.

## Console

Console commands inspect the game, e.g. to test a level. There are three ways to run them:

- In the console window, which the `/~ key opens over the top half of the picture. It shows the log and
  an input line. While it is open, the keys type into it and the player stands still.
- In the terminal the game was started from (not on Windows, where the game has no console window): type them one per
  line. They can also be piped into a normal run, which, unlike `--exec`, uses the settings (e.g. full screen and
  mouse look, which takes the mouse pointer once the start menu is closed) and saves, e.g. with a scratch directory
  for the save:

  ```sh
  (sleep 2; echo "menu close"; echo "screenshot full.png"; sleep 1; echo quit) | XDG_DATA_HOME=/tmp/m ./build/manifold 42
  ```

- On the command line with `--exec`, separated by `;`:

```sh
# From high above the middle of the level, looking down into the second layer. The arrow shows where the
# player is, also when the player is in another layer.
./build/manifold 42 --exec "arrow on; cutaway 6.2; camera 0 0 40 90 -90; screenshot top.png 800 450; quit"
```

In `--exec`, a command that fails, or a screenshot that can't be saved, stops the game with an error. When
typed into the console window or the terminal, it only shows the error. Commands are read from the terminal
only while the game runs in the foreground of the shell. Words are separated by spaces and can't contain
any, so neither can file names. Angles are in degrees. Screenshots don't show the console window, but show
the crosshair, the portraits of the party, the spells in effect, the bar of mana, the messages to the
player and an open menu.

The log, which the console window shows, also goes to stderr and to `manifold.log` in the game's data directory, next
to the saves (`~/.local/share/manifold/` on Linux, `%APPDATA%\manifold\` on Windows). The file is written through after
every message, so it holds everything up to a crash. When the game starts, also for runs with `--exec`, the log of the
previous run is kept as `manifold.old.log`, so that the log of a crash survives one more start.

The log is what a bug report needs, with a save if there is one. It starts with the game's version, commit and build
type, on Windows with the id of the build (the time when the executable was linked, in hex), the platform, and the
date and time in UTC. The commit is that of when CMake last configured the build, so it is right for
a release, which is built in a new build directory, but may be an older one in a build directory used for a while. In
the file, each message starts with the seconds since then, e.g. `[   12.345] [info] ...`. Besides what the console
window shows, the file and stderr have `[debug]` messages that tell how the run went:

- the events of the window, the screens and the keyboard layout, e.g. `Window lost the focus`;
- the console window being opened and closed, and the commands given with `--exec` or typed into the console window
  or the terminal;
- frames that took a second or longer, with what the time went into, e.g.
  `Slow frame 1234: 2.50 s (update 0.01, draw 0.02, showing 2.46, events 0.01)`. Loading a level may make one too.

If the picture freezes while the game goes on, look for these errors, each logged when it first occurs and again at
its 10th, 100th, ... occurrence: `Can't show the frame: ...`, when the frame that was drawn can't be shown, and
`OpenGL error ...`, which is checked once per frame, e.g. `GL_OUT_OF_MEMORY`.

When the graphics driver is reset, e.g. after it crashed or was updated, everything that OpenGL held is lost and
nothing more can be drawn. The game asks OpenGL to tell of that, and the log says at the start whether the driver does
(`OpenGL tells when the graphics driver is reset`, or `doesn't tell`). If it tells of a reset, the game saves as when
it is quit and stops with an error that says so, on Windows in a message box.

If the main loop gets no further for 5 seconds, a warning tells what it was doing, `Main loop: Stuck for 5.0 s in:
draw` (or `update`, `showing the frame`, `events`), on Windows with the stack of the main thread, and another when it
goes on. On Windows, dragging the window holds the loop up in `events`. The console window doesn't show these.

### Crashes

An exception that nothing catches is logged with its message before the game ends: `The game ends by a bug: ...`. On
Windows, so is a crash, with its kind and the address it read or wrote, e.g.
`The game crashed: access violation (0xC0000005), writing 0x0000000000000008`; a minidump of it is written to
`manifold.dmp` next to the log, replacing that of an earlier crash; and a message box tells the player, while the
game's other threads go on until it is closed. A stack overflow may leave no report, where the system has too little
stack left to start one (under Wine, it sometimes hangs then). On Linux, a crash is left to the system and its core dumps.

On Windows, these reports and that of a stuck main loop come with a stack: where the thread was, then its callers,
each as a file and an offset in it, e.g. `manifold.exe+0x1a2b3c`. The Windows build moves its debug information into
`manifold.debug`, next to `manifold.exe` in the build directory, which isn't part of a copy of the game; a release has
it as a file of its own. With the `manifold.debug` of the same build as the game that wrote the log, this prints the
log with the function, file and line after each frame of `manifold.exe`:

```sh
scripts/symbolize_log.py manifold.log build-windows/manifold.debug
```

The debug information of another build, also of the same commit, would give other functions and lines without a sign
that they are wrong, so the script compares the id of the build in the log's first line with that of the file and
stops if they differ; `--any-build` makes it go on with a warning, for an executable whose header was written again
after the build, e.g. by `cmake --install --strip`. A log without the id, of an older version of the game, is
symbolized with a warning: there, a stack that doesn't end in `SDL_main` and `SDL_RunApp_REAL` tells that the file is
the wrong one. Builds made with the environment variable `SOURCE_DATE_EPOCH` set all have the same id, so the check
can't tell them apart.

To try these reports, see the `fail` command below.

Keys of the console window:

| Key | Action |
|---|---|
| Enter | Run the command |
| Left / Right, Home / End | Move the cursor |
| Backspace / Delete | Delete the character before / after the cursor |
| Up / Down | Go back / forward in the commands run before |
| Page Up / Page Down | Show older / newer output |
| `/~ or Escape | Close the console |

The console font has only ASCII characters. The `/~ key only opens and closes the console, so the character
it types can't be typed. With a keyboard layout without Latin letters, such as Russian, the keys whose characters of
the layout aren't ASCII type those of a US keyboard, also with Shift but not with AltGr: e.g. the Russian ф types a, and ж
types ; (or : with Shift). Characters of the layout that are ASCII, such as the Russian . on the / key, are typed as they
are. Keys that a US keyboard lacks, such as the one left of Z on European keyboards, type only ASCII characters.

| Command | Action |
|---|---|
| `help` | List all commands |
| `level_info` | Describe the level, depending on its layout, its texture (its key in the asset mapping and its index there, see [Assets](#assets)), its ambient light and the height of its water surface, if it has water, with how many torches are out under it. For rooms: how tiles map to world coordinates, the start, the exit, how many openings have doors and what they are made of, the chests with their tiles, how many monsters there are and how many of each type, and a plan of all layers (`@` the start, `E` the exit). For the debug layout: all obstacles, ramps, the exit, the chests and the monsters with their types |
| `monster_info` | Describe the monsters and their navigation mesh: how many tiles and polygons the mesh has, and for each monster its type, whether it is awake or dormant, where its feet are, how far it is from the player's feet, how fast it moves, whether it walks or stands (which tells its animation) and where it faces (in degrees, counter-clockwise from +x), its hit points and how many seconds until it can attack again (0 if it can attack now), or only its type, where a dead monster was and whether it is still dying (flashing white before it disappears). Only levels with monsters have them |
| `player_info` | Describe the player: where their feet are, yaw and pitch, whether they stand on the ground, the horizontal velocity and its speed, the vertical speed, and whether noclip is on and Levitate in effect. In a level with water, also how deep the player is in it (as a part of their height), whether they swim or climb out of it and have the eyes under water, the seconds of breath left and how long the party has been drowning |
| `camera` | Show where the camera is |
| `camera X Y Z YAW PITCH` | Put the camera at (X, Y, Z), looking towards YAW (counter-clockwise from +x) and PITCH (from -90, straight down, to 90). The player still moves with the keys |
| `camera player` | Put the camera back at the player's eyes |
| `teleport X Y Z [YAW [PITCH]]` | Move the player's feet to (X, Y, Z), facing YAW if given, and looking up by PITCH degrees if given (negative looks down, at most 45 either way), e.g. to look down at a monster. Obstacles are not checked, and the player falls from there unless noclip is on |
| `doors` | List the doors of the level: what they are made of, their numbers, where they stand, the direction of their wall, and whether they are open, closed, opening or closing |
| `door N open\|close` | Start to open or close door N, as E does. Fails if the door moves, is already open or closed, or the player stands in it |
| `activate [X Y]` | Strike the monster or else activate what the center of the player's view points at, like E, or what a click at (X, Y) would: fractions of the view's width and height from its top-left corner, from 0 to 1. Uses the player's eyes also while `camera` shows another view |
| `walk FRAMES` | Walk the player forward for this many frames, as holding W does, e.g. to hear the footsteps. The commands after it don't wait for it: use `wait`. A walk goes on in the next level, and so does a run |
| `run FRAMES` | Run the player forward for this many frames, as holding Shift and W does, like `walk`. A `walk` or `run` replaces the one before |
| `jump` | Press the jump key (Page Up) for one frame: the player jumps, if they stand on something and the party has the stamina, or flies or swims up for that frame. Goes together with `walk` and `run`. The commands after it don't wait for it: use `wait`, at least `wait 2` before another `jump`, since the key must be released in between |
| `next_level` | Start the next level, as if the player reached the exit, with the exit's sound. The commands after it run in the next frame, when the new level is set up. A camera put in place with `camera` stays where it is, so `camera player` brings the view back to the player |
| `load [level_start]` | Load the saved game as it was at the last autosave or exit (`save.json`), as F9 does, or with `level_start`, from the start of its level (`save_level_start.json`), as Restart last level does, which leaves `save.json` until the next autosave or the exit. The commands after it run in the next frame, in the loaded level. Fails if there is no such save or it can't be read. As with `next_level`, a camera put in place with `camera` stays where it is, and a `walk` or `run` goes on in the loaded level |
| `party` | Show the party's mana and the spells in effect with the seconds left of each, and list the characters of the party, from the left: their name, gender, hit points, armor class (AC, the sum of those of the items that they have equipped), stamina, attributes and portrait (its key in the asset mapping and its index there), for how long it is still on cooldown, if it is, which one is active, and the spells that each knows |
| `select [N\|previous]` | Make character N (from 0, see `party`) the active one, as a click on its portrait does, or without N the next one who can act, as Tab does, or with `previous` the previous one, as Shift+Tab does. Fails if character N is dead or on cooldown |
| `hp N VALUE` | Set the hit points of character N (from 0, see `party`) to VALUE, from 0 to their maximum. A cheat, e.g. to see the red bar below the portrait shrink. 0 kills the character, whose portrait turns gray and whose death a message tells, and once all are dead, the Game over menu opens in the next frame. A dead character comes back to life with more, with 0 stamina at first, but a Game over menu that is open stays until an item is chosen or `menu close` |
| `stamina N VALUE` | Set the stamina of character N (from 0, see `party`) to VALUE, from 0 to its maximum. A cheat, e.g. `stamina 0 5` to see that the party can't start to run, or jump, when one character is tired, or `stamina 0 0` to see that the character can't strike. Fails for a dead character, whose stamina stays 0 |
| `attribute N STR\|DEX\|END\|INT\|PER\|WIL VALUE` | Set an attribute of character N (from 0, see `party`), by its abbreviation in capital or small letters, to VALUE, an integer of 0 or more, also above the limit for new characters. A cheat, e.g. `attribute 0 STR 5`. Restart last level undoes it |
| `cast candlelight\|levitate\|waterbreathing\|mass_heal\|burning_hands [N]` | Let the active character, or character N (from 0, see `party`), cast a spell, as the spellbook does (see Spells in [GAME_MANUAL.md](GAME_MANUAL.md#spells)), which puts the caster on cooldown and makes the next character active, with its sound and that of the monster it hurts, and show the party's mana, the spells in effect and the hit points of the characters afterwards, e.g. to see what Mass Heal healed, and for Burning Hands, the hit points of the monster it hurt, whether it killed it, or that no monster was within touch. Fails if the caster is dead or on cooldown, also in god mode, if they don't know the spell (see `learn`) or, unless in god mode (see `god`), if the party has less mana than it costs. A script that casts more spells than there are living characters must `wait` until a cooldown ends |
| `learn candlelight\|levitate\|waterbreathing\|mass_heal\|burning_hands [N]` | Let character N (from 0, see `party`), or without N all characters, know a spell, so that their spellbook lists it and they can cast it. A cheat, e.g. to teach Levitate to everyone, or a spell that no one knows from the start by `data/spells.json`. A spellbook that is open lists it once a tab is selected again. Saves keep the spells that each character knows, but the save of the level's start, which Restart last level and `load level_start` load, has those they knew when the level started |
| `mana VALUE` | Set the party's mana to VALUE, from 0 to its maximum. A cheat, e.g. to cast spells again |
| `items` | List all kinds of items: their keys, names, weights, values, chances and slots, see [Items](#items) |
| `inventory [N]` | List the stacks of items of the party, or of character N (from 0, see `party`), each with its index, number of items, key, name, the weight and value of one item, and whether a character has one equipped, and the numbers of items and stacks and their total weight and value |
| `give ITEM [COUNT [N]]` | Give the party, or character N (from 0, see `party`), COUNT items (by default one, at most 1000000) of the key ITEM, see `items`, which join the stack of that kind, also beyond the limit of weight. A cheat, e.g. to see large stacks |
| `chests` | List the chests of the level: their numbers, what they are made of, where they stand, and the stacks of items they hold now with their total value |
| `drop ITEM [COUNT]` | Drop COUNT of the party's items of the key ITEM (by default all of them) into the bag on the floor that the Drop items button would show (see Inventory in [GAME_MANUAL.md](GAME_MANUAL.md#inventory)), without opening it, e.g. to look at bags. Fails if the party can't drop items there: with the feet off the floor (in the air, afloat in water or with noclip), or without a floor of about the same height 0.4 m ahead |
| `piles` | List the bags of items on the floor (piles): their numbers, the centers of their circles, the stacks of items they hold with their total weight and value, and the size of the bag, one of four by the weight, see `item_piles` in [data/README.md](data/README.md). A pile that the Drop items button made and that got no items is listed until the game goes on |
| `open inventory [N\|party]\|chest N\|pile N\|drop [N\|party]\|spellbook [N]\|party [N\|party]` | Show the inventory, as I does, chest N (see `chests`) or pile N (see `piles`) with the party's items, as activating it does, or the bag that items are dropped into with the items of the party or of character N, as the Drop items button does (which fails, with a warning, where `drop` fails), instead of an inventory that is open, or the spellbook or the party screen over the open screens, as C or P does. The inventory, the spellbook and the party screen open with the tab of the active character selected, or with that of character N (from 0, see `party`), or with `party`, the Party tab, which the spellbook doesn't have; if the spellbook or the party screen is already on top, it selects that tab. The commands after it run in the next frame, when it is open, so that a screenshot shows it. `menu close` closes it |
| `noclip [on\|off]` | Let the player fly through obstacles and walls, without falling, with Page Up / Page Down, or not |
| `monster_ai [on\|off]` | Turn the monster AI off or on (a cheat), without an argument toggle it. While it is off, the monsters stand still where they are, don't attack and don't wake by hearing or sight (a hurt one still wakes), and the time until their next attack doesn't pass; the player still collides with them and pushes them, and Burning Hands and strikes still hurt them, e.g. to look at a monster flashing white. On at first; it stays as it is in other levels and after `load`, and saves don't keep it |
| `god [on\|off]` | Turn god mode on or off (a cheat), without an argument toggle it. While it is on, the party takes no damage from landings, monsters or drowning, but the screen still flashes red and the monsters' attacks still sound, and the party still loses its breath under water; spells cost no mana, so they can be cast with too little, though the spellbook still shows their cost and the mana doesn't change, but casting and striking still put a character on cooldown; running, jumping, swimming, being under water and striking cost no stamina, and the party can run, jump and strike without any. Off at first; it stays as it is in other levels, in a new game and after `load`, and saves don't keep it |
| `spawn_monster [skeleton\|zombie] [dormant\|awake [DISTANCE]]` | Add a monster (a cheat) of the type given, a skeleton by default, on the floor DISTANCE metres in front of the player's feet (3 by default), facing them, dormant unless `awake` is given, e.g. to see a monster wake. A level without monsters builds its navigation mesh for it, which takes a moment. Saves keep added monsters. Fails if there is no floor near that point, or if the level already has 32 living monsters more than it started with |
| `water [HEIGHT\|off]` | Show the height of the level's water surface and how many torches are out under it, or fill the level with water up to HEIGHT, or drain it. The level gets its own water back when it starts again, e.g. after `load` |
| `cutaway HEIGHT` | Leave out everything above HEIGHT, to look into a layer from a camera above it. Solids that are cut open are dark. For room levels, `level_info` tells the height for each layer |
| `cutaway off` | Show everything again |
| `arrow [on\|off]` | Show an arrow at the player's feet, pointing where the player faces. It is drawn on top of everything, so it is seen through floors and walls, and also when the player is above a `cutaway` |
| `navmesh [on\|off]` | Show the edges of the polygons of the navigation mesh that the monsters walk on, as thin lines a little above it, on top of everything like the arrow. Only levels with monsters have a mesh. With `lighting off`, `cutaway` and a camera above, e.g. `cutaway 4; camera 0 0 22 0 -90` in a debug level, the whole mesh of a floor can be seen. `cutaway` doesn't cut the lines, so those of floors above, such as the tops of blocks and ramps, are drawn over it too |
| `crosshair [on\|off]` | Show the crosshair at the center of the player's view, or not. It is hidden while the camera is put in place with `camera` |
| `lighting [on\|off]` | Turn lights off to see the plain texture colors, or on again |
| `shadows [on\|off]` | Turn shadows off or on |
| `shadow_midpoint [on\|off]` | Let shadow maps hold the midpoints between the nearest surfaces that face each light and that face away from it, or only the latter, see `shadows` in [data/README.md](data/README.md). It starts as `data/constants.json` sets it. All shadow maps are drawn again when it changes |
| `shadow_bias [METRES\|default]` | Show, or set, how much closer to a light surfaces count as than they are when they are compared with its shadow map, from -1 to 1 m (5 mm by default, see `kShadowBias`), as the debug overlay's slider does (from -5 to 5 cm), or put back the default. A negative bias counts them as farther |
| `ambient [R G B\|level]` | Show, or set, the ambient light in linear RGB, as the debug overlay does, e.g. `ambient 0 0 0` to see only the lights of torches, or put back the level's own. Each new level sets it again |
| `ao [on\|off]` | Turn ambient occlusion on or off, which darkens the ambient light in corners and next to obstacles. It starts as `ambient_occlusion` in `data/constants.json` sets it (see [data/README.md](data/README.md)), and the Lights section of the debug overlay has its settings |
| `ao_only [on\|off]` | Show only the ambient occlusion on the world, in grey from black (no ambient light arrives) to white, or the world again. Only where it is computed: in levels with ambient light, with lighting on and without `cutaway` |
| `ao_quality [SAMPLES DIVISOR]` | Show, or set, how many points each pixel of the ambient occlusion tests (1 to 64) and by how much its resolution is below that of the picture (1 to 8), e.g. to [profile](#profiling) them |
| `vsync [on\|off]` | Let showing a frame wait for the screen's refresh, as it does at first, or not, e.g. to [profile](#profiling) without that limit |
| `profile FRAMES` | Measure how long the phases of the next FRAMES frames take and log a summary, see [Profiling](#profiling). The commands after it run once it is done |
| `imgui [on\|off]` | Show or hide the debug overlay, like F3 |
| `menu start\|game\|help\|close` | Show the start menu (the one with a save if there is one), the game menu, or the quick help over the game menu (see Menus in [GAME_MANUAL.md](GAME_MANUAL.md#menus)) instead of the open menus, or close them. The commands after it run in the next frame, when the menu is open, so that a screenshot shows it. The game is paused while a menu is open, but commands still run. While the whole party is dead, the Game over menu opens again after `close` |
| `screenshot FILE [WIDTH HEIGHT]` | Save the view as a PNG file after this frame, by default as large as the window, in full screen the whole screen in its pixels, with black bars if it isn't 16:9. The commands after it run in the next frame, so they don't change the picture. The game goes on for that frame, as with `wait 1`. Other sizes keep the 16:9 view, with black bars |
| `wait FRAMES` | Run the next commands this many frames later: with 1 in the next frame. E.g. to let the player fall |
| `fail crash\|overflow\|terminate\|reset\|hang SECONDS` | Make the game fail, to try how it reports that, see [Crashes](#crashes): crash by writing to memory that isn't there; crash by calls that go on until the stack is full; end by an exception that nothing catches; act as if the graphics driver was reset; or stop the main loop for SECONDS, at most 3600. On Windows and under Wine, all but the last end with a message box that waits for a click, also in a run with `--exec` |
| `quit` | Quit the game after this frame, without running the commands after it |

Commands that take `[on|off]` toggle the setting when run without it, and log the new state. Numbers may
start with `+` or `-`. `--screenshot FILE.png` is short for `--exec "screenshot FILE.png"`, with
`quit` after all other commands.

## Profiling

`profile FRAMES` measures the next FRAMES frames and then logs, for each phase of a frame, the mean, median, 95th
percentile and longest duration in milliseconds, with the frames per second, the size of the picture, whether vsync
is on, and the lights and the triangles (of the world, the chests, the torch handles and the doors) of the last picture
of the game. The profile measures the frame of the command and the next ones:

- **frame**: the whole frame, without handling the events at its end, which takes little time.
- **update**: everything before drawing: the console commands, input, the game's update with the player's movement,
  sounds and saves.
- **draw**: issuing the OpenGL calls of the picture and the overlays on the CPU.
- **gpu**: the GPU's work on the same, measured with timer queries. Its results come in a frame or two late, so a
  profile of very few frames may have fewer of them, or none.
- **swap**: showing the picture, which waits for the GPU to finish and, with vsync, for the screen. Screenshots taken
  in the frame count here, with their GPU work, which gpu leaves out.

If gpu is about as long as frame, the GPU limits the frame rate, and swap shows the CPU waiting for it. With vsync on,
frames take at least a refresh of the screen, so `vsync off` comes first, e.g. at the start of the level of seed 7,
after the first frames, which draw the shadow maps:

```sh
./build/manifold 7 --exec "vsync off; wait 60; profile 300; quit"
./build/manifold 7 --exec "vsync off; wait 60; run 600; profile 600; quit"   # while running forward
```

Runs with `--exec` use a window. To profile in full screen, as the game is usually played, pipe the commands into a
normal run, see [Console](#console). On a computer with two GPUs, OpenGL may use the slower, built-in one; the log
names the GPU at the start (`OpenGL ...`). Build with `-DCMAKE_BUILD_TYPE=Release` (see [README.md](README.md)) to
measure the CPU phases as in a release.

## Debug overlay

F3 or the `imgui` command shows a window in the top right corner that is used with the mouse:

- **Frame**: frames per second, a graph of the last frame times, and how many lights were drawn, how many
  of them with shadows, and how many shadow maps were drawn in this frame.
- **Player**: position, yaw and pitch, vertical speed, whether the player stands on something, the party's
  mana, whether Levitate is in effect, and a checkbox for noclip.
- **View**: checkboxes for the arrow, the crosshair, lighting and shadows, as the commands of the same names
  set them, and Only AO, as `ao_only` sets it.
- **Lights**: the ambient light; the color, intensity and range of the player's light; the intensity and
  range of the torches; the intensity and range of the exit's light; ambient occlusion: whether it is on, its
  radius, strength, bias, samples and resolution divisor; the most lights drawn at once, the distance over which
  they fade out before they are left out, the shadow bias (from -5 to 5 cm; a negative one counts surfaces as
  farther from the light than they are), and Shadow midpoints, as `shadow_midpoint` sets it. Reset lights puts them
  back as `data/constants.json` sets them (the most lights and the shadow bias to their defaults in code), with the
  level's ambient light. Each new level sets the ambient light again.

Ctrl+click on a slider to type a value. While a value is typed, or a control is held with the mouse, the
keys don't move the player and don't open the console; only F3 still works. Clicks on the overlay don't
activate what the game shows behind it. The overlay can't be used while
the console is open. Screenshots don't show it, but they show the lights it set.
