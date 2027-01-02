# Manifold — Decisions

Important technical decisions, newest last. Each entry says what was decided, why, and what it costs.
Plans that follow from a decision are in [ROADMAP.md](ROADMAP.md).

Statuses:

- **ACCEPTED**: decided; the work is planned or done.
- **CONSIDERED**: looks useful, but not decided yet. It may be accepted or rejected later.

## 2026-11-11: Use OpenGL 4.1 core instead of 3.3

Status: **ACCEPTED**. Done in v0.2.

Decision: move the renderer from OpenGL 3.3 core to 4.1 core.

Gains:

- **Cubemap arrays** (core since 4.0): shadow maps for several point lights fit in one texture, which suits
  the planned shadows.
- **Separate shader objects**, **program binaries** and more texture units and uniform space than 3.3
  guarantees.
- 4.1 is the newest version that macOS supports, so this upgrade keeps the macOS path open.

Drawbacks:

- GPUs that only support 3.3 can't run the game, for example Intel Sandy Bridge (2011) on Linux. Every
  GPU from about 2012 on supports 4.1.
- The shaders move to `#version 410`, which is a small change.

## 2026-11-11: Use OpenGL 4.5 core instead of 4.1

Status: **CONSIDERED**.

Decision: move the renderer from OpenGL 4.1 core to 4.5 core.

Gains:

- **Debug output** (`glDebugMessageCallback`, 4.3): GL errors and misuse are reported at once, with a
  message, through our logger.
- **Direct State Access** (4.5): buffers, textures and framebuffers can be changed without binding them
  first. The renderer code is shorter and has fewer bugs from hidden GL state.
- **Shader storage buffers and compute shaders** (4.3): a light list of any length, and clustered forward
  lighting, where a compute shader finds the lights that reach each part of the screen. This matters only
  if we have many lights.

Why 4.5 and not 4.6: 4.6 adds little we would use (SPIR-V shaders, anisotropic filtering in core), while
4.5 also runs on Mesa's software renderer (llvmpipe), which VMs and headless CI use.

Drawbacks:

- **macOS can't be supported** while we need 4.5, because Apple stopped at OpenGL 4.1. Supporting it would
  need a separate 4.1 render path, or a Vulkan (MoltenVK) or Metal renderer.
- Virtual machine GPUs (virgl) and some older GPUs with open drivers can't run the game.
- The setup code in the renderer must be rewritten for DSA.

## 2026-11-11: Use Jolt Physics for collision

Status: **CONSIDERED**.

Decision: replace our own collision code with Jolt Physics. The player becomes a Jolt `CharacterVirtual`.

Gains:

- **Character controller**: CharacterVirtual handles step-up on stairs, the steepest walkable slope,
  ground detection and moving platforms.
- **Speed**: Jolt's broad phase only tests shapes near the player. Our code tested every obstacle on each
  move, which is about 12–20k in room levels, until v0.3 added spatial grids, with which collision and ray
  casts test only nearby obstacles.
- **More shapes**: convex hulls, meshes and cylinders, which glTF props need.
- **Ray and shape casts**: for aiming spells, line of sight and AI.
- **Moving bodies**: doors as kinematic bodies, objects that can be pushed around, and buoyancy for
  water.

Drawbacks:

- Most of `physics/collision.cpp`, much of `Game::update` and many tests must be rewritten. Behavior we
  tuned (jump height that doesn't depend on frame rate, sticking to ramps, landing and bump detection)
  must be rebuilt on top of Jolt, which works differently.
- Jolt is a large dependency, so clean builds take longer.
- Jolt has its own math types, so values are converted to and from GLM where the two meet. Jolt is
  y-up by default, but its up direction can be set, so our z-up convention stays.
- Less of the collision algorithm is our own code, which matters for the goal of practicing C++.
- Alternative: keep our own code and add a spatial grid for speed. This was done in v0.3, so speed matters
  less for this decision now, and it is mostly about stairs, props, doors and water, which would each need more
  of our own physics.

## 2026-11-11: Use glad instead of libepoxy to load OpenGL functions

Status: **ACCEPTED**. Done in v0.2.

Decision: replace the system package libepoxy with a glad 2 loader generated for OpenGL 4.1 core, with its
files kept in the repo in `external/glad/`. After the context is created, the window calls
`gladLoadGL` with `SDL_GL_GetProcAddress` and stops with an error if loading fails.

Gains:

- **No system dependency**: libepoxy-dev drops out of the install command. (pkg-config stays, because
  SDL3 uses it to find Wayland, PipeWire and PulseAudio.) The same code builds on Linux, Windows and
  macOS, which helps both of those "later" items.
- **The version is checked at compile time**: the header only declares functions of OpenGL 4.1 core, so
  using a newer function by mistake (for example one from 4.5) doesn't compile. With libepoxy, such code
  compiles and fails only on a GPU or OS without that function, such as macOS.
- Small and simple: one header and one source file, with no system library to find and link.

Drawbacks:

- Generated code (a few thousand lines) lives in the repo. It must be left out of formatting and lint.
- The loader must be generated again (with the glad web service or its Python tool) when the version or
  the extensions change, for example if we move to OpenGL 4.5 or need an extension.
- The loading call is our code: libepoxy finds functions by itself, on first use, and handles GLX and
  EGL. With glad, a missing call or a call before the context exists gives null function pointers.
- Alternative: keep libepoxy and get it from vcpkg or MSYS2 on Windows and from Homebrew on macOS. This
  works, but each platform needs its own setup, and the version is not checked at compile time.
- Alternative: let CMake generate the loader during the build with glad's CMake support. Nothing
  generated is in the repo, but the build then needs Python with Jinja2.

## 2026-11-11: Store assets in plain git, without Git LFS

Status: **ACCEPTED**.

Decision: textures, images and other assets are committed to the repo as normal git files, in their own
directory (`assets/`). Only game-ready files are committed, for example textures already scaled down to
64–128 px. Large originals (such as 2K/4K downloads and work files) stay outside the repo. A file next to
the assets records where each one came from, its license and author (for attribution), and how it was
processed, so that the committed files can be made again.

Gains:

- **Nothing extra to install or set up**: a normal clone has all the assets. With LFS, everyone who
  clones needs `git-lfs`, and without it they get pointer files instead of images. CI and archives would
  also need extra setup.
- **No LFS limits**: hosts limit LFS storage and bandwidth on free plans, and every clone, CI runs
  included, counts toward the bandwidth.
- **The files are small**: a low-res PNG is a few KB to a few tens of KB, so even hundreds of textures add
  only a few MB to the history.

Drawbacks:

- Git keeps every version of a binary file in full, so assets that change often or large files (high-res
  textures, audio, music, 3D models over roughly 1 MB) would make the history grow quickly. If such files
  are needed, or `.git` grows past a few hundred MB, we should move to LFS. Because the assets are in one
  directory, one `.gitattributes` rule can then cover them.
- Moving files that are already in the history to LFS (`git lfs migrate import`) rewrites the history,
  and everyone must clone again. Tracking only new files with LFS doesn't rewrite anything, but the old
  versions stay in the history.
- The originals aren't kept in the repo, so they must be downloaded again (from the recorded source) to
  process an asset differently.

## 2026-11-12: Torches as a mesh handle and a shader flame, with the nearest lights in a uniform buffer

Status: **ACCEPTED**. Done in v0.2. Shadows followed in a separate change, which also stopped the light
from moving with the flicker. Since 2026-12-14, a flame faces the camera's position rather than turn with the view, see
"Sprites of objects in the world face the camera's position".

Decision: a torch is a static wall decoration made of two parts, and its light is one of a few dozen
point lights that the CPU chooses each frame.

- **Handle**: two six-sided prisms (the stick and a wider, charred end), added to the world mesh. They are
  untextured: each vertex has a color and a texture weight (0 for the color alone, 1 for the texture).
- **Flame**: a quad that turns around the vertical to face the camera (so it stays upright when looking up
  or down), drawn in a second, instanced pass. A fragment shader paints a pixelated, swaying teardrop in
  three color bands and discards the pixels outside it. The flame is unlit and needs no texture asset.
- **Lights**: the player's light plus the 31 torches whose range comes closest to the player (distance
  minus range) go to the shader in a std140 uniform buffer of 32 lights. Falloff is inverse-square with a
  smooth fade to zero at the range, `(1 - (d / range)^4)^2`, and a minimum distance of 0.3 m.
