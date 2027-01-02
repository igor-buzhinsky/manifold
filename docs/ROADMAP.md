# Manifold — Roadmap and Changelog

*Manifold* is a working title. It is a hobby first-person fantasy game played by a party of mages.
It looks and feels like *Daggerfall*, but is structured as a linear series of
rogue-like, procedurally generated 3D levels. There is no story or lore yet.

## Goals and constraints

- Runs on Linux, with full-screen support.
- Low performance requirements, no fancy graphics: a low-fi, retro look.
- Textures and models come from free sources or are AI-generated.
- Believable lighting is a core feature: dark levels lit by the player's light spell
  and by multiple other light sources.
- Open and non-commercial.

## Technical decisions

### Language and build

- **C++20**.
- **CMake** with Ninja, pulling dependencies with FetchContent. Only the development packages that SDL3 needs come
  from the system.
- **clang-format** and **clang-tidy** enforce the style (see [CODING_STYLE.md](CODING_STYLE.md)).
- **GoogleTest** for unit tests. Game logic lives in the `manifold_core` library, which has no window or
  OpenGL code, so it can be tested.

### Libraries

| Concern | Choice | Status | Notes |
|---|---|---|---|
| Window, input, full-screen, audio | **SDL3** | In use | Built from source as a static library. Works on Wayland and X11. |
| Rendering API | **OpenGL 4.1 core** | In use | The newest version on macOS. 4.5 is considered, see [DECISIONS.md](DECISIONS.md). Vulkan is not worth the effort for this scope. |
| GL loader | **glad 2** | In use | Generated for OpenGL 4.1 core and kept in `external/glad/`, see [DECISIONS.md](DECISIONS.md). |
| Math | **GLM** | In use | |
| Images | **stb_image**, **stb_image_write** | In use | stb_image loads textures (PNG only), stb_image_write saves screenshots. |
| Models | **cgltf** (glTF 2.0) | Planned | glTF is the single asset format. Blender converts other formats to it. |
| Collision | Own code | In use | See below. **Jolt Physics** is considered, see [DECISIONS.md](DECISIONS.md). |
| Debug UI | **Dear ImGui** | In use | The debug overlay (F3): live tuning of lights, frame times, player state. |
| Game UI | Own code | In use | Menus, the inventory, the spellbook and the party screen: own controls drawn with the console's blocky font, see [DECISIONS.md](DECISIONS.md). |
| Navigation | **Recast/Detour** | In use | Navmeshes for monsters, built from the 3D geometry, so also for floors above each other; DetourCrowd moves the monsters. See [DECISIONS.md](DECISIONS.md). |
| Sound decoding | **stb_vorbis** | In use | OGG Vorbis, decoded when the game or a level starts. SDL3 mixes up to 4 sounds at a time, and a loop besides them. |
| Save files | **nlohmann/json** | In use | Saves are plain JSON, see [DECISIONS.md](DECISIONS.md). |

Rejected alternatives:

- **raylib**: the fastest start, but HDR and multi-light shadows would mean working around it.
- **Godot**: gives most features for free, but most code would be GDScript instead of C++.

### Architecture principles

The core is fully 3D, so that water, levitation and arbitrary 3D objects can be added later without
rewrites.

- All positions, velocities and transforms are `vec3`. Nothing in the game logic assumes `(x, y)`.
- No grid or raycaster renderer. The renderer draws arbitrary triangle meshes.
- **Collision is our own code**, not Jolt. The player is a vertical cylinder that moves and slides against
  rotated boxes, ramps and the level bounds, in 3D. Gravity, jumping, landing, and sticking to ramps
  when walking down them work on top of this. This was simpler than Jolt for the shapes needed so far,
  and is good C++ practice. The world sorts obstacles, ramps and doors into grids of 2 m cells, so each move
  and ray cast tests only those near the player or the ray. Replacing it with Jolt Physics is considered,
  see [DECISIONS.md](DECISIONS.md).
- A level is a 3D data structure: obstacles, ramps, bounds, gravity and the player start (position and yaw). Later also
  lights. Water is one surface height per level, not volumes (see [DECISIONS.md](DECISIONS.md)). Generators may work on a 2D grid internally, but nothing
  downstream depends on that.
- Level generation is deterministic from a seed, so levels can be reproduced for debugging. All random choices are
  made with the helpers of `src/util/random.hpp`, whose results are the same on every platform (see
  [DECISIONS.md](DECISIONS.md)).
- Each level can have its own gravity. The jump take-off speed is the same everywhere, so the player
  jumps higher where gravity is weaker.

### Rendering and lighting principles

- **Linear-space lighting** from the start, converted to sRGB for the display.
- **Tonemapping** (Reinhard, for now in the main shader). A level with zero ambient light is truly dark.
  A separate HDR render target can come when post-processing needs it.
- Point lights with inverse-square falloff and a smooth range cutoff.
- Omnidirectional shadows from cubemap shadow maps, limited to the nearest N lights. (The first plan was
  about 4–8. Static lights made more affordable: all 31 torch lights in use cast shadows, see v0.2.)
- Forward rendering first. Move to clustered forward or deferred only if the light count requires it. A depth
  pre-pass (except in cutaways) lets the lighting run only once per pixel, for the nearest surface, and each pixel
  skips the lights out of its range, with their shadow map lookups.
- Retro look: low-res textures with nearest-neighbour filtering, optional low-res render target,
  distance fog, billboard sprites for items and creatures.

## v0.1 — Exploration prototype (finished: 2026-11-11, commit 3d75613)

Scope: walk around a randomly generated level in the dark with a light at the player. Done:

- SDL3 window with an OpenGL 3.3 context. The view keeps a fixed aspect ratio inside the window.
  `--screenshot FILE.png` saves the first frame and exits, which helps to check rendering.
- First-person camera: keyboard turning and looking up and down (at most 30°), WASD movement.
- **Gravity and jumping**: one jump per Page Up press; the height depends on the level's gravity.
- **Collision** with sliding along walls, ramps that can be walked up and down, and a noclip cheat
  for flying through everything.
- **Level layouts**, chosen at random with configurable probabilities, or with `--layout`:
  - **Rooms** (the default): rectangular rooms on a grid of 2 m tiles, connected by openings in their
    walls, in three layers on top of each other. Holes of 1 × 2 tiles lead down to the next layer, and
    some of them have a ramp under them that leads back up. A text plan of the level is printed.
  - **Debug**: scattered rotated blocks on the floor and under the ceiling, plus ramps, in an open area.
  - The player never starts inside an obstacle, and all rooms are reachable.
- **Lighting**: one warm point light at the player's eyes plus a small ambient term. Linear-space
  lighting, Reinhard tonemapping and sRGB output. A 1 m checker pattern on all surfaces stands in for
  textures and shows scale (replaced by textures in v0.2).
  - Shadows are not needed yet. A light at the camera position lights exactly the surfaces the camera
    can see, so its shadows are never visible. This changes once the light is offset (for example held
    in a hand) or other lights are added.
- Logging to stderr with info, warning and error levels.
- Unit tests for geometry, collision, level generation, game logic and logging.

## v0.2 — Lighting and level structure (finished: 2026-11-15, commit bf38f65)

Scope: lights, shadows and textures in levels of several layers, a series of levels connected by exits, doors,
and tools for inspecting the game. Done:

- **OpenGL 4.1**: the renderer moved from 3.3 core to 4.1 core, which is as far as macOS goes, and loads OpenGL
  with glad instead of libepoxy, which helps Windows and macOS support (see [DECISIONS.md](DECISIONS.md)).
