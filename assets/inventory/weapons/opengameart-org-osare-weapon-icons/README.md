# OSARE weapon icons

Icons of weapons made from [OSARE weapon icons](https://opengameart.org/content/osare-weapon-icons) on OpenGameArt.

- **Author**: [Blarumyrran](https://opengameart.org/users/blarumyrran), who drew them over 3D renders by pfunked.
- **License**: [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/).
- **Files taken**: `dagger.png`, `shortsword.png`, `longsword.png` and `greatsword.png` of `valmis.zip`, each 60 x 60
  pixels on black. The other icons of the pack (staffs, bows, shields, armor and so on) are not used.
- **Processing**: `poetry run python make_equipment_icons.py weapons DIRECTORY_OF_THE_PACK
  ../assets/inventory/weapons/opengameart-org-osare-weapon-icons` in `scripts/`, which adds a margin of 2 pixels on
  each side, so that they are 64 x 64 pixels like the other icons, doesn't scale them, and makes the black background
  transparent, and the reddish smudge below the blade of the greatsword.

## Files

`steel-dagger.png`, `steel-shortsword.png`, `steel-longsword.png` and `steel-greatsword.png`, each from the file of the
same name without `steel-`.
