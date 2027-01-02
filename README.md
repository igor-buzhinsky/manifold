# Manifold

[![CI](https://github.com/igor-buzhinsky/manifold/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/igor-buzhinsky/manifold/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/igor-buzhinsky/manifold)](https://github.com/igor-buzhinsky/manifold/releases/latest)
[![License](https://img.shields.io/github/license/igor-buzhinsky/manifold)](LICENSE)

A hobby first-person fantasy game about a party of mages, in the spirit of *Daggerfall*: a retro, low-fi look,
dark dungeons lit by torches and spells, and a linear series of procedurally generated, rogue-like 3D levels. It is
written in C++20 from scratch, almost entirely by an AI coding agent, and is an early work in progress: monsters are few
and simple so far, and there is no story yet. It runs on Linux and Windows.

![Screenshots of four generated levels](docs/images/screenshots.gif)

## Features

Done so far (v0.1 to v0.5):

- **Procedural levels** from a seed: rooms on a grid in three layers, connected by openings, holes and ramps, with
  sliding wooden or metal doors. A spinning portal cube leads to the next level. Some levels are flooded. The same
  seed gives the same level, and its random choices don't depend on the standard library.
- **Lighting**: linear-space lighting with tonemapping, flickering torches in three flame colors, up to 32 point
  lights at once, cubemap shadows, cached for static lights, for up to 31 of them, and screen-space ambient occlusion.
  Some levels are lit only by torches and the player's spells.
- **Movement and collision** in full 3D: walking, running, jumping with momentum, ramps, doors that block movement
  and light, swimming and diving, and climbing out of the water. Keyboard controls or mouse look.
- **A party** of three characters with hit points, stamina, shared mana and portraits from public-domain artworks in
  museum collections. Falls from high enough hurt them, and they drown if they stay under water too long.
- **Monsters**: skeletons and zombies, drawn as sprites rendered from 3D models, stand across each level, in groups in
  room levels, and wake when they hear or see the party. Then they chase it along navigation meshes, surround it
  and attack it.
- **Items**: chests in levels hold gems and sometimes clothes or armor, which the party takes into its shared inventory,
  gives to its characters, who each have an inventory of their own, and can drop on the floor. Characters start with
  clothes and a dagger equipped; there are also swords. Equipped armor takes a part of the damage of monsters' attacks,
  and characters strike monsters with the weapon that they have equipped. The weight of what is equipped is limited, as
  is that of all other items.
- **Spells**, which the characters cast one by one, each from a spellbook of their own: Candlelight (a light around the
  party), Levitate, Waterbreathing and Mass Heal, and Burning Hands, which hurts monsters.
- **Saving**: the game saves itself at the start of each level, every 10 seconds and when it quits, and can go back
  to the start of the level.
- **Sound**: footsteps that depend on the level's texture (grass, wood, metal or stone), doors, chests, portals,
  spells, moving items, splashes, sounds under water, strikes, and monsters that attack and are hurt.
- **Tools**: an in-game console with commands for inspecting levels, taking screenshots and cheats, which can also
  be scripted from the command line, and a Dear ImGui debug overlay.

Planned (see [docs/ROADMAP.md](docs/ROADMAP.md)):

- Effects of the characters' attributes, more basic stats on the party screen, experience, and a ranged attack spell
  (v0.6).
- Levels that grow larger and harder as the game goes on, monsters with levels of their own, keys and locked doors,
  switches on walls, exits far from the start, and spells that must be found (v0.7).
- Better level generation (secrets, several exits), more types of monsters, static 3D props loaded from glTF,
  more level layouts, in-game settings, macOS support.
- Story and lore, eventually.

## Technologies

- **C++20** with **CMake** (Ninja); the libraries are fetched by CMake with FetchContent, except
  the OpenGL loader, which is generated code.
- **SDL3** for the window, input and audio; **OpenGL 4.1 core** for rendering, loaded with **glad**; **GLM** for
  math.
- **stb_image**, **stb_image_write** and **stb_vorbis** for textures, screenshots and sounds; **nlohmann/json** for
  saves, settings and data files; **Dear ImGui** for the debug overlay; **Recast/Detour** for the navigation meshes
  that monsters walk on. Collision, level generation and the game's interface are own code.
- **GoogleTest** for unit tests of the game logic, which is kept in a library without any window or OpenGL code.
- **MinGW-w64** for the Windows build, cross-compiled on Linux, with **Wine** to run its tests.
- **clang-format** and **clang-tidy** for style and lint; **AddressSanitizer** and **UndefinedBehaviorSanitizer**
  for memory errors and undefined behavior, and **ThreadSanitizer** for data races between threads; **GitHub
  Actions** builds with GCC and Clang and for Windows, all with warnings as errors, runs the tests (the Windows ones
  under Wine), runs the tests and the movement simulation once more with each of the two kinds of sanitizers, runs the
  lint and the Python checks, and makes the releases.

The reasons for the main choices, and the alternatives that were rejected, are in
[docs/DECISIONS.md](docs/DECISIONS.md).

## Agentic development

Nearly all code and documentation is written by [Claude Code](https://claude.com/claude-code), an AI coding agent,
under the direction of the author, who sets goals, makes design decisions and reviews the results. The workflow is
written down in [AGENTS.md](AGENTS.md), which the agent reads at the start of each session:

1. **Plan**: for a pull request, the agent first asks about decisions that aren't obvious from the request.
   Substantial ones that affect gameplay are recorded in [docs/DECISIONS.md](docs/DECISIONS.md) with their gains,
   drawbacks and rejected alternatives.
2. **Implement**, on a branch for a pull request, following [docs/CODING_STYLE.md](docs/CODING_STYLE.md), with
   unit tests for new logic.
3. **Check**: format, build without warnings, run the tests and lint the changed files. Rendering and levels are
   checked by running the game with scripted console commands and looking at the screenshots it saves.
4. **Review**: after each nontrivial change, a separate subagent reviews the commit with fresh context and reports
   concrete findings. The agent fixes the clear ones in a follow-up commit, asks the author about those that need a
   decision, and reports which were fixed or rejected and why. For a pull request, the findings are posted as a
   GitHub review and answered one by one.
5. **Merge**: the author merges the pull request once CI is green.

Where possible, rules are enforced by tools rather than by instructions alone: clang-tidy checks naming, and a
test fails if a source makes random choices with the standard library's distributions, whose results differ
between platforms.

## Download

[Releases](https://github.com/igor-buzhinsky/manifold/releases) have a build for Linux x86_64, made on Ubuntu 26.04
(it needs glibc 2.43 and the libstdc++ of GCC 15 or newer), and, from v0.4 on, one for Windows x86_64. Both need a GPU
with OpenGL 4.1. Unpack the archive and run `manifold` (`manifold.exe` on Windows) in its directory. The Windows build
isn't signed, so Windows may warn about an unknown publisher: choose "More info", then "Run anyway".

## Building (Linux)

Requirements: a C++20 compiler (GCC 15+ or Clang 21+, which CI builds with), CMake 3.25+, optionally Ninja, and a GPU
with OpenGL 4.1 or newer (any GPU from about 2012 on).
On Ubuntu 26.04, everything needed to build and lint the project is installed with:

```sh
sudo apt install build-essential cmake ninja-build git clang-format clang-tidy pkg-config \
    libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev libxss-dev libxtst-dev \
    libxkbcommon-dev libwayland-dev wayland-protocols libdecor-0-dev libegl1-mesa-dev libgl1-mesa-dev \
    libasound2-dev libpulse-dev libpipewire-0.3-dev libdbus-1-dev libudev-dev pipx
```

The first line is the toolchain (pkg-config is used by SDL3's build). The rest are system development packages
that SDL3 needs to talk to X11/Wayland, the GPU, audio, the desktop (D-Bus) and input devices (udev).
The full list of SDL's optional dependencies is in its
[README-linux](https://wiki.libsdl.org/SDL3/README-linux#build-dependencies). SDL3 itself and the other libraries
(GLM, stb including stb_vorbis, Dear ImGui, nlohmann/json, Recast/Detour, GoogleTest) are downloaded and built by
CMake. The OpenGL loader (glad) is generated code in `external/glad/`.

Build and run:

```sh
cmake -S . -B build -G Ninja
cmake --build build
./build/manifold                            # random level
./build/manifold 42                         # level generated from seed 42
./build/manifold 42 --layout rooms          # force the layout of the first level: debug or rooms (by default rooms; debug only on request)
./build/manifold 42 --screenshot view.png   # save the first frame as a PNG and exit
./build/manifold 42 --exec "lighting off; screenshot flat.png 800 450; quit"   # run console commands
```

The game reads its textures, sounds and portraits from the `assets/` directory next to the executable, if there is one,
and otherwise from `assets/` in the source tree, whose path is built into the executable. `assets/asset_mapping.json`
says which files it uses for what, see [DEBUGGING.md](DEBUGGING.md#assets). It reads the files that define the game,
such as the kinds of items, the spells, the settings of the level layouts and other constants (speeds, the party,
lights), from `data/` in the same way, so they can be tuned without building the game again, see
[data/README.md](data/README.md). It reads its settings,
such as full-screen mode and mouse look, from `settings.json` in the same way, and then from the player's own
`settings.json`, which takes priority, see [GAME_MANUAL.md](GAME_MANUAL.md#settings). To make a copy of the game that
runs from anywhere, without the checkout:

```sh
cmake --install build --prefix ~/games/manifold   # copies the executable, assets/, data/, the manual, DEBUGGING.md, settings.json and the licenses there
~/games/manifold/manifold
```

Without `--prefix`, the copy goes into `build/install/`. The build is a Debug one unless the first `cmake` command
has `-DCMAKE_BUILD_TYPE=Release`, which makes the game faster.

If a level's texture can't be used, its surfaces are plain grey. Without an audio output device, the game runs without sound.

Controls are described in [GAME_MANUAL.md](GAME_MANUAL.md), and console commands in [DEBUGGING.md](DEBUGGING.md).
Escape opens the game menu, from which the game can be left. Ctrl+Q or closing the window quits at once.

## Building for Windows

The Windows build is cross-compiled on Linux with MinGW-w64 (GCC 13 on Ubuntu 26.04), see
[DECISIONS.md](docs/DECISIONS.md). Besides CMake, Ninja and git from the packages above, it needs the compiler, and Wine
to run the tests:

```sh
sudo apt install g++-mingw-w64-x86-64-posix
sudo apt install --no-install-recommends wine wine64
```

Then build in a directory of its own, with the toolchain file [cmake/mingw-w64.cmake](cmake/mingw-w64.cmake):

```sh
# Keeps Wine running, so that each test takes about 0.1 s instead of 1.5 s; wineserver with -k instead of -p stops it.
# The server needs Wine's directory, which wineboot fills only after the server runs.
mkdir -p ~/.wine; /usr/lib/x86_64-linux-gnu/wine/wineserver -p > /dev/null 2>&1; wineboot --init > /dev/null 2>&1
cmake -S . -B build-windows -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake
cmake --build build-windows
ctest --test-dir build-windows --output-on-failure      # runs the tests with Wine
cmake --install build-windows --prefix manifold-windows  # a copy of the game to take to Windows
```

The executables are linked statically, so they need only the DLLs of Windows itself. Under Wine,
`wine build-windows/manifold.exe 42` runs the game, with the OpenGL driver of Linux. On Windows, the game has no console
window: it writes its log to `manifold.log` in `%APPDATA%\manifold\`, where its saves are (the log of the previous run
is `manifold.old.log` there), and shows an error that stops it in a message box. A crash is logged with its stack, and
`manifold.debug` in the build directory turns that into functions and lines, see Crashes in
[DEBUGGING.md](DEBUGGING.md#crashes): keep it for a build that you give to others. Console commands can't be typed into
its terminal or piped into it, but `--exec` works.

## Tests

Unit tests use GoogleTest, which CMake downloads. Build as above, then:

```sh
ctest --test-dir build --output-on-failure
```

Each test fails after 60 s. `./build/manifold_sim` plays many levels with random input and checks the player's
movement after every frame, see [AGENTS.md](AGENTS.md); CI runs it in the builds with sanitizers.
`scripts/scratch_build.py` builds a throwaway program against the game's library, for experiments.
`scripts/symbolize_log.py` turns the stacks in a log of the Windows build into functions and lines.

Pass `-DMANIFOLD_BUILD_TESTS=OFF` to the first `cmake` command to skip building the tests,
`-DMANIFOLD_WARNINGS_AS_ERRORS=ON` to fail on compiler warnings in Manifold's own code, or `-DMANIFOLD_SANITIZE=ON` to
build with AddressSanitizer and UndefinedBehaviorSanitizer (with GCC or Clang). These stop the program at a memory
error (out-of-bounds access, use after free) or undefined behavior (such as an overflow of a signed integer), and
report leaks when it exits, which then exits with 1. Make that build in a directory of its own, so that switching
doesn't rebuild everything in `build/`. `UBSAN_OPTIONS=print_stacktrace=1` adds a stack trace to the reports of
undefined behavior, which otherwise name only the file and line:

```sh
cmake -S . -B build-sanitize -G Ninja -DMANIFOLD_SANITIZE=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build-sanitize
export UBSAN_OPTIONS=print_stacktrace=1
ctest --test-dir build-sanitize --output-on-failure && ./build-sanitize/manifold_sim
```

`-DMANIFOLD_SANITIZE_THREADS=ON` builds with ThreadSanitizer instead, which can't be combined with the two above, so it
has a directory of its own too. It reports data races between threads (those that build the navigation meshes, the
watchdog of the main loop and the log) with the stacks of both, and the program then exits with 66 when it ends. The
tests take about twice as long as usual, the movement simulation about four times:

```sh
cmake -S . -B build-tsan -G Ninja -DMANIFOLD_SANITIZE_THREADS=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build-tsan
ctest --test-dir build-tsan --output-on-failure && ./build-tsan/manifold_sim
```

The game itself reports many races under ThreadSanitizer that aren't its own: between threads of the system libraries
that open the window, draw and play sound (GLib, libdecor, Mesa, PipeWire), which aren't built with it, so it doesn't
see their locks. Only a report whose two stacks both end in the game's or SDL's code tells of a race of the game.

[CI](.github/workflows/ci.yml) builds with GCC and with Clang, with warnings as errors, runs the tests, builds with
Clang and the sanitizers, and once more with ThreadSanitizer, and runs the tests and the movement simulation in both,
cross-builds for Windows with warnings as errors and runs the tests under Wine, and runs the checks of the `lint`
target (split among three jobs, with `scripts/lint_changed.py --all --shard K/3`) and the Python checks on each push
to `main` and on each pull request that changes more than Markdown files.

To make a release, raise the version in `project()` in [CMakeLists.txt](CMakeLists.txt), merge that into `main`,
and push a tag of the same version, such as `v0.5.0`, on that commit:

```sh
git fetch origin && git tag v0.5.0 origin/main && git push origin v0.5.0
```

CI then runs its checks on the tag and, if they pass, makes a draft release with two archives of a Release build of
the game, as `cmake --install` makes it: a `.tar.gz` for Linux and a `.zip` for Windows, and the debug information of
the Windows build, `manifold-VERSION-windows-x86_64.debug`, which turns the stacks in a log of a crash into functions
and lines (see Crashes in [DEBUGGING.md](DEBUGGING.md#crashes)). It fails if the tag doesn't match the version. Check
the draft on GitHub, try the Windows archive on a Windows computer, and publish it. To run the release jobs again for
the same tag, delete its draft first, since the release job fails if a release of that tag exists.

## Code style

Formatting is defined in `.clang-format` (Google style, 4-space indent, 120 columns) and
lint rules, including naming conventions, in `.clang-tidy`. `tests/.clang-tidy` turns off the Clang Static Analyzer
for the tests, where it took most of the lint time.

```sh
cmake --build build --target format   # reformat all sources in place
cmake --build build --target lint     # check formatting, then run clang-tidy (fails on any issue)
scripts/lint_changed.py               # the same, but only for what changed since the last commit
```

The Python scripts in `scripts/` need Python 3.11 or newer. They are formatted with black and checked with ruff and
pyrefly, which are installed with [Poetry](https://python-poetry.org/) 2.0 or newer (`pipx install poetry`) together
with the packages that some scripts need, such as Pillow: run `poetry install` once in `scripts/`, then
`poetry run black .`, `poetry run ruff check .` and `poetry run pyrefly check` there. A script that needs such a
package is run with `poetry run python NAME.py` from `scripts/`; see the
[Python scripts](docs/CODING_STYLE.md#python-scripts) section of the coding style. `render_monster_sprites.py`, which
renders the sprites of monsters from a Blender model, runs inside [Blender](https://www.blender.org/) instead (tried
with 5.3), which is needed only to render them again: the sprites are in the repository.

See [docs/CODING_STYLE.md](docs/CODING_STYLE.md) for all conventions, including doc comments.

## Credits

Third-party assets in `assets/`, each listed in `assets/asset_mapping.json`, the sprite sheets of monsters by the file
of their animations. Each pack's directory has a `README.md`
with its source, license, the files taken and how they were processed. A pack whose files are in several groups, such as `assets/textures/stone/` and
`assets/textures/wood/`, has a directory in each.

- Textures: [Tiny Texture Pack 1](https://screamingbrainstudios.com/sbs_-_tiny_texture_pack_1_-_128x128/) and
  [Tiny Texture Pack 2](https://screamingbrainstudios.com/sbs_-_tiny_texture_pack_2_-_128x128/) by
  Screaming Brain Studios, CC0 1.0.
- Sounds: [Digital Audio](https://kenney.nl/assets/digital-audio) and
  [RPG Audio](https://kenney.nl/assets/rpg-audio) by Kenney (kenney.nl), CC0 1.0.
- Footstep sounds: from [Freesound](https://freesound.org/), CC0 1.0. The author of each is in the README next to
  it, under `assets/sounds/footsteps/`.
- Sound of moving items and opening bags: [grab-item](https://freesound.org/people/1bob/sounds/651515/) by 1bob,
  from Freesound, CC0 1.0, converted to OGG Vorbis.
- Sound under water: [Underwater [Loop] AMB](https://freesound.org/people/DCSFX/sounds/366159/) by DCSFX, from
  Freesound, CC0 1.0, cut to 15 s and made to loop.
- Sound of surfacing: [Coming up from underwater](https://freesound.org/people/adviseme333/sounds/679410/) by
  adviseme333, from Freesound, CC0 1.0, cut to 2.55 s.
- Splashes: [Water Splash in Lake 05](https://freesound.org/people/vero.marengere/sounds/524524/) by vero.marengere,
  from Freesound, CC0 1.0, cut into 5 splashes.
- Sound of a skeleton's attack and of characters who strike:
  [Sword sound 1.wav](https://freesound.org/people/Merrick079/sounds/568170/) by Merrick079, from Freesound, CC0 1.0,
  cut and scaled.
- Sound of a hurt skeleton: [Retro Monster Roar](https://opengameart.org/content/retro-monster-roar) by greg300, from
  OpenGameArt, CC0, faded out and scaled.
- Sounds of zombies that attack and are hurt: [ZombiePackSFX](https://opengameart.org/content/zombiepacksfx) by
  Colodical, from OpenGameArt, CC-BY 3.0, cut, faded and scaled.
- Portraits: paintings, prints and photographs from the
  [Metropolitan Museum of Art](https://www.metmuseum.org/hubs/open-access) (Open Access, CC0 1.0) and the
  [Rijksmuseum](https://www.rijksmuseum.nl/) (public domain), cropped. The artist and title of each are in the
  README next to it, under `assets/portraits/`.
- Sound of Candlelight: [Shimmer glitter magic](https://opengameart.org/content/shimmer-glitter-magic) by the
  Berklee College of Music, CC-BY 3.0, converted to OGG Vorbis.
- Sounds of the other spells, from Freesound, cut and scaled:
  [Fire 3 - Rpg](https://freesound.org/people/colorsCrimsonTears/sounds/563536/) by colorsCrimsonTears (CC0 1.0),
  [f_Synth_Wind_Whoosh_6.wav](https://freesound.org/people/cyclonek/sounds/529411/) by cyclonek (CC BY 4.0),
  [Bubbles2_Zoom.wav](https://freesound.org/people/Greener_Sounds/sounds/672392/) by Greener_Sounds (CC0 1.0) and
  [Magic Healing Spell SFX - Fantasy RPG Restore Effect](https://freesound.org/people/TommasoMotteran/sounds/853303/)
  by Coghezzi - Freesound.org (TommasoMotteran there), CC BY 4.0.
- Gem icons: [Six grades of gems](https://opengameart.org/content/six-grades-of-gems) by
  [Hansjörg Malthaner](http://opengameart.org/users/varkalandar), CC-BY 3.0, recolored and scaled.
- Icons of clothes and armor:
  [Armor Icons by Equipment Slot](https://opengameart.org/content/armor-icons-by-equipment-slot) by Clint Bellanger,
  Blarumyrran, crowline and Justin Nichol, from OpenGameArt, CC0, cut out of their sheet, with the
  background made transparent.
- Icons of weapons: [OSARE weapon icons](https://opengameart.org/content/osare-weapon-icons) by
  [Blarumyrran](https://opengameart.org/users/blarumyrran), drawn over 3D renders by pfunked, from OpenGameArt, CC0,
  with a margin added and the background made transparent.
- Bag of items on the floor: [Bag Icon](https://opengameart.org/content/bag-icon) by
  [Flowly](https://opengameart.org/users/flowly), CC0 1.0, cropped.
- Monsters: sprites rendered from the models of the skeleton and the zombie of [Flare](https://flarerpg.org/),
  [Skeleton Warrior](https://opengameart.org/content/skeleton-warrior) and
  [Zombie](https://opengameart.org/content/zombie-0) by Clint Bellanger (CC-BY 3.0), as updated in
  [flare-game-art-src](https://github.com/flareteam/flare-game-art-src) (CC-BY-SA 3.0). The sprites are licensed under
  CC-BY-SA 3.0.

## License

The source code of Manifold is licensed under the [Mozilla Public License 2.0](LICENSE). Third-party files keep
their own licenses: the assets in `assets/` (see Credits above), the generated OpenGL loader in `external/glad/`
(see its [LICENSE](external/glad/LICENSE)), and the libraries that CMake downloads (glm, SDL3, stb, Dear ImGui,
nlohmann/json, Recast/Detour and googletest). SDL3 is built with a small change to its sources, see
[cmake/patches](cmake/patches/README.md). The Windows build also has the MinGW-w64 runtime linked in, whose license
`cmake --install` copies into `licenses/` with the others.
