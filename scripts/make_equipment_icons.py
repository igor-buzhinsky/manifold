#!/usr/bin/env python3
"""Makes the icons of armor and weapons from two packs of OpenGameArt, as PNG files of 64 x 64 pixels.

``armor`` cuts the sheet ``flare_armor.png`` from https://opengameart.org/content/armor-icons-by-equipment-slot, 320 x
320 pixels, into its cells of 64 x 64. The columns are the head, chest, hands, legs and feet, and the rows are clothes,
robes, leather, chain and plate. The robes, which the game doesn't use, and the first cell of the clothes, which is
empty, are left out.

``weapons`` takes the dagger and the swords, 60 x 60 pixels each, from the files of
https://opengameart.org/content/osare-weapon-icons, and puts each into the middle of a larger square.

The black background that both packs have becomes transparent: the dark pixels that a dark square, the brush, reaches
from outside the icon, see Background. Dark parts inside an item, such as the opening of a helmet, stay opaque. The
reddish smudge below the blade of the greatsword is removed too, see SMUDGES. The icons are written in RGBA without
metadata.

Needs Pillow, so run it with ``poetry run`` from this folder, not with ``poetry -C scripts run`` from elsewhere: that
also runs it in this folder, so relative paths in the arguments would be wrong.

Usage::

    cd scripts
    poetry run python make_equipment_icons.py armor SHEET OUTPUT_DIR
    poetry run python make_equipment_icons.py weapons ORIGINALS_DIR OUTPUT_DIR
"""

import argparse
import sys
from dataclasses import dataclass
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw

ICON_SIZE = 64  # Width and height of an icon, and of a cell of the sheet of armor, in pixels.
WEAPON_SIZE = 60  # Width and height of an original weapon icon, in pixels.


@dataclass(frozen=True)
class Background:
    """How the black background of the icons of a pack is found."""

    max_brightness: int  # The largest component, from 0 to 255, that a pixel of the background can have.
    # Width and height of the brush in pixels: gaps in the outline of a dark item that are narrower than this don't let
    # the background into the item.
    brush: int


# As a flood fill with a threshold of 3 in GIMP: the leather and the shadows of the armor are hardly brighter than that.
ARMOR_BACKGROUND = Background(max_brightness=3, brush=1)
WEAPON_BACKGROUND = Background(max_brightness=15, brush=3)

# The names of the icons in each row of the sheet of armor, or None for a cell that is left out.
ARMOR_ROWS: list[list[str | None]] = [
    [None, "clothes", "fingerless-gloves", "breeches", "sandals"],
    [None, None, None, None, None],
    ["leather-hood", "leather-cuirass", "leather-gloves", "leather-leggings", "leather-boots"],
    ["steel-chain-coif", "steel-chain-hauberk", "steel-chain-gauntlets", "steel-chain-leggings", "steel-chain-boots"],
    ["steel-plate-helm", "steel-plate-cuirass", "steel-plate-gauntlets", "steel-plate-leggings", "steel-plate-boots"],
]

# The original file of each weapon without its extension. Its icon is named "steel-" and this.
WEAPONS = ["dagger", "shortsword", "longsword", "greatsword"]

# A pixel of the smudge to remove from an icon, by the name of the icon. The smudge is the visible pixels with little
# green that are connected to it.
SMUDGES = {"steel-greatsword": (36, 60)}
SMUDGE_GREEN = 38  # Pixels of a smudge have less green than this, from 0 to 255. The blade beside it has more.


def read_original(path: Path, size: int) -> Image.Image:
    """The image at `path` in RGB, on black where it is transparent.

    :param size: The width and height that it must have, in pixels.
    :raises ValueError: If it has another size.
    """
    with Image.open(path) as original:
        if original.size != (size, size):
            raise ValueError(f"{path} is {original.width}x{original.height}, not {size}x{size}")
        image = original.convert("RGBA")
    result = Image.new("RGB", image.size)
    result.paste(image, mask=image.getchannel("A"))
    return result


