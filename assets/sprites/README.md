# Sprites

Pictures that the game draws in the world as billboards: turned to face the camera, standing on the floor at their
bottom edge. They are PNG files with a transparent background, whose bottom edge is the bottom of the object, and look
as blocky as the walls, which have 64 pixels per metre. They are grouped by what they show:

- `item_piles/`: the bags that show items lying on the floor, listed under `ITEM_PILE_SPRITES` of
  `assets/asset_mapping.json`. The game uses the first. They are cropped to what they show, turn and lean back to face
  the camera's position, and the game scales them down to the texel density of the textures of levels
  (`bag_texels_per_metre` in `data/constants.json`).
- `monsters/`: the monsters, which stay upright, one pack for each type of monsters (skeleton, zombie). Each pack has a
  JSON file of its animations, listed under its type in `MONSTER_SPRITES` of `assets/asset_mapping.json`, which names
  the sprites of each animation as seen from each direction, and how long each is shown, see `MonsterSprites` in
  `src/world/monster_sprites.hpp`. The sprites of a pack all have the same size, with the monster's axis in the middle,
  and are rendered as small as they are drawn: the game shows `body_height` of their pixels as high as a monster's body
  (`height` of its type in `monsters.types` of `data/constants.json`), which makes 64 pixels per metre for the 109
  pixels of the skeleton (1.7 m) and the 94 of the headless zombie (1.47 m). `scripts/render_monster_sprites.py` renders
  them from a Blender model.

Inside each group, the files of each pack are in a directory of their own, with a `README.md` that tells where they
come from, their license, which files were taken and how they were processed.
