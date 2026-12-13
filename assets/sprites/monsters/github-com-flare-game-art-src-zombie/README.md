# Zombie of Flare

The sprites of the zombies, rendered from the Blender model of the zombie of the game [Flare](https://flarerpg.org/),
as updated for current versions of Blender in
[flareteam/flare-game-art-src](https://github.com/flareteam/flare-game-art-src). An older version of the model is in
[flareteam/flare-game](https://github.com/flareteam/flare-game) (`art_src/characters/zombie`).

- **Authors**: the model, [Zombie](https://opengameart.org/content/zombie-0), is by
  [Clint Bellanger](https://opengameart.org/users/clint-bellanger). The version used here was committed to
  `flare-game-art-src` by Justin Jacobs.
- **License**: the sprites are licensed under
  [CC-BY-SA 3.0](https://creativecommons.org/licenses/by-sa/3.0/), the license of the repository (`LICENSE.txt`), and
  stay under it: they are an adaptation of its files, so whoever passes them on or changes them must keep this license
  and these credits. `LICENSE.txt` is copied here as it is at the commit below. `CREDITS.txt` of the repository, which
  credits all its files and isn't copied, gives the model itself as CC-BY 3.0, as its page on OpenGameArt does; its
  entry is quoted below. The rest of Manifold has other licenses, see the [README](../../../../README.md#license).
- **Files taken**, at commit `8830c68b420b631e09a459e5b0bf87c0e068a558`, none of them kept here:
  `art_src_hd/characters/zombie/zombie.blend`, which holds the zombie, with procedural materials that need no
  textures. It is stored with Git LFS, so it is downloaded with `git lfs pull` in a clone, or from
  `https://media.githubusercontent.com/media/flareteam/flare-game-art-src/COMMIT/PATH`. The model also names
  `steinbach_field_4k.hdr`, the surroundings that light it, which the rendering replaces.
- **Processing**: rendered with Blender 5.3.1 by `scripts/render_monster_sprites.py`, which says how, into one sheet,
  which is then reduced to a palette of 256 colors with transparency by [pngquant](https://pngquant.org/) (tried with
  4.0.3), without dithering, which also strips its metadata. The model's materials have two variants of colors, chosen
  by a property of the zombie: the recipe `flare-zombie` of the script chooses variant 0, the zombie with red blood,
  which Flare calls `zombie`, rather than variant 1, `zombie_dark`, with green blood, which the file has selected. It
  also leaves out the gibs, the pieces of the zombie's gory death, and removes the zombie's head, whose face has no
  features: the 38 vertices of its vertex group `Head`, once the height of the whole zombie has been measured, so that
  the rest keeps its scale, and closes the neck with the bloody material of its wounds. The script writes the height of
  the rest as `body_height`.

```sh
blender -b --disable-autoexec art_src_hd/characters/zombie/zombie.blend \
    --python scripts/render_monster_sprites.py -- \
    flare-zombie assets/sprites/monsters/github-com-flare-game-art-src-zombie --body-height 109
pngquant --force --strip --nofs --ext .png 256 \
    assets/sprites/monsters/github-com-flare-game-art-src-zombie/zombie.png
```

## Credit in the repository

The entry of the model in `CREDITS.txt` of `flare-game-art-src`, at the commit above:

```
File: art_src_hd/characters/zombie/*
Author: Clint Bellanger
License: CC-BY 3.0
Source: https://opengameart.org/content/zombie-0
```

## Files

`zombie.png` holds all sprites, as cells of 104 x 124 pixels in 8 columns and 17 rows, in each of which the standing
zombie would be 109 pixels high with its head, 1.7 m at 64 pixels per metre, in its own proportions. Without it, its
neck is 94 pixels high, the `body_height` of `zombie.json`, which the game draws as high as the 1.47 m of a zombie's
body (`height` of `zombie` in `monsters.types` of `data/constants.json`). The arms raised for an attack set the height
of the pictures. Frames in which its feet reach below the ground are lifted by 1 pixel, so that they aren't cut off, see
the script. `zombie.json` tells which cells each animation shows, and for how long; it is the file named under `zombie`
in `MONSTER_SPRITES` of `assets/asset_mapping.json`.

| Animation | Frames of the model, one per column from column 0 | Rows of the sheet |
| --------- | ------------------------------------------------- | ----------------- |
| Stand | 1 to 4 (stance), played forth and back, 0.2 s each | 0 to 7, 8 directions |
| Walk | 5 to 12 (run), 0.1 s each | 8 to 15, 8 directions |
| Attack | 13 to 16 (swing), 0.1 s each | 16, from the front only |

Direction 0, the first row of an animation, shows the zombie from the front, and each next one from 45 degrees further
around it, counterclockwise as seen from above: 2 shows its left side and 4 its back. The cells right of the 4 frames of
standing and attacking are empty. The model has more animations (cast, block, hit and die, critical death and rising
from the ground), which aren't rendered yet.