def background_pixels(icon: Image.Image, background: Background) -> set[tuple[int, int]]:
    """The pixels of the black background around the item of `icon`, an RGB image, see the top of this file."""
    size = background.brush
    brush = [(x, y) for x in range(size) for y in range(size)]
    bright = {
        (x, y)
        for x in range(icon.width)
        for y in range(icon.height)
        if max(icon.crop((x, y, x + 1, y + 1)).tobytes()) > background.max_brightness
    }
    # The places of the brush's top left corner that it reaches from outside the icon.
    start = (-size, -size)
    reached = {start}
    waiting = [start]
    while waiting:
        x, y = waiting.pop()
        for place in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
            inside = -size <= place[0] <= icon.width and -size <= place[1] <= icon.height
            if (
                inside
                and place not in reached
                and not any((place[0] + dx, place[1] + dy) in bright for dx, dy in brush)
            ):
                reached.add(place)
                waiting.append(place)
    covered = {(x + dx, y + dy) for x, y in reached for dx, dy in brush}
    return {(x, y) for x, y in covered if 0 <= x < icon.width and 0 <= y < icon.height}


def with_transparent_background(icon: Image.Image, background: Background) -> Image.Image:
    """The RGB image `icon` in RGBA, with its background_pixels() transparent.

    The transparent pixels keep their dark colors, since the game mixes them into the edges when it scales the icon:
    brighter ones would show as outlines.
    """
    alpha = Image.new("L", icon.size, 255)
    for place in background_pixels(icon, background):
        alpha.putpixel(place, 0)
    result = icon.convert("RGBA")
    result.putalpha(alpha)
    return result


def without_smudge(icon: Image.Image, start: tuple[int, int]) -> Image.Image:
    """The RGBA image `icon` without the smudge that has the pixel `start`, see SMUDGES.

    Its pixels become transparent, and black, so that its color doesn't show at the edge of the item when the game
    scales the icon.
    """
    _, green, _, alpha = icon.split()
    # White where the smudge can be, and gray where it is.
    mask = ImageChops.darker(green.point(lambda g: 255 if g < SMUDGE_GREEN else 0), alpha)
    ImageDraw.floodfill(mask, start, 128)
    smudge = mask.point(lambda m: 255 if m == 128 else 0)
    result = icon.copy()
    result.paste((0, 0, 0, 0), mask=smudge)
    return result


def armor_icons(sheet_path: Path) -> dict[str, Image.Image]:
    """The icons of the sheet of armor, by their names, see ARMOR_ROWS.

    :raises ValueError: If the sheet has another size than expected.
    """
    sheet = read_original(sheet_path, len(ARMOR_ROWS) * ICON_SIZE)
    icons = {}
    for row, names in enumerate(ARMOR_ROWS):
        for column, name in enumerate(names):
            if name is not None:
                left, top = column * ICON_SIZE, row * ICON_SIZE
                icons[name] = sheet.crop((left, top, left + ICON_SIZE, top + ICON_SIZE))
    return icons


def weapon_icons(originals_dir: Path) -> dict[str, Image.Image]:
    """The icons of the weapons whose files are in `originals_dir`, by their names, see WEAPONS.

    :raises ValueError: If a file has another size than expected.
    """
    icons = {}
    margin = (ICON_SIZE - WEAPON_SIZE) // 2
    for weapon in WEAPONS:
        icon = Image.new("RGB", (ICON_SIZE, ICON_SIZE))
        icon.paste(read_original(originals_dir / f"{weapon}.png", WEAPON_SIZE), (margin, margin))
        icons[f"steel-{weapon}"] = icon
    return icons


def main() -> int:
    """Makes the icons of the pack given on the command line.

    :returns: The exit code: 0 on success, 1 if an original has another size than expected.
    :raises SystemExit: With code 2 if the arguments are wrong.
    :raises OSError: If an original can't be read or an icon can't be written.
    """
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("pack", choices=["armor", "weapons"], help="which icons to make")
    parser.add_argument("original", type=Path, help="the sheet flare_armor.png, or the directory of the weapon icons")
    parser.add_argument("output_dir", type=Path, help="directory to write the icons to")
    args = parser.parse_args()

    try:
        if args.pack == "armor":
            icons, background = armor_icons(args.original), ARMOR_BACKGROUND
        else:
            icons, background = weapon_icons(args.original), WEAPON_BACKGROUND
    except ValueError as error:
        print(error, file=sys.stderr)
        return 1
    args.output_dir.mkdir(parents=True, exist_ok=True)
    for name, icon in icons.items():
        path = args.output_dir / f"{name}.png"
        result = with_transparent_background(icon, background)
        if name in SMUDGES:
            result = without_smudge(result, SMUDGES[name])
        # A new image from the pixels alone, so that no metadata of the original is kept.
        Image.frombytes("RGBA", result.size, result.tobytes()).save(path, format="PNG", optimize=True)
        print(path)
    return 0


if __name__ == "__main__":
    sys.exit(main())