- **Flicker**: computed on the CPU from the game time and a per-torch phase, as a sum of sines that
  changes the brightness (75–100%). (At first it also moved the light by up to 2 cm. That was dropped
  with shadows, because a torch's shadow map is drawn once.) Animations use the game time wrapped
  into one hour, so floats stay precise during long play.
- **Placement**: in room levels, each wall side that faces a room's floor gets a torch with the same
  chance, except where a ramp runs along it. The chance is random for each level, from 5% to 10%. (At
  first it was always 10%.) In debug levels, torches hang on the outer walls 8 m apart. Torches have no
  collision.
- **Flame colors**: all torches of a level burn with the same flame, chosen at random: orange (50%), or a
  colder, unsettling blue or green (25% each). The flame sets the light's color and the colors of the
  flame sprite. All flames have the same intensity, so the levels differ in brightness on purpose: by
  perceived brightness, a blue level is lit about 45% as brightly as an orange one, and a green level
  about a third more brightly.
- **No torch or player shadows at this point**: torch lights cast shadows of the level, but torch
  handles and the player cast none, and this won't be implemented now. Under a point light just above
  the stick, a handle would throw a hard, long shadow down the wall, and the player has no body yet.
  Both are under "Later (unordered, low priority, might not be done)" in [ROADMAP.md](ROADMAP.md).

Gains:

- **Simple shapes come from code**: prisms (and spheres later) are a few lines in `world_mesh.cpp`, and
  static ones cost nothing extra to draw, because they are part of the one world mesh.
- **The flame never looks dark**: a lit mesh around its own light would face away from it and get no
  light. A sprite drawn without lighting avoids this, and the shader animates it without a sprite sheet.
- **Discarding instead of blending**: flames are opaque where they are drawn, so they need no sorting by
  depth and work with the depth buffer as it is.
- **OpenGL 4.1 is enough**: a uniform buffer of a fixed size works without shader storage buffers or
  compute shaders.
- **Testable**: torch geometry, flicker, the choice of lights and the placement are plain code in
  `manifold_core`, with unit tests.

Drawbacks:

- **Light went through walls and floors** until shadows came: a torch lit the room behind a wall, and
  the ceiling of the layer above.
- **Lights that are about to be left out are dimmed**: at first, a torch's light switched on or off at
  once when it entered or left the nearest 31. Now, when lights are left out, the chosen ones fade out
  over the last 2 m (of distance minus range) before the first light left out, so no light pops. The
  cost: when many torches are near (also on the layers above and below, since nearest is measured in 3D),
  the chosen torches near the cut are dimmed, even ones whose light reaches the player.
- **Nearest is measured in 3D**, so torches on the layer above or below can take light slots from those
  in the player's room.
- Every pixel loops over all 32 lights. This is cheap at the current resolution, but the count can't grow
  much without clustered lighting (see the OpenGL 4.5 decision).
- The handle is drawn with flat colors, while the walls are textured. Later, a glTF prop could replace
  it.
- Alternatives: an emissive low-poly flame (a solid shape, which has to be animated by changing its
  shape on the CPU or GPU, or looks static), or a flame sprite sheet from a CC0 pack (an asset to find and
  credit, and frames to play through).

## 2026-11-15: Level exit as a spinning, see-through portal cube that leads to a new level

Status: **ACCEPTED**. Done in v0.2. Placing the exit far from the start, where it is surely reachable, is
left for later.

Decision: every level has one exit, a portal cube floating above the floor. Touching it generates the next
level, which is a minimal version of the linear series of levels.

- **Placement**: in room levels, the exit is in the center of a random floor tile on another layer than the
  start, so the player has to find the way there. The tile is not part of a hole in its floor or ceiling, and
  doesn't share a side with an opening, where it would stand in the way between rooms. With a single layer,
  it is on the start layer, but not on the start tile. If no tile fits, the level is planned again, like when
  the holes don't fit. In debug levels, it is at a random place away from the start, the ramps and the
  obstacles that reach its height. The text plan shows it as `E`.
- **Shape and trigger**: a 0.5 m cube whose bottom is 0.6 m above the floor. It belongs to the static
  `World`, but doesn't collide: the player walks into it. The level changes when the player's cylinder
  overlaps or touches the cube without rotation, also with noclip.
- **Next level**: its seed comes from the current one through a SplitMix64 step, so a series of levels
  repeats from the same first seed. Its layout is chosen at random as for the first level; `--layout`
  applies only to the first level. The player starts at the new start, standing still; noclip and the game
  time stay. The main loop builds a new renderer, with the meshes and texture of the new level.
  `next_level` does the same from the console.
- **Light**: a blue point light at the center of the cube, 5 m in range, whose brightness pulses between
  60% and 100% every 2 s. Only the brightness changes, so its shadow map, drawn once like a torch's, stays
  valid. It casts shadows and competes with the torch lights for the 31 places by distance.
- **Portal look**: the cube has its own vertex buffer, program and draw call, after the opaque world and
  the flames. Its vertex shader spins it once every 8 s around the vertical through its center. Its
  fragment shader paints each face as 8 × 8 big pixels: a bright frame around a turning, two-armed blue
  swirl with sparkles. It is unlit, so it glows in the dark, and pulses with the light. It is blended without
  writing depth, far faces first, then near faces. The darker bands of the swirl, and faces seen from the
  side, are partly see-through, so the far faces show behind the near ones. The cube casts no shadows.

Gains:

- **Easy to find**: the blue, pulsing light shows the way from a distance and around corners, and stands out
  against the orange torches.
- **No light needed on the cube**: a lit cube around its own light would face away from it and stay dark.
  An unlit shader avoids this, like the torch flames do.
- **Blending is easy here**: with one see-through object, drawn last, nothing needs sorting by depth. Back
  faces before front faces is a correct order for a convex shape, also with the camera inside it.
- **No asset**: the pattern is made in the shader, so it needs no texture file.
- **Reproducible**: the series of levels depends only on the first seed, and placement, the trigger, the
  light and the spin angle are plain code in `manifold_core`, with unit tests.

Drawbacks:

- **No reachability check**: in room levels, the exit should be reachable by how they are built (the rooms
  of a layer are connected, and neighboring layers have holes and, with the default settings, ramps), but
  nothing checks it. In debug levels, obstacles may enclose the exit. It may also be close to the start, e.g.
  right below it.
- **Failed generation quits the game**: when the next level can't be generated, the game stops with the
  error, see "Error-proof level generation" in [ROADMAP.md](ROADMAP.md).
- **The trigger doesn't spin**: it is checked for the cube without rotation, so a corner of the spinning
  cube can reach up to about 10 cm past it.
- **A new renderer per level** compiles all shaders again and drops all shadow maps. This is a short pause
  at the level change, which is fine as long as levels change rarely.
- **Blending works only for this one object**: more see-through things (water, glass) will need sorting, or
  order-independent transparency.
- Alternatives: a lit or emissive cube in the world mesh (the first two steps of this change: simple, but it
  can't move or be see-through), or a sprite that faces the camera like the flames (cheap, but flat when
  the player walks around it).

## 2026-11-15: Sliding doors in openings, activated with E by a ray from the camera

Status: **ACCEPTED**. Done in v0.2. The halves cast shadows since a later change. Since shadow maps hold midpoints
(see "Shadow maps hold midpoints between front and back faces"), drawing the maps near a moving door costs about twice
as much as the Drawbacks below say.

Decision: openings between rooms get doors whose two halves slide sideways into the walls. The player opens and
closes them with E, which acts on what the center of the view points at.

- **Placement**: in room levels, each opening gets a door with the same chance, chosen for the level uniformly from
  10% to 100%.
- **Frames**: two near-black blocks in the opening, on its left and right, are plain static obstacles of the world.
  They collide, are part of the world mesh and cast shadows like walls. The gap between them (1.6 m with 2 m tiles)
  leaves room for the player (1.2 m wide).
- **Door**: two halves with a door texture, made on the CPU as an image, slide into the walls next to the opening,
  behind the frames, within one second. All doors of a level have the same look, chosen at random with a chance of 50%
  each: wood (planks with an iron band) or metal (brushed steel plates with a riveted rib), repeated up the door. The
  halves are opaque, so that closed doors can later block light and monsters.
- **State**: the shape of a door belongs to the static `World`. How far it is open and whether it moves live in `Game`,
  like the player.
- **Collision**: a door that is not fully open is one box between the frames, as thick as the door. It is passed to
  `move_and_slide()` next to the world. Passing is possible only when the door is fully open. A door doesn't close
  while the player overlaps the box.
- **Activation**: E casts a ray from the eyes along the view, up to 2 m. The ray stops at walls, slabs and closed
  doors. A hit on a closed door opens it, and a hit on a frame opens or closes its door. While a door moves, E on it
  does nothing. The ray test and its result are meant to be reused by other things that can be activated.
- **Drawing**: the halves have their own vertex buffer in the world's vertex format, drawn with the world's program
  and the door texture instead of the level texture. So they are lit and cut away like the world. The buffer is
  built again on the CPU when a door moves.
- **Shadows**: at first, the halves cast no shadows, like the exit. Now they are drawn into the shadow maps too.
  When a door moves, the maps of the lights whose range reaches anywhere its halves can slide are drawn again in
  that frame, also maps that are kept for lights not drawn now. A torch's map is 256 pixels square and its range
  6 m (9 m since v0.3, see the entry on the torch range), so the few maps near a door are redrawn every frame for the
  one second the door moves.
- `Obstacle` gets a rectangular footprint and a choice of surface (textured or dark), which the frames and the
  door boxes need.

Gains:

- Frames and collision reuse what exists: obstacles and `move_and_slide()`. Only the ray test and the moving mesh are
  new.
- No new shader and no new asset file: the door texture is an image made in code, bound in place of the level texture.
- Everything except drawing is in `manifold_core` and can be tested.

Drawbacks:

- While a door moves, the shadow maps of the lights near it are drawn in every frame, each with all 6 cube faces and
  the whole level mesh. Next to a door with a torch 2 m away, this took about 3 ms more per frame. If it gets too
  slow, only the cube faces that can see the door could be drawn again, which is usually 1 to 3 of them.
- The ray test checks every obstacle of the level, which is fine once per key press, but not every frame.
- Closing works only by aiming at a frame, since an open door's halves are hidden in the walls.
- Alternative: hinged doors that swing. They look more natural, but need rotated, moving collision, which can push
  the player, and swing into the room.

## 2026-11-17: Footsteps by distance walked, with sounds chosen by the directory of the level texture

Status: **ACCEPTED**. Done in v0.3. Since running was added (see below), walking is 2.5 m/s (2 m/s since 2026-12-24), a
footstep is 1 m walking and 1.5 m running, and the first one comes a quarter of a step after starting from standing.
Since the asset mapping (see below), the kind is the key of the texture in `assets/asset_mapping.json`
(`LEVEL_TEXTURES_GRASS`, ...) rather than its directory, and the footsteps are the files of `FOOTSTEP_SOUNDS_GRASS`,
...; level generation chooses the texture, and `Game::set_texture_kind()` is gone. A file must be listed in the mapping,
wherever it is, rather than put in a directory, and a kind without textures in the mapping is left out of the choice
when levels are generated.

Decision:

- **Surface**: each level has a `TextureKind` (grass, wood, metal or stone), the kind of its texture. The kind is the
  directory the texture is in: `assets/textures/grass/`, `wood/`, `metal/` or `stone/`, with any subdirectories.
  Stone covers everything else that is hard underfoot, such as bricks, tiles, plaster and dirt. PNG files elsewhere
  under `assets/textures/` are not used. The texture is still picked from all files at once, in the same sorted
  order as before, so each file has the same chance as before and a seed gives the same texture. The main loop picks
  the texture and sets the kind with `Game::set_texture_kind()`. The plain grey fallback counts as stone.
- **Sounds**: `assets/sounds/footsteps/<kind>/` has single steps, at least one per kind. Each step is cut from a
  recording of several steps by `scripts/cut_sounds.py`, which also fades its ends and scales it to a peak of
  -6 dBFS. The README next to the files gives the exact command, with the original recording and the times of the
  steps in it.
- **When**: `Game` counts footsteps. A player on the ground makes one per 1 m walked, which is 3 per second at the
  walking speed of 3 m/s. The first one comes 0.25 m after starting from standing, so that short moves are heard too.
  Landing faster than 2 m/s, after a fall of more than about 0.2 m, makes one too. Noclip and falling make none.
  `Game::take_footsteps()` gives the count since the last call, like `take_door_moves()`.
- **Playing**: the main loop plays a random step of the level's kind for each footstep, never the same one twice in a
  row, at half volume. `AudioOutput` mixes up to 4 sounds, so steps don't cut off other sounds.
- **Missing files**: a kind without textures or without footstep sounds only logs a warning when the game starts. Its
  textures are left out of the choice, or its steps are silent.

Gains:

- Adding a texture or a step sound needs no code: putting the file in the right directory is enough. Adding a kind
  needs one enum value and its two directories.
- The pace of the steps follows the actual movement: walking into a wall or standing makes no steps, and a different
  walking speed or frame rate keeps 1 step per metre.
- The counting is in `manifold_core` and is unit tested. With the `walk` console command, scripted runs can make
  footsteps, which can be checked with SDL's disk audio driver.
- Single steps in random order sound less repetitive than a looped recording, and they start and stop with the
  player.

Drawbacks:

- The whole level has one kind: all floors, ramps and slabs sound the same, since they share one texture.
- The kind comes from where a file is, not from what it shows. A texture in the wrong directory gets the wrong steps.
- Steps don't depend on how far away or in which direction they are, which is right for the player's own steps but
  not for others' later.
- A few recordings with a few steps each (5 to 10) still repeat noticeably over a long walk.
- Alternatives:
  - **Loop the whole recording while walking.** Simpler, but its rhythm doesn't match the speed, and stopping cuts a
    step in half.
  - **Play steps on a timer while a movement key is held.** No distance needed, but walking into a wall or on the spot
    would make steps.
  - **A kind for each surface of the level**, e.g. from the tile under the player. More realistic, once levels have
    several textures. It would replace the level's kind with a lookup of the surface under the player's feet.
  - **Speed up the recordings instead of cutting them** (the first try: 1.5x and 2x). It changes only the pace of the
    recording, which the game sets itself now.

## 2026-11-17: Save games as plain JSON in the user's data directory

Status: **ACCEPTED**. Done in v0.3. Since v0.4, saves are also made in the middle of a level, in a second file, see
"Save the middle of a level too" below; what is said here of saves made only at the start of a level holds for
`save_level_start.json`.

Decision: a save is a small JSON file, `save.json`, written with nlohmann/json to the directory that
`SDL_GetPrefPath()` gives: `$XDG_DATA_HOME/manifold/` on Linux, by default `~/.local/share/manifold/`. It holds only
what is needed to generate the saved level again (seed, level number, game time at the level's start, a layout given on the command line)
and a format version.

Gains:

- Saves are made only at the start of a level, so they are tiny. Plain JSON can be read and edited by hand, which
  helps to debug, and nlohmann/json is a header-only library that CMake downloads.
- The XDG data directory is where Linux games keep saves (`~/.config` is for settings, `~/.cache` for files that
  may be deleted). SDL3 gives the right directory on Windows and macOS too.
- Writing a temporary file and renaming it keeps the old save if the game stops while saving.

Rejected alternatives:

- **Zipped JSON** (renamed to `.sav`): needs a zip library, saves nothing for a file of a hundred bytes, and only
  hides the contents, which doesn't matter for a single-player game.
- **YAML**: no simpler to read for files this small, while its libraries (yaml-cpp) are larger and its syntax has
  more pitfalls.
- **A binary format**: can't be checked by hand, and needs care for byte order and versions.

Drawbacks:

- Levels are not stored but generated again, so a save only gives the same level with the same level generation.
  The version number must be increased when generation from a seed changes, which refuses older saves.
- When levels get state that changes during play (monsters, items), it must be added to the save, but only the state
  at the start of a level, since saves are made only then.

## 2026-11-18: Build the game's interface from own controls on the overlay renderer

Status: **ACCEPTED**. Done in v0.3. Since the inventory, the interface is scaled by the picture's height over 300,
also by fractions, so that it looks the same at every size; the console is still scaled by whole pixels. The party
screen came in v0.6, with a column of tabs of its own rather than a `ButtonList`, and only hit points, mana and the
spells in effect so far. Since 2026-12-22, screens also get typed text (`TextEvent`, `EditKey`), for the dialog that
renames a character, whose button on the party screen works only with the mouse.

Decision: the game's menus, and later the party screen with tabs for stats, level-ups and inventory, are built from a
small set of own controls in `manifold_core` (`src/ui/`), drawn as an `OverlayMesh` with the blocky font of the
console. Open screens form a stack (`ScreenStack`): only the top one gets input, all are drawn, and the game is paused
while any is open. A `Screen` keeps its state (which control has the focus) but no layout: it lays itself out for each
event and each drawing from the size of the picture, so that the mouse always hits what is shown, also in screenshots
of other sizes. Input reaches screens as device-independent events (`NavKey`, `PointerEvent`), so every control is
used with the keys and with the mouse. Escape opens the game menu, and Ctrl+Q quits at once.

Gains:

- No new library: the menus look like the console, with the same retro font, and the colors are shared in
  `ui_style.hpp`, so later screens look the same.
- Everything except drawing the mesh is in `manifold_core` and unit tested: layout, focus, clicks, which item does
  what.
- New screens are new `Screen` classes made of the same controls (`ButtonList` now, later tabs, labels, lists), and a
  dialog opened from a menu is pushed onto the stack above it.
- Ctrl+Q is the usual quit shortcut of Linux applications, and hard to press by accident.

Rejected alternatives:

- **Dear ImGui with a custom style**: it already draws the debug overlay and has tabs, tables and drag and drop, but
  it looks like a tool unless it is restyled heavily, uses another font, and can't be tested without a window.
- **RmlUi** (HTML and CSS for game interfaces): good for large screens such as an inventory, but it needs FreeType and
  a render backend, which is a lot for a few menus. It can still be adopted if the own controls grow too complex.
- **Shift+Escape to quit**: easy to remember next to Escape, but unusual elsewhere.

Drawbacks:

- Every control must be written by hand: tabs, scrolling lists and drag and drop for the inventory are still to come.
- The font has only ASCII characters and one size, scaled by whole pixels (since the inventory, by the picture's
  height over 300, so also by fractions, at which it looks a little uneven).
- Layouts are computed for every event and drawing. This is cheap for a few controls, but large screens may need to
  cache them.

## 2026-11-19: A party of three characters with random portraits, kept in the save

Status: **ACCEPTED**. Done in v0.3. Since the asset mapping (see below), the portraits are the files of the keys
`PORTRAITS_MALE`, `PORTRAITS_FEMALE` and `PORTRAITS_ANY` of `assets/asset_mapping.json`, and the save holds each
portrait as its key and index instead of its path, so a remapping changes the portraits of saved parties.

Decision: the player is a party of three characters that moves as one body: the player's cylinder, as before. A new
game chooses each character's portrait at random, without repeats, from the game's seed, among those in
`assets/portraits/`, whose directories (`male/`, `female/`, `any/`) give the character's gender; for `any/` the
gender is random. Each character has its own hit points. The party is stored in the save, as it was at the start of the level,
instead of being made again from the seed when the game is loaded.

Gains:

- A party gives the feel of classic party role-playing games, with room for each character to have its own
  stats, spells and portrait, while movement and collision stay as simple as for one body.
- A seed gives the same party, as it gives the same level, so screenshots and bugs can be reproduced.
- Keeping the party in the save keeps it unchanged when portraits are added or removed, and keeps what changes during
  play, such as hit points, and later experience and items.
- The gender stored with each character lets later features (names, voices, texts) depend on it without looking at the
  portrait's directory again.

Rejected alternatives:

- **One character**: simpler, but the roadmap plans a party with shared mana, and portraits are a large part of the
  look of the game.
- **Four or six characters**: more to manage and to draw for each one, before there is anything that tells them apart.
- **Making the party again from the seed when loading**: a smaller save, but the party would change with the portraits,
  and its state during play would still have to be saved.

Drawbacks:

- Old saves (format version 1) are refused, so a player loses a saved game when updating.
- With few portraits, some characters have none, and with many, players see only a few of them per game.
- The characters can't be told apart in the world, since they move as one body.

## 2026-11-19: Make random choices with own helpers on the raw output of the engine

Status: **ACCEPTED**. Done in v0.3.

Decision: every random choice that a seed decides (level generation, the level's texture, sounds and ambient light,
the party) is made with small helpers in `src/util/random.hpp` (`random_index`, `random_int`, `random_float`,
`random_chance`, `random_weighted_index`, `random_shuffle`), which use only the raw output of `std::mt19937_64`. The
standard distributions, `std::shuffle` and `std::sample` are not used, and a test (`PortableRandomChoices`) checks the
sources for them.

Gains:

- The C++ standard fixes the output of `std::mt19937_64` for each seed, but not the algorithms of the distributions
  and of `std::shuffle`, which differ between libstdc++, libc++ and MSVC's library. With the helpers, the random
  choices of a seed are the same on Linux, macOS and Windows, which is needed for saves, which store only the seed, to
  move between platforms, and for seeds in bug reports and PRs to show the same level everywhere.
- The helpers are unbiased (`random_index` draws again instead of taking a biased modulo), and their results for a seed
  are pinned by a test, so a change that would change all levels can't happen unnoticed.
- One place explains why, instead of a comment at each use.

Rejected alternatives:

- **The standard distributions everywhere**, accepting that a seed gives other levels on other platforms: the least
  code, but saves and seeds wouldn't be portable once Windows and macOS are supported.
- **Own helpers only where convenient** (the state before): the texture, sounds and party were portable, but the level
  itself wasn't, so the portable parts gained nothing.
- **A third-party library** of portable distributions (such as Boost.Random): more than the few helpers needed.

Drawbacks:

- Changing to the helpers changed the levels of all seeds, so saves of the earlier format are refused.
- Each new kind of random choice needs a helper of its own, with tests.
- It is necessary but not enough for the same levels everywhere: level generation also uses math functions such as
  `std::cos`, whose last bits can differ between C libraries, see "The same levels on every platform" in
  [ROADMAP.md](ROADMAP.md).
- The check for banned functions is textual, so it fails on a comment that names them as code would use them.

## 2026-11-19: Spells as timed effects that cost shared mana, starting with Candlelight and Levitate

Status: **ACCEPTED**. Done in v0.3. The keys of the spells (C and L) later gave way to a spellbook that C opens, which
also shows how long a spell has left. Each spell's duration is now in `data/spells.json`, and
Waterbreathing, added later, lasts 120 seconds. Mass Heal, added later still, takes effect at once instead of lasting.

Decision: the party has one pool of mana (100 of 100 at the start), which regains 1 per second of game time. A spell is
an effect that lasts 60 seconds of game time after it is cast and costs mana when it is cast. Casting a spell that is in
effect starts its duration again instead of adding to what was left. A cast without enough mana does nothing, without a
message for now. The first spells are **Candlelight** (cost 5), the party's light at the eyes, which was always on
before, and **Levitate** (cost 10), which turns off gravity and lets the party fly up and down with collision, unlike
noclip. Each spell has its own key for now (C and L), and loading moved from L to F9. Durations and mana are floats in
seconds and mana units. The mana and the spells in effect, with the time left of each, are kept in the save, as they
were at the start of the level.

Gains:

- Light becomes a resource: levels are darker by default, so torches and the portal matter more, which fits the goal of
  believable lighting in dark levels.
- Levitation reuses the movement and collision code: it is the noclip path with move_and_slide() instead of a free
  move, without gravity, footsteps or sticking to ramps.
- Starting the duration again keeps a spell's effect easy to predict, and spamming a key can't stack up hours of it.
- Floats in seconds follow the convention of the game time and the frame duration, and make mana regain smoothly
  rather than in steps of whole points.
- Shared mana is simpler than mana per character while the characters can't be told apart.

Rejected alternatives:

- **Adding the duration of a new cast to what is left**: lets players stock up on effects, and makes mana worth less.
- **Toggled spells that drain mana while on**: closer to a switch than a spell, and harder to show and balance.
- **Mana per character**: needs choosing who casts, before there is anything that tells the characters apart.
- **Durations in whole frames or milliseconds**: exact, but the game advances by float seconds anyway.
- **Keeping L for loading and casting Levitate with another key**: L is easier to remember for Levitate, and loading is
  rare and also in the game menu.

Drawbacks:

- Saves of format version 3 are refused, so a player loses a saved game when updating.
- A key for each spell doesn't scale to many spells; a spell book or a quick bar will be needed.
- A failed cast gives no feedback, and the screen doesn't show how long a spell has left.
- Without Candlelight, levels without ambient light are nearly black away from torches, which can be confusing at the
  start of a game.

## 2026-11-19: Torch range of 9 m and a torch next to the start of the first level

Status: **ACCEPTED**. Done in v0.3. The torch next to the start is replaced since v0.6, see the entry
on the start beside a torch (2026-12-24).

Decision: torch lights reach 9 m instead of 6 m. The first level of a game also gets an extra torch on the wall side of
the start room nearest to the player start that has no torch, whether or not the room has torches or the level has
ambient light. This replaces the torch on a random wall of the start room that only dark first levels without a torch
in that room got. Among equally near sides, one is chosen from the level seed with its own salt, so the rest of the
level stays the same.

Gains:

- A new game starts without Candlelight, and the first room is now always lit near the party, which shows where it is.
- With the longer range, rooms are lit further from their torches, so levels are less confusingly dark.
- Levels of all seeds are otherwise unchanged, and saves stay valid.

Rejected alternatives:

- **12 m**: more light, but each torch reaches about 4 times the area of 6 m, so many more torches reach a moving door,
  whose lights' shadow maps are drawn again in every frame (see the entry on doors), and more of them compete for the
  31 places of the lights drawn.
- **Keeping 6 m and making torches brighter**: brightens the rooms near the torches, but leaves their far parts dark.
- **The extra torch only for dark first levels, or on a random wall**: as before; the first room could still be dark
  where the party starts.

Drawbacks:

- More shadow maps are drawn while a door moves, which may cause stutter near many torches; limiting them is planned
  (see Fewer shadow maps per frame in ROADMAP.md).
- Lights fade out at the cut of the lights drawn more often.
- The extra torch can hang 1 m beside the start, which is bright up close.

## 2026-11-21: Small chests as objects of their own, placed at walls

Status: **ACCEPTED**. Done in v0.4. Since the asset mapping (see below), activating a chest plays its sound, and
ray casts hit chests. Since the inventory (see below), chests hold items, which activating a chest shows.

Decision: a small chest is an object of its own in the world (`World::chests()`), with a position on the floor, the
direction it faces and its look, not a decoration of a wall or of a floor tile. Level generation puts it at a wall, 5 cm
from it, facing into the room. In room levels, each room at least 2 x 2 tiles, except the start room, gets one with a
chance of 20%, at a random wall side of a tile that isn't part of a hole or a ramp, isn't next to an opening and isn't
the exit's tile. 20% of chests are golden, the others wooden. For now chests don't collide and do nothing when
activated. They are placed after all other random choices of a level.

Gains:

- A chest stays where it is if its wall is ever removed, and it can later get its own state (contents, open or
  closed), like doors have DoorState.
- The same kind of object serves room levels and the debug layout, which has no tiles.
- Levels of all seeds are otherwise unchanged, and saves stay valid.

Rejected alternatives:

- **Chests as wall decorations, like torches**: a chest stands on the floor, not on the wall, so it would have to be
  moved or dropped when its wall goes.
- **Chests as floor tile decorations**: ties chests to the tile grid, which the debug layout doesn't have, and to one
  place per tile.
- **Chests in corridors and next to openings**: they would stand in the way once chests collide.

Drawbacks:

- Without collision, the player walks through chests.
- A chest right below a torch gets little light on its front, which faces away from the torch.
- Golden chests look shiny only by their color: the renderer has no specular highlights.

## 2026-11-23: Full screen at the desktop's resolution, set in layered settings files

Status: **ACCEPTED**. Done in v0.4.

Decision: the game reads its settings from JSON files: its own `settings.json` (in the root of the repo, next to the
executable in a copy of the game), then the player's `settings.json` in the directory of the save, whose fields replace
those of the game's file. The first setting is `fullscreen`, which the game's file sets to `true`. Full screen is
SDL's borderless mode at the desktop's resolution: the screen's mode isn't changed, and the 16:9 picture is scaled to
the screen with black bars, as in a window. Runs with `--exec` or `--screenshot` always open a window. There is no key
to switch while playing; in-game settings come later.

Gains:

- No mode switch: the game starts and quits without the screen going black, other windows keep their places, and the
  picture uses the screen's own pixels, so it isn't blurred by scaling in the monitor.
- The player changes settings in their own file, which a new copy of the game doesn't replace, while the game's file
  gives the defaults and can get new settings in later versions.
- Scripted test runs, as used to check rendering, don't take over the screen, and their screenshots keep the size of
  the window.

Rejected alternatives:

- **Exclusive full screen with a mode change**, e.g. to a 16:9 mode without black bars: slow to switch, leaves
  other windows misplaced on some desktops, and the modes on offer differ between screens.
- **A command-line option** such as `--fullscreen`: has to be given on every start, and doesn't suit settings that
  the game menu will change later.
- **One settings file, copied to the user's directory on the first start**: new settings of later versions wouldn't
  reach a player who already has the file.

Drawbacks:

- The picture is drawn at the screen's full resolution, which is slower than a 1600 x 900 window on large screens.
- Settings are changed only by editing a file until the game menu gets a settings screen.

## 2026-11-23: Running with Shift at 4.5 m/s, and walking at 2.5 m/s

Status: **ACCEPTED**. Done in v0.4. Since 2026-12-24, walking is 2 m/s and running 4 m/s, for more realistic values, and
running uses up the stamina of the characters, without which they can't run.

Decision: holding Shift makes the player run. Walking slows from 3 m/s to 2.5 m/s, a brisk walk, and running is
4.5 m/s, a fast run (3:42 minutes per km). Only the forward part of the movement, in the horizontal direction of the
view, gets the running speed: walking backward and stepping aside stay at walking speed, and running diagonally is
faster only in its forward part. If a frame of running is pushed back sideways by a wall, a block or a door by more
than half of its horizontal movement (sin 30°), the frame is moved again at walking speed. So running into something at
more than 30° from along it, also sliding along it, is no faster than walking, while at a shallower angle the player
slides along it at running speed. Ramps push the player straight up, so running up them stays fast. Running works on
the ground and with noclip, but not with Levitate. A running footstep is 1.5 m instead of 1 m. Running costs nothing
yet; stamina comes later.

In the air, after a jump or a step off a ledge, without noclip or Levitate, the player keeps the horizontal velocity
of the take-off, the frame that left the ground and was still moved by the keys. The keys change nothing until the
player lands, and turning only turns the view. The velocity is that of the actual movement of each frame, so what
stops the player in the air, such as a wall, also removes that part of it. Teleporting, noclip and Levitate leave the
player at rest, so a fall after them is straight down.

Gains:

- Speeds near real ones: 3 m/s was a jog, with 180 steps per minute. Now a walk is about 150 steps per minute and a
  run 180, at step lengths of 1 m and 1.5 m.
- Running only forward keeps strafing and backing away slow, as they are for a real runner.
- Slowing down at walls keeps running from making the player shoot along walls and into corners, and the check is
  cheap: a second collision pass only in frames that hit something steeply.
- Momentum in the air is realistic: a running jump goes farther than a walking one, and a jump can't be steered or
  stopped in the air. It is simple, since only the take-off velocity is kept, and the velocity isn't used on the ground.
- The 30° limit lets the player run along a corridor without holding a heading exactly parallel to its walls, which
  the keys can't do. The check compares the push with the frame's movement, so it doesn't depend on the frame rate.

Rejected alternatives:

- **Twice the walking speed of 3 m/s, i.e. 6 m/s**: faster than the pace of elite marathon runners, which doesn't
  fit the game's realistic speeds.
- **A realistic slow walk of 1.4 m/s**: too slow to cross the levels, which are tens of metres wide.
- **Running in every direction**: runners don't run backwards or sideways at full speed.
- **Clamping the speed of the slide along a wall** instead of moving the frame again: needs changes in the collision
  code, while moving again at walking speed gives the same slide as walking.
- **Control in the air**, as before: a jump could be steered, stopped or sped up with Shift in mid-air, which a real
  jump can't.
- **Momentum on the ground too**, with acceleration and friction: smoother starts and stops, but the player would
  slide past doors and ledges, and it needs tuning.
- **Slowing down at any touch of an obstacle**: running along a wall at a heading even a little into it, as when
  hugging a corridor wall, would be at walking speed for as long as the wall is touched.

Drawbacks:

- Walking is a sixth slower than before.
- On the ground there is no momentum: running stops at once when Shift is let go. In the air, a jump can't be
  corrected, so a missed jump onto a ledge can't be saved.
- Running into a wall at about 30° switches between walking and running speed as the angle crosses the limit, and
  a frame that hits a corner steeply moves at walking speed, which can feel like a small stutter.

## 2026-11-24: Mouse look toggled with M, off by default, paused while the pointer is needed

Status: **ACCEPTED**. Done in v0.4. (The limit of pitch is 45° since dropping items, 2026-11-29. Mouse look is on by
default since 2026-12-13, see below.)

Decision: the mouse can turn the view, as the arrow keys do, within the same 40° of pitch (45° since dropping items, see
below). M turns mouse look on and off while playing, and the `mouse_look` setting, `false` in the game's
`settings.json`, says how the game starts; M doesn't write the setting. `mouse_sensitivity` gives degrees per unit of
mouse motion, 0.1 by default. While mouse look is on, SDL's relative mouse mode hides the pointer and keeps it in the
window, and a left click activates what the center of the view points at, as E does. Menus, the console and the debug
overlay pause mouse look, since they are used with the pointer, and it goes on again when they close. Runs with `--exec`
or `--screenshot` start with it off.

Gains:

- Turning and looking with the mouse is faster and finer than with the arrow keys, as players of first-person games
  expect, while the keys still work, also together with the mouse.
- With it off, as by default then, the pointer stays free for activating what it points at anywhere in the view, as
  before.
- A click with mouse look on does what it would do in most first-person games, at the crosshair, rather than nothing.
- Pausing rather than turning it off means a quick look at the debug overlay or a menu doesn't need M again.
- Scripted runs don't take the mouse from the desktop, as they don't take the screen.

Rejected alternatives:

- **Mouse look always on**, or holding a button to look: always on would lose clicking anywhere in the view, and
  holding a button is tiring for long walks.
- **Ignoring clicks with mouse look on**, so that only E activates: a click is the usual way to activate at the
  crosshair, and nothing would be lost by it, since with a hidden pointer a click can't aim elsewhere.
- **Turning mouse look off when the debug overlay opens**: the player would have to press M after every look at it.
- **M writing the player's `settings.json`**: settings are written only once the game menu has a settings screen.
- **A sensitivity scaled by the frame time or smoothed**: a motion of the mouse should turn the view by the same angle
  at any frame rate, without lag.

Drawbacks:

- The sensitivity is in the mouse's own units, so the same setting turns more with a mouse of a higher resolution,
  and there is no inverted look yet.
- The mouse look key is the key at the place of M on US keyboards, which is labelled otherwise on some layouts, as are
  the other game keys.

## 2026-11-25: Assets referred to by keys of a mapping file, and by indices in game objects

Status: **ACCEPTED**. Done in v0.4. Since the inventory (see below), the mapping also has `ITEM_ICONS`, an object
from the keys of items to their icons, which aren't keys of `AssetKey`, so that items are added without code. Since
the casting sounds, it also has `SPELL_SOUNDS`, an object from the keys of spells to their casting sounds.

Decision: `assets/asset_mapping.json` says which files the game uses for what. Each of its keys, such as
`DOOR_OPEN_SOUNDS`, `CHEST_OPEN_SOUNDS`, `LEVEL_TEXTURES_GRASS` or `PORTRAITS_MALE`, has a path or a list of paths,
relative to `assets/`, and one file may serve several keys: chests use the files of door opening for now. The keys and
the type of file each needs (OGG sound, PNG texture of at most 128 × 128, PNG portrait) are fixed in code
(`AssetKey`). The file lists every file explicitly, not directories. Game objects keep the index of their asset among
the files of its key (`AssetIndex`), not a file name: doors, chests and exits their sounds, levels their texture, and
characters their portrait, also in saves. Level generation chooses each index uniformly among the files that the key
has (`choose_asset()`), with random numbers of its own, so the rest of a level doesn't depend on the assets. A file
that is missing, can't be read or isn't of the right type keeps its index but gives no sound, the plain grey texture or
an empty portrait, after a warning; so does an index beyond the files of its key, e.g. in a save made with another
mapping. A test checks that every key of the game's mapping has files, that each can be used, and that every OGG and
PNG file under `assets/` is mapped.

Gains:

- Assets can be remapped, and new files added, without building the game again, also in a copy of the game.
- One file can serve several purposes, such as doors and chests, without copies or a directory tree that spells out
  every use.
- Indices stay valid when files are moved or renamed, and are small and stable to store in saves, which mid-level
  saves and asset choices made after level generation will need.
- A broken or missing file costs one asset, with a warning, instead of stopping the game or shifting the others.

Rejected alternatives:

- **Directories as the mapping** (the state before): each use needs a directory of its own, so a file used twice
  must be copied, and renaming a directory needs a change of code.
- **Directories as values in the mapping**: shorter, but which files and in which order an index means would depend
  on what is on disk; explicit files make each index mean one file.
- **A mapping file for each type of asset** (sounds, textures, portraits): three files to keep in sync, and a key
  could be put in the wrong one.
- **File names in game objects and saves**: break when a file moves, and tie objects to the file tree.
- **Raw random numbers taken modulo the number of files** (as doors had): level generation wouldn't depend on the
  mapping, but an index wouldn't name a file, and a remapping would silently change every choice.

Drawbacks:

- The mapping must be edited to add a file: a new file is unused until it is listed. The test of the game's mapping
  names files that are listed nowhere.
- How many files a key has decides the random choices, so a remapping that adds or removes files changes the assets
  that seeds give and the portraits of new parties.
- The order of the files decides what a saved index shows: a save shows another portrait if portraits are inserted,
  removed or reordered before its own, and none if the key has fewer files than its index.
- The mapping is long: about 240 files, most of them textures of stone.
- Old saves (format version 4) are refused, since they store portraits as paths.

## 2026-11-25: Items chosen for chests by number and value, in one inventory of the party without stacking

Status: **ACCEPTED**. Done in v0.4. The limits of chests and the chance of golden chests moved to `data/constants.json`
on 2026-11-27, see "Game settings in strict JSON files of `data/`". Items of a kind are stacked in one cell since
2026-11-28, and saved as stacks of keys with numbers, see "Items of a kind stacked in one cell". Since 2026-12-23, each
character has an inventory too, see "An inventory for each character, with the party's tabs". Since 2026-12-26, the
weight of all items that aren't equipped is limited, see "Equipped items marked in the inventory, and one limit of
weight for the whole party". Since 2026-12-25, there are also clothes, armor and weapons, whose chance is 0, so chests
don't hold them, and adding or moving such items doesn't change the chests of seeds. Since 2027-01-01, clothes, leather
and chain armor have small chances, and chests take items worth 5 or more rather than 100, so that they hold them, see
"Damage dealt in one way, and an armor class of equipped items"; the shares of chests with 1, 2, ... items below are now
38%, 44% and 18% (wooden) and 13%, 25%, 36%, 19% and 7% (golden). Since 2027-01-02, shortswords have a small chance too,
see "Characters strike with the key that activates things".

Decision: the kinds of items are listed in `data/items.json`, each with a key, a name, a value, a weight in grams and a
chance; their icons are in `ITEM_ICONS` of the asset mapping, by the same keys. `data/` is a new directory, found like
`assets/`, for files that define the game rather than how it looks and sounds; later it will hold level settings and
other constants. When a level is generated, each chest gets a number of draws, uniformly from 1 to 3 for a wooden chest
and from 3 to 5 for a golden one. Each draw chooses an item with a probability proportional to its chance among the
items worth 100 to 2000 (wooden) or 100 to 5000 (golden). A drawn item that would make the chest's items worth more than
2000 (wooden) or 6000 (golden) together is left out, and the filling stops there, so chests often get fewer items than
draws: in a simulation, wooden chests got 1, 2 or 3 items 39%, 46% and 15% of the time, and golden chests 1 to 5 items
14%, 28%, 35%, 17% and 6% of the time. These limits are constants in code for now (`ContainerLoot`). Values are never
shown to the player. The party shares one inventory, a list of items without a limit of weight, which is saved by the
keys of the items at the start of each level; what chests hold isn't saved, since a loaded level starts again. The
inventory is a scrollable grid of cells, one item per cell. An item is moved by selecting it with a click and clicking
an empty cell, which puts it at the end of that grid's list; with a chest open, the two grids are side by side, a double
click or Enter moves an item to the other side, and Take all moves everything. The first items are ten gems: a large
diamond is worth 5000, a ruby 4000, an emerald 3000, a sapphire 2500 and an amethyst 500, a small gem a quarter of its
large one, and all have the same chance.

Gains:

- The number of draws says how much a chest holds, and the range of values how rich it is, independently: a golden
  chest holds more items on average and finds the dear ones, a wooden chest never gets more than a few.
- A new item needs only its value and chance, and monsters and other containers can be filled the same way with their
  own limits.
- Chances tune how common an item is independently of its value, and they needn't add up to anything, so adding an
  item doesn't change the others' numbers.
- Items, values and icons change without building the game, and `data/` keeps the rules apart from the assets.
- Saving item keys keeps saves valid when items are added or reordered.
- One shared inventory is simple to use and to save, and fits a party that moves as one.

Rejected alternatives:

- **Filling up to a random total value** (the first version of this change: wooden 500 to 1500, golden 2000 to 6000,
  at most 8 items, each chosen among those that still fit): once the dear items no longer fit, only the cheapest are
  left, so chests filled up with amethysts.
- **Skipping an item that doesn't fit and drawing again**, or retrying a few times: chests would nearly always get
  their fewest items, but the number of draws would no longer bound the work, and after a dear first item the rest
  would mostly be the cheapest gems.
- **Loot tables per container** (fixed lists of items with probabilities): each container would need its own table,
  and every new item would mean editing all of them.
- **Realistic prices**, where an amethyst is worth about a hundredth of a diamond: amethysts would be worthless next to
  the other gems. Amethyst is valued as it was when it counted among the precious stones.
- **`items.json` in `assets/`**: it holds rules, such as values and chances, not files of assets. **`config/`** as the
  name of the new directory: it reads like the player's configuration, which `settings.json` is.
- **An inventory for each character**: needs moving items between characters before there is any reason to, such as
  equipment or a limit of weight per character. Added on 2026-12-23.
- **Drag and drop**: more code for the same moves; selecting and clicking, and double clicking, also work without it.
- **Stacking items of a kind in one cell**: worth doing, but later, see ROADMAP.md. Done on 2026-11-28.

Drawbacks:

- Chests often get fewer items than draws, 42% of golden chests fewer than 3: e.g. a large diamond (5000) drawn first
  for a golden chest leaves room for at most 1000, so most second draws end the filling. Stopping instead of drawing
  again keeps the filling simple and bounded, and the number of draws an upper limit. A total below the largest value of
  an item would let a dear first draw leave a chest empty, so the game warns about such limits.
- The limits of containers are in code, not yet in `data/`.
- An item can only be put at the end of a grid; there is no way to put it into a cell in between.
- Without stacking, many small items fill the grid quickly, and it must be scrolled. Solved by stacking on
  2026-11-28.
- What a chest holds depends on the order and number of the items in the file, so changing them changes the chests of
  seeds, as remapping assets changes the assets of seeds.
- Items taken from chests during a level are lost when the level is loaded again, as everything else of the level is.

## 2026-11-27: Game settings in strict JSON files of `data/`, with defaults in code for tests

Status: **ACCEPTED**. Done in v0.4. In v0.5, the luminance of the levels' ambient light became the `level_ambient`
group, with the chance of ambient light, and the `ambient_occlusion` group came next to it.

Decision: the settings that are worth tuning move from code into three files of `data/`, next to `items.json`:
`spells.json` (the name, cost and duration of each spell, by its key; since Mass Heal, a spell that takes effect at
once has no duration, and a spell may have an effect strength), `level_layouts.json` (all fields of
`RoomLayoutConfig` and `DebugLayoutConfig` and the probability of each layout) and `constants.json` (the player's
radius, height, speeds and jump height, the party's size, hit points, mana and regeneration, the weights of the flames
of torches, the chance of golden chests, the loot limits of both kinds of chests, and the lights of `LightSettings` with
the luminance of the levels' ambient light). The game reads them at the start with `load_game_data()` into the structs
it already had (`GameConfig`, `LevelConfig`, `MagicConfig`, `LightSettings`). The files are strict: every field must be
there, in its range, and no field may be unknown; the game also generates a level of each layout to check settings that
only fail together. If anything is wrong, the game doesn't start and logs every problem with its file and field. The
structs keep their defaults in code, which the unit tests use; the game and the movement simulation use the files.
Angles are in degrees per second in the files, unlike the radians of the code. The sizes of the HUD, the colors of the
interface and of objects, the step lengths of footsteps and the like stay in code. What a spell does stays in code, so
the file can't add spells. Saves don't record the settings: a save gives another level when the layouts or the chances
of the objects of levels change, and a spell in effect is cut to its new duration when it is loaded.

Gains:

- Speeds, chances, layouts and lights can be tuned by editing a file and restarting, without building the game.
- A misspelt or forgotten field is an error rather than a silent default, so a tuned value can't be lost unnoticed,
  and all problems of all files are listed at once.
- The trial levels catch most combinations that each field's range can't, such as tiles too narrow for the player, at
  the start instead of when a level is generated in the middle of a game.
- The defaults in code keep tests independent of tuning: changing a value in `data/` doesn't break them, except the
  test that the files load without problems or warnings.
- The movement simulation checks the movement with the values the game uses.

Rejected alternatives:

- **Lenient files like `items.json`**, where a wrong field is left out with a warning and the default in code is kept:
  a typo in a tuned value would go unnoticed, and the game would play with a value nobody chose.
- **No defaults in code**, so that the files are the only place of the values: every test would have to read the data
  files or build all settings, and tuning a value would change the results of tests.
- **A test that the files match the defaults in code**: it would keep the two copies equal, but tuning would then need
  a change of the code too, which is what the files should save.
- **A hash of the settings in saves**, to refuse saves made with other settings: tuning would throw away saves while
  a game is being tuned, and changing items or assets already gives other levels without it.
- **One file for everything**: the spells and the layouts are tuned separately and have their own structure, and
  smaller files are easier to read.
- **Also the HUD sizes and the colors of the interface and objects**: they are about how the game looks rather than
  how it plays, and are rarely tuned. The lights are in, since they decide how dark the levels are.

Drawbacks:

- The values are in two places, the files and the defaults in code, which can drift apart; the tests then check other
  values than the game plays with.
- The trial levels take about 80 ms at the start, and try only one seed: settings that fail for some seeds, such as too
  few attempts to plan a level, can still stop the game when such a level comes.
- A field added to a struct must also be added to the reader and to the file.
- Saved games give other levels after the layouts or the chances of objects change.

## 2026-11-27: Save the middle of a level too, every 10 s of play and on exit, besides its start

Status: **ACCEPTED**. Done in v0.4. Since 2026-11-28, items are saved as stacks, each with a key and a number, see
"Items of a kind stacked in one cell", in the same version 5, which still reads the keys of older saves. Since
2026-12-21, saves older than format version 7 are refused, and saves must have all their fields, see "Names of
characters drawn as a given name and a surname": the keys of single items and a missing inventory are no longer read.

Decision: the game keeps two saves in the user's data directory, in the same JSON format (version 5).
`save_level_start.json` is the save of the start of the level, as `save.json` was before, written when a level starts.
`save.json` holds the game as it is: written when a level starts, every `autosave_interval` seconds of game time (10 by
default, in `settings.json`, with `autosave` to turn it off) and when the game quits. It is the start of the level with
an optional `progress` object: the game time, the party, its magic and items, the player's position, view, velocity and
whether they stand, the state of each door (openness and target) and the item keys of each chest, by their index in the
level. Loading generates the level again from its seed, as before, and then puts the progress back; a progress whose
numbers of doors or chests differ from the level's is refused. The start menu offers Continue (`save.json`) and
Restart last level; the game menu has Load game (also F9) and Restart last level, and the console `load
[level_start]`. Loading the start of the level writes nothing: `save.json` is replaced by the next autosave, an
autosave interval later, or on exit, so until then, loading it undoes a restart chosen by mistake. Saves are written on
the main thread, each to a `.tmp` file that is then renamed over the old one; autosaves aren't logged, nor are those
that fail after a failed one.

Gains:

- Quitting and coming back continues where the player was, with what they did in the level, and a crash loses at most
  10 s of play.
- The format stays the same, and the progress is optional: old saves load as saves of the start of a level, and older
  versions of the game ignore the progress, so the version needn't change.
- A save of the start of the level is always there, so a level can be restarted, e.g. after a mistake that the last
  autosave already holds.
- Doors and chests are saved by their index, without ids of their own, since the level generated again from the same
  seed has them in the same order.
- Game time doesn't advance while a menu is open, so autosaves don't rewrite the same state while the game is paused.

Rejected alternatives:

- **Two formats, or a new version**: the progress only adds to what a save of the start of a level holds, so one format
  with an optional object reads both, and keeps the old saves.
- **Saving only the progress in `save.json`, without the start of its level**: loading it couldn't give the start of
  the level for the next `save_level_start.json` or Restart last level, unless both files were always read together.
- **Writing on a worker thread**: the file is about 10 to 40 KB in a rooms level (most of it the doors), which takes well
  under a millisecond to write, and a thread would need a copy of the state and care when the game quits while writing.
- **Timing autosaves by wall-clock time**: they would rewrite the same state while the game is paused.
- **`fsync` before the rename**: it can take tens of milliseconds on a slow disk, every 10 s on the main thread. The
  rename alone keeps the old save if the game stops while writing; only a power loss right after it can lose both.
- **Saving by hand (quick save)**: autosaves and the save on exit make it less needed; it can be added later.
- **Replacing `save.json` at once when the start of the level is loaded**: one misclick on Restart last level, right below
  Load game, would throw away the progress in the level for good.
- **A confirmation for Restart last level**: an extra step every time, while keeping `save.json` until the next autosave
  makes a mistake easy to undo with F9.

Drawbacks:

- The save of the middle of a level grows with the number of doors and chests, and with what later changes during play
  (monsters), which must be added to the progress.
- A save made by a game whose level generation changed in a way that keeps the numbers of doors and chests is loaded,
  but puts the doors, chests and player into another level, e.g. into a wall.
- Noclip and footstep timing aren't saved, so a player who flew with noclip falls after loading.
- After a restart, quitting before the next autosave still replaces `save.json`, since the game always saves on exit,
  so the progress before the restart is then lost.
- A restart no longer makes the two files agree at once: an unreadable `save.json` stays until the next autosave, so F9
  fails until then, and if writing `save_level_start.json` failed when a level started, F9 after a restart goes to the
  level of `save.json`, which may be another one.
- Without `fsync`, a power loss right after saving can leave an empty or old save, depending on the file system.

## 2026-11-28: Items of a kind stacked in one cell, split with a dialog when moved between inventories

Status: **ACCEPTED**. Done in v0.4. Since 2026-12-21, saves older than format version 7 are refused, so the keys of
single items of older saves are no longer read. Since 2026-12-23, stacks also move between the party and its characters,
with the same dialog, see "An inventory for each character, with the party's tabs".

Decision: an inventory holds stacks (`ItemStack`: the kind of item and how many, at least 1), at most one of each kind,
in a list that keeps their order, with a hash map from the kind to the place of its stack (`Inventory`). Adding items
joins the stack of their kind, or starts one at the end, in constant time; taking all items of a stack removes it, and
the stacks after it move up, which renumbers them in the map. A stack takes one cell of the grid, which shows its
number at the bottom right, in orange with a dark shadow over the icon, if it has more than one item; numbers above
9999 are shortened to thousands, millions or billions (`12k`), so that four characters fit. Moving a stack within its
inventory moves all of it to the end, as before. Moving it to the other inventory, with a chest open, by a click on an
empty cell there, a double click or Enter, first opens a dialog over the inventory screen (`ItemSplitDialog`) when the
stack has more than one item: it starts with all of them, and a slider, - and + buttons, Left, Right, Up, Down (by
ten) and the wheel change the number; Enter or Move moves them, Escape, Cancel or a press outside cancels. Take all
moves everything without asking. Saves store each stack as `{"item": KEY, "count": N}`, and read a plain key, as older
saves of version 5 have, as one item; stacks of the same kind in a save are joined when loaded. Items with properties,
such as enchantments, will stack only with equal ones: the key of the hash map and of `ItemStack` becomes the kind with
its properties instead of the `ItemId`.

Gains:

- Many items of a kind take one cell, so the grid rarely needs scrolling, and the number is seen at a glance.
- Adding an item and finding its stack take constant time, and a stack of a million items takes as little memory and
  as little room in a save as one item, which `give` now allows.
- The dialog starts with all items, so Enter, Enter moves a whole stack as Enter did before, and splitting needs only
  a few more keys or clicks.
- The dialog is part of the inventory screen rather than a screen of its own, so it needs no new way for a screen to
  open another or to pass a result back, and it is tested like the screen.
- Old saves still load, so the version needn't change.

Rejected alternatives:

- **A `std::map` or a sorted list by kind**: the order of the stacks would be that of the item file rather than the
  order in which the party got them, and moving a stack to the end, as a click on an empty cell does, would be
  impossible.
- **A plain list of stacks, searched for the stack of a kind**: simple, and fast enough for a few dozen stacks, but
  adding an item would take time linear in the number of stacks, and inventories of monsters and containers will grow.
- **Several stacks of a kind, or a largest stack size**: splitting within one inventory would then make sense, but two
  stacks of rubies in one grid are only clutter while items have no properties, and a limit would be arbitrary.
- **Splitting within one inventory, or in the party's inventory alone**: with one stack per kind, the split part would
  join the same stack again.
- **Starting the dialog with one item, or half**: moving a whole stack, the most common move, would need more steps.
- **Typing the number**: the screens got no text input then (they do since 2026-12-22); the slider reaches any
  number with one press, and the keys fine-tune it.
- **The number at the top left or the top right of the cell**: the bottom right is where most games put it, and the
  icons of gems leave it emptier.
- **A new save version**: it would refuse the old saves, though the new format only adds a way to write several items
  of a kind.

Drawbacks:

- Taking a whole stack, or moving one to the end, renumbers the stacks after it in the map, in time linear in their
  number, as erasing from the list already takes.
- The second press of a double click on an empty cell is ignored, so that it doesn't press what the dialog opened by
  the first press shows there; a quick click there that was meant for the dialog is lost too.
- Shortened numbers above 9999 are exact only on the line at the bottom of the screen and in the console.
- Saves written now can't be read by the game before this change.

## 2026-11-28: Fall damage by the energy of the landing, randomized for each character, and Game over

Status: **ACCEPTED**. Done in v0.4.

Decision: a landing hurts by its vertical speed v, not by the height fallen: up to `safe_speed` (8.5 m/s, a free fall of
3.7 m) not at all, and above it by 100 hit points times (v² - safe²) / (full² - safe²), with `full_damage_speed` 18 m/s
(16.5 m). 100 hit points are an ordinary person's, so the damage doesn't scale with `max_hp`, and a character with more
hit points survives more. Each living character gets that damage times its own random factor from 1 - `spread` to
1 + `spread` (0.3), rounded to whole hit points, from a generator seeded by the level's seed. A character at 0 is dead
and stays at 0; when all are, the Game over menu offers Restart last level, New game and Exit game, `save.json` is
deleted, and neither save is written while the party is dead. A landing that hurts flashes the picture red for 0.5 s of
game time, by the largest damage dealt, before it is cut to the hit points left.

Gains:

- Close to real falls: people mostly walk away from 3 m, are badly hurt from 6 to 10 m, and rarely survive 15 m or
  more onto a hard floor. The thresholds are a little higher than real ones, so dropping down a hole between two layers
  of rooms (3.3 m) is free, even at a low frame rate, whose landing speed has up to a frame more of gravity, which keeps
  the room levels playable.
- The kinetic energy of the impact, which the square of the speed measures, is what hurts, so the same rule holds in
  levels with other gravity, and a running jump hurts no more than a standing one.
- The spread makes a fall near the limit a gamble without making small falls deadly, and a fall can kill one
  character and spare another.
- The constants are in `data/constants.json`, so they can be tuned without building the game.
- The random numbers of falls have their own generator, so they don't change levels, and the same seed and play give
  the same damage.

Rejected alternatives:

- **Damage by the height fallen**: simpler to explain, but the height would have to be tracked from the top of each
  fall, e.g. of a jump, and the same height lands slower under weaker gravity, so it would hurt too much there.
- **Damage linear in the speed above the threshold**: the jump from harmless to deadly would be steeper at low speeds
  and flatter at high ones than the energy gives.
- **A share of `max_hp` instead of absolute hit points**: stronger characters wouldn't survive more, and the "100 hit
  points are an ordinary person" scale would be lost.
- **The same damage for the whole party**: the party would always die together.
- **Saving the generator's state**: a loaded game would give the same damage for a fall as the game it was saved
  from, but the save format would change, for little gain.
- **Saving while the party is dead**: Exit game would leave a save whose Continue only shows Game over again.
- **Keeping `save.json` from before the death**: Exit game and Continue, or F9, would go back to the last autosave,
  up to 10 s before the death, which makes death cheap, and may land in the middle of the deadly fall anyway.
- **A flash by the damage taken, cut to the hit points left**: a fall that kills a hurt party would flash weakly.

Drawbacks:

- A death costs the progress of the whole level: only its start can be loaded.
- The landing speed is that at the end of the landing frame, so it is up to a frame of gravity faster than at the
  contact: 0.33 m/s at 30 fps. The safe speed leaves room for it.
- Only falls hurt so far, so the Game over menu is only reached by them or by the `hp` cheat.
- The Game over menu's Restart last level loads `save_level_start.json`, so in runs that don't save, such as those with
  `--exec`, it loads whatever save is there, as the other menus do.

## 2026-11-29: Dropped items in piles in front of the party, drawn as bags of four sizes

Status: **ACCEPTED**. Done in v0.4. Since then, a drop also works while levitating or swimming with the feet on a floor.
Since 2026-12-12, the player is 1.7 m tall, so looking down by 45° meets the floor 2.2 m from the eyes. Since
2026-12-14, a bag turns and leans back to face the camera's position rather than lie parallel to the view, see "Sprites
of objects in the world face the camera's position". Since 2026-12-21, saves older than format version 7 are refused, so
`piles` must be in a save, see the drawbacks. Since 2026-12-23, the button drops the items of the selected tab, the
party's or a character's, see "An inventory for each character, with the party's tabs".

Decision: the Drop items button of the party's inventory shows the party's items next to those of a pile on the floor,
where they are moved as into a chest. A drop puts its pile 0.4 m in front of the player, in the direction they face, on
the floor that a thin upright probe finds there, falling from 0.5 m above the player's feet to 1 m below them: only
while the player's feet touch a floor (at first, only while they stood on the ground, not while levitating),
and only if the probe finds a floor in that range without being pushed sideways by an edge, such as the side of a ramp.
(The spot is within the player's circle, which nothing enters above the feet, and the floor up a ramp is below the feet
too, which rest on its highest point under the player.) A pile (`ItemPile`) is a circle of the rest of the player's
radius, 0.2 m, so it is within the player's circle. A drop joins the pile on the same floor (heights within 0.5 m) whose
circle overlaps its own most, which for circles of one radius is the one with the nearest center, and otherwise makes a
new pile, which is removed at the next update if it gets no items, as is any pile that loses all its items. A pile is
drawn at its center as a billboard of one picture of a bag, lit like the world, with shadows, but casting none. It
stands on its bottom edge and leans back as the camera looks down, parallel to the picture, so that it isn't flattened
when seen from above. It has one of four sizes by the weight of its items: a pouch of 0.3 m below 5 kg, 0.45 m from 5
kg, 0.6 m from 20 kg and a sack of 0.8 m from 60 kg. For each size, the one picture is scaled down on the CPU, averaging
its pixels, to 64 pixels per metre, as many as the textures of levels have, so that bags are as blocky as walls.
Activating a bag, which has no collision, shows its items as for a chest; a bag is within reach if the view meets it
within 2 m of the eyes horizontally, since looking down by 45° meets the floor 2.2 m from the eyes, and E that activates
nothing else opens the nearest pile within the player's radius of the spot where a drop would go, whose bag is below the
view, also one that a drop put down a ramp. Looking up and down reaches 45° instead of 40°, so that the bag in front of
the feet can be seen. Piles are saved in the progress of a save.

Gains:

- Items can be left behind, e.g. to make room once the inventory has a limit of weight, with the screen and the moves
  that chests already have.
- Joining the pile that a drop overlaps most keeps the floor from filling with bags of one item each, also when the
  party drops items one by one while moving a little.
- A bag stays where it was dropped, as a real one does, and is seen right after a drop, when looking down: by 45°, the
  nearest floor that can be seen is about 0.31 m from the player's center, and the bag is 0.4 m away.
- A pile is within the player's circle, which is never in a wall, so the bottom of its bag isn't either.
- The floor of a drop follows ramps up and down, and a drop at the edge of a hole or a ledge is refused instead of
  putting a bag in the air or far below.
- The bag's size tells at a glance roughly how much lies there, and four sizes are easy to tell apart. One picture
  scaled in code needs no extra files, and scaling it to the texel density of the walls makes it fit their look.
- Lights and shadows fall on the bag as on the world, so it doesn't glow in a dark room.
- A missing `piles` in a save means none, so older saves still load without a new version.

Rejected alternatives:

- **3D models of items** (preferred in the roadmap): each item would need a model, and the game can't load models yet;
  moved to Later.
- **Piles under the party, of the player's radius, with the bag drawn 0.4 m from the center on the far side from the
  viewer** (the first version of this change): the party saw the bag in front of their feet whichever way they faced,
  but seen from close by, the bag moved around its pile as the viewer walked.
- **A bag at the center of a pile under the player**: it can't be seen.
- **A size that grows smoothly with the weight**, e.g. the side of a cube of the items' volume (also a first version): a
  40 kg bag was only 0.4 m, and each size would need its own scaled picture to be as blocky as the walls.
- **The bag's picture at its own resolution**: 2 to 7 times finer than the walls, it looked too detailed.
- **Pixelating in the shader**: picking one texel of the picture for each block loses detail, and averaging there would
  take many samples per pixel; averaging once on the CPU costs nothing per frame.
- **Dropping in the air onto the floor below**: a cast down to the floor, and a pile that may land far below, e.g. at
  the bottom of a hole, for little gain.
- **The pile at the feet as the one whose circle holds the player's center**: after turning round, E opened a pile
  behind the player; the one in front of the feet, around the spot where a drop goes, is the one below the view.
- **Upright billboards**, as flames are: seen from above, they shrink to a thin line.
- **Billboards without lighting**, as flames are: a bag would glow in the dark.
- **A pile for every drop**: many bags of one item each, which clutter the floor.

Drawbacks:

- After turning away, the party no longer sees the bag it dropped, and drops while turning on the spot by more than
  about 60° make new piles.
- Looking straight ahead, the floor within about 2.5 m isn't seen, so a bag at the feet shows only when looking down.
- Bags of a few gems all have the smallest size, and bags of 5 and 19 kg look the same.
- A bag at the edge of a floor can still hang over the hole next to it, since only the floor at its center is checked.
- A pile without items lives until the next update, so the `piles` command lists the one that the Drop items button made
  while the screen is open.
- Bags cast no shadows.
- The sides and the top of a large bag next to a wall can reach into it, where the wall hides them.
- Bags are within reach of E farther along the view than doors and chests, which are reached within 2 m of the eyes.

## 2026-11-29: Water as one flat surface per level, drawn as fog, with swimming and drowning by breath

Status: **ACCEPTED**. Done in v0.4. Since 2026-12-12, the player is 1.7 m tall, so the floating feet are 1.36 m deep.
Since 2026-12-23, the surface keeps away from floors and ceilings, see "No water surface near a floor or a ceiling", so
it flickers with a floor only when the `water` command puts it there. Since 2026-12-24, swimming, floating and being
under water cost stamina, drowning takes as much stamina as hit points, and walking is 2 m/s, see "Stamina of each
character limits running and jumping, and slower walking and running". Also since then, a message counts the seconds of
breath down.

Decision: a level has at most one water surface, a height below which the whole level is water (`Level::water_level`). A
level gets it with a chance of 30%, at a height drawn uniformly from the bottom of the level to 1 m below the eyes at
the start. Everything seen through water is tinted blue and faded into the water's color by the length of the line of
sight under water, computed in each fragment shader of the world, and the color of the water is lit by the lights around
the camera. The surface is one see-through rectangle over the level's bounds. In water, walking slows down in proportion
to the depth at the feet, to the swimming speed at shoulder depth (80% of the height), and running to walking at waist
depth (50%); from shoulder depth, the player swims as with Levitate, at 1.2 m/s, no higher than floating with the head
above water, and a fall into the water slows down to the speed of the keys. Swimming up and towards a ledge whose top is
at most 0.5 m above the water rises above floating, at the speed of swimming, until the feet are at its top, and steps
onto it. Torches whose flame is under water go out, unless each level's draw for their flame, orange with a chance of
10%, blue 50% and green 40%, lets them burn there. With the eyes under water, the party shares one breath of 60 s; then
each character loses at least 1 hit point per second, and as fast as 100 (t / 120)² hit points after t seconds without
air grows once that is faster (after 72 s), rounded up to whole hit points, with no spread.

Gains:

- One height per level is all the request needs, is cheap to test against (a comparison of heights), and has no
  volumes to place or keep apart from the geometry, so no layout changes.
- Fog by the length under water works the same from above, from below and across the surface, so shallow water looks
  clear with a tint, deep water hides the floor, and what is above the surface fades when seen from below it, without a
  pass of its own. It needs no extra pass over the picture or depth buffer, and the lit fog can't glow in a dark room.
- The speeds join without jumps: walking reaches the swimming speed where swimming starts, and running reaches walking
  where it stops.
- Floating with the head above water lets the party swim across a flooded room without drowning, and swimming into a
  ramp walks up it out of the water. Climbing onto ledges, as one pulls oneself out of a pool, keeps blocks and floors
  just under or above the surface reachable. It rises at the swimming speed rather than jumping to the top, so the
  movement stays as fast as swimming.
- Ordinary fire goes out under water, while the colder flames, which feel magical, may burn on, and a choice per level
  keeps all torches of one flame alike, so the player learns it once per level. The choice has its own random numbers,
  so levels are otherwise the same.
- Drowning hurts from the first second, as the struggle for air does, and quickens with the square of the time without
  air, as losing consciousness does; with 100 hit points as an ordinary person, death after about 2.6 minutes under
  water is close to real drowning, and characters with more hit points last longer. The damage per second has no jump
  where the quadratic damage takes over. Since all characters breathe the same, they share one breath and the same
  damage.

Rejected alternatives:

- **Water volumes** (boxes of water in some rooms, as the roadmap first said): pools with walls of their own and
  surfaces at several heights need placement rules in the layouts and tests against each volume; one height per level
  does what was asked.
- **A post-process pass that fogs by the depth buffer**: it would need the positions rebuilt from depth, and the
  see-through surface and the exit, which write no depth, would be fogged by what is behind them.
- **A fog of a fixed color**: it glows in dark levels; the screenshot of Daggerfall is of a lit corridor.
- **Swimming at the walking speed**: 2.5 m/s is a racing swimmer's speed.
- **A jump from floating** to get onto ledges: a swimmer can't push off water, and the floating feet are 1.36 m below
  the surface, so a jump of 0.5 m wouldn't reach a ledge at the surface anyway.
- **A draw for each torch** whether it burns under water: a level would mix burning and dark torches of the same flame
  without a reason the player could see.
- **All torches going out under water**, whatever the flame: the blue and green flames would be no different from
  fire.
- **Going out when the light point is under water** rather than the flame's bottom: a flame half under water would
  still burn.
- **2 HP per second after 60 s** (the first idea of the request): a constant rate kills an ordinary person in 50 s
  more, with no time for a struggle that gets worse.
- **Only the square of the time** (the first version): the first hit point went only after 12 s without air, so
  running out of air seemed harmless at first.
- **The larger of the two totals**, 1 hit point per second or the quadratic damage, instead of the larger rate: the
  quadratic total passes the linear one only after 144 s, when an ordinary person is long dead, so it would be a
  constant rate.
- **Drowning with a spread for each character**, as falls have: every character runs out of air at the same time.

Drawbacks:

- A level can't have pools at different heights or dry rooms below the surface.
- The color of the fog is that of the light at the camera, so a torch far away under water doesn't brighten the water
  near it, and looking from a dark place into a lit one under water shows dark water there.
- The surface is drawn across the level's whole bounds, also inside solid blocks. It can't be seen there in play, but in
  a cutaway, the cut insides of solids below the surface look flooded. On a floor at the same height as the surface, the
  two can flicker.
- Swimming has no sideways momentum, so a running jump into deep water stops dead there, while a fall slows down.
- A torch goes out as soon as the bottom of its flame is under water, also with most of the flame above it, and it goes
  out without smoke or sound. A torch lights again at once when the `water` command lowers the water.
- There is no bar of breath: only a message tells how much is left, and with the red of drowning, that it ran out.

## 2026-11-30: A spellbook on C instead of a key for each spell

Status: **ACCEPTED**. Since Burning Hands, the spellbook lists only the spells that the party knows. Since 2026-12-27,
it has a tab for each character, who casts the spells and is then on cooldown, see "One active character, who casts the
spells, and a cooldown after each action". Since 2026-12-31, each tab lists only the spells that its character knows,
see "Each character knows spells of their own".

Decision: C opens a spellbook, a screen over the paused game, and the keys of the spells (C for Candlelight and L for
Levitate) are gone. It lists all spells in short rows on the left, which scroll when there are more than fit, and shows
the selected spell's name, description, cost, duration and the time it has left on the right, as text that scrolls if
it is too long, with the party's mana and the Cast and Exit buttons below. Unlike in a menu, a click only selects a
spell; a double click, as in the inventory, Enter or Cast casts it and closes the book, and only if the party has enough
mana. The descriptions are in `data/spells.json`, next to the names. The book lists the same spells for the whole party,
since mana is shared.

Gains:

- Scales to many spells, where a key per spell runs out of keys and of what players can remember.
- Tells the player what each spell does and costs, and whether the party can afford it, before casting.
- Shows how long a spell has left, which the HUD only hints at by blinking in the last seconds.
- Descriptions can be reworded without building the game, as the names can.

Rejected alternatives:

- **Keeping the keys next to the book**: two ways to cast while there are two spells; keys for chosen spells fit better
  into a later quick bar.
- **A menu of spells (MenuScreen)**: a click would cast at once, its rows are tall, and it has no room for descriptions.
- **Casting with a single click**: easy to cast the wrong spell while reading about the others.
- **Descriptions in code**: they are text to tune, like the names in the data file.

Drawbacks:

- Casting takes more keys or clicks: C, maybe a selection, then Enter, instead of one key.
- The spell takes effect while the game is paused, so the book can't be used to time a cast to the frame, which doesn't
  matter for spells that last a minute or more.
- The list doesn't remember the last spell cast; it opens with the first spell selected.

## 2026-12-01: Waterbreathing, a spell that replaces the breath instead of adding to it

Status: **ACCEPTED**. Since 2026-12-24, the spell also cancels the stamina that holding the breath costs, see "Stamina
of each character limits running and jumping, and slower walking and running". Also since then, a message tells the
breath under water, but not while the spell lasts.

Decision: a third spell, **Waterbreathing** (cost 10, 120 seconds), lets the party breathe under water. While it is in
effect with the eyes under water, drowning neither hurts nor goes on, and drowning that had started stops, as above
water. But the party then holds no breath: the air is 0 (`advance_breath()`), so when the spell ends under water,
drowning starts at once instead of after the usual 60 seconds. Above water, the spell changes nothing, and the breath
comes back as without it.

Gains:

- Lets the party explore flooded levels for two minutes at a time, which holding the breath alone doesn't allow.
- The spell has a risk to weigh: running out of it deep under water is worse than never casting it, so the party has
  to watch its time left (the HUD blinks in the last seconds) or cast it again in time.
- One flag of `advance_breath()`, with no new saved state: a save under water keeps the empty air and the spell.

Rejected alternatives:

- **Keeping the air as it was while the spell lasts**: the party would get its 60 seconds of breath on top of the
  spell, so the spell's end would hardly matter.
- **Filling the air instead**: the same, and even more generous.
- **Freezing the drowning time, as it was when cast**: the screen would stay red while the party breathes, and drowning
  would go on at its later, faster rate when the spell ends.

Drawbacks:

- Casting it with a full breath right before diving wastes that breath, which may surprise players; the description
  in the spellbook says so.
- While the spell lasts under water, only its line in the HUD tells that the party has no air.

## 2026-12-01: Mass Heal, a spell that takes effect at once, with an effect strength in `spells.json`

Status: **ACCEPTED**. Burning Hands, added later, also has an `effect_strength` (its damage).

Decision: a fourth spell, **Mass Heal** (cost 20), heals 5 hit points of each living character at once, up to its
maximum. Dead characters stay dead, and the spell can be cast also when no one is hurt. Unlike the other spells, it
doesn't last: it is never in effect, so the HUD, the `party` command and saves never list it. How strong it is goes into
`data/spells.json` as `effect_strength`, a positive integer, separate from `duration`, since later spells may have both.
Which of the two each spell has is in code (`spell_fields()`), as what a spell does is, and the file must have exactly
those fields: Mass Heal has no `duration`, and the other spells have no `effect_strength`. The spellbook shows the
duration but not the strength, which the description tells instead, with the placeholder `{effect_strength}`:
"Instantly heals {effect_strength} HP for all living party members." A description with any other brace, or a spell
with a strength whose description doesn't tell it, is an error of the file.

Gains:

- A way to recover hit points, which falls and drowning take, without waiting for anything else.
- The strength can be tuned in the data file like the cost and the duration, and the description always tells the
  number that the spell uses.
- The strict file keeps catching mistakes: a duration given to Mass Heal, or a strength to a spell that has none, is an
  unknown field instead of a number that silently does nothing.

Rejected alternatives:

- **Merging the duration and the strength into one number**: simpler now, but a spell that both lasts and has a
  strength would need two.
- **A line "Effect strength: 5" in the spellbook**: cryptic without saying what the number means for the spell.
- **Optional `duration` and `effect_strength` for every spell, an instant spell being one without a duration**: the file
  would decide what kind of spell it is, although what the spell does is in code, and a missing field would change the
  spell instead of being reported.
- **Reviving dead characters**: makes death cheap; bringing them back could be a costlier spell later.
- **Refusing the cast when no one can be healed**: one more rule to explain, and the spellbook would grey out the spell
  for a reason other than mana.

Drawbacks:

- The strength is a whole number, as hit points are. A later spell with a fractional strength would need a float.
- A placeholder in a description is a small template language of its own; only `{effect_strength}` is known.
- Casting it with the party unhurt wastes 20 mana.

## 2026-12-01: Windows support by cross-compiling with MinGW-w64 on Linux, as a windowed program with a log file

Status: **ACCEPTED**. Done in v0.4: the portability part, the CI job and the Windows release archive.

Decision: support Windows x86_64 from v0.4, with these parts:

- **Toolchain**: the Windows build is cross-compiled on Linux with Ubuntu's MinGW-w64 GCC (13.2 on Ubuntu 26.04, the
  "posix" variant) and `cmake/mingw-w64.cmake`, locally and in CI, which runs on Ubuntu as before. The executables are
  linked statically, so they need only the DLLs of Windows itself and no runtime to install.
- **Testing**: the unit tests run under Wine, which the toolchain file sets as CMake's emulator, also in CI, on each push
  to `main` and each pull request that changes more than Markdown files. A real Windows computer is the last check of
  each release archive before it is published.
- **No console window**: the game is a windowed program (`WIN32_EXECUTABLE`), with the `WinMain()` of SDL_main.h,
  which also gives `main()` its arguments in UTF-8. Since stderr is lost there, the log also goes to `manifold.log` in
  the game's data directory (`%APPDATA%\manifold\` on Windows), written through after each message. At each start, the
  log of the previous run is kept as `manifold.old.log`, so that the log of a crash survives one more start, also a
  start with `--exec`. This is done on Linux too, so that bug reports work alike. An error that stops the game is also shown in a
  message box on Windows. Console commands can't come from the terminal on Windows; `--exec` and the console window
  work.
- **Paths in UTF-8**: all text in the game is UTF-8, so paths are converted with `path_to_utf8()` and `utf8_to_path()`
  instead of `std::filesystem::path::string()` and its constructor from `std::string`, which use the system's code
  page on Windows. Files are opened by the game's own streams, and stb only decodes and encodes in memory, since its
  `fopen()` takes paths in the code page too.

Gains:

- One development platform: Windows builds, their tests and the release archive come from the Linux machine and CI
  that build the game now, without a Windows runner or a second toolchain to keep working.
- The same compiler family and the same warning flags (`-Wall -Wextra -Wpedantic`) as on Linux: before this change, all
  the code but the terminal input already compiled for Windows, without a warning.
- Under Wine, all tests and the movement simulation pass, and the game runs and draws seed 42 as on Linux.
- Players see no console window, and a log to send with a bug report is in a known place on every platform.
- Folders whose names are outside the code page, e.g. a Windows user name in Cyrillic, which `%APPDATA%` contains,
  work for the saves, the settings, the assets and screenshots.

Rejected alternatives:

- **MSVC on a Windows CI runner**: the native toolchain, but it needs a second CI platform, its own warning flags
  (`/W4`), likely many new warnings to fix, and Windows to build locally. MinGW gives the same result for a game that
  uses only portable libraries.
- **A console program**: simpler, since logs and terminal commands would work unchanged, but every start would open a
  console window next to the game.
- **A log file only on Windows**: less to write on Linux, but bug reports would differ between platforms.
- **Only one log file, emptied at each start**: simpler, but the next start, such as a run with `--exec` for a
  screenshot, would erase the log of a crash before it is sent.
- **No log file for runs with `--exec`**, as they leave the saves alone: a crash's log would survive such runs, but not
  a normal start, and scripted runs on Windows would have no log at all.
- **stb's own UTF-8 options (`STBI_WINDOWS_UTF8`)**: they cover stb_image and stb_image_write but not stb_vorbis, so
  reading the files with the game's streams is needed anyway.

Drawbacks:

- Ubuntu's MinGW GCC is older (13) than the GCC that builds the game on Linux (15), so newer library features, such as
  those of C++23, can't be used until Ubuntu updates it.
- Wine isn't Windows: drivers, file system details and window handling are checked only on a real computer, by hand,
  before each release.
- MinGW links the older `msvcrt.dll` instead of the Universal C Runtime, and the executables are larger (static
  linking) than with MSVC.
- On Windows, console commands can't be piped into a normal run, so a full-screen run can't be scripted there.

## 2026-12-04: Monsters navigate on a Recast/Detour navigation mesh built from the 3D geometry

Status: **ACCEPTED**. Since 2026-12-11, obstacles aren't rasterized as triangles but their voxels are filled directly,
the tiles are built on several threads, Recast is compiled with optimization also in Debug builds, and room levels have
monsters, see the drawbacks.

Decision: monsters find their way with **Recast/Detour** (v1.6.0, zlib license), built from source by CMake. Recast
builds a navigation mesh of each level that has monsters, from the level as it is in 3D: its floor, obstacles and ramps,
as triangles, with the voxels inside each solid filled, since Recast builds from surfaces only. (Since 2026-12-11,
obstacles, which are blocks, are only filled, up to the top their top face would have, which is a floor.) The mesh is
split into tiles of 6.4 m, so that a change of the geometry in an area only builds the tiles there again
(`NavMesh::rebuild()`, `Monsters::geometry_changed()`), for obstacles that will disappear later. Doors are built open,
and the polygons in and next to each door get a flag that leaves them out of paths while the door isn't passable; a door
doesn't close while a monster stands there. **DetourCrowd** moves the monsters along their paths, keeps them apart and
steers them around each other.

Gains:

- Nothing depends on the grid of the room layout: the debug layout and any later layout get navigation without code of
  their own, also for floors above each other, joined by ramps.
- Paths turn only at corners, instead of zigzagging between tile centres, and the mesh keeps a body's radius away from
  walls and blocks, so monsters don't brush along them.
- Proven code for the hard parts: path search, straightening, local steering and keeping a crowd apart.
- Tiles make changes of the geometry cheap, and the crowd searches new paths for monsters whose old ones crossed tiles
  that were built again.

Rejected alternatives:

- **A* on the tiles of the room layout**: about 200 lines of our own code, without a library, but it ties navigation to
  one layout's grid, which nothing downstream should depend on, doesn't work for the debug layout, and gives paths
  along tile centres.
- **Our own navigation mesh or path following without DetourCrowd**: monsters that chase the same player would walk
  into each other; DetourCrowd keeps them apart at the cost of a little more code that we don't own.
- **Rebuilding the whole mesh when the geometry changes**: simpler, but a room level takes seconds, too long during
  play. (Since 2026-12-11, about 0.2 s in a Debug build, still too long for a frame.)

Drawbacks:

- A level's mesh takes time to build: 0.2 s for a debug level and 6 to 8 s for a room level in a Debug build, about ten
  times less in a Release build. Only levels with monsters build one, which were only those of the debug layout until
  2026-12-11, when room levels got monsters too. (Since 2026-12-11, about 0.01 s for a debug level and 0.2 s for a room
  level in a Debug build on 16 threads: Recast is compiled with `-O2` also in Debug builds, obstacles aren't
  rasterized, which took most of the time for the high walls of room levels, and the tiles are built in parallel.)
- The mesh is made of voxels of 0.1 m, so monsters may come up to that much closer to an obstacle than their radius,
  and stand up to 5 cm above the floor. (Since 2026-12-11, all voxels that an obstacle touches are filled, so the mesh
  keeps about the radius from obstacles, or up to a voxel more.)
- One mesh is for one size of body. Monsters of other sizes, or that fly or swim, will need meshes or ways of their own.
- DetourCrowd's steering depends on floating-point rounding, so monsters may move a little differently on another
  platform. Level generation doesn't depend on it, so seeds still give the same levels.

## 2026-12-05: The player collides with monsters and pushes them slowly; monsters are moved out of the player

Status: **ACCEPTED**. Since 2026-12-05, monsters stop next to the player rather than 0.5 m away, and the crowd doesn't
keep them apart near the player, see "Monsters near the player walk to a point beside them" below. Since 2026-12-12,
the player is 1.7 m tall, and skeletons are 1.7 m tall, so standing on one needs 3.4 m; zombies, also since
2026-12-12, are 1.47 m tall, so standing on one needs 3.17 m, see "Types of monsters" below.

Decision: the player collides with the bodies of the monsters, as upright cylinders, in `move_and_slide()`
(`Blockers::bodies`). The contact with another body pushes sideways, or up onto it where that is shorter, never down. A
player who falls onto a monster thus lands on its head, and then slides off it at `slide_off_speed` (1 m/s,
`data/constants.json`), straight away from its axis (from the axes on average, on several), onto the floor
(`Game::slide_off_monsters()`). A monster's head is no footing: there the player can't walk or jump, and a swimmer only
rises or sinks. The monsters that the player stands on stop walking and make way: each moves straight away from the
player's axis, along the mesh, at the same speed. A gap thus opens under the player also where monsters stand too close
together for the player to drop between them, which would otherwise keep a player who lands in the middle of a group
going from head to head, and where a wall stops the slide. A player on monsters counts as standing on their floor, and
the other monsters stop `kMonsterMakeWayGap` (2 m) further from the player than usual, rather than walk in under the
player and press together those that make way, which in a passage too narrow for monsters to pass each other would keep
the gap from opening. The player leaves a single monster within half a second, or a second against a wall, a group
within about 1.5 s, and a line in a passage 1.4 m wide within about 2 s. A swimmer can't climb onto a monster as onto a
ledge. Walking into a monster pushes it straight away from the player at `push_speed` (0.2 m/s), scaled by the cosine of
the angle between the walk and the way to the monster, along the navigation mesh, as far as the mesh allows
(`Monsters::push()`), and the player follows into the space it left. A monster against a wall doesn't move, so monsters
can trap the player, which is meant. Other monsters don't stop a push: the crowd moves them apart afterwards, so the
push shoves them too, but a group wedged against a wall stops the player. After the crowd moves the monsters, each one
whose body overlaps the player's is moved out of it along the mesh (`Monsters::move_out_of()`), unless the player flies
with noclip: monsters stop short of the player by themselves, but not under a player who jumped or swims low, nor when
other monsters shove them. A push sideways out of something doesn't add to the player's horizontal velocity, so one who
falls onto the edge of a monster isn't flung on.

Gains:

- Monsters feel solid, and being surrounded is a real danger, without making the player helpless: one or two monsters
  in the open can be shoved aside slowly.
- Pushes go along the mesh, so a pushed monster never enters a wall or leaves the floor, with no new collision code for
  monsters.
- The crowd itself is unchanged, so monsters still approach and stop as before (until the change of the entry below).

Rejected alternatives:

- **The player as an agent of the crowd**, which monsters would steer around and that the crowd's collision handling
  would push them out of. It would look more natural for monsters that pass the player, but they all walk to the
  player and stop next to them, so they rarely pass. The crowd's separation, which keeps monsters apart within 12 times
  their radius, would also push those that approach away from the player, at nearly their full speed where they
  stop (it is now off near the player, see the entry below), and the crowd resolves overlaps only partly in a frame,
  so the move out of the player would be needed anyway.
- **Monsters as boxes among the blockers of doors**: a few lines, but the player would slide along square corners.
- **Monsters that can't be pushed**: simpler, but a single monster in a corridor would block the way for good.
- **Sliding off a monster at once**, by a contact that only pushes sideways: simpler, but a player who falls onto the
  middle of a monster is moved off it in one frame, up to the sum of their radii (1 m) sideways.
- **Standing on monsters**, as on low blocks, with footing: monsters would carry the player, or walk from under them,
  and a player could stand above a crowd out of its reach.
- **Footing on two monsters or more**, so that the player can walk off a group: it brings back standing above a crowd.
- **Pushing a player who stays on monsters for too long off them at once**: a safety net with the sudden jump sideways
  of sliding off at once, just where the player lands in a group.
- **Letting the player drop through the monsters after a while**, and moving the monsters out of the player: monsters
  would be shoved aside hard in one frame.
- **Monsters that stop when the player is above them**, so that they don't crowd under a player who jumps or falls:
  it makes a platform of monsters rarer, but doesn't help a player who lands on a group that stood there already.

Drawbacks:

- Standing on a monster needs room above it: 3.4 m from the floor for a monster of 1.7 m and the player's 1.7 m, more
  than the 3 m of a room. Where the ceiling is lower, a player who falls onto a monster, e.g. through a hole, is pushed
  off it at once, as by a contact that only pushes sideways.
- A monster that the crowd can't move, such as one off the mesh, or one against a wall under a player who lands on it,
  stays in the player's body for a frame; the player is then pushed out of it, as from anything they overlap.
- Near a player on heads, the other monsters stop 2 m further away than usual, so they close in again only once the
  player falls from the heads.
- While the player is on heads, which monsters are level with them, and stop near them, is judged from the floor of
  those heads, a monster's height lower: monsters on a ledge at the player's height don't stop for them then.
- A monster off the mesh can't be pushed, but still blocks the player. Spawns are put on the mesh, so it is rare.
- A pushed monster that still approaches the player is sent to them again, which costs a path search. While the
  player is beyond the mesh, it waits for the crowd to search a new path, up to a second.

## 2026-12-05: Monsters near the player walk to a point beside them, and come up to touch them

Status: **ACCEPTED**.

Decision: monsters come up to the player until the gap between their bodies is `approach_distance` (0.05 m, about
touching, was 0.5 m), and walk on once it grows by `kMonsterResumeGap` (0.05 m, was 0.3 m), so that a step back of more
than a few centimetres makes them follow. Within `kMonsterNearGap` (2 m) of a player level with it, a monster walks to
its own point beside the player rather than to the player's feet: on the way from the player to the monster, found along
the mesh from the player's point of it, so that it is never beyond a wall. It does so only where it can walk straight
there on the mesh: a path around a wall takes Detour longer to find than the quick search it makes for a new target, and
would be lost each time the point moves. There, the monster's body would overlap the player's by 0.1 m
(`kMonsterAimBeyond`, 0.15 m beyond the gap where it stops), so that the monster reaches the gap where it stops still
walking, instead of creeping the last centimetres as Detour slows it down near the end of its path, and it is followed
closely (`kMonsterNearRetargetDistance`, 0.05 m, rather than 0.5 m far away). Near the player, the crowd no longer keeps
monsters apart (`DT_CROWD_SEPARATION`), which within 12 times their radius would hold those that gather around the
player 0.3–0.6 m away; they still don't walk into each other.

Gains:

- Monsters come up to touch the player and follow every step, which feels like being hunted rather than watched.
- Monsters approaching from different sides take different points, so about six fit around the player, and the
  rest wait behind them.
- Arrival is smooth: a monster slows down from 2 m/s to about 0.4 m/s near the player and stops at about 0.04 m,
  without overlapping the player.

Rejected alternatives:

- **Only smaller values for the gaps**: monsters would walk at the player's feet at full speed until they touch, since
  Detour slows them down only within 0.8 m of the end of their path, the player's feet, which they never come nearer
  than 1 m, and would bump into the player.
- **Never stopping near the player**, held back by the player's body: the crowd doesn't know the player, so monsters
  would press into them, be moved out in every frame and jitter.
- **The player as an agent of the crowd**: the crowd would steer monsters around the player and keep them apart, the
  opposite of coming up to them.

Drawbacks:

- Monsters near the player ask for a new path whenever the player moves 5 cm, which Detour spreads over frames.
- A crowd larger than fits around the player keeps pressing in slowly, at a few centimetres per second, and those in
  front may be shuffled. Monsters placed in a perfect ring jam all at once, about 0.6 m away, which play hardly makes.
- Walking into a monster a little off its axis slips around it rather than pushing it, now that monsters stand close
  to the player at any angle; in the open the player can walk around a monster anyway, and in a passage too narrow for
  that it still blocks them.

## 2026-12-05: Monsters attack the party when their bodies touch, with a cooldown per monster

Status: **ACCEPTED**. Since 2026-12-12, `attack_interval`, `min_damage` and `max_damage` are of each type of monsters:
the values below are a skeleton's, and a zombie attacks every 2.5 s for 3 to 5, see "Types of monsters" below. Since
2026-12-24, the player walks at 2 m/s, as fast as skeletons, so only running gets away from them. Since 2027-01-01, a
skeleton deals 5 to 10 and a zombie 5 to 8, less what the character's armor takes, see "Damage dealt in one way, and an
armor class of equipped items".

Decision: a monster attacks when the horizontal gap between its body and the player's is at most `attack_reach`
(0.15 m) and their heights overlap by more than touching. Each monster attacks at most once per `attack_interval`
(2 s), with its own cooldown, which starts at 0, so a monster attacks as soon as it reaches the player. An attack takes a
uniformly random `min_damage` to `max_damage` (3 to 6) hit points from a living character chosen uniformly at random,
drawn from a random generator of its own, seeded from the level's seed as that of falls. Monsters don't attack a player
who flies with noclip or an all-dead party, and their cooldowns don't pass then. Saves keep each monster's cooldown.

Gains:

- Simple and predictable: standing next to monsters costs about 2.25 hit points per monster per second, so a few
  monsters are a threat while one is a nuisance, and walking away, faster than monsters walk, escapes them.
- The reach is checked on the bodies that already collide, so no new geometry is needed, and the extra 0.15 m covers a
  monster that stopped near the player, up to `approach_distance` and `kMonsterResumeGap` (0.1 m) away.
- The overlap of heights keeps monsters from hitting a player who stands on their heads, flies above them or is on
  another floor.

Rejected alternatives:

- **One cooldown shared by all monsters**: a crowd would be no more dangerous than one monster.
- **Hitting the character in front, or the one with the most hit points**: the party has no formation yet, and a
  random target spreads the damage, as monsters around the party would.
- **A 3D contact test, or a line of sight between the bodies**: costs more and gains nothing while only the debug
  layout, which has no doors, has monsters; see the drawbacks.
- **Not saving the cooldowns**: a quickload would let monsters that just attacked attack again at once.

Drawbacks:

- Nothing between the bodies stops an attack, so `attack_reach` must stay below about 0.2 m, the thickness of a closed
  door with the voxel of the navigation mesh around it, or monsters would hit through closed doors.
- The cooldown counts in whole frames, so attacks come up to a frame later than every 2 s.
- Monsters walk on the floor under water, so they reach a player who swims in shallow water.

## 2026-12-06: Burning Hands hurts the closest monster near the center of the view, and spells are learned

Status: **ACCEPTED**. Since 2026-12-11, Burning Hands is available from the start, as room levels have monsters too.
Since 2026-12-12, the player is 1.7 m tall, so the view straight ahead meets a monster that stands close, rather than
passing just over its head. Since 2026-12-21, saves older than format version 7 are refused, so `known_spells` must be
in a save, and saves without it no longer know the four spells of older ones. Since 2026-12-31, characters rather than
the party know spells, and `known_at_start_by` replaces `available_from_start`, see "Each character knows spells of
their own".

Decision: a fifth spell, **Burning Hands** (cost 10), deals its `effect_strength` (35) of damage at once to the closest
living monster within the reach of activation (2 m from the eyes), as for doors and chests, either one that the center of
the view meets before the world, or one whose body is within 15° of the center of the view (`Game::kTouchAimAngle`) and
that nothing hides on the way from the eyes to its axis. Without such a monster, it is cast all the same and spends its
mana. A hurt monster is drawn all white for 0.2 s of game time; a killed one is dead at once (it no longer moves,
attacks, collides or can be hit), is drawn white for the same 0.2 s and then disappears, but keeps its place among the
level's monsters with 0 hit points, so that saves keep it dead. Spells have `available_from_start` in
`data/spells.json`, and a new party knows only the spells with it; the spellbook lists, and casting allows, only spells
that the party knows. Burning Hands isn't available from the start, since only the debug levels have monsters (since
2026-12-11, when room levels got monsters, it is); the `learn` console command teaches it, and saves keep the spells
known in `known_spells`. The `monster_ai` console command stops the monsters from walking and attacking, to look at
them.

Gains:

- The first way of hurting monsters, with the reach and the feel of activating things, and without aiming exactly: the
  view needn't meet the monster, e.g. one that passes just over the head of a monster that stands close.
- Of several monsters in front, the one nearest to the party is hurt, which is the one that would be touched.
- Dead monsters keep their indices, so a save, which stores the monsters in the order of their spawns, needs no new
  fields, and a dead one can't come back to life at its spawn after loading.
- Learned spells prepare for spells that are found during the game, and saves made before them load with the four
  spells that the party knew then.

Rejected alternatives:

- **Only the monster that the center of the view meets**: it misses a monster standing close while looking straight
  ahead, and asks for precise aiming that a touch spell doesn't need.
- **A projectile, or a cone of fire hitting all monsters in it**: more than a first damage spell needs, and a projectile
  needs physics and drawing that the game doesn't have yet.
- **Removing dead monsters from the list**: saves would have to tell which monsters are gone, or dead monsters would come
  back at their spawns after loading.
- **Refusing the cast without a monster within touch**: it would need a message telling why, and spending the mana keeps
  the spell as simple as Mass Heal, which costs its mana also when no one is hurt.

Drawbacks:

- The cone treats a monster's body as a ball around one point of its axis, which narrows it a little for bodies well
  above or below the eyes; a party standing on a monster can't burn it.
- A monster whose axis is hidden is hit only if the center of the view meets it, not by the cone.
- Spells can be learned only with the console so far, so Burning Hands is out of reach in normal play.
- The save of a level's start keeps the spells known when the level started, so restarting the level forgets those
  learned in it.

## 2026-12-11: Monsters are sprites rendered from 3D models in 8 directions, with animations listed in JSON

Status: **ACCEPTED**. Since 2026-12-12, monsters start a level facing random directions, see the drawbacks, and are
1.7 m tall, 109 pixels, stretched vertically, in pictures of 214 x 123 pixels, see "Monsters are 1.7 m tall" below.
Since 2026-12-13, each sprite turns to the camera's position, so that the weapons seldom show through a door or a wall,
see "Each monster's sprite turns to the camera's position" below.
Zombies of Flare joined the skeletons as a second type of monsters, with their own sprites, without heads, 1.47 m and
94 pixels tall, see "Types of monsters" below. Since 2026-12-13, the sprites of a type are the cells of one sheet
reduced to 256 colors, which the JSON file describes, see "The sprites of a type of monsters are one sheet" below.

Decision: monsters are drawn as upright billboards with pictures rendered ahead of time from Blender models, first the
skeleton of Flare for all monsters. `scripts/render_monster_sprites.py` runs inside Blender without its window and
renders the frames of standing, walking and attacking at eye level, without perspective, with even light, standing and
walking from 8 directions and the attack from the front. It renders them as small as they are drawn, without
smoothing: the standing model is 102 pixels high, which are the 1.6 m of a monster's body at the 64 pixels per metre of
the walls, and the weapons reach beside and above the body, so the pictures are wider (214 x 114 pixels) than the
body's cylinder. The script writes a JSON file that lists, for each animation and direction, the sprites with their
durations in seconds; the asset mapping names that file under `MONSTER_SPRITES`, and the sprites are in the repository,
but the model isn't. A monster keeps the direction it faces (`Monster::facing`, also in saves): the way it walks, or
towards the player when it attacks or stands within 2 m of them at about its height, and the look nearest to the side that the camera sees
is drawn. Whether it walks or stands follows its speed, with two thresholds (0.4 and 0.2 m/s). The swing of an attack
starts when the attack hurts, and a hurt monster still flashes white. The sprites are licensed under CC-BY-SA 3.0, the
license of the repository of the model's version that is used.

Gains:

- Side and back views, any number of frames, and the same light, scale and blockiness for every monster, from models
  that exist with their animations; the other models of Flare go through the same script.
- The sprites are made again by one command, so the height in pixels, the light or the choice of frames can change
  later without drawing anything.
- No 3D models, skeletons or animation code in the game: a monster is one quad, lit like the bags, and its pictures are
  one array texture (one per type of monsters since 2026-12-12).
- The JSON file keeps frames and timings out of the code, so they can be tuned, and other monsters added, without
  building the game.
- Rendering at the size that is drawn keeps the files small (0.9 MB for 100 sprites) and needs no scaling when they
  are loaded.

Rejected alternatives:

- **3D models drawn in the game**: needs loading of models, skinning and animation blending, and the smooth models
  wouldn't fit the blocky look without more work.
- **Ready 2D sprites**: the free packs that fit the look have a view from above, a front view only, or no animation.
- **The `bpy` package from PyPI in the scripts' Poetry project**: a large download bound to one version of Python; the
  installed Blender runs the same script, and only someone who renders sprites again needs it.
- **Keeping the model in the repository**: 2 MB that the game doesn't use; its README tells the commit to download.
- **Sprites no wider than the body**: the skeleton reaches up to 1.7 m from its axis with its sword, so it would have
  to be rendered at a quarter of its size, or without its sword and shield.
- **Rendering large sprites and scaling them down when loading**, as for the bags: averaging keeps thin bones from
  flickering between frames, but blurs their colors into the background and makes the files many times larger. It
  stays possible if the thin parts look bad.
- **Sprite sheets**: fewer files, but the frames of a sheet bleed into each other in mipmaps, and single files map
  straight to the layers of an array texture.
- **Listing every sprite in the asset mapping**: 100 more lines there, and the frames would still need their order,
  directions and durations elsewhere.
- **A CC-BY 3.0 version of the sprites**: the original model is CC-BY 3.0, but the updated version with its materials
  and the wood texture is only offered under the repository's CC-BY-SA 3.0.

Drawbacks:

- The sprites are the first share-alike assets: they and what is made from them stay under CC-BY-SA 3.0, unlike the
  other assets.
- The weapons reach beyond the body, so they can show through a wall or a door beside the monster (since 2026-12-13
  only beyond about 0.6 m to 0.8 m from the body, seen from aside), and Burning Hands and collisions follow the
  cylinder, not the picture.
- Monsters turn at once, between 8 looks, and walk at one pace whatever their speed, so their feet slide a little when
  they start and stop.
- The attack is seen from the front from everywhere, and its swing begins when the damage is dealt.
- Thin parts of 1 pixel, such as ribs and the sword, can flicker between frames and disappear at a distance.
- All monsters start a level facing +x. (Since 2026-12-12, each faces a random direction.)
- Rendering again needs Blender (tried with 5.3), and another version may give slightly other pixels.

## 2026-12-12: Monsters are dormant until they hear or see the player, and alert each other

Status: **ACCEPTED**. Room levels now have 30 monsters in groups of up to 3, not 10 alone (see "Monsters of room levels
stand in groups, likelier near treasure and the exit"), so chained alerts wake more of them at once. Closed doors now
muffle sound rather than keep it out (see "Closed doors muffle the sound that monsters hear", 2026-12-13), so they keep
out only sight. Since 2026-12-21, saves older than format version 7 are refused, so `awake` must be in a save.

Decision: a monster is **dormant** (`Monster::awake` false) until it notices the player, and stands where it is. Every
0.25 s, a dormant monster wakes if it **hears** the player, within `hear_distance` (12 m) in a straight line and with
a path of the navigation mesh at most twice as long, or **sees** them, within `sight_distance` (40 m), with a ray from
its eyes to theirs that no wall, obstacle, chest or closed door stops, whichever way it faces; a hurt monster wakes at
once. A monster that wakes **alerts** the dormant monsters within `alert_distance` (6 m) that would hear it, by the
same rule, and those alert others in turn. An awake monster goes for the player as before, and becomes dormant again
where it stands once the player has been more than `forget_distance` (60 m) away for `forget_time` (30 s). The
monsters of levels start dormant, facing random directions. Saves keep whether each is awake (saves made before have
all their monsters awake, as they all went for the player). The `spawn_monster` console command adds monsters, which
saves keep after those of the level.

Gains:

- The monsters of a large room level no longer all chase the player from anywhere, which with rare doors gathered them
  at the nearest closed door, and they meet the player in their rooms.
- Hearing along the mesh keeps a monster behind a wall from waking when the way around is long, and closed doors keep
  out both sound and sight, so doors matter.
- Groups wake together, and hurting one monster brings its neighbours.
- Dormant monsters cost little: 4 times a second, each within 40 m of the player casts a ray, and each within 12 m
  searches a path, which is short unless a closed door cuts the way to the player, see the drawbacks.

Rejected alternatives:

- **Waking by distance only**: monsters behind walls would wake and walk the long way around.
- **A field of view**: lets the player sneak up from behind, but makes the facing matter for play; a clear line is
  enough for now.
- **Alerts that don't chain**: a group could be woken only partly; chaining can wake a dense area at once, which is
  rare with 10 monsters.
- **Dormant monsters out of the crowd**: a smaller crowd, but the player could no longer push them, nor they keep
  apart, and they would need adding back when they wake.
- **A save that lists added monsters among those of the level**: a level whose data files changed its number of
  monsters would take saved ones for added ones; a separate list keeps them apart.

Drawbacks:

- Monsters see in all directions, also through each other and over ramps, which don't stop rays.
- A monster stays awake until the player has been away for long, also if it lost sight of them nearby.
- Hearing and alerts take a path search each, up to 4 times a second per dormant monster within 12 m of the player.
  Where a closed door cuts the way to the player, the search covers all that the monster can reach, up to 4096 nodes
  of the mesh, which a level dense with monsters may feel.
- The crowd has room for 32 living monsters more than a level starts with, so later spawning is limited.

## 2026-12-12: Monsters of room levels stand in groups, likelier near treasure and the exit

Status: **ACCEPTED**. Since then, each group is of one type of monsters, see "Each group of monsters of a room level is of
one type" (2026-12-13).

Decision: a room level has `monster_count` (30, was 10) monsters, at least `monster_min_start_distance` (20 m, was 8 m)
from the start, in groups of `monster_group_min` to `monster_group_max` (1 to 3) monsters, uniformly at random, the last
cut to the monsters still missing. The level is split into parts, rooms that openings without doors and holes (with or
without a ramp) connect, and each group goes into a random part with free tiles that has no group yet, or, once each
part with free tiles has one, into any part with free tiles. A part with the exit is `monster_exit_weight` (4) times as
likely as a part with neither a chest nor the exit, one with a golden chest `monster_golden_chest_weight` (3) times and
one with a wooden chest `monster_wooden_chest_weight` (2) times; of several, the largest counts. A group's first monster
stands on a random free tile of the part, and each further one on a random free tile of the same room beside a tile of
the group; a group without one stays smaller. If not all monsters fit, the level has fewer, after a warning.

Gains:

- Fights are with small groups, which wake together, instead of single monsters spread evenly.
- Treasure and the exit are guarded more often, so they cost a fight.
- One group per part spreads the groups over the level: closed doors separate them, and a part seldom has two unless the
  level has few doors.
- The start is quiet: 20 m keeps out the rooms behind the first doors.

Rejected alternatives:

- **No monsters in the part where the player starts**: with few doors, that part is most of the level (in about 12%
  of the levels at least 80% of its floor), which would leave the rest crowded and much of the way empty; the distance
  from the start keeps the start quiet without that.
- **Weights multiplied when a part has several things**: a part with the exit and both kinds of chest would be 24
  times as likely, which would gather groups there; the largest weight is easier to tune.
- **Weights by the size of a part**: a large part would get most groups; with one group per part first, small parts,
  often single rooms behind doors, get as many as large ones.
- **Groups across rooms**: a group split by a wall, with neighbors in two rooms, would meet the player one by one.

Drawbacks:

- A part counts the same however large it is, so the monsters are denser where many doors split the level.
- Parts are known only once the doors are placed, so the monsters change with the door chance of a level.

## 2026-12-12: Water slows monsters down in the proportion that it slows the player's walking

Status: **ACCEPTED**. Since monsters have types (see "Types of monsters" below), the speed is that of each type,
`MonsterStats::speed`, which this factor slows down alike: zombies are the first monsters of another speed. Since
2026-12-24, the player walks at 2 m/s, so the factor in deep water is 1.2 / 2 = 0.6.

Decision: a monster's fastest speed is its speed on dry ground times a factor of the depth of the water at its feet, as a
part of its height, the same factor that slows the player's walking (`WadingSlowdown`): from 1 on dry ground down to
`swim_speed / walk_speed` (1.2 / 2.5 = 0.48) at `swim_depth` (80%) and deeper. The monsters set it for each agent of
the crowd before each update (`Monsters::set_water()`).

Gains:

- The water slows everyone alike, as a fraction of their own speed, so monsters with other speeds, which will come,
  need nothing of their own, and a monster slower than the player on dry ground stays slower in water, if it is no
  taller than the player (the depth is a part of the walker's height, so a taller monster is slowed less).
- No new constants: tuning the player's swimming tunes the monsters too.

Rejected alternatives:

- **The player's speeds in water for monsters too**: monsters slower than the player on dry ground would be as fast as
  the player in deep water, and faster monsters would slow down more than the player.
- **Water constants of their own for monsters**: more to tune, with nothing yet that needs it; a kind of monster that
  wades better, e.g. a large one, can get its own `WadingSlowdown` later.

Drawbacks:

- The walking animation plays at the same pace in water, so the feet of a slowed monster slide a little.
- The depth is measured at the monster's position on the navigation mesh, a few centimetres above the floor.

## 2026-12-12: The player is 1.7 m tall, with the eyes 0.12 m below the top of the head, in the data

Status: **ACCEPTED**. Since 2026-12-12, monsters are 1.7 m tall too, so the eyes are 12 cm below the top of a skeleton,
see "Monsters are 1.7 m tall" below.

Decision: the player is 1.7 m tall instead of 1.8 m, so the eyes, where the camera is, are at 1.58 m instead of 1.68 m,
just below the top of a skeleton of 1.6 m. How far the eyes are below the top of the head, 0.12 m as in a real
head, is `player.eye_depth` of `data/constants.json`, at most the height. Monsters look for the player's eyes there.

Gains:

- Monsters no longer look short: the view no longer passes over the head of one that stands close.
- 1.7 m is about an adult man, more ordinary than 1.8 m.
- The depth of the eyes can be tuned without building the game, e.g. for a lower view.

Rejected alternatives:

- **Taller monsters**: their sprites would be scaled up, both higher and wider, and blockier than the walls, which have
  as many pixels per metre.
- **A lower camera in a body of 1.8 m**: the eyes would be lower in the head than in a real one, and the body that
  collides would stay taller than what the view suggests.
- **A narrower field of view**: makes everything look larger, not monsters against the player, and is worth deciding
  on its own.

Drawbacks:

- What depends on the height changes with it: swimming starts in 1.36 m of water, the start may be in water up to
  0.58 m, and a view down by 45° meets the floor 2.2 m from the eyes.

## 2026-12-12: Monsters are 1.7 m tall, stretched vertically, with frames lifted onto the ground

Status: **ACCEPTED**. Since types of monsters, also on 2026-12-12, each type has its own height, the skeleton's in
`monsters.types.skeleton.height`, and `monsters.height` is the height that the navigation mesh is made for; the
headless zombie is 1.47 m tall, see "Types of monsters" below.

Decision: the skeleton is rendered 109 pixels high, the 1.7 m of a monster's body (`monsters.height`) at the 64 pixels
per metre of the walls, by stretching the model vertically by 1.0686 (109 / 102) when rendering
(`render_monster_sprites.py --stretch`), so that it is as wide as before, when it was 102 pixels and 1.6 m high. Each
frame whose feet reach below the model's ground, by 1 to 3 pixels in most frames of the skeleton, is lifted by that
much, so that its lowest point rests on the bottom edge of the picture instead of being cut off.

Gains:

- Monsters look as tall as the player (1.7 m), rather than short, without becoming wider or blockier.
- The feet are whole: the game draws the bottom edge on the floor, which hides whatever is drawn below it, so frames
  cut at the ground lost their toes.

Rejected alternatives:

- **Scaling the model evenly to 1.7 m**: it would also be 7% wider.
- **Drawing all monsters bigger in the game**: their pixels would be larger than those of the walls.
- **Lifting all frames alike** by the most that any reaches below the ground: the standing skeleton would float.
- **1.65 m**: tried, and also fine; 1.7 m was chosen to make monsters as tall as the player.

Drawbacks:

- The skeleton is 7% lankier than its model, its shield and sword too.
- A frame lifted alone bobs by a pixel or two against the frames around it, as feet do in a walk.
- A frame is lifted alike from all directions, by the most it reaches below the ground from any, so from some
  directions its feet float a pixel above the floor (frames 6, 8 and 10 of the walk from 2 to 4 directions).
- Taller monsters need more room for a player who stands on them (3.4 m), and Burning Hands reaches a monster 1.5 m
  away from a view about 4° higher; dropping off a line of monsters in a narrow passage takes 2.04 s instead of 1.70 s.

## 2026-12-12: Types of monsters share their navigation mesh and senses, and differ in their stats, heights and sprites

Status: **ACCEPTED**. Since then, each type has its own sounds, by type in `MONSTER_ATTACK_SOUNDS` and
`MONSTER_HURT_SOUNDS` of the asset mapping, so the drawback that all types have the same sounds no longer holds, and
room levels have zombies too, see "Each group of monsters of a room level is of one type" (2026-12-13). Since
2026-12-21, saves older than format version 7 are refused, so each saved monster must have its `type`, and older saves
no longer load as described below. Since 2027-01-01, a zombie deals 5 to 8 damage and a skeleton 5 to 10, see "Damage
dealt in one way, and an armor class of equipped items".

Decision: monsters have a type (`MonsterType`): skeletons, as before, and zombies, rendered from the zombie of Flare
with red blood and without its head, whose face has no features, with its neck closed by the material of its wounds.
What differs between types is in `MonsterStats`, by type under `monsters.types` of `data/constants.json`: the height of
the body, speed, acceleration, hit points, time between attacks and damage. A zombie walks at 1.4 m/s rather than 2 m/s,
has 150 hit points rather than 100, and deals 3 to 5 damage every 2.5 s rather than 3 to 6 every 2 s, so it is easy to
outrun and slow to kill, but hurts less. Its body is 1.47 m tall, up to its neck, rather than 1.7 m, for collisions, its
eyes and the water that slows it down, and its sprites give the 94 pixels up to its neck as `body_height`, so that they
are drawn at the same 64 pixels per metre. The radius of the body, the height that the navigation mesh is made for
(`monsters.height`, 1.7 m, at least that of each type), the steps and slopes they walk on, the reach of attacks,
hearing, sight and forgetting stay shared, in `monsters`. Each type has its own sprites, under its name in
`MONSTER_SPRITES` of the asset mapping, and the renderer draws each type from its own array texture. For now, only the
debug layout has zombies, with `monster_counts` by type (3 skeletons and 3 zombies); room levels keep 30 skeletons.
Saves write each monster's type; in older saves, a monster of the level gets the type of its spawn, and an added monster
is a skeleton. So an older save of the debug layout, which had 5 skeletons, loads its fourth and fifth monsters as
zombies, with a zombie's hit points, as the level's spawns are now 3 skeletons and 3 zombies.

Gains:

- One navigation mesh and one crowd serve all monsters, since they have one body, and the separation, the pushing and
  the attacks that depend on the bodies stay as they were tested.
- The differences that make types play differently (speed, toughness, damage) are tuned in the data files without
  building the game.
- Another type no wider or taller than the others needs only its sprites, its stats and a name.
- A headless zombie is as tall as it looks: the player doesn't stand on, or burn, the air above its neck.

Rejected alternatives:

- **A full `MonsterConfig` per type**, with its own body and senses: bodies of other widths, or that need more
  headroom, need a navigation mesh, and a crowd, for each size, which isn't worth it while both types are humans.
- **A navigation mesh for 1.47 m bodies too**: it would let zombies walk where only they fit, under overhangs lower
  than 1.7 m, which levels hardly have, at the cost of a second mesh and crowd.
- **The same height of 1.7 m for all bodies**: a zombie's body would reach 0.23 m above its neck, where the player
  would stand on or burn nothing that is seen.
- **Types as data only**, named in the data files without an enum in code: saves, the console and the asset mapping
  would need to check names against the data files, and code that treats a type specially, such as which types room
  levels place, would compare strings.
- **One array texture for the sprites of all types**: the layers of an array texture have one size, and the zombie's
  pictures (104 x 124 pixels) are smaller than the skeleton's (214 x 123), so they would be padded to the largest.
- **The dark zombie of Flare, with green blood**: the file has it selected, but Flare's ordinary zombie is the
  red-blooded one; the dark one may become a recolored type later.

Drawbacks:

- A type can't be wider or taller than the mesh is made for, e.g. a giant, until meshes for more sizes are built, and
  a lower type, e.g. a zombie or a rat, keeps out of places that are too low for a 1.7 m monster.
- The height of a type and the `body_height` of its sprites must fit together, for the same pixels per metre, which
  a test checks for the defaults.
- Monsters are drawn in one draw call per type, and copied by type every frame, which is cheap for tens of monsters.
- All types have the same sounds, and a zombie hears and sees as far as a skeleton.

## 2026-12-13: The sprites of a type of monsters are one sheet, reduced to 256 colors

Status: **ACCEPTED**.

Decision: `scripts/render_monster_sprites.py` writes the sprites of a type of monsters as the cells of one PNG file,
the sheet, instead of one file per frame: a row for each animation and direction (stand and walk from 8 directions,
the attack from the front, 17 rows), and a column for each frame of the model that the animation uses, each once, so
that a stand played forth and back over 4 frames has 4 columns. Cells that no frame uses stay transparent. The JSON
file names the sheet and its grid of `columns` and `rows`, and gives each animation the `rows` of its directions and
its `frames`, each a `column` with its duration, instead of a file and a duration for each frame and direction. The
game cuts the cells that the animations use out of the sheet into the layers of the array texture of the type, as it
loaded the files before. The sheet is then reduced to a palette of 256 colors with transparency by `pngquant`, without
dithering, as the `README.md` of each pack tells, which keeps the mean error of a color channel of the visible pixels
below 1 of 255.

Gains:

- One PNG and one JSON file per type of monsters instead of 101 files, which matters as types are added.
- The files are a third as large: 310 KB instead of 973 KB for the skeleton, 201 KB instead of 619 KB for the zombie.
  The palette saves nearly all of it: one sheet with all colors would be 701 KB and 522 KB.
- The JSON file is a sixth as long (1.8 KB instead of 11 KB) and lists the frames of an animation once for all
  directions, so they can't differ by mistake.
- Frames don't bleed into each other in mipmaps, which made the decision of 2026-12-11 reject sheets: each cell is
  still a layer of its own.

Rejected alternatives:

- **Merging the frames without fewer colors**: one sheet per type, or one strip per animation and direction, saves
  only 8 to 10 percent, since PNG compresses each frame about as well alone.
- **Packing the frames cropped to what they show**: 15 percent smaller than a grid with all colors, but each frame
  would need its offset in the JSON file and the loader would need to place it in a layer of the cell's size, while
  the layers of an array texture all have one size anyway.
- **One layer per cell of the sheet, also unused ones**: simpler, but 36 empty layers of the skeleton's 136 would
  take memory on the GPU.
- **Pillow's faster quantization (octree)**: 43 percent smaller still, but with about 10 times the error of
  `pngquant`; **dithering**: hardly smaller, and it adds noise to blocky sprites.
- **WebP or QOI**: the game would need another decoder, and lossless WebP saves less than the palette.
- **Compressed GPU textures (KTX2, Basis)**: a large dependency, and the block compression blurs sprites that are
  drawn without filtering.

Drawbacks:

- The palette loses a little color: pngquant 4.0.3 changed the color channels of the visible pixels by 0.34 of 255 on
  average for the skeleton and 0.82 for the zombie, and by up to 93 only in a few dozen faint, nearly transparent
  pixels at the edges. It made no pixel of the skeleton and 30 of the zombie fully transparent or visible.
- Rendering again needs `pngquant` besides Blender, and another version of it may give other colors.
- A change to one frame changes the whole sheet in git.
- The skeleton was rendered again, which gave its shield the wood texture that its first sprites lacked: they match a
  rendering without `wood.png`.

## 2026-12-13: Each group of monsters of a room level is of one type, chosen by weights

Status: **ACCEPTED**. Since 2026-12-21, saves older than format version 7 are refused, so the drawback about older
saves without the types of monsters no longer holds.

Decision: room levels have zombies as well as skeletons. Each group of monsters (see "Monsters of room levels stand in
groups", 2026-12-12) gets one type, chosen at random with a chance proportional to its weight in
`monster_type_weights` of the room layout in `data/level_layouts.json` (0.5 for skeletons and 0.5 for zombies), and all
of its monsters are of that type. The types are chosen after the places and facings of all monsters, so the weights
change nothing else in a level of a seed.

Gains:

- A group fights alike: zombies, which are slower, come together rather than trailing behind the skeletons of their
  group.
- A level mixes both types, so each fight differs, and the mix is tuned in the data files without building the game.
- Once a type exists, how often room levels have it is set by its weight in the data files.

Rejected alternatives:

- **A type for each monster**: groups would mix the slow zombies and the fast skeletons, which then come one by one.
- **A type for each level, or for each layer**: a level would play the same all through.
- **Types by where a group stands**, e.g. zombies near treasure: nothing in the game sets the types apart enough yet
  for it to matter.

Drawbacks:

- Room levels of a seed have other monsters than before: about half of their groups are zombies now. An older save
  without the types of monsters gives each monster of a level the type of its spawn, so some of its skeletons load as
  zombies, with the hit points that the save kept.

## 2026-12-13: No ambient light in levels whose texture lacks horizontal lines or contrast

Status: **ACCEPTED**, then replaced in v0.5 by ambient occlusion (see "Ambient occlusion lets every texture have
ambient light" below): the measures of textures and their thresholds were removed, and every texture may have ambient
light again.

Decision: a level never has ambient light, whatever its seed, if its texture shows horizontal lines less strongly than
`min_horizontal_lines` (0.33) or has less contrast than `min_texture_contrast` (2.2), both of the `level_ambient` group
of `data/constants.json`. Both are measured from the image when the level starts:

- `texture_horizontal_lines()`: for each row of pixels, the mean difference of lightness (CIE L*) to the row below
  (the last row to the first, as the texture repeats); then the standard deviation of these means over the rows,
  divided by their mean. The joints of bricks and tiles, which run across the texture, put the edges into a few rows.
- `texture_contrast()`: the standard deviation of the lightness of the pixels of the texture scaled down to 32 × 32
  pixels, averaging in linear RGB.

The other levels have ambient light for half of the seeds, as before; that chance is in the same group now.

Gains:

- In ambient light, which comes from all directions, the walls, floors and ceilings of grass, dirt, plaster, metal and
  most wood looked alike, and the level became hard to see rather than eerie. Those levels are now dark away from
  torches, where the light of torches and of Candlelight shows their shapes. The horizontal joints of bricks and tiles
  on the walls run towards the vanishing point and show the shape of a corridor or a room in uniform light.
- Judged by looking at a level of every texture with and without ambient light, the rule agrees with 158 of the 177
  textures of grass, dirt, plaster, metal, wood (none of them good in ambient light), bricks and tiles (all good but two
  bricks). Grass, dirt, plaster and wood lose ambient light, and so do the 19 textures of stone, which weren't judged
  and mostly look like rock or marble; 36 of 44 bricks and 25 of 32 tiles keep it. The thresholds were set a little
  above those that agree most (0.24 and 2, which agree with 164 but keep ambient light for 2 wood and 1 more metal
  texture), after looking at the levels in the game.
- The rule follows from the image, so new textures need no flag, and both thresholds are tuned in the data file.
- The choice of ambient light for a seed draws the same random number as before, so levels of textures that pass are
  lit as before.

Rejected alternatives:

- **A flag for each texture**: exact, but each of the about 200 textures needs one, and so does each new one.
- **Contrast alone** (with 4 as the threshold, as first tried): it disagreed with 47 of the 177 textures. Bricks with
  faint joints and tiles have little contrast after scaling down, and some wood and grass much.
- **Lines in both directions**, i.e. the smaller of the measure for rows and for columns, which doesn't depend on how
  the texture is turned: 23 disagreements, since the vertical joints of bricks are staggered from course to course and
  don't run across the texture. **Lines in either direction**: the grain and planks of wood count as lines.
- **The contrast at full size, the share of dark pixels (gaps), measures of edges**: worse predictors of how levels
  looked.
- **Directional ambient light**, e.g. darker ceilings than floors, or ambient occlusion: it would let the surfaces of
  any texture be told apart, but changes the look of every level and costs more in the shaders. It may still come.

Drawbacks:

- Fewer levels have ambient light: 63 of the 196 textures pass, so about 16% of levels have it rather than 50%.
- The measure depends on how a texture is turned: walls show textures upright, so it measures what walls show, but a
  texture with lines only across its columns would count as without lines.
- It misses some. Two red bricks with large blocks and thin light joints (Brick_01 and Brick_02 of the second pack)
  look flat in ambient light but keep it, since they have strong horizontal lines (1.7), and nothing measured set them
  apart from good bricks. Two metal textures with blotches (Metal_01 and Metal_02) keep it too, being just above the
  threshold (0.38 and 0.35). 8 bricks and 7 tiles with faint joints lose it.
- A level whose texture can't be loaded, and is plain grey, never has ambient light, while half of them had it.
- The thresholds were chosen by eye, which is a matter of taste.

## 2026-12-13: Ambient occlusion lets every texture have ambient light

Status: **ACCEPTED**.

Decision: screen-space ambient occlusion (SSAO) darkens the ambient light in corners, along the edges between walls,
floors and ceilings, and next to obstacles, and every texture may have ambient light again, for half of the seeds as
before. It replaces the exclusion of textures that lack horizontal lines or contrast (see the entry above). Each frame
with ambient light draws the depth and view-space normals of the world and the doors at a quarter of the resolution of
the picture in each dimension (`divisor` 4), tests 16 points in the hemisphere above each pixel within 1 m (`radius`)
against the depth, raises the share that arrives to the power 1.5 (`strength`), and blurs the result over 4 × 4
pixels. The lit pass of the world multiplies only the ambient light by it. The settings are the `ambient_occlusion` group
of `lighting` in `data/constants.json`, chosen by looking at levels of many textures in the game.

Gains:

- The surfaces of every texture can be told apart in ambient light, also those of grass, dirt, plaster, metal and wood,
  which looked alike in it before; corners and the feet of walls show the shape of rooms and corridors.
- Half of the levels have ambient light again, rather than about 16%, so fewer levels are dark away from torches.
- No rule about textures that misjudges some of them, such as two flat red bricks that kept ambient light and bricks
  and tiles with faint joints that lost it.
- It works for any geometry, such as doors and the obstacles of the debug layout, without changing the world mesh.

Rejected alternatives:

- **Keeping the exclusion of textures by their measures**: about 16% of levels had ambient light, and the rule
  disagreed with how 19 of 177 judged textures looked.
- **Ambient occlusion baked into the world mesh**, per vertex or in a texture: free when drawing, but the large faces of
  the mesh would need many more vertices or a lightmap, and moving doors would need it again.
- **Directional ambient light**, e.g. darker ceilings than floors: cheap, but flat walls that meet at a corner would
  still look alike, and it doesn't darken corners.
- **The full resolution or half of it**: about 10 ms or 2.6 ms a frame at 1600 × 900 on an Intel UHD (TGL GT1) rather
  than 0.85 ms, and looks about the same, since the occlusion is soft.

Drawbacks:

- It costs about 0.85 ms a frame at 1600 × 900 on an Intel UHD (TGL GT1), more at larger sizes, and it can only be
  turned off in the data file, not in the game's settings.
- Being in screen space, it misses what the picture doesn't show, e.g. a wall behind the camera, so corners near the
  edges of the picture get lighter as they leave it, and the blur over 4 × 4 low-resolution pixels can darken a little
  across the edges of near objects.
- Monsters, bags and water get no ambient occlusion, and don't darken what is behind them.

## 2026-12-13: Mouse look on by default

Status: **ACCEPTED**.

Decision: the game starts with mouse look on: the `mouse_look` setting is `true` in the game's `settings.json` and
without any file. M still turns it on and off while playing, and a player's `settings.json` with `"mouse_look": false`
starts the game with it off. Runs with `--exec` or `--screenshot` still start with it off, and the movement simulation
and the tests don't read the settings.

Gains:

- The game is played as first-person games usually are, without first finding the key that turns the mouse on.
- Scripted runs still leave the mouse to the desktop, as before.

Rejected alternatives:

- **Keeping it off by default**: new players would turn the view with the arrow keys, which is slower and coarser, and
  might not know about M.
- **Asking in the start menu**: one more question before every new player's first game, for what the setting and M
  already change.

Drawbacks:

- Clicking anywhere in the view, rather than at the crosshair, now needs M first.
- Commands piped into a normal run (see the Console section of DEBUGGING.md) take the mouse pointer once the start
  menu is closed, as a normal run does.

## 2026-12-13: Shadow maps hold midpoints between front and back faces

Status: **ACCEPTED**.

Decision: each texel of a shadow map holds the midpoint between the distances to the nearest surface that faces the
light and the nearest one that faces away from it, rather than only the latter. Each face of a cube map is drawn twice
into a scratch depth texture, front faces and back faces, and a full-screen pass writes their midpoint into the shadow
map, or the back face's distance if no front face comes before it. The 5 mm bias and the hardware 2 × 2 filtering stay.
`lighting.shadows.midpoint` in `data/constants.json` turns it on (the default) or off.

Gains:

- Light no longer leaks into thin strips where a surface in shadow meets the occluder whose back face goes on beyond
  it: the floor just behind a wall, and the bottom of walls that a torch on the layer below reaches through the floor
  slab under them. There, the bias and the texels next to the surface's own one counted it as lit. The midpoint is half
  the occluder's thickness nearer to the light: at least 15 cm for a floor slab and 1 m for a wall of a 2 m tile, more
  along oblique rays.
- Lit surfaces still never shadow themselves: their midpoint lies half the thickness of their solid behind them.
- The lookup in the shaders doesn't change.

Rejected alternatives:

- **A negative bias**, which counts surfaces as farther from the light: −5 cm hid some seams but not those at the
  bottom of walls under steep light, and it shadowed lit surfaces near the back faces of other solids in saw-toothed
  triangles, e.g. the bottom of a wall next to the floor slab. No single bias fixes both.
- **A smaller bias**: narrows the strips, but texels next to the surface's own one still find the back face beyond it.
- **A bias that grows with the slope or the distance**: only a larger positive bias, which lets more light through.
- **Front faces with a large bias**: shadow acne at grazing angles, shadows that come loose from their objects, and
  light through doors, which are 10 cm thick.
- **Moving the back faces into their solids in the shadow pass**: much like a negative bias, with the same shadows near
  other solids, and it needs normals in the shadow pass.

Drawbacks:

- Drawing a shadow map costs about twice as much. Steady play doesn't change, but while a door moves near the start of
  seed 5, the GPU takes about 16 ms a frame rather than 10.6 ms on an Intel UHD (TGL GT1), and the first frame of a
  level takes longer.
- Solids thinner than about two texels of a shadow map, such as the low end of a ramp, still get little margin.
- The one-sided floor, ceiling and boundary walls of the level have only the shell 10 cm behind them (`kShellThickness`
  in `src/render/renderer.cpp`), so their margin against shadowing themselves drops from 10 cm to 5 cm, divided by the
  sine of the angle at which the light meets them. No acne showed in the screenshots; if it does at grazing angles, the
  shell can be moved farther out.

## 2026-12-13: Closed doors muffle the sound that monsters hear

Status: **ACCEPTED**.

Decision: sound goes through closed doors, but each closed door on its way shortens how far it is heard by
`closed_door_muffling` of `data/constants.json` (0.5: half). A dormant monster hears the player if they are within
`hear_distance` (12 m) in a straight line and a path of the navigation mesh to them is at most twice as long, as before,
but with both reaches halved by each closed door on that path: within 6 m with a path of at most 12 m through one
door. Alerts between monsters (`alert_distance`, 6 m) are muffled the same way. The path of sound
(`NavMesh::find_sound_path()`) is the shortest, whether its doors are open or closed. If it crosses a closed door and
isn't heard, the shortest path through open doors only, as monsters walk, is tried at the full reach.

Gains:

- Noise right in front of a closed door wakes the monsters just behind it, as players expect, while those farther in the
  room stay asleep. Opening a door may then meet awake monsters, which waited at it.
- `closed_door_muffling` of 1 brings back doors that keep out all sound.

Rejected alternatives:

- **Hearing by the distance in a straight line only**: monsters would hear through walls and wake to walk the long way
  around, or gather at the nearest closed door.
- **Closed doors that keep out all sound**, as before: stomping at a door didn't wake a monster a metre behind it.
- **A penalty in metres added to the path for each closed door**: with a path allowed to be twice the reach, a penalty
  that muffles noticeably at 12 m would keep out all alerts, whose reach is 6 m; a share of the reach muffles both alike.
- **Only the path of sound**: a closed door on it would hide the player from a monster that hears them along a way
  around through open doors, a little longer, so a nearer player could go unheard where a farther one is heard.
- **A path of sound that avoids closed doors**, at a higher cost per metre on their polygons: it took a way around
  through open doors, too long to hear, rather than a short way through a closed door, which would be heard, so opening
  a door elsewhere could keep a monster from hearing an alert.

Drawbacks:

- A monster woken behind a closed door can't reach the player, and stands as near as it can, at the door.
- A monster near a closed door that doesn't hear the player through it takes two path searches, the second as costly
  as before: where a closed door cuts the way to the player, it covers all that the monster can reach, up to 4096 nodes
  of the mesh.
- With several closed doors, the shortest path may cross more of them than a longer way through fewer ones that would
  be heard.
- The movement simulation, whose monsters hear across the level, now also wakes those behind closed doors, which gather
  at them.

## 2026-12-13: Each monster's sprite turns to the camera's position

Status: **ACCEPTED**. Since 2026-12-14, bags face the camera's position too, and `u_turn_to_camera` gave way to
`u_lean`, see "Sprites of objects in the world face the camera's position".

Decision: the quad of a monster's sprite turns around the vertical through its feet to face the camera's position,
rather than lie parallel to the view, as the sprites of bags still did (`u_turn_to_camera` in `kSpriteVertexShader` of
`src/render/renderer.cpp`). It is lit with its own normal, towards the camera, and the look of the 8 directions is chosen
from the camera's position as before.

Gains:

- A skeleton behind a closed door no longer shows its sword through the door when the player stands at the door and
  turns aside, though one seen from aside still can, see the drawbacks: turned with the view, the quad reached through
  the door with the parts of the wide picture beside the body, while one that faces the camera lies behind the door,
  parallel to it. In seed 5, with a skeleton pressed against door 156 and the player at the door, 3 of 48 screenshots at
  yaws all around showed the sword before, and none after.
- The same holds for walls, within the same limits.

Rejected alternatives:

- **One depth for the whole picture**, that of the front of the body: the depth of a pixel is its distance along the
  camera's direction, so where the camera looks past a door at an angle, the parts of the door at the side of the view
  are farther than the body's front, and the sword was still drawn over them, as a screenshot showed.
- **Cutting the picture at the plane of the nearest closed door**: exact for doors, but a plane per monster, and nothing
  for walls.
- **Keeping monsters farther from doors**: a margin of half the picture's width changes how they move.

Drawbacks:

- A monster pressed against a closed door, seen from aside, can still reach through it with what its picture holds
  more than about 0.8 m beside the body when seen at 45° from the door, down to about 0.6 m when seen along it, since
  its quad then is at an angle to the door.
- Away from the middle of the view, a monster's picture is wider on the screen than before, by 1 / cos of its angle
  from the middle, up to about 1.6 times at the edges of the view: it covers the same angle as in the middle, stretched
  by the perspective as the walls are, where a quad parallel to the view covered less.

## 2026-12-14: Sprites of objects in the world face the camera's position

Status: **ACCEPTED**.

Decision: the sprites of objects that stand in the world face the camera's position, rather than lie parallel to the
view, as monsters do since 2026-12-13: now also bags and the flames of torches, and so should later props. A bag's quad
turns around the vertical through its bottom to face the camera, and leans back about its bottom edge towards it by the
camera's elevation above the bottom, at most 45°, so that a bag at the player's feet leans back by 45°, and one far
away stands almost upright, wherever the camera looks; before, a bag leaned back by as much as the camera looked down,
also at most 45°, the limit of the pitch. Leaning back further, a bag would sink into a floor that rises away from the
camera, such as a ramp: one dropped up a ramp of 37° in a debug level was hidden but for a line. Below the camera, a
bag stands upright rather than lean forward out of its box of activation (`bag_box()`). Monsters stay upright
(`u_lean` in `kSpriteVertexShader` of `src/render/renderer.cpp`), and so do flames, which turn only around the vertical
(`kFlameVertexShader`). Short-lived effects, many and see-through, such as smoke or sparks,
may stay parallel to the view, where the difference doesn't show.

Gains:

- One rule for objects: they keep still in the world as the camera turns in place, rather than swing around their
  bottoms, and are as wide on the screen as solid objects in their place.
- A bag next to a wall or a chest no longer swings into it as the camera turns.
- How far a bag leans follows where it is seen from, not where the player looks, so a bag looked at from the corner of
  the eye looks as it does when looked at.

Rejected alternatives:

- **Bags parallel to the view**, as before: they swung around their bottoms as the camera turned, unlike monsters.
- **Bags that only turn, upright, as monsters do**: seen from above, they would be flattened.
- **Bags that lean back all the way to face the camera**: up to lying flat right below it, but sunk into ramps.
- **Bags that lean back as far as the floor under them allows**: would need the slope of the floor at each bag.

Drawbacks:

- Away from the middle of the view, bags and flames are wider on the screen than before, up to about 1.6 times at its
  edges. As the camera looks down, bags also tilt outwards on the screen, as the vertical edges of the walls and the
  flames there do; before, they stood straight up on it.
- Near the player's feet, a bag leans back only by 45°, so it looks flattened from above, as it did before when looking
  down by 45°.
- On a floor that rises away from the camera by more than 45°, a bag near the feet still sinks into it. The ramps of
  levels are less steep (about 40° in room levels and 37° in debug ones), but leave a bag near the feet only a few
  degrees above them, as before.

## 2026-12-21: Names of characters drawn as a given name and a surname

Status: **ACCEPTED**. Since 2026-12-22, the player can rename characters, also to at most `max_length` characters.

Decision: each character of a new party gets a random name, a given name and a surname drawn from the lists of
`party.names` in `data/constants.json` (`name_characters()` in `src/party/party.hpp`). The given name is of the
character's gender or of the `other` list, which either gender may use; surnames are invented, some compound, some
hyphenated and some epithets such as "the Forgotten". The two parts are drawn independently, except that every pair
longer than `max_length` (24 characters) is left out; if no pair is that short, which only changed data files can
cause, one of the shortest pairs is drawn, after a warning. Characters of a party share no given name or surname
while other pairs are left. Saves keep the names, in format version 7, which refuses older saves.

Gains:

- Thousands of names from a few lists (60 given names for each gender, 75 surnames), which the data files can change
  without building the game.
- A limit on the length keeps names short enough for the party screen, and later narrower places such as the HUD,
  without leaving out a given name or a surname as such.
- Required names in saves keep the code of saves simple.

Rejected alternatives:

- **Lists of whole names**: fewer names for the same work, and no mixing of given names and surnames.
- **Given names and surnames that go together**, e.g. by culture: needs more lists and rules; the mix is intended.
- **Rejecting long names by drawing again**: the same as drawing among the pairs that fit, but needs a limit on
  attempts.
- **Reading older saves**, giving their characters names from the save's seed: more code for saves that matter
  little before a release.

Drawbacks:

- Saves of format version 6 (v0.4 and v0.5) are refused, so a player loses a saved game when updating.
- Some pairs read oddly, e.g. names that rhyme or repeat a sound; the lists can only make them rarer.
- Names could not be edited at first; since 2026-12-22, the party screen has a button to rename a character.

## 2026-12-22: Six attributes of characters, chosen by random points with a limit

Status: **ACCEPTED**. The attributes have no gameplay effects yet.

Decision: each character has six attributes: Strength (STR), Dexterity (DEX), Endurance (END), Intelligence (INT),
Personality (PER) and Willpower (WIL). For a new party, each starts at `base` (2), and then `random_points` (12) are
added one by one, each to an attribute chosen at random among those below `max_initial` (6), so that every character has
the same sum (24). The three numbers are in `party.attributes` of `data/constants.json`. As for the other constants, a
wrong value there, a base above the limit or more points than the attributes have room for is an error at the start of
the game. `make_party()`, given such settings by code, leaves out the points without room, after a warning. The values
are signed integers of 0 or more. The limit is only for new characters: the `attribute` console command, and later
gameplay, can go above it. Saves keep the attributes by their abbreviations, in format version 8, which refuses older
saves.

Gains:

- Characters differ from each other, but none is better in sum.
- The limit keeps a new character from being extreme in one attribute.
- Signed integers can't wrap around to huge values when later effects subtract from them.
- The attributes have a random generator of their own, so changes to the names or portraits don't change them.

Rejected alternatives:

- **Drawing each attribute independently**: simpler, but some characters would be better than others in everything.
- **Every allowed set of attributes equally likely**: harder to compute, and gives extreme characters more often.
- **Best effort with a warning for wrong values in the data file**: the game would start with other settings than the
  file says, unlike for most other constants. The exceptions, which only give a warning, are a `max_length` that no
  name fits and loot whose largest total is below its dearest item.
- **Awareness as a seventh attribute**: left for later, see ROADMAP.md.

Drawbacks:

- Saves of format version 7 are refused, so a player loses a saved game when updating.
- The attributes are shown before they do anything.

## 2026-12-23: An inventory for each character, with the party's tabs

Status: **ACCEPTED**. Done for v0.6. Since 2026-12-26, the weight of all items that aren't equipped is limited, the
panel of the inventory is larger than that of the party screen, and the grids have 16 columns on the Party tab, and 9
and 6 on the tab of a character, see "Equipped items marked in the inventory, and one limit of weight for the whole
party". Since 2026-12-27, the spellbook has tabs too, so the keys keep the character's tab there as well, and the Party
tab is at the bottom, and Tab and Shift+Tab select tabs on all three screens, see "One active character, who casts the
spells, and a cooldown after each action".

Decision: each character has an inventory of their own, without a limit of weight, next to the party's shared one. What
is picked up from chests and bags still goes to the party. The inventory screen (I) has the same column of tabs as the
party screen (P), in a panel of the same size, and the two keys switch between the screens and keep the tab; C and the
spellbook take part in this too, without tabs. The Party tab shows the party's items in a grid of 12 columns; the tab of
a character shows the character's items in 7 columns and, to the right of them, the party's in 4, which with the gap is
as wide. Items move between the two grids as between a chest's and the party's. A right click on a tab moves the
selected stack to the inventory of that tab. The Drop items button drops the items of the selected tab: on the screen it
opens for a character, what is taken back out of the bag returns to the character, while a bag opened in the level gives
its items to the party. Saves keep the characters' items as a list beside the party's inventory, one entry for each
character.

Gains:

- Characters can carry what they will equip (v0.6), and weight can later be limited for each of them.
- Moving items works as with a chest, with the party on the right in both, so there is little new to learn.
- A right click moves items from one character straight to another, and from the Party tab to anyone, in one step.
- A mistaken drop from a character is undone on the same screen.

Rejected alternatives:

- **Only the two grids, without right clicks**: an item goes from one character to another in two moves with a change of
  tab between them, and the Party tab can't give items to anyone.
- **Drag and drop** onto grids and tabs: the most familiar way, but much more code. It can still be added to this
  layout.
- **Picking items up into the inventory of a chosen character**: each chest would need a choice of whom to give to.
- **The items in `Character`**: saves name items by keys rather than by `ItemId`, so a character in a save would differ
  from one in the game.

Drawbacks:

- Right clicks are hard to discover: only the line of the selected stack tells of them, while the pointer is over a tab.
- With the keyboard alone, tabs can be selected only on the party screen, which P opens from the inventory.
- The party's grid on the tab of a character is narrow, so many kinds of items need scrolling there.
- The spellbook has no tabs, so I and P open the Party tab from it, whichever tab was selected before.
- Saves have format version 9, which refuses older saves, so a saved game is lost with the update.

## 2026-12-23: No water surface near a floor or a ceiling

Status: **ACCEPTED**. Done for v0.6.

Decision: the water surface of a generated level is never from 1 cm below to 10 cm above a floor, nor within 1 cm of a
ceiling. The other heights, from the bottom of the level to 1 m below the eyes at the start, are equally likely, and the
chance of a flooded level stays at 30%. Each layout tells the heights of its floors and ceilings (`Level::surfaces`), so
the rule holds for any number of layers. The `water` command still puts the surface anywhere.

Gains:

- Steps on a flat floor under water always splash, since they do from 8.5 cm (5% of the player's height). Before, water
  up to that depth sounded like dry ground, in about a seventh of the flooded levels that start on the bottom layer.
- The surface is no longer at the height of a floor, where some slabs showed the water and others didn't. The same could
  happen at a ceiling seen from below. It didn't in the one place that was looked at, so that rule is a precaution,
  which costs little.

Rejected alternatives:

- **Splashes in water of any depth**: the splashes are those of deeper water and sound wrong in a film of it.
- **Sounds of their own for very shallow water**: more assets for a rare case, and the flicker would stay.
- **Moving a forbidden height to the nearest allowed one**: water of exactly 10 cm would be unusually common.
- **Drawing again until the height is allowed**: the same heights, but the loop needs a limit in case none is allowed.

Drawbacks:

- Where a ramp rises out of the water, a step in less than 8.5 cm of water still sounds dry.
- Saves have format version 10, which refuses older saves, since the same seed gives water at another height.

## 2026-12-24: The first level starts beside a torch

Status: **ACCEPTED**. Done for v0.6.

Decision: in the first level of a game, the player starts on a tile right beside a wall, facing along that wall, and a
torch hangs on it. With equal chances, the torch is one tile ahead, 2.2 m away and 27° off the view, or right beside the
player, 1 m to the left or right and out of view. The start room has no ramps and no holes in its floor; a hole in its
ceiling is allowed, but not above the start or the tile ahead. The start is chosen among all such tiles after the holes
and ramps (`LevelStart::kBesideTorch`), and the level is planned again if there is none. If the torch chance already
gives that place a torch, it gets no second one. Later levels start on any free tile, as before.

This replaces the extra torch on the wall nearest to the start (2026-11-19). The start faces no adjacent wall, while the
nearest wall is usually adjacent, so in 2000 levels that torch was behind the player in 31% and in view (within 45°) in
only 7%. In 49%, no torch within 9 m was in view.

Gains:

- A new game always starts in lit surroundings, however large the room is, and often with a burning torch in view.
- The two places of the torch make starts less alike.
- The party can't walk into a hole in the first room before it sees, and no ramp hides the torch.
- The torch is part of the plan, so the level no longer keeps a list of free places for it.
- In 500 levels, the new start never needed another attempt at planning.

Rejected alternatives:

- **The torch always one tile ahead**: always in view and a little brighter ahead, but all first levels start alike.
- **Only choosing a torch in view, or turning the player**, with the start on any tile: the torch would often be 3 to 5
  m away, leaving the player's own surroundings dim.
- **Choosing the start room first and keeping holes and ramps out of it**: constrains the holes, which connect the
  layers, for no gain, since there are always rooms without them.
- **The same start in all levels**: later on, the party can have Candlelight, and starts would be more alike.

Drawbacks:

- With the torch beside the player, its flame is out of view, and the view is darker, most of all with blue flames and
  dark textures.
- First levels start more alike than on any free tile, and never in a room of a single tile.
- The far end of a large room can still be dark.
- The seed of a later level, given to a new game, gives another start, exit, chests, monsters and water height than
  that level had, though the same rooms, holes and ramps.
- Saves have format version 11, which refuses older saves, since the same seed gives another first level.

## 2026-12-24: Stamina of each character limits running and jumping, and slower walking and running

Status: **ACCEPTED**. Done for v0.6. Since 2027-01-02, strikes with weapons take stamina too, only from the character
who strikes, also with noclip, and need it, see "Characters strike with the key that activates things".

Decision: each character has stamina, from 0 to 100, which comes back at 1 per second. What the party does costs stamina
per second, and all costs add up with the regeneration: running 2, swimming 1, floating without moving 0.5, and holding
the breath under water 1 more, unless Waterbreathing is in effect. Drowning takes as much stamina as hit points on top.
So running loses 1 per second, swimming at the surface nothing, and swimming under water 1. A jump takes 3 at once, and
the time in the air costs nothing. God mode and noclip cost nothing. The numbers are in the `stamina` group of
`data/constants.json`.

Running stops when a living character has no stamina left, and can't start while one has less than 10. Nor can the party
jump then, also while it runs. A message in the top-left corner tells why for 10 seconds, in a list with the newest at
the bottom, where the same message again moves instead of being added. Running out of stamina has no other effect yet.

Walking is 2 m/s instead of 2.5 m/s, and running 4 m/s instead of 4.5 m/s.

Gains:

- Running is a resource to save for escapes: 100 seconds from full stamina, rather than free at any time.
- Costs that add up are easy to predict and to extend, and Waterbreathing gets a second use.
- Each character has a value of their own, so later actions, such as strikes with swords, can cost one character's.
- The least stamina to start running keeps an exhausted party from switching between running and walking every frame.
- The speeds are closer to those of real people.

Rejected alternatives:

- **One stamina of the party**, as mana: simpler while all characters lose the same, but it would have to be split up
  for actions of single characters.
- **The larger of the costs under water** instead of their sum: moving under water would cost no more than staying
  still.
- **Damage or death at 0 stamina**: hit points are there for that.
- **Dead characters count too**: a character who died exhausted could keep the others from running. (The dead have no
  stamina at all, so that a bar that fills again doesn't look like life.)
- **A running jump that costs as running until the landing**, instead of a cost of its own: a standing jump would be
  free, and stamina would fall while the party does nothing.

Drawbacks:

- Skeletons walk at 2 m/s too, so walking no longer gets away from them, and a tired party can't escape on foot.
- All living characters lose the same so far, so their green bars usually look alike.
- Levitate and noclip are slower too, since they fly at the walking speed.
- Water slows monsters less, to 60% of their speed instead of 48%, since the swimming speed stays 1.2 m/s.
- Under Earth gravity, a jump takes 0.64 s, so running in jumps tires faster than running. In a level with gravity below
  about 0.43 of Earth's, where a jump takes over 1.5 s, it would tire less.
- A tired party can't jump out of a dead end, and has to rest until it has 10 stamina.
- Saves have format version 12, which refuses older saves.

## 2026-12-26: Equipped items marked in the inventory, and one limit of weight for the whole party

Status: **ACCEPTED**. Done for v0.6. Since 2027-01-01, equipped armor has an effect, its armor class, see "Damage dealt
in one way, and an armor class of equipped items", and weapons have a damage and a cooldown, see "Characters strike with
the key that activates things".

Decision: a character can equip one item in each of six slots: weapon, head, chest, arms, legs and feet. The slot of a
kind of items is in `data/items.json`; gems have none. An equipped item stays in the character's inventory, and its
stack is marked as equipped, which a checkbox in its cell shows and switches, only on the character's tab. Equipping an
item takes off the one in its slot. A new party starts with its items equipped. Equipped items have no effect yet.

The inventories of the party and its characters are parts of one dimensional storage, which holds at most 500 kg.
Equipped items are out of the storage, and the equipped items of a character weigh at most 50 kg (`max_weight` and
`max_equipped_weight` in `data/constants.json`). The limit of the storage is checked when items come into it: from a
chest or a bag, or from a character who takes off an equipped item, replaces it with a lighter one, or gives it to the
party or another character. What doesn't fit is refused with a message at the bottom of the screen, the dialog that
splits a stack offers only as many items as fit, and Take all takes what fits, also a part of a stack, and leaves the
rest. The inventory shows the weights with their limits in three lines at the bottom, or two on the Party tab.

Gains:

- Equipping takes one click, without another screen, and what is equipped is seen among the other items.
- Moving items within the party never fails, but for equipped ones, so they can be sorted freely however full the
  storage is.
- Equipping items makes room in the storage, as one would expect of things that are worn.
- The player sees why something is refused, and never has to find out by trying how many items of a stack fit.

Rejected alternatives:

- **Equipped items that count towards the storage**: taking one off would never fail, but what is worn isn't stored.
- **Equipped items outside the inventory**, in slots of their own: a character's items would be in two places on the
  screen, which has little room.
- **A limit for each inventory**: moves within the party would need checks, and the storage is meant to be shared.
- **Refusing to equip an item while its slot is taken**: two clicks for each change, for no gain.
- **Take all that takes only whole stacks, or nothing**: the player would split stacks by hand to fill the storage.
- **A dialog that tells of a refused move**: it would have to be closed each time.
- **Shorter labels, or labels on two lines**, in the old panel: less clear, or too high. The panel is wider instead.

Drawbacks:

- The panel of the inventory covers more of the game. It is larger than that of the party screen, so the tabs move when
  one screen replaces the other.
- With the items so far, nobody reaches the limit of equipped items: the heaviest set weighs 25.3 kg.
- Checkboxes work only with the mouse.
- With a full storage, an equipped item can't be taken off, until something is dropped or the item itself is.
- Equipping is a way around the limit of the storage: each character can carry up to 50 kg more. This is intended.
- The storage can get too heavy by cheats, or by a save with an equipped item that can't be equipped any more, e.g.
  after a change of the files in `data/`. Then nothing more can be taken or taken off until enough is dropped.
- Saves have format version 13, which refuses older saves.

## 2026-12-27: One active character, who casts the spells, and a cooldown after each action

Status: **ACCEPTED**. Done for v0.6. Since 2026-12-31, the characters no longer share the spells they know, see "Each
character knows spells of their own". Since 2027-01-02, striking is an action too, with the cooldown of the weapon, see
"Characters strike with the key that activates things".

Decision: one character of the party is always the active one, shown by a white frame around the portrait and bars. An
action, so far only casting a spell, is that of one character, who is then on cooldown for 2 seconds of game time
(`party.action_cooldown` in `data/constants.json`), with a dimmed portrait. Tab makes the next character active who is
neither dead nor on cooldown, Shift+Tab the previous one, and a click on a portrait, while mouse look is off, the one
that is clicked. An action does the same as Tab, starting from the character who acted, or if no one else can act,
chooses the living character whose cooldown ends first. So does the death of the active character.

The spellbook has the tabs of the characters, without the Party tab. The character of the selected tab casts, also one
who isn't active. One who is dead or on cooldown can be selected but can't cast, and a message tells why. The party
still shares its mana and the spells it knows. The Party tab of the party screen and the inventory is below those of the
characters. I, P and C open with the tab of the active character, and switching between the screens keeps the character;
selecting a tab doesn't change the active one. Tab and Shift+Tab select the next and the previous tab there, also of
characters who can't act. Cooldowns also hold in god mode and for the `cast` command. Saves keep them and the active
character.

Gains:

- Characters act one by one, which later actions, such as strikes with swords, and spellbooks of their own need.
- A party casts at most as many spells in a row as it has living characters, so the death of one weakens it, and mana
  can't be spent all at once.
- After an action, the next character is ready without a key press, so the party can act in turns.
- The three screens look and work alike, and the tabs of the characters are at the same place in their columns.

Rejected alternatives:

- **One cooldown of the whole party**: simpler, but the characters would still not matter one by one.
- **Selecting a tab makes the character active**: looking at someone's items would change who acts next.
- **Closing or refusing the tabs of characters who can't cast**: the player would wonder where they are; the message
  tells it.
- **Not saving the cooldowns**: loading a save would be a way around them, as for the attacks of monsters.
- **No cooldowns in god mode**: it is about damage, mana and stamina, and the switching of characters should be easy to
  try with it.

Drawbacks:

- Shift is also held to run, so Tab chooses the previous character while the party runs.
- With mouse look on, portraits can't be clicked, only Tab and Shift+Tab change the active character.
- The game is paused while the spellbook is open, so a cooldown doesn't end there.
- When everyone is on cooldown, the active character can't act at first, and Tab does nothing in the game.
- Saves have format version 14, which refuses older saves.

## 2026-12-31: Each character knows spells of their own

Status: **ACCEPTED**. Done for v0.6.

Decision: each character knows spells of their own, and can cast only those, which their tab of the spellbook lists.
The mana stays shared, and a spell in effect still works for the whole party. Each spell of `data/spells.json` has
`known_at_start_by`, how many characters of a new party know it, from 0 (it must be learned) to the size of the party
(all know it), instead of `available_from_start`. It is 3 for Candlelight and Burning Hands, and 1 for Levitate,
Waterbreathing and Mass Heal.

Who knows a spell is chosen at random, with a seed derived from that of the game, but evenly: no character starts with 2
or more spells more than another. The spells are given one by one in a random order, each to the characters who know the
fewest so far, chosen at random among equals. This always keeps the numbers within 1 of each other, whatever the numbers
of the file are. With those above, each of three characters gets one of the three spells.

Gains:

- Characters differ in what they can do, so it matters who is alive, who is on cooldown and who acts next.
- Light and a way of hurting monsters don't depend on one character.
- One number covers all cases: no one, some or all, and new spells need no new rule.
- The rest of the party (names, portraits, attributes) stays the same for a seed when the spells change.

Rejected alternatives:

- **Drawing the characters of each spell independently**: one character could get all three spells, and another none.
- **Drawing again until the numbers are even**: the same result, but without a limit to how long it takes.
- **A list of spells for each character in the file**: every party would be alike.
- **`true` and `false` besides a number**: two ways to say the same.
- **Cutting a `known_at_start_by` above the size of the party to it**: a typo would go unnoticed. It is an error
  instead.

Drawbacks:

- When the only character who knows a spell dies, the party can't cast it any more, e.g. Waterbreathing in a flooded
  level.
- Casting a certain spell again must wait for the cooldown of the one who knows it.
- The player must remember who knows what, or look through the tabs of the spellbook.
- A change of `party.size` may need a change of `known_at_start_by` too: a larger party has characters without
  Candlelight, and a smaller one is an error, until it is changed.
- Saves have format version 15, which refuses older saves.

## 2027-01-01: Damage dealt in one way, and an armor class of equipped items

Status: **ACCEPTED**. Done for v0.6. Since 2027-01-02, characters deal physical damage with weapons, and chests also
hold shortswords, see "Characters strike with the key that activates things".

Decision: what happens at once, damage and healing, is a value that its source makes and one function applies, rather
than a general "effect" that would also cover what lasts. A `Damage` is an amount with a `DamageKind`: physical (the
attacks of monsters, and later weapons), fire (Burning Hands), fall or drowning. `apply_damage()` deals it to a
character and `Monsters::hurt()` to a monster, and `heal()` heals a character; nothing else changes hit points, but the
`hp` cheat. A spell that takes effect at once has an `InstantEffect`, a `Healing` or a `Damage`, and, apart from it, a
`SpellTarget` that tells whom it reaches (the party, or the monster within touch); `Game::cast()` delivers the one to
the other. What lasts stays where it is: a spell in effect is in `PartyMagic` with its time left, and what an item gives
lasts while it is equipped. So how long something lasts and whom it is for aren't fields of an effect, but follow from
where its state is kept.

Armor has an armor class (AC), `armor_class` in `data/items.json`: 1 or 2 for a piece of leather, 2 to 4 for steel chain
and 3 to 6 for steel plate, so 6, 13 and 19 for a full set; clothes have none. The armor class of a character is the sum
of those of the equipped items, added up whenever damage is dealt rather than kept (`armor_class()`, `Defense`). It
takes a uniformly random whole number of hit points from 0 to itself off each physical damage, down to no damage, and
leaves other kinds alone. Monsters deal more to make up for it, 5 to 10 (skeleton) and 5 to 8 (zombie) rather than 3 to
6 and 3 to 5: a character in full leather takes about as much as before on average, and one in clothes about two thirds
more. Chests hold clothes, leather and chain armor with small chances (0.05, 0.04 and 0.02 a piece, next to 1 for a
gem), for which they take items worth 5 or more: about one chest in seven has such a piece. The inventory shows the
armor class of the selected item, and a character's tab of the party screen and the `party` command that of each
character.

Gains:

- Armor and weapons to come need one place where damage is reduced, and there were four places that took hit points.
- A blow, a projectile and a healing spell for one character can deal the `Damage` and `Healing` that exist, each in its
  own way of reaching a target.
- An armor class that is added up when needed can't differ from what is equipped, and saves needn't keep it.
- A character without armor draws no extra random number, so the attacks of a seed stay the same but for their damage.
- Finding armor matters: chain armor takes about two thirds of a skeleton's damage on average.

Rejected alternatives:

- **One `Effect` type for everything** (magical or not; permanent, temporary or at once; for the party, a character or a
  monster): damage is an event and Waterbreathing is a state, so they would share little but the name, and each of the
  features planned next would be the only user of its part. It is worth it once one effect can come from two sources,
  such as Waterbreathing from a ring, which then needs the kinds of effects apart from the spells.
- **Keeping the armor class on the character**, updated when items are equipped: one more thing to keep in step and to
  save.
- **Armor that takes a fixed amount or a percentage**: a fixed amount makes weak monsters harmless for good, and a
  percentage needs fractions of hit points. A random amount up to the armor class lets weak attacks through sometimes.
- **Armor that makes attacks miss**, as the armor class of tabletop games: the same on average, but in larger jumps.
- **Armor against all damage**: a cuirass doesn't help against flames, falls or drowning.
- **The effects of spells listed in `data/spells.json`**: what a spell does stays in code, as its fields do.

Drawbacks:

- A new party, in clothes, takes about two thirds more damage from monsters than before.
- A full set of plate armor stops most attacks of the monsters that exist, but it isn't found in chests.
- An attack that the armor stops still plays the sound of a hit, and only the missing red tells that it did nothing.
- An armor class in the item file is at most 1000, so that those of the equipped items can be added up.
- Monsters have no defense, so the kind of a damage dealt to them doesn't matter yet.
- Saves have format version 16, which refuses older saves, since seeds give other chests.

## 2027-01-02: Characters strike with the key that activates things

Status: **ACCEPTED**. Done for v0.6. Changed on the same day: a character without a weapon no longer activates
what is behind a monster, and a message tells that the weapon is missing.

Decision: E and a left click, which open doors, chests and bags, also strike monsters. If the player points at a monster
within reach, the active character strikes it with the equipped weapon; only otherwise are things activated. The point
is the center of the view for E and for clicks with mouse look on, and the clicked point with mouse look off. Unlike for
Burning Hands, which hurts a monster within 15° of the view, it must be on the monster as it is drawn
(`Game::pointed_monster()`): on a pixel at least 10% opaque of the picture that the monster shows now, whose body is up
to 2 m from the eyes, as for Burning Hands, with nothing in front, such as a door or a bag within reach, but ramps don't
count, as for activating things. A strike at a monster never misses. Like a cast, it puts the character on cooldown and
makes the next one active. While no one can act, a press at a monster does nothing, and neither does one with a
character without a weapon, but a message tells that they have no weapon equipped.

Each weapon has `min_damage`, `max_damage` and `cooldown` in `data/items.json`. A strike deals a uniformly random whole
number between the two, of physical damage, drawn as that of monsters (`random_blow()`); monsters have no defense that
would reduce it. The cooldowns are about how often someone can strike in a fight, with the time to recover and to look
for an opening, rather than how fast a blade can be swung: 1 s for a dagger, 1.2 s for a shortsword, 1.5 s for a
longsword and 2 s for a greatsword. The damages (2 to 6, 4 to 8, 6 to 12 and 10 to 18) give 4, 5, 6 and 7 hit points per
second, so a larger weapon is always better on average, but not by much. Each strike takes 1.25 stamina from the
character who strikes for each second of the cooldown (`stamina.strike_cost` in `data/constants.json`), and with less,
the character can't strike, which a message tells. The inventory shows the damage and the damage per second, but not the
cooldown. Chests hold shortswords with a chance of 0.05, next to 1 for a gem, and the larger swords are only in the
debug levels so far.

Gains:

- No new key to learn, and with mouse look, the left button strikes, as in most first-person games.
- Striking takes aim, so it feels different from Burning Hands, and what is beside a monster can still be opened.
- What is struck is what the player sees, since the game reads the pictures that the renderer draws.
- Pressing E again and again lets the party strike in turn: three characters with daggers deal 12 hit points per second,
  so a skeleton (100 hit points) falls in about 8 seconds and a zombie (150) in about 13.
- Striking has random numbers of its own, so it doesn't change what the attacks of monsters draw.

Rejected alternatives:

- **The aim of Burning Hands for strikes**, as at first: a chest or a door beside a monster couldn't be opened, and a
  strike hit monsters that the player didn't point at.
- **The whole picture of a monster, also its transparent pixels**: simpler, but the picture of a skeleton is 3.3 m wide,
  for its sword, and only 8% of it shows the skeleton, so it would cover nearly all doors, chests and bags near one.
- **Only pixels that are at least half opaque**, as the renderer draws: a ghost that can be seen through, which may come
  later, couldn't be struck.
- **Things before monsters**: a press at a monster in front of a chest or in a doorway would open the chest, which
  pauses the fight, or try to move the door.
- **Activating things while no one can strike**: the same, whenever the player presses E a little too early.
- **Activating things if the character has no weapon**, as at first: the same, in every fight of that character.
- **A swing that hits the air without a monster**: E would swing whenever there is nothing to open, and waste the
  cooldown.
- **Equal damage per second for all weapons**: nothing would be gained by finding a better one.
- **A reach of each weapon**: left for later, see the roadmap.

Drawbacks:

- A press that just misses a monster in a fight opens the door, the chest or the bag that is there instead.
- `Game` needs the pictures of the monsters, as masks (`MonsterShape`). Without them, as in tests, a monster is a square
  as high as its body.
- A character without a weapon can't strike, not even with the fists, nor open a door or a chest behind a monster. The
  character stays the active one, so the player must press Tab to let another strike.
- A greatsword reaches no farther than a dagger.
- A character who is too tired to strike stays the active one, so the player must press Tab to let another strike.
- Striking without a break costs only 0.25 stamina per second more than comes back, so it seldom keeps anyone from
  striking. But since the party runs and jumps only as long as its most tired character can, the strikes of one may keep
  all from it.
- Weapons of one kind are all alike, and the attributes of characters have no effect on strikes yet.
- The panel of the inventory is one line higher, which is empty unless a weapon is selected.
- Saves have format version 17, which refuses older saves, since seeds give other chests.
