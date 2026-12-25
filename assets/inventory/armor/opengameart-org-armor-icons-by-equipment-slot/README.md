# Armor Icons by Equipment Slot

Icons of clothes and armor made from
[Armor Icons by Equipment Slot](https://opengameart.org/content/armor-icons-by-equipment-slot) on OpenGameArt.

- **Authors**: Clint Bellanger, Blarumyrran, crowline (CrowLineStudio) and Justin Nichol; submitted by
  [Clint Bellanger](https://opengameart.org/users/clint-bellanger). They were made for [Flare](http://flarerpg.org).
- **License**: [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/). Credit is not required.
- **File taken**: `flare_armor.png`, 320 x 320 pixels, 5 x 5 icons of 64 x 64 on black: the columns are the head, chest,
  hands, legs and feet, and the rows are clothes, robes, leather, chain and plate. It is not kept here.
- **Processing**: `poetry run python make_equipment_icons.py armor flare_armor.png
  ../assets/inventory/armor/opengameart-org-armor-icons-by-equipment-slot` in `scripts/`, which cuts out the icons and
  makes their black background transparent. The second row (robes) and the first cell of the first row, which
  is empty, are left out.

## Files

| Row of the sheet | Head | Chest | Hands | Legs | Feet |
| ---------------- | ---- | ----- | ----- | ---- | ---- |
| 1, clothes | - | `clothes.png` | `fingerless-gloves.png` | `breeches.png` | `sandals.png` |
| 3, leather | `leather-hood.png` | `leather-cuirass.png` | `leather-gloves.png` | `leather-leggings.png` | `leather-boots.png` |
| 4, chain | `steel-chain-coif.png` | `steel-chain-hauberk.png` | `steel-chain-gauntlets.png` | `steel-chain-leggings.png` | `steel-chain-boots.png` |
| 5, plate | `steel-plate-helm.png` | `steel-plate-cuirass.png` | `steel-plate-gauntlets.png` | `steel-plate-leggings.png` | `steel-plate-boots.png` |
