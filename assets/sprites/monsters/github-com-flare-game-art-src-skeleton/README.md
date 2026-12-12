# Skeleton of Flare

The sprites of the monsters, rendered from the Blender model of the skeleton of the game
[Flare](https://flarerpg.org/), as updated for current versions of Blender in
[flareteam/flare-game-art-src](https://github.com/flareteam/flare-game-art-src).

- **Authors**: the model, [Skeleton Warrior](https://opengameart.org/content/skeleton-warrior), is by
  [Clint Bellanger](https://opengameart.org/users/clint-bellanger). The version used here, with new materials, was
  committed to `flare-game-art-src` by Justin Jacobs. Its shield uses the texture `wood.png` of that repository, which
  the repository's [`CREDITS.txt`][credits] doesn't credit on its own.
- **License**: the sprites are licensed under
  [CC-BY-SA 3.0](https://creativecommons.org/licenses/by-sa/3.0/), the license of the repository (`LICENSE.txt`), and
  stay under it: they are an adaptation of its files, so whoever passes them on or changes them must keep this license
  and these credits. `LICENSE.txt` is copied here as it is at the commit below. `CREDITS.txt` of the repository, which
  credits all its files and isn't copied, gives the model itself as CC-BY 3.0, as its page on OpenGameArt does; its
  entry is quoted below. The rest of Manifold has other licenses, see the [README](../../../../README.md#license).
- **Files taken**, at commit `8830c68b420b631e09a459e5b0bf87c0e068a558`, none of them kept here:
  `art_src_hd/characters/skeleton/skeleton.blend`, which holds the skeleton with a sword and a shield, and
  `art_src_hd/textures/wood.png`, which it reads from `../../textures/`. They are stored with Git LFS, so they are
  downloaded with `git lfs pull` in a clone, or from
  `https://media.githubusercontent.com/media/flareteam/flare-game-art-src/COMMIT/PATH`. The model also names
  `leather.jpg`, used only by its other variants, and `steinbach_field_4k.hdr`, the surroundings that light it, which
  the rendering replaces; Blender reports them as missing.
- **Processing**: rendered with Blender 5.3.1 by `scripts/render_monster_sprites.py`, which says how, then stripped of
  metadata:

```sh
blender -b --disable-autoexec art_src_hd/characters/skeleton/skeleton.blend \
    --python scripts/render_monster_sprites.py -- \
    flare-skeleton assets/sprites/monsters/github-com-flare-game-art-src-skeleton --body-height 109 --stretch 1.0686
mogrify -strip assets/sprites/monsters/github-com-flare-game-art-src-skeleton/*.png
```

## Credit in the repository

The entry of the model in `CREDITS.txt` of `flare-game-art-src`, at the commit above:

```
File: art_src_hd/characters/skeleton/*
Author: Clint Bellanger
License: CC-BY 3.0
Source: https://opengameart.org/content/skeleton-warrior
```

## Files

All sprites are 214 x 123 pixels, in which the standing skeleton is 109 pixels high, the 1.7 m of a monster at 64 pixels
per metre: it is stretched to that height, 1.0686 (109 / 102) times taller than its own proportions, but as wide as
when 102 pixels high, its height unstretched at 1.6 m. Frames in which its feet reach below the ground are lifted by 1
to 3 pixels, so that they aren't cut off, see the script. `skeleton.json` lists
them with the time that each is shown; it is the file named under `skeleton` in `MONSTER_SPRITES` of `assets/asset_mapping.json`.

| Animation | Frames of the model | Files |
| --------- | ------------------- | ----- |
| Stand | 1 to 4 (stance), played forth and back, 0.2 s each | `stand_DIRECTION_FRAME.png`, 8 directions |
| Walk | 5 to 12 (run), 0.1 s each | `walk_DIRECTION_FRAME.png`, 8 directions |
| Attack | 13 to 16 (swing), 0.1 s each | `attack_0_FRAME.png`, from the front only |

Direction 0 shows the skeleton from the front, and each next one from 45 degrees further around it, counterclockwise
as seen from above: 2 shows its left side and 4 its back. The model has more animations (cast, block, hit and die,
shoot), which aren't rendered yet.

[credits]: https://github.com/flareteam/flare-game-art-src/blob/8830c68b420b631e09a459e5b0bf87c0e068a558/CREDITS.txt
