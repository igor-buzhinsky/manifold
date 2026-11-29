# Sprites

Pictures that the game draws in the world as billboards: turned to face the camera, standing on the floor at their
bottom edge, and leaning back as the camera looks down. The game scales them down to the texel density of the textures
of levels (`bag_texels_per_metre` in `data/constants.json`), so they look as blocky as the walls. They are PNG files
with a transparent background, cropped to what they show, so that their bottom edge is the bottom of the object. They
are grouped by what they show:

- `item_piles/`: the bags that show items lying on the floor, listed under `ITEM_PILE_SPRITES` of
  `assets/asset_mapping.json`. The game uses the first.

Inside each group, the files of each pack are in a directory of their own, with a `README.md` that tells where they
come from, their license, which files were taken and how they were processed.
