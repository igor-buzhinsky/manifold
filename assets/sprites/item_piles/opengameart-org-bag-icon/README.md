# Bag Icon

The picture of a pile of items on the floor, made from [Bag Icon](https://opengameart.org/content/bag-icon) on
OpenGameArt.

- **Author**: [Flowly](https://opengameart.org/users/flowly).
- **License**: [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/), as stated on the picture's page.
  OpenGameArt gives no license file with the download.
- **File taken**: `bag.png`, 128 x 128 pixels, a brown sack tied with a string on a transparent background. The
  `bag.psd` of the page is not used.
- **Processing**: cropped to its pixels that aren't fully transparent, which leaves 118 x 98 pixels with the bottom
  of the bag (and its soft shadow) at the bottom edge, and stripped of its metadata:

```sh
convert bag.png -trim +repage -strip bag.png
```