- **Console**: commands that inspect the game, for testing levels by hand and for scripted checks, see
  [DEBUGGING.md](../DEBUGGING.md). They are typed into the in-game console window (the `/~ key), into
  the terminal the game was started from, or given with `--exec`; `--screenshot` is short for a script.
  Commands: `help`, `level_info` (its text depends on the layout), `camera`, `teleport`, `next_level`,
  `noclip` (no longer a key of its own), `cutaway` (leaves out everything above a height, to look into a layer
  from above), `arrow`, `crosshair`, `lighting`, `shadows`, `imgui`, `doors`, `door`, `activate`, `screenshot`
  (of any size, drawn off screen), `wait` and `quit`. The console window shows the log and has an input line with
  history. Its parts are reusable for the game's interface later: `TextField` (a line of typed text),
  `OverlayMesh` (rectangles and text in screen pixels, with the blocky stb_easy_font in cells of equal width) and
  `OverlayRenderer`.
- **Level exit**: a cube floating above the floor, drawn as a portal in its own draw call: it spins slowly, glows
  without lighting, and its faces show a pixelated blue swirl with sparkles inside a bright frame. The darker parts
  of the swirl, and faces seen from the side, are partly see-through. A slowly pulsing blue light, which casts
  shadows, sits at its center, and the portal pulses with it. Touching the cube starts the next level, with a seed
  derived from the current one and the layout chosen as for the first level (`--layout` applies only to the first
  level), which is a minimal version of the linear series of levels. Room levels put it in the center of a random
  floor tile on another layer than the start, away from holes and openings (`E` on the plan); the debug layout puts
  it anywhere free. `next_level` starts the next level from the console.
- **Doors between rooms** (see [DECISIONS.md](DECISIONS.md)): each opening of a room level gets a door with a
  chance chosen for the level from 10% to 100%. A closed door blocks movement and light. A door is two halves with
  a texture made in code, between two dark frames that are static obstacles. All doors of a level are of wood or
  all of metal, each with a chance of 50%. E (or the `activate` command) casts a ray from the eyes up to 2 m: on a
  closed door it opens it, on a frame it opens or closes the door, and on a moving door it does nothing. The halves
  slide into the walls in one second, and the door blocks the player until it is fully open. It doesn't close while
  the player stands in it. The halves cast shadows: while a door moves, the shadow maps of the lights that reach it
  are drawn again in every frame. A thin white crosshair with a black outline marks the center of the view that E
  activates.
- **Multiple point lights**: torches, static light sources with color and flicker. Room levels get torches on random
  wall sides facing a room (5–10% of them, random for each level), debug levels on their outer walls. All torches of a
  level have one flame color: orange (50%), blue or green (25% each). A torch is a six-sided handle in the world mesh
  (untextured, with a per-vertex color) and a flame sprite: an upright quad facing the camera's position, painted by a
  shader as a pixelated, flickering teardrop. Each frame, the player's light and the 31 torch lights nearest to the
  player (by distance minus range) go to the shader in a uniform buffer; the light of the level exit competes with the
  torches for these places. Torch lights flicker and fade out smoothly at 6 m (9 m since v0.3, see Torch range below).
  The player's light also has a range (15 m), and every light treats surfaces closer than 0.3 m as 0.3 m away, so the
  wall behind a flame doesn't turn white. Lights don't pop when they enter or leave the nearest 31: when lights are left
  out, the gap (distance minus range) of the first one left out is the cut, and chosen lights fade out over the last 2 m
  before it. A light that is replaced has faded out fully, and the one that takes its place comes in from zero. This
  needs no state between frames.
- **Shadows**: cubemap shadow maps for torch lights and the light of the level exit, up to 31 at once, all in one
  cubemap array texture, with each light's six faces drawn in separate passes. The player's light casts none,
  because it is at the camera, where its shadows can't be seen (and the player has no body yet). Torches and the
  world don't move, so each torch's shadow map is drawn once, when the torch becomes one of the nearest, and kept
  in one of 48 slots of a 256 × 256 depth cube map array (about 38 MB). The slot used longest ago is reused.
  Drawing all 31 maps on the first frame took about 0.2 s before midpoints (see below), which draw each map twice.
  A map stores the distance to the faces that point away from the light (back faces), divided by the range, so lit
  surfaces never shadow themselves and a 5 mm bias is enough. For this, the shadow pass also draws faces that the
  visible mesh leaves out: a shell behind the one-sided floor, ceiling and boundary walls, and the hidden tops and
  bottoms of blocks and ramps. Back faces alone let light leak into corners where a surface in shadow meets the
  occluder, such as the floor behind a wall, so now, by default (`lighting.shadows.midpoint` in
  `data/constants.json`), a map stores the midpoint between the nearest back face and the nearest front face, drawn
  in two depth passes that a full-screen pass combines, which is half the occluder's thickness nearer to the light.
  Lookups use
  hardware comparison with 2 × 2 linear filtering. Torch handles and the player cast no shadows (see "Later
  (unordered, low priority, might not be done)").
- **Textures**: each level uses one random texture (chosen from the level seed) for walls, floor and ceiling,
  instead of the checker pattern, from the PNG files under `assets/textures/` (since v0.4, those of the asset
  mapping), at most 128 × 128 pixels, with nearest-neighbour filtering.
- **Dear ImGui debug overlay**: F3 or `imgui [on|off]` shows a window with the frame times, what the renderer
  drew, the player's state, the view switches, and sliders for the lights and the shadow bias. The lights are a
  `LightSettings` in `ViewSettings`, so screenshots use them too. A shadow map is drawn again when the range of its
  light changes.

## v0.3 — Game menu, party and rudimentary spellcasting (finished: 2026-11-20, commit 650f5e2)

Scope: menus, saving and loading, sound, a party of characters with mana and the first spells. Done:

- **Ambient light**: half of the levels (chosen from the level seed) have no ambient light, the others have
  ambient light of the hue of the level's texture (its mean linear color scaled to a set luminance, so that
  light and dark textures give equally bright light), which lights the level with no visible source.
  `level_info` shows it. Since v0.5, ambient occlusion darkens it in corners and next to obstacles, see "Ambient
  occlusion" in v0.5.
- **Faster collision**: the world sorts its obstacles, ramps and doors into grids of 2 m cells (`SpatialGrid`), and
  collision tests only those in the cells under the player, instead of all of them (about 12k obstacles and 660
  doors in room levels; 1.7k to 2.9k obstacles since v0.4, see Faster rendering). A move takes about 0.5 µs instead of
  58 µs. Ray casts test only the obstacles and doors in the cells under the box around the ray, which is small for
  short rays such as the reach for activating doors.
- **Audio: footsteps, entering portals, doors**. Portals: each level picks its exit sound among the OGG files in
  `assets/sounds/portal/` from the level seed, and plays it when the player enters the exit (SDL3 audio, decoded with
  stb_vorbis). Doors: level generation gives each door a random open and close sound, from `assets/sounds/door_open/`
  and `assets/sounds/door_close/`, played when the door starts to move. Footsteps: the directory of the level's texture
  (grass, wood, metal or stone) gives the level's texture kind, and walking plays a random footstep of that kind every
  metre (every 1.5 m running, since v0.4). Since v0.4, the files of each use are listed in the asset mapping, and the
  texture's key there gives its kind.
- **Saving and loading**: the game saves itself when it starts and when the player reaches a new level, in one save
  (`save.json` in the user's data directory, `~/.local/share/manifold/` on Linux; since v0.4 there is also a save of
  the middle of the level, see "Saving in the middle of a level" under v0.4), so a level that is left can't be returned
  to. Until v0.4, F9 or the `load` command started the saved level again from its start. A save holds the level seed,
  the level number, the game time at the level's start and a layout given with `--layout`; the level is generated again
  from them. Runs with `--exec` don't save, so test runs keep the player's save.
- **Game menu and start menu**: Escape opens a vertical menu over the dimmed game, which is paused while it is open:
  Resume, New game, Load game and Exit game. Ctrl+Q quits at once. When the game starts and there is a save, a menu of
  the same style on black asks whether to continue it, to start a new game, which replaces the save only once it is
  chosen, or to exit. (Later, the game menu and the start menu got Quick help, which lists the main keys and points
  to the portal, and the game starts with a menu of New game, Quick help and Exit game also without a save.) Menus
  are used with the arrow keys and Enter or with the mouse. They are built of the game's own controls
  (see [DECISIONS.md](DECISIONS.md)): a stack of screens (`ScreenStack`), each a `Screen` that lays itself out anew
  for every event and drawing; `MenuScreen` with a `ButtonList`, drawn as an `OverlayMesh` in shared colors
  (`ui_style.hpp`). Later screens, such as the party screen with tabs, add controls to this. The `menu` command opens
  and closes menus, and screenshots show them.
- **Activating with the mouse**: a click with the left button over the game activates what the clicked point of the
  view shows, as E does at the center: a ray from the eyes through that point (`Camera::ray_direction`), with the
  same 2 m reach. Since the point can be anywhere in the view, clicks reach things that E can't, beyond the 30° that
  the view can be turned up or down, which is fine for now. Clicks are ignored while a camera put in place with
  `camera` shows the view. `activate X Y` does the same from the console.
- **Basic party implementation** (see [DECISIONS.md](DECISIONS.md)): a new game makes a party of 3 characters, which
  moves as one body, the player. Each gets another portrait, chosen at random from the game's seed among the PNG files
  in `assets/portraits/male/`, `female/` and `any/`, and the gender of its directory, or a random one in `any/`. If
  there are too few portraits, a warning is logged and the last characters get none. (Since v0.4, the portraits are
  the files of keys of the asset mapping, and the save holds their keys and indices.) Each character has current and
  maximum hit points (100), which nothing lowered yet (falls do since v0.4). The portraits are drawn scaled down in the
  bottom-left corner of the screen, side by side with small gaps (`layout_party_hud()`, textured by `ImageRenderer`),
  with a thin red bar of hit points below each, or an empty dark place for a missing portrait. The save holds the party
  at the start of the level: portraits, genders and hit points. `party` lists the characters, and the `hp` cheat sets
  their hit points.
- **Portable random choices** (see [DECISIONS.md](DECISIONS.md)): all random choices made from a seed (levels,
  textures, sounds, ambient light, the party) use the helpers of `src/util/random.hpp` on the raw output of
  `std::mt19937_64`, instead of the standard distributions and `std::shuffle`, whose results differ between standard
  libraries. So the random choices of a seed are the same on Linux, Windows and macOS. Levels may still differ, since
  the math functions such as `std::cos`, which level generation also uses, may differ in their last bits between
  platforms (see The same levels on every platform below). A test (`PortableRandomChoices`) fails if a source uses the
  standard tools, and `random_test.cpp` pins the results for a seed. Levels of a seed are not those of before, so the
  save format version is 3, which also refuses saves of version 2, the first with a party.
- **Spells and mana** (see [DECISIONS.md](DECISIONS.md)): the party has shared mana (`PartyMagic`), 100 of 100 at the
  start, which regains 1 per second of game time. Spells are effects that last 60 seconds (Waterbreathing, added in v0.4,
  lasts 120): casting one costs mana and starts its duration, also again while it is in effect, without adding what was
  left. Without enough mana, a cast does nothing. **Candlelight** (C, cost 5) is the party's light at the eyes, which
  was always on before, so a new game starts darker; without it the torches get its place among the lights drawn.
  **Levitate** (L, cost 10) turns off gravity: Page Up / Page Down fly as with noclip, but with collision, without
  footsteps and sticking to ramps; when it ends in the air, the party falls from rest. Loading moved from L to F9. The
  spells in effect are listed in white boxes in the top-right corner, and a blue bar in the bottom-right corner shows
  the mana (`spell_hud.hpp`). The save holds the mana and the spells in effect at the start of the level, with the time
  left of each, so the save format version is 4. The `cast` command casts a spell as its key did, the `mana` cheat sets
  the mana, and `party` shows both. In v0.4, C opened a spellbook instead, and L no longer casts Levitate, see Spellbook
  there.
- **A torch at the start**: the first level of a game gets an extra torch on the wall nearest to where the player
  starts, so the party isn't in the dark before casting Candlelight. In v0.6, the start is chosen together with its
  torch instead, see A lit start there.
- **Torch range** of 9 m instead of 6 m, so rooms are less dark. The light changes little within 3 m, so the gain is in
  the far parts of rooms. More torches now reach a door, whose shadow maps are drawn again in every frame while it
  moves (see Fewer shadow maps per frame below), and more torches compete for the places of the lights drawn.
- **Spells that end soon**: the box of a spell blinks in its last 10 seconds, shown for half a second and hidden for
  half a second, by the spell's time left in game time, so it stops while the game is paused (`spell_box_visible()`).
  A hidden box keeps its place, so the boxes below it don't move.

## v0.4 — Inventory, water, spellbook, mouse look, Windows support (finished: 2026-12-02, commit 5337611)

Scope: items in chests and the party's inventory, water with swimming and drowning, damage from falling, a spellbook
with new spells, running and mouse look, saving in the middle of a level, game settings in data files, more sounds,
faster rendering, and Windows support. Done:

- **Small chests** (`Chest`): boxes with a lid of another color, at a small gap from a wall, without collision.
  In room levels, each room at least 2 x 2 tiles, except the start room, gets one with a chance of 20%, at a random
  wall side of a tile that isn't part of a hole or a ramp, isn't next to an opening and isn't the exit's tile. The
  debug layout puts one below every third torch, unless an obstacle, a ramp or the exit is in the way. 20% of
  chests are golden, the others wooden. A chest is an object of its own in the world, not a part of a wall or a floor
  tile, so it stays if a wall goes. Activating a chest does nothing yet (since the asset mapping below, it plays the
  chest's sound, and since the inventory below, it shows what the chest holds). Chests are drawn with the world and
  cast shadows.
- **Asset mapping** (see [DECISIONS.md](DECISIONS.md)): `assets/asset_mapping.json` lists the files of each use,
  by keys such as `DOOR_OPEN_SOUNDS`, `CHEST_OPEN_SOUNDS` and `LEVEL_TEXTURES_GRASS` (`AssetMapping`), so assets can
  be remapped without building the game again, and one file can serve several uses. Game objects keep the index of
  their file among those of its key, not its name: doors, chests and exits their sounds, levels their texture, and
  characters their portrait, also in the save (format version 5). Level generation chooses them, each from its own
  random numbers. A file that can't be used gives no sound, a plain grey texture or an empty portrait, after a
  warning. Activating a chest, which ray casts now hit, plays its sound, one of the door opening sounds for now.
- **Looking up and down by 40°** instead of 30°, so that E reaches a chest on the floor more easily. (Since Dropping
  items below, 45°.)
- **Screenshots wait a frame**: the commands after `screenshot` run in the next frame. A screenshot is drawn after
  the commands of its frame, so a `teleport` right after it used to show in the picture.
- **Full-screen mode and settings files**: `settings.json` in the root of the repo (next to the executable in a copy
  of the game) holds the game's settings, and the player's `settings.json` next to the save replaces what it gives
  (`src/settings/settings.hpp`). `fullscreen`, `true` in the game's file, fills the screen at the desktop's
  resolution without changing the screen's mode, in its pixels also on high-DPI screens. The 16:9 picture is scaled
  to fit, with black bars, as in a window (`fit_viewport()`). Runs with `--exec` or `--screenshot` stay in a
  window.
- **Running** with Shift, at 4.5 m/s (4 m/s since v0.6), and **a slower walk** of 2.5 m/s (2 m/s since v0.6) instead of
  3 m/s, which was a jog. Only the forward part of the movement, in the horizontal direction of the view, is faster. A
  frame in which running would be pushed back sideways by a wall, a block or a door by more than half of its movement,
  i.e. a run into it at more than 30°, moves at walking speed instead; ramps push straight up, so running up them stays
  fast. Running works with noclip, but not with Levitate. A running footstep is 1.5 m instead of 1 m, about 3 steps per
  second. The `run FRAMES` console command runs like `walk FRAMES` walks.
- **Momentum in the air**: after a jump or a step off a ledge, without noclip or Levitate, the player keeps the
  horizontal velocity of the take-off (`Player::horizontal_velocity()`, from the actual movement of the last frame),
  whatever the keys, so a running jump goes farther and can't be steered. What stops the player, such as a wall,
  also removes that part of the velocity. Teleporting, noclip and Levitate leave the player at rest, so a fall after
  them is straight down. At the start of a level, the player stands on the floor.
- **Stopping at narrow gaps**: in a gap narrower than the player, e.g. between the high end of a ramp and a
  wall in debug levels, each push out of one side went into the other, and the pushes ran out before the shallow one
  out of the floor, so the player was left inside both sides and below the floor, and lost the ground for a frame
  (and, with momentum in the air, the keys for a few). Now a step of `move_and_slide()` whose pushes don't get a
  body that was free before it free again (to less than 0.1 mm) moves only vertically, so the player stops at such a
  gap, and overlaps are pushed out up to 16 times per step instead of 4. A player who is in such a gap already, after
  `teleport` or noclip, is pushed as before, so they can walk out. In a simulation of 80 levels with random walking,
  the short losses of the ground went from 116 to 0.
- **Tools for checking changes**: a limit of 60 s on each test, and limits on the loops of tests that wait for
  something. `manifold_sim` (`src/sim/movement_sim.hpp`) plays 40 seeds of each layout with random input, opening
  and closing doors near the player, and checks the player's movement after every frame: brief losses of the ground,
  overlaps, endless falls and speeds above running. It catches the collision bug of narrow gaps fixed above on the old
  code. `scripts/scratch_build.py` builds throwaway programs against `manifold_core`. The `player_info` console command
  shows the player's position, view, velocity, whether they stand on the ground, noclip and Levitate; `level_info` no
  longer shows the player.
- **Mouse look** (see [DECISIONS.md](DECISIONS.md)): M turns it on and off while playing, and the `mouse_look` setting,
  `false` in the game's `settings.json` (`true` since v0.5), says how the game starts; `mouse_sensitivity` is in degrees
  per unit of mouse motion. While it is on, SDL's relative mouse mode hides the pointer and keeps it in the window,
  mouse motion turns the view (`mouse_look_rotation()`, `PlayerInput::mouse_rotation`) within the same 40° (now 45°)
  of pitch, and a left click activates at the center, as E does. Menus, the console and the debug overlay pause it,
  since they need the pointer. Runs with `--exec` or `--screenshot` start with it off.
- **Items and the party's inventory** (see [DECISIONS.md](DECISIONS.md)): `data/items.json` lists the kinds of items
  (`ItemCatalog`), each with a name, a value hidden from the player, a weight in grams and a chance, and `ITEM_ICONS` of
  the asset mapping gives their 64 × 64 icons. `data/` is a new directory for files that define the game rather than how
  it looks, which later also got the spells, the level layouts and other constants. The first items are ten gems,
  small and large, made from "Six grades of gems" (CC-BY 3.0) by `scripts/make_gem_icons.py`. Level generation fills
  each chest (`fill_chest()`, `ContainerLoot`) with 1 to 3 draws for a wooden chest and 3 to 5 for a golden one, each
  choosing an item by its chance among those worth 100 to 2000 (wooden) or 100 to 5000 (golden), and from 5 since v0.6;
  an item that would make the chest worth more than 2000 (wooden) or 6000 (golden) is left out and ends the filling, so
  chests often get fewer items than draws. The party shares one inventory (`Inventory`) without a limit of weight, kept from level to level and
  saved by the keys of its items. I opens it as a scrollable grid (`InventoryScreen`, `ItemGrid`), with the selected
  item's name and weight and the total weight; activating a chest shows the chest's grid next to the party's, with a
  Take all button (T). Items are moved by selecting them and clicking an empty cell, which puts them at the end of that
  grid, with Enter, or, with a chest open, by double clicking them; there is no drag and drop. The console has `items`,
  `inventory`, `give`, `chests` and `open`. (Since Stacking of items below, a cell holds a stack of items of a kind,
  and saves store the number of each stack. Since v0.6, each character has an inventory too, see Inventories of
  characters below, and the weight of all items that aren't equipped is limited, see Equipping items and limits
  of weight below.)
- **Game settings in data files** (see [DECISIONS.md](DECISIONS.md)): besides the items, `data/` holds `spells.json`
  (the names, costs and durations of the spells, and since Mass Heal below, their effect strengths),
  `level_layouts.json` (the settings of the room and debug layouts, such as the number of layers, and their
  probabilities) and `constants.json` (the player's size and speeds, the
  party's size, hit points and mana, the flames of torches, golden chests and the loot of chests, and the lights), so
  they can be tuned by restarting the game. `load_game_data()` reads them strictly: a missing, unknown or wrong field,
  or a layout that can't generate a level, stops the game with a list of all problems. The movement simulation reads
  them too; the tests use the defaults in code.
- **Casting sounds**: `SPELL_SOUNDS` of the asset mapping gives each spell, by its key (`candlelight`, `levitate`),
  the sound that plays when it is cast (`Game::take_casts()`, `SpellSounds`), from the spellbook or with the `cast` command;
  a cast that fails for want of mana is silent. Each spell has a sound of its own, from `assets/sounds/spells/`:
  Candlelight plays "Shimmer glitter magic" (CC-BY 3.0), and the other spells play sounds from Freesound.
- **Saving in the middle of a level** (see [DECISIONS.md](DECISIONS.md)): there are two saves. `save.json` holds the
  game as it is, written when a level starts, every 10 s of play (`autosave` and `autosave_interval` in
  `settings.json`) and when the game quits; `save_level_start.json` holds the start of the level, as the one save did
  before. Both have the same format, version 5: `save.json` adds a `progress` object (`LevelProgress`) with the game
  time, the party, its magic and items, the player's position, view and velocity, the state of each door and the items
  of each chest, which `Game::load()` puts back after generating the level again. Continue in the start menu, Load
  game (F9) in the game menu, Restart last level in both, and `load [level_start]` load them. Loading the start of the
  level leaves `save.json` until the next autosave or the exit, so F9 undoes a restart.
  Each file is written to a `.tmp` file first, which then replaces it.
- **Stacking of items** (see [DECISIONS.md](DECISIONS.md)): items of a kind share one cell of the inventory, which
  shows their number in orange at its bottom right if there are more than one. `Inventory` is a list of stacks
  (`ItemStack`: an `ItemId` and a count) with a hash map from the kind to the place of its stack, so adding an item
  takes constant time and a stack of any size the same memory. Items moved to the other inventory join their stack
  there or start one at the end. With a chest open, moving a stack of more than one item to the other side (a click on
  an empty cell there, a double click or Enter) first opens `ItemSplitDialog`, which asks how many, all by default,
  with a slider, - and + buttons and the keys; stacks aren't split within one inventory. Saves store each stack as an
  object with the item's key and its count, and read the keys of older saves as one item each (until v0.6, whose saves
  refuse older ones). `give` gives up to
  a million items.
- **Damage from falling** (see [DECISIONS.md](DECISIONS.md)): landing faster than 8.5 m/s, after a free fall of 3.7 m,
  hurts each living character of the party by its own damage: 100 hit points, those of an ordinary person, times
  (v² - 8.5²) / (18² - 8.5²) for the vertical landing speed v, so 100 on average at 18 m/s (16.5 m), times a random factor
  from 0.7 to 1.3 drawn for each character (`apply_fall_damage()`, `src/party/fall_damage.hpp`). The numbers are in the
  `fall_damage` group of `data/constants.json`. The random numbers come from the level's seed, so the same play gives
  the same damage. A landing that hurts (`Game::last_fall_impact()`) turns the picture red for half a second of game
  time, from 25% to 60% opaque by the largest damage dealt, also beyond the hit points left (`damage_flash_opacity()`).
  A character at 0 hit points is dead (`Character::dead()`), with a gray portrait, and takes no more damage; once all are
  dead (`Game::defeated()`), the main loop opens the Game over menu (`make_game_over_menu()`: Restart last level,
  New game, Exit game), which can't be left with Escape. Then `save.json` is deleted, so that the game can't go back to
  just before the death, and while the party is dead, neither save is written and the exit doesn't start the next level.
- **Faster rendering**: the `profile` console command measures the phases of frames, also the GPU's work (see
  Profiling in [DEBUGGING.md](../DEBUGGING.md)). It showed that the GPU set the frame rate of room levels, almost all
  of it in the lighting of each pixel: 14–20 FPS in full screen on a built-in Intel GPU. Each pixel now skips the
  lights out of its range, a depth pre-pass lets only the nearest surface be lit, and the walls and the floors between
  layers are blocks of a rectangle of tiles each instead of one per tile (`cover_with_rectangles()`), so room levels
  have 5 to 7 times fewer obstacles and 3 to 4.5 times fewer triangles, which also makes drawing the shadow maps at
  the start of a level 3 to 4 times faster. The start of seed 7 in full screen went from 19.7 to over 100 FPS on that
  GPU.
- **Dropping items on the floor** (see [DECISIONS.md](DECISIONS.md)): the Drop items button of the party's inventory
  shows the party's items next to those of a pile on the floor (`ItemPile`, `Game::drop_pile()`), titled "Items on the
  floor", where they are moved as into a chest. A drop puts its pile 0.4 m in front of the player, where they face, on
  the floor that a thin probe finds there (`Game::drop_point()`): only while the player's feet touch a floor, also while
  levitating or swimming, and only if that floor is less than 1 m lower than the feet, so up or down a ramp but not over
  a hole. A pile is a circle of 0.2 m, the rest of the player's radius, so it is within the player's circle; a drop
  whose circle overlaps piles on the same floor (within 0.5 m of height) joins the one it overlaps most
  (`pile_for_drop()`), and a pile without items is removed at the next update. A pile is drawn at its center as a bag, a
  billboard of "Bag Icon" by Flowly (CC0, `ITEM_PILE_SPRITES` of the asset mapping), lit like the world with shadows,
  turned to the camera's position and leaning back to face it from above. It has one of four sizes by the weight of its
  items, 0.3 m below 5 kg, 0.45 m from 5 kg, 0.6 m from 20 kg and 0.8 m from 60 kg (`bag_size_index()`), each with the
  picture scaled down on the CPU to the 64 pixels per metre of the textures of levels, so it is as blocky as the walls
  (`scale_to_texel_density()`), with the numbers in the `item_piles` group of `data/constants.json`. Activating a bag,
  which has no collision, shows its items as for a chest; it is within reach if the view meets it within 2 m of the eyes
  horizontally, and E opens the pile in front of the party's feet if the view points at nothing else. Piles are saved in
  the progress of `save.json` (`piles`, optional, so the format stays version 5). Looking up and down now reaches 45°
  instead of 40°, which also makes chests easier to activate. The console has `drop`, `piles`, `open pile N` and `open
  drop`. (Since v0.6, the button drops the items of the selected tab, the party's or a character's, see Inventories of
  characters below.)
- **No loss of the ground in very short frames**: standing still, gravity pulls the player down by g·dt² in a frame, and
  the push back out of the floor tells that they stand on it. In a frame shorter than about 0.15 ms, at a height of 6.6
  m, that is less than a float can add to the height, so the player lost the ground for a frame, which disabled the Drop
  items button and could lose a jump; it happened with vsync off at thousands of frames per second, and in the first
  frames of runs with `--exec`. After moving, a player on the ground now looks for the ground at least 1 mm below
  (`Game::kMinSnapDistance`), as walking down a ramp already did farther.
- **Water and swimming** (see [DECISIONS.md](DECISIONS.md)): 30% of levels (`water.level_chance` of
  `data/constants.json`) are flooded up to a height drawn uniformly from the bottom of the level (z = 0) to 1 m below
  the player's eyes at the start (`choose_water_level()`, from the level's seed with its own salt), also in the debug
  layout, as `Level::water_level`. The heights from 1 cm below to 10 cm above each floor and within 1 cm of each ceiling
  (`Level::surfaces`) are left out since save format version 10 (`water.min_depth_on_floors` and
  `water.min_gap_to_surfaces`). Everything seen through water is tinted blue over 1 m and fades into the color of the
  water over 7 m of the line of sight under water, in every shader of the world (`through_water()`,
  `src/render/water.hpp`); the color of the water is lit by the lights around the camera, at least 3 m away, so it is
  dark in the dark. The surface is a rectangle over the level, drawn after the opaque things with blocky ripples that
  drift, lit as the world, see-through from above (more at a steep view) and nearly opaque from below. Walking slows
  down with the depth at the feet, from the walking speed to the swimming speed of 1.2 m/s at 80% of the player's
  height, and running slows down to walking at 50%. From 80%, the player swims (`Game::swimming()`): no gravity, Page Up
  and Page Down swim up and down as with Levitate, at 1.2 m/s, no higher than floating with the feet at that depth, and
  a fall into the water slows down to the speed of the keys with a time constant of 0.3 s. Swimming up and towards a
  ledge whose top is at most 0.5 m above the water climbs onto it (`Game::climbing()`). Torches whose flame is under
  water go out (`Game::torches_out()`: no light, no flame), unless the torches of their flame burn under water in that
  level, which each level chooses from its seed with the chances of `water.burning_torch_chances`: orange 10%, blue 50%,
  green 40% (`choose_torches_burn_under_water()`). With the eyes under water, the party holds its breath for 60 s, then
  drowns: each living character loses at least 1 hit point per second, and faster once 100 (t / 120 s)² after t seconds
  without air grows faster, after 72 s, with the damage rounded up to whole hit points, so an ordinary person is dead
  after about 2.6 minutes under water (`advance_breath()`, `src/party/drowning.hpp`), and the picture turns 12% to 35%
  red by the damage, reddest when it kills an ordinary person. Above water, the breath comes back at 10 s per second.
  The numbers are in the `water` and `drowning` groups of `data/constants.json`. The breath is saved (format version 6,
  also since levels change with water). The `water` console command shows, sets or drains the water, `level_info` and
  `player_info` tell about it, and the movement simulation floods half of its first levels up to 2.5 m above the start,
  so the player swims.
- **Spellbook** (see [DECISIONS.md](DECISIONS.md)): C opens a spellbook over the paused game instead of casting
  Candlelight, and L no longer casts Levitate (`SpellbookScreen`). It lists the spells in short rows that scroll when
  there are more than fit, and shows the selected spell's name, description (`description` in `data/spells.json`),
  cost, duration and time left, as text that scrolls if it doesn't fit, with the party's mana and the Cast and Exit
  buttons. A click only selects a spell; a double click, Enter or Cast casts it and closes the book, if the party has
  enough mana. `open spellbook` opens it from the console.
- **Waterbreathing** (see [DECISIONS.md](DECISIONS.md)): a spell, cost 10, that lasts 120 s. With the eyes under water
  while it is in effect, the party doesn't drown, and drowning that had started stops, but it has no breath either:
  `advance_breath()` sets the air and the drowning time to 0, so when the spell ends under water, drowning starts at
  once. Above water, the breath comes back as without it.
- **Mass Heal** (see [DECISIONS.md](DECISIONS.md)): the first spell that takes effect at once instead of lasting. It
  costs 20 mana and heals 5 hit points of each living character, up to its maximum (`heal_party()`); dead characters
  stay dead. `spell_fields()` tells which numbers each spell has: a `duration` for one that lasts, an
  `effect_strength` (a positive integer) for one with a strength, or both, for spells to come. `data/spells.json` has
  only those fields of each spell, and the description tells the strength with the placeholder `{effect_strength}`,
  since the spellbook shows the duration but not the strength. A spell without a duration is never in effect, and a
  save with one in effect is refused.
- **Windows portability**, the first part of Windows support (see [DECISIONS.md](DECISIONS.md)): the game builds for
  Windows x86_64 with MinGW-w64, cross-compiled on Linux with `cmake/mingw-w64.cmake`, into executables linked
  statically, and its tests pass under Wine. Paths are text in UTF-8 (`path_to_utf8()`, `utf8_to_path()`), so that
  folders named outside the system's code page work on Windows, and textures, sounds and screenshots are read and
  written by the game's own file streams instead of stb's `fopen()`. On Windows, the game is a windowed program without
  a console: SDL_main.h gives it `WinMain()`, an error that stops it is shown in a message box, and nothing is read from
  the terminal. On every platform, the log also goes to `manifold.log` in the game's data directory, and the log of the
  previous run is kept as `manifold.old.log` (`set_log_file()`).
- **Windows in CI**: a CI job cross-builds the game for Windows with MinGW-w64, with warnings as errors, and runs the
  unit tests under Wine, on each push to `main` and each pull request that changes more than Markdown files; releases
  wait for it too. Agents also build for Windows locally after changes to platform code, file and path handling,
  system headers or CMake (see [AGENTS.md](../AGENTS.md)).
- **Windows releases**: each release also has a Windows archive, `manifold-VERSION-windows-x86_64.zip`, of a Release
  build cross-compiled like the CI job and made by `cmake --install`, which a job of its own builds before the release
  job builds the Linux one and makes the draft. The draft release is tried on a real Windows computer before it is
  published. The release notes tell how to start the game, which Windows may warn about since it isn't signed, and
  where its log is.
- **Sound of moving items**: each move of items between the party's inventory and a chest or a bag on the floor plays a
  sound of `ITEM_MOVE_SOUNDS` of the asset mapping, "grab-item" (CC0 1.0) from `assets/sounds/item_move/`, and Take all
  plays one for all items; moves within one grid are silent. `InventoryScreen` asks for it with a `UiSound`
  (`Screen::take_sounds()`), which `ScreenStack` collects after each event, so it isn't lost when the screen closes, and
  the main loop plays it. Activating a bag plays a sound of `PILE_OPEN_SOUNDS`, for now the same file, picked at random
  each time (`ObjectSounds`) rather than when the level is generated, since bags come and go during a level. (Since
  v0.6, the first sound also plays for items that move to or from the inventory of a character.)
- **Sound under water**: while the player's eyes are under water (`Game::eyes_under_water()`), a sound of
  `UNDERWATER_SOUNDS` of the asset mapping plays over and over, at 0.3 of its level, since the party may stay under
  water for minutes, and fades in and out in 0.3 s (`fade_level()`, `WaterSounds` in `main.cpp`). It also plays
  while a screen pauses the game, but not once the party is defeated (e.g. drowned), and pauses where it is when the
  eyes come out, to go on from there.
  `AudioOutput::play_loop()` plays it on an audio stream of its own besides the 4 voices, which SDL asks for more data
  when it runs short, so the loop has no gap. The sound is "Underwater [Loop] AMB" (CC0 1.0) from
  `assets/sounds/underwater/`, 15 s of it with the first second crossfaded so that the end joins the start.
- **Sound of surfacing**: when the player's eyes come up out of the water by their own move, after at least 0.5 s
  under it (`Game::kMinTimeUnderWaterToSurface`), so that dipping briefly under the surface doesn't repeat it, a sound
  of `SURFACING_SOUNDS` of the asset mapping plays at 0.7 of its level (`Game::take_surfacings()`, `WaterSounds` in
  `main.cpp`). The water draining, a teleport or another level doesn't surface. The sound is 2.55 s of "Coming up from
  underwater" (CC0 1.0) from `assets/sounds/surfacing/`: the splash of rising out of the water.
- **Splashes**: a footstep in water at least 5% of the player's height deep (`Game::kSplashDepth`, about the ankles)
  is a splash instead, and a swimmer with the eyes above water splashes every 1.2 m swum horizontally
  (`Game::kSwimStrokeLength`), about a stroke a second; floating, swimming up or down and swimming under water are
  silent (`Game::take_splashes()`). A random sound of `SPLASH_SOUNDS` of the asset mapping plays for each, at the gain
  of the footsteps (`WaterSounds` in `main.cpp`). The sounds are the 5 splashes of "Water Splash in Lake 05" (CC0 1.0)
  in `assets/sounds/splashes/`, cut by `scripts/cut_sounds.py`.

## v0.5 — Monsters (finished: 2026-12-15, commit 974cb46)

Scope: monsters of two types on navigation meshes, drawn as sprites rendered from 3D models and with sounds of their
own, which wake when they hear or see the party, chase and attack it, and can be hurt and killed with Burning Hands,
the first attack spell; ambient occlusion; and mouse look on by default. Done:

- **Navigation meshes** (see [DECISIONS.md](DECISIONS.md)): `NavMesh` (`src/nav/nav_mesh.hpp`) builds a navigation mesh
  of a level with Recast, from its 3D geometry: the floor, the obstacles and the ramps, whose insides are filled, so
  that it works for every layout and for floors above each other, without the grid of the room layout. It is split
  into tiles of 6.4 m, built on as many threads as the machine has, and `rebuild()` builds the tiles of an area again,
  for obstacles that will disappear later, e.g. when a lever is pulled. Obstacles aren't rasterized as triangles: their
  voxels are filled directly, and Recast is compiled with optimization also in Debug builds, so the mesh of a room level
  takes about 0.2 s to build in a Debug build (6 to 8 s before). Doors are built open, and the polygons of a door that
  isn't passable are left out of paths; each door knows its own polygons, so that one that opens or closes changes only
  theirs. Paths are searched and straightened with Detour.
- **Monsters**: `monster_count` of them (`data/level_layouts.json`; `monster_counts` of each type in the debug layout)
  stand on each level, at least `monster_min_start_distance` from the start, facing random directions: 3 skeletons and 3
  zombies at random places on the floor in the debug layout (8 m from the start), and 30 in room levels (20 m), in the
  centers of tiles of rooms other than the start room, one per tile, away from holes, the exit and chests, in groups of
  1 to 3 on neighboring tiles of a room, all of a group skeletons or all zombies, equally likely
  (`monster_type_weights`). Each group goes into its own part of the level (rooms that openings
  without doors and holes connect) while there are parts with free tiles that have no group yet; a part with the exit is
  4 times as likely, one with a golden chest 3 times and one with a wooden chest 2 times (see
  [DECISIONS.md](DECISIONS.md)). `Monsters` (`src/nav/monsters.hpp`) moves the awake ones (see below) as a DetourCrowd
  along the mesh towards the player, keeping apart from each other, until the gap between their bodies is
  `approach_distance` (0.05 m, about touching); then they stand until it grows by 0.05 m. Within 2 m of the player, each
  walks to its own point beside the player, if it can walk straight there, which follows the player closely, and no
  longer keeps apart from the others, only out of them, so that they gather around the player and come up again after a
  step back. A skeleton has 100 hit points and a zombie 150, which Burning Hands takes away (see below). The player
  collides with their bodies, slides off a monster that they fell onto at `slide_off_speed` (1 m/s), without walking or
  jumping on it, while it makes way, and pushes monsters out of the way at `push_speed` (0.2 m/s), as far as the mesh
  lets them go, so that monsters against a wall trap the player. A monster that ends up in the player's body, e.g. under
  a player who jumped, is moved out of it along the mesh, or, if the mesh keeps it from getting out, e.g. at a wall,
  back to where it stood before the crowd moved it. Their size and the slopes and steps they walk on are in the
  `monsters` group of `data/constants.json`, and the speed (2 m/s for a skeleton, 1.4 m/s for a zombie) and what else
  differs by type in its `types`, see "Types of monsters" below. They can't fly or swim: under water, they walk on the
  floor, slowed down by the depth in the proportion that slows down the player's walking (`WadingSlowdown`), from their
  `speed` to `swim_speed / walk_speed` of it where the water reaches 80% of their height. A level without monsters
  builds no mesh.
- **Monsters attack the party**: a monster whose body comes within `attack_reach` (0.15 m) of the player's,
  horizontally, at heights that overlap, attacks at most once per `attack_interval` of its type (2 s for a skeleton,
  2.5 s for a zombie), and hurts a random living character by `min_damage` to `max_damage` of its type (3 to 6 for a
  skeleton, 3 to 5 for a zombie; since v0.6, 5 to 10 and 5 to 8, less what armor takes) hit points, uniformly at random.
  The picture flashes red as for a landing. Monsters don't attack a player who flies with noclip. Saves keep the time
  until each monster's next attack.
- Saves keep where the monsters are and their hit points. The console commands `monster_info` and `navmesh` show them
  and their navigation mesh.
- **Types of monsters** (see [DECISIONS.md](DECISIONS.md)): skeletons and zombies (`MonsterType`), in groups of one type
  in room levels (`monster_type_weights`). Each type has its own sprites and `MonsterStats` (`types` of `monsters` in
  `data/constants.json`): height (1.7 m, and 1.47 m for a zombie, which has no head), speed, acceleration, hit points,
  time between attacks and damage; the radius, the navigation mesh, made for 1.7 m, hearing and sight are the same for
  all. Saves keep the type of each monster (until v0.6, saves without it gave the monsters of a level the types of their
  spawns, and added ones were skeletons), `level_info` and `monster_info` show it, and `spawn_monster` takes it.
- **Monster sprites** (see [DECISIONS.md](DECISIONS.md)): monsters are upright billboards with pictures rendered from
  the Blender models of the skeleton and the zombie of Flare (CC-BY-SA 3.0) by `scripts/render_monster_sprites.py`, at
  the texel density of the walls: 109 pixels for the 1.7 m of a skeleton's body (94 for the 1.47 m of a zombie), with
  the weapons reaching beside and above it. The skeleton is stretched to that height, 7% taller than its own
  proportions, without getting wider (the zombie has those proportions already, and has no head, since its face has no
  features), and each frame whose feet reach below the ground is lifted onto it, so that they aren't cut off. The
  sprites of a type are the cells of one sheet, a PNG reduced to 256 colors, one row per animation and direction; a JSON
  file beside it (under its type in `MONSTER_SPRITES` of the asset mapping, `MonsterSprites` in
  `src/world/monster_sprites.hpp`) gives its grid and the rows and columns of standing, walking and attacking with their
  durations, the first two as seen from 8 directions and the attack from the front. The game cuts the cells that are
  used into the layers of an array texture. A monster faces the way it walks, or the player when it attacks or stands
  within 2 m of them at about its height (`Monster::facing`, which saves keep), and the look nearest to the side that
  the camera sees is drawn (`monster_look()`). Each sprite turns to the camera's position, so that the weapons beside a
  monster seldom show through a closed door or a wall in front of it. It walks above 0.4 m/s and stands again below
  0.2 m/s, and the swing of an attack starts when the attack hurts. If the sprites can't be loaded, monsters are dark
  red squares.
- **Burning Hands and learned spells**: spells have `available_from_start` in `data/spells.json`, and the party knows
  only those of a new game (`PartyMagic::known`, `starting_spells()`); the spellbook lists, and `Game::cast()` casts,
  only spells that it knows. The `learn` console command teaches it others, and saves keep them in `known_spells` (saves
  without it know the four spells there were before). In v0.6, `known_at_start_by` replaced `available_from_start`, and
  each character knows spells of their own. Burning Hands (available from the start since 2026-12-11, when room levels
  got monsters) costs 10 mana and deals its `effect_strength` (35) of damage at once to the nearest living monster
  within the reach of activation (2 m) that the center of the view meets before a wall, a closed door or a chest, or
  whose body is within 15° of the center of the view (`Game::kTouchAimAngle`) with nothing of those in the way to its
  axis (`Game::touched_monster()`, `cast_ray()` of a `VerticalCylinder`), so that it needn't be aimed exactly; it costs
  its mana also without one. A hurt monster is drawn all white for 0.2 s of game time (`Monster::hit_flash`,
  `kMonsterHitFlash`). A monster without hit points is dead (`Monster::alive()`): it leaves the crowd at once and is no
  longer collided with, moved or attacking, and it is drawn only while it flashes white after the hurt that killed it
  (`Monster::shown()`), but it keeps its place in `Game::monsters()`, so that saves keep it dead with its 0 hit points.
- **Monster sounds**: a sound of the monster's type in `MONSTER_ATTACK_SOUNDS` of the asset mapping plays for each
  attack that hurts the party (`Game::take_monster_attacks()`), and one in `MONSTER_HURT_SOUNDS` for each hurt of a
  monster, along with the sound of Burning Hands (`Game::take_monster_hurts()`, `MonsterSounds`, played by
  `MonsterSoundPlayer` in `main.cpp`). Skeletons strike with a sword, "Sword sound 1" (CC0 1.0) from
  `assets/sounds/monster_attack/freesound-org/`, and roar when hurt, "Retro Monster Roar" (CC0) from
  `assets/sounds/monster_hurt/opengameart-org-retro-monster-roar/`; zombies growl when they attack and groan when hurt,
  with the sounds of "ZombiePackSFX" by Colodical (CC-BY 3.0) in the `opengameart-org-zombiepacksfx/` directories
  there.
- **Monster AI switch**: the `monster_ai` console command stops the monsters where they stand (`Monsters::stop()`) and
  keeps them from walking and attacking until it is turned on again (`Game::set_monster_ai()`).
- **Monsters that wake** (see [DECISIONS.md](DECISIONS.md)): monsters start dormant (`Monster::awake`), standing
  where they are, so that those of a large room level don't all chase the player at once. Every 0.25 s
  (`kMonsterSenseInterval`), a dormant monster wakes if it hears the player, within `hear_distance` (12 m) with a path
  of the mesh at most twice as long, both halved by each closed door on the path (`closed_door_muffling`, see
  `NavMesh::find_sound_path()`), or sees them, within `sight_distance` (40 m) from its eyes to theirs with no
  wall, obstacle, chest or closed door in the way (`cast_ray()`), or at once if it is hurt. A monster that wakes wakes
  the dormant ones within `alert_distance` (6 m) that would hear it, and those wake others in turn. An awake monster
  becomes dormant again once the player has been more than `forget_distance` (60 m) away for `forget_time` (30 s).
  Saves keep whether each monster is awake.
- **Added monsters**: `Monsters::add()` adds monsters to those of a level, while the crowd has room for up to 32
  living ones more, and the `spawn_monster` console command (`Game::spawn_monster()`) puts one in front of the
  player, dormant or awake, e.g. to see one wake; a level without monsters builds its mesh for it. Saves keep added
  monsters in `added_monsters`, after those of the level.
- **God mode**: the `god` console command keeps the party from losing hit points and spells from costing mana
  (`Game::set_god_mode()`). Damage is still drawn, on a copy of the party (`Game::hurt_party()`), so the red flashes
  and the sounds of attacks stay, and so do the random numbers, until a character would have died without god mode.
- **Ambient occlusion** (see [DECISIONS.md](DECISIONS.md)): screen-space ambient occlusion (`AmbientOcclusion`,
  `src/render/ambient_occlusion.hpp`) darkens the ambient light in corners, along the edges between walls, floors and
  ceilings, and next to obstacles, so that the surfaces of every texture can be told apart in ambient light, which
  comes from all directions. It draws the depth and view-space normals of the world and the doors at a quarter of the
  resolution of the picture in each dimension, tests 16 points in the hemisphere above each pixel within 1 m against
  the depth, each pixel of a 4 × 4 pattern turning and moving its points by its own amount, raises the share that
  arrives to `strength` (1.5), and blurs the result over 4 × 4 pixels; the lit pass of the world multiplies only the
  ambient light by it. Monsters, bags and water get none.
  It costs about 0.85 ms a frame at 1600 × 900 on an Intel UHD (TGL GT1), and is left out in levels without ambient
  light, without lighting and for cutaways. Its settings are the `ambient_occlusion` group of `lighting` in
  `data/constants.json`, which the debug overlay changes; the console commands `ao`, `ao_only` and `ao_quality`
  inspect it. It replaces the exclusion of textures by measures of their images (`texture_contrast()` and
  `texture_horizontal_lines()`, first in this version), which left ambient light to about 16% of levels; the chance
  of ambient light (0.5) and its luminance stay in the `level_ambient` group.
- **Mouse look on by default** (see [DECISIONS.md](DECISIONS.md)): the `mouse_look` setting is `true` in the game's
  `settings.json` and in `Settings`, so the game starts with mouse look on; M still turns it off. Runs with `--exec` or
  `--screenshot` still start with it off, and the movement simulation and the tests don't read the settings.

## v0.6 — Character actions and equipped items

TODO:
- A spell that heals one character.
- It is possible to configure a quick action (weapon or spell) for each character.
- Gameplay effects of the characters' attributes, which are only shown so far.
- More basic stats of characters on the party screen, which shows the armor class so far.
- Experience, which is increased by defeating monsters.
- A ranged attack spell. Ideally, the projectile should emit light.

Done:

- **Strikes with weapons** (see [DECISIONS.md](DECISIONS.md)): E or a left click lets the active character strike the
  monster that they point at with the equipped weapon (`Game::activate()`), which puts the character on cooldown and
  makes the next one active, as casting does. It also takes 1.25 stamina from the character for each second of the
  cooldown (`stamina.strike_cost` in `data/constants.json`); with less, the character can't strike, which a message
  tells, as it does for a character without a weapon. Unlike Burning Hands, a strike must point at the monster as it is
  drawn (`Game::pointed_monster()`): the center of the view or the clicked point must be on a pixel of the picture that
  it has now that is at least 10% opaque (`MonsterShape`, `kMinPointedOpacity`), with the monster within the same 2 m
  and nothing in front. Without a monster there, E and clicks activate things as before. Weapons have `min_damage`,
  `max_damage` and a `cooldown` in `data/items.json` (`WeaponStats`): 2 to 6 every 1 s for a dagger, 4 to 8 every 1.2 s
  for a shortsword, 6 to 12 every 1.5 s for a longsword and 10 to 18 every 2 s for a greatsword, so 4, 5, 6 and 7 per
  second. The damage is drawn as that of monsters (`random_blow()`), and no monster has a defense that would reduce it.
  The inventory shows it in a second line about the selected item ("damage: 2-6 (per second: 4.0)"), for which its panel
  got one line higher. A strike plays the sound of a skeleton's sword (`STRIKE_SOUNDS`). Chests hold shortswords with a
  chance of 0.05, so about 1 in 65 has one. The save format version is 17, which refuses older saves, since seeds give
  other chests.
- **Damage dealt in one way, and armor class** (see [DECISIONS.md](DECISIONS.md)): whatever hurts makes a `Damage`, an
  amount with a `DamageKind` (physical, fire, fall or drowning, `src/world/damage.hpp`), which `apply_damage()` deals to
  a character and `Monsters::hurt()` to a monster, and `heal()` heals a character. A spell that takes effect at once has
  an `InstantEffect`, a `Healing` or a `Damage` (`instant_effect()`), apart from whom it reaches (`SpellTarget`), which
  `Game::cast()` delivers, so that a blow, a projectile and a spell for one character can later deal the same damage
  and healing in other ways. Leather, chain and plate armor have an `armor_class` in `data/items.json` (1 to 6 a piece;
  6, 13 and 19 for a full set), and that of a character is the sum of those of the equipped items, added up when it is
  needed (`armor_class()`, `Game::defense()`). It takes a uniformly random whole number of hit points from 0 to itself
  off each physical damage, so far only the attacks of monsters, which got stronger to make up for it: 5 to 10 for a
  skeleton instead of 3 to 6, and 5 to 8 for a zombie instead of 3 to 5. An attack that the armor stops still sounds,
  but doesn't turn the picture red. Chests hold clothes, leather and chain armor, with small chances (0.05, 0.04 and
  0.02 a piece, while a gem has 1), for which they take items worth 5 or more instead of 100: about 14% of the chests
  have such a piece. The inventory shows the armor class of the selected item ("Leather cuirass, AC 2, weight 4.0"), and
  a character's tab of the party screen ("Armor Class (AC): 6", below the stamina) and `party` that of each character.
  The save format version is 16, which refuses older saves, since seeds give other chests.
- **Spells of each character** (see [DECISIONS.md](DECISIONS.md)): each character knows spells of their own
  (`Character::known_spells`), and only those are in their spellbook and can be cast by them. `known_at_start_by` of a
  spell in `data/spells.json` tells how many characters of a new party know it, from 0 to all: 3 for Candlelight and
  Burning Hands, and 1 for Levitate, Waterbreathing and Mass Heal. `give_starting_spells()` chooses them at random, so
  that no one knows 2 or more spells more than another. The `learn` command teaches a spell to one character or to all,
  and `party` lists the spells of each. Saves keep them (format version 15), which refuses older saves.
- **Levels of spells**: each spell has a `level` in `data/spells.json`, 1 for Candlelight and Burning Hands and 2 for
  the others. It has no effect on the game yet and isn't shown, but the spellbook lists the spells by level and then by
  name (`sort_spells()`).
- **The active character and cooldowns** (see [DECISIONS.md](DECISIONS.md)): one character is always the active one
  (`Game::active_character()`), with a white frame around the portrait and bars. Tab makes the next one active,
  Shift+Tab the previous one, and a click on a portrait, with mouse look off, the one clicked. Casting a spell, the only
  action then, puts the caster on cooldown for `party.action_cooldown` (2 s, `data/constants.json`), with a dimmed
  portrait, and makes the next character active who is neither dead nor on cooldown, or else the one whose cooldown ends
  first. The spellbook has the tabs of the characters, without the Party tab, and the selected one casts; a message
  tells why one can't. The Party tab is now below those of the characters, I, P and C open with the tab of the active
  character, and switching between the screens keeps the character. Tab and Shift+Tab also select the tabs there,
  instead of Up and Down on the party screen. The `select` command chooses the active character, and `cast` and `open
  spellbook` take the number of one. Saves keep the active character and the cooldowns (format version 14), which
  refuses older saves.
- **Party screen**: P opens a screen over the paused game (`PartyScreen`), with a column of tabs on the left: one for
  each character, with its portrait, larger than in the HUD and gray if the character is dead, and the Party tab. On the
  right, the Party tab shows the party's mana and a list of the spells in effect with the seconds that they still last,
  and a character's tab their name, hit points, stamina and attributes. It leaves room for the stats of the TODO above.
  The tabs of a party of more than three characters get smaller, so that all fit. A screen shows portraits with
  `Screen::add_portraits()`, which the main loop draws with the images of the HUD's portraits. `open party [N|party]`
  opens it from the console, with the Party tab or the tab of character N selected.
- **Names of characters** (see [DECISIONS.md](DECISIONS.md)): each character of a new party gets a random name
  (`name_characters()`), a given name of their gender or of either gender and a surname, some of them epithets such as
  "the Forgotten", from the lists of `party.names` in `data/constants.json` (50 given names for each gender, 10 for
  either and 75 surnames). Each pair of at most `max_length` (24) characters is equally likely, so the two parts are
  drawn independently but for the length; if none is that short, one of the shortest is drawn, after a warning.
  Characters of a party share no given name or surname while others are left. On the party screen, the details of a
  character's tab show their name as the title instead of "Character N", and `party` lists it. Saves keep the names
  (format version 7), which refuses older saves.
- **Renaming characters**: the Rename character button of the party screen, gray for the Party tab, opens a dialog
  (`RenameDialog`) where the player types another name, of at most `max_length` characters. Spaces at its ends or
  several in a row are cleaned up (`clean_name()`), and it can't be empty. Restart last level undoes it, as everything
  since the start of the level. While a screen wants text (`Screen::wants_text()`), the main loop passes typed text and
  editing keys to it instead of the keys of the screens, so that letters such as P and I are typed.
- **Character attributes** (see [DECISIONS.md](DECISIONS.md)): each character has Strength (STR), Dexterity (DEX),
  Endurance (END), Intelligence (INT), Personality (PER) and Willpower (WIL), integers of 0 or more (`Attributes`,
  `src/party/attributes.hpp`), without gameplay effects so far. Those of a new party start at 2, and 12 more points go
  to random attributes of each character, none above 6 (`party.attributes` in `data/constants.json`,
  `random_attributes()`). A character's tab of the party screen shows them below the hit points, `party` lists them, and
  the `attribute` cheat sets one. Saves keep them (format version 8), which refuses older saves.
- **Inventories of characters** (see [DECISIONS.md](DECISIONS.md)): each character has an inventory of their own
  (`Game::character_inventories()`), next to the party's, which gets what is picked up. The inventory (I) has the tabs
  of the party screen (`PartyTabs`), and the tab of a character shows their items next to the party's. A right click on
  a tab moves the selected stack there. The Drop items button drops the items of the selected tab. I, P and C switch
  between these two screens and the spellbook and keep the tab. `inventory`, `give`, `open inventory` and `open
  drop` take the number of a character. Saves keep the items (format version 9), which refuses older saves.
- **Clothes, armor and weapons as items**, which can be equipped since the entry below: clothes, leather armor, steel
  chain and steel plate, 19 pieces in all, and a steel dagger, shortsword, longsword and greatsword, with icons from two
  packs of OpenGameArt (CC0) cut, padded and made transparent around the items by `scripts/make_equipment_icons.py`.
  Their chance was 0, so chests didn't hold them, until the entries "Damage dealt in one way, and armor class" and
  "Strikes with weapons" above. Each character of a new party carries clothes, breeches, sandals and a steel dagger
  (`party.starting_items` in `data/constants.json`), and levels of the debug layout start with a pile of one item of
  each kind in front of the player (`start_pile` in `data/level_layouts.json`).
- **Equipping items and limits of weight** (see [DECISIONS.md](DECISIONS.md)): items have a `slot` in `data/items.json`
  (weapon, head, chest, arms, legs or feet, none for gems), and a character can equip one item in each
  (`ItemStack::equipped`, `src/items/equipment.hpp`), with a checkbox in the upper left part of its cell on the
  character's tab, which plays the sound of moving an item. A new party starts with its items equipped. The equipped
  items of a character weigh at most `max_equipped_weight` (50 kg), and all other items of the party and its characters
  together at most `max_weight` (500 kg), both under `party` in `data/constants.json`. The inventory shows the weights
  with their limits at the bottom, for which its panel got wider and higher than that of the party screen, with more
  columns in the grids. Items that would make the storage too heavy can't be taken from chests and bags: a message tells
  why, `ItemSplitDialog` offers only as many as fit, and Take all takes what fits. An equipped item is out of the
  storage, so it can't be taken off or replaced by a lighter one if the storage has no room for it. Saves keep what is
  equipped (format version 13), which refuses older saves.
- **A lit start** (see [DECISIONS.md](DECISIONS.md)): in the first level of a game, the player starts right beside a
  wall, facing along it, with a torch on that wall, one tile ahead or right beside the player with equal chances, in a
  room without ramps and without holes in its floor (`LevelStart::kBesideTorch`, `choose_start_beside_torch()`). Before,
  the extra torch of v0.3 on the nearest wall was usually behind or beside the player, who could face the dark part of a
  room. Later levels start anywhere, as before. The save format version is 11, which refuses older saves, since a seed
  gives another first level.
- **Stamina** of each character (see [DECISIONS.md](DECISIONS.md); `src/party/stamina.hpp`), 100 at the start, which
  comes back at 1 per second. Running costs 2 per second on top of that, swimming 1 and floating without moving 0.5 (the
  `stamina` group of `data/constants.json`), but nothing in god mode. A jump takes 3 at once. Under water without
  Waterbreathing, holding the breath costs 1 more, and drowning takes as much stamina as hit points on top. When a
  living character has none left, running stops, and it can't start while one has less than 10, nor can the party jump
  then. A character who dies loses all stamina and regains none. All living characters lose the same, except by
  strikes (see above), and the `stamina` cheat sets that of one. A green bar below the hit points of each portrait shows
  it, as do the party screen and `party`. Saves keep it (format version 12), which refuses older saves.
- **Messages to the player** in the top-left corner, each for 10 seconds of game time (`MessageQueue`,
  `add_message_hud()`): why the party can't run or jump (later also why a character can't strike), and, in red, that a
  character died. The newest is at the bottom, and a message with the key of another (`MessageKey`) replaces it there
  with its full time. Below them, as long as the party holds its breath or drowns, one tells how many seconds of breath
  are left, so that the stamina bar isn't taken for the breath.
- **More realistic speeds**: walking at 2 m/s instead of 2.5 m/s, as fast as skeletons, and running at 4 m/s instead of
  4.5 m/s. Since the swimming speed stays 1.2 m/s, deep water slows monsters down to 60% of their speed, not 48%.

## v0.7 — Better level logic and progressive difficulty

TODO:
- The game starts with simpler levels, which gradually become larger and contain more monsters.
- Monsters have their own levels, which increase with the level of the game.
- Keys and locked doors.
- Level exit far from the start: place the exit where it is far from the start and surely reachable.
- Switches on walls, which can open doors and make wall sections disappear.
- Some spells are no longer available from the start but must be obtained. Fully flooded levels will not be generated
  if the party had no way to obtain Waterbreathing yet. Some levels might require Levitate once it becomes obtainable.

## Later (unordered)

- Better level generation logic
  - **Error-proof level generation**: generating a level can fail, e.g. when the holes, the player start or the
    exit of a room level don't fit after `max_plan_attempts` attempts, or when a debug level has no room for a
    block or the exit. Generation then throws, and the game quits, also when the player reaches the exit of a
    level that was fine. Trying again with the same seed fails again. Generation should always give a level,
    e.g. by trying other seeds or relaxing the settings, or by construction.
  - Better abstraction of level planning, ideally with separation of the room graph and 3D placement.
  - Secrets.
  - Two or more exit portals per level (different colors) with non-equivalent next level generation, and a
    possibility to know the distinction by finding secrets.
  - **More 3D level structure**: stairs (?), pits and bridges in generated levels.
  - **The same levels on every platform**: random choices already are the same everywhere (`src/util/random.hpp`), but
    level generation also uses math functions such as `std::sin` and `std::cos` (e.g. `bounding_half_size()` in
    `src/world/geometry.cpp`, which decides whether a block of a debug level fits), whose last bits can differ between C
    libraries. Before saves move between platforms, compare the levels of many seeds on each platform, and make
    generation independent of such differences where they show, e.g. by deciding on the tile grid.
- Monsters
  - **Animations of being hurt and of dying**: the models of the skeleton and the zombie have them (frames 23 to 28),
    but a hurt monster only flashes white, and a dead one disappears after the flash.
  - **More types of monsters** with pictures and strengths of their own, from the other models of Flare (goblin,
    minotaur, ...) and elsewhere, also of other sizes, which need a navigation mesh for each size of body, and recolored
    versions of one type, such as the dark zombie of Flare, by parameters of its JSON file.
  - Non-swimming monsters, which don't enter water, and swimming ones, which are placed only in water and don't leave it,
    in addition to monsters that walk on the floor under water (zombies and skeletons).
  - Monsters that cast ranged spells, with simple AI for them.
  - Defeated monsters can drop items.
  - More monster-specific sounds.
  - **An attack that hurts in the middle of its swing**, not at its start, and is seen from all sides.
- 3D objects
  - **Static 3D props** loaded from glTF, with simple collision shapes (boxes, cylinders, hulls): furniture and
    decoration such as tables, crates, pillars and statues, and models for braziers, crystals and items, made in
    Blender or taken from free packs. Props don't move, so they can join the level mesh and cast shadows like walls.
    This needs several textures per level, placement rules that keep doorways, ramps, the start and the exit free,
    and new collision shapes (or Jolt). A first version can use a few box-shaped props with box collision.
  - **3D items in the world**: items on the floor as 3D models of their own (see Static 3D props above), e.g. a sword
    or a heap of gems, instead of the bag that shows a pile of dropped items now, and items placed in levels, which the
    party can pick up.
- **Reach of each weapon**: a range of its own for each weapon, e.g. longer for a greatsword than for a dagger, instead
  of the 2 m from the eyes that all strikes, Burning Hands and activating things share (`Game::kActivationReach`).
- **Hearing by the player's activity**: how far monsters hear the player depends on how much noise the party makes:
  running is heard farther than walking, standing still and flying with Levitate, which makes no footsteps, aren't
  heard, so that the player can sneak past dormant monsters. Later, other sounds too, such as doors, chests and spells.
- **OpenGL 4.5** (considered, see [DECISIONS.md](DECISIONS.md)): debug output through the logger, Direct State
  Access, shader storage buffers and compute shaders. A shader storage buffer could hold all lights of the level,
  and a compute shader could choose the lights for each part of the screen. This closes the macOS path unless we
  keep a 4.1 render path.
- **Jolt Physics** (considered, see [DECISIONS.md](DECISIONS.md)): replace our collision code with Jolt, with the
  player as a `CharacterVirtual`. Keep the current behavior: sliding, ramps, gravity, jumping and noclip.
- **Fewer shadow maps per frame**: a limit on how many shadow maps are drawn in one frame, so that many torches at
  once don't cause a stutter. While a door moves, only the cube faces that can see it could be drawn again.
- **In-game settings**: a screen in the game menu to change the settings of `settings.json`, such as full-screen
  mode, which writes them to the player's `settings.json`.
- A quick bar of chosen spells, each cast with a key, and a sign when a cast fails.
- Attack spells, spell effects, projectiles that emit light (?).
- Audio: ambient sound.
- Visibility culling (rooms and portals) if levels get large.
- **macOS support**: possible as long as the renderer runs on OpenGL 4.1 (Apple's newest, and
  deprecated, version). Needs testing on a Mac. If we move to OpenGL 4.5, macOS needs a separate 4.1
  path or another renderer.
- **Sanity** of each character of the party, next to its hit points and stamina.
- A way to temporarily transport characters to a pocket dimension.
- New level layouts: areas with floating platforms and no walls, open areas, pseudo-platformer levels.
- Story and lore.
- Water enhancements: a splash sound when falling into water, and muffling the other sounds under water.

## Later (unordered, low priority, might not be done)

- **More static light sources**: braziers and glowing crystals, next to the torches.
- **Shadows of torches**: torch handles cast no shadows now. Under a point light just above the stick,
  a handle throws a hard, long shadow down the wall that a real torch, with its large flame, doesn't.
  A good-looking version needs a softer or larger light source.
- **Level and texture inspectors in the debug overlay**: a tree of the level (layers, rooms, obstacles,
  ramps, torches), where picking an item highlights it or moves the camera there, and views of GPU textures
  (the level texture, the faces of a torch's shadow map, the shadow map slots and which light each holds).
  This would make generated levels and shadow bugs faster to understand than with `level_info` and
  screenshots. Later, a panel with the generator's parameters and a button that generates the level again
  from a new seed, without restarting.
- **Shadows of the player**: the player's light is at the camera, so its own shadows can't be seen, and
  the player has no body to cast shadows from other lights. Once there is a body (or a party), it could
  cast shadows from torches, which needs shadow maps that are drawn again whenever it moves.
- **Different textures** for walls, floor and ceiling.
- **Buoyancy** for floating objects.
- **Awareness**, a seventh attribute of characters, next to those of v0.6.
