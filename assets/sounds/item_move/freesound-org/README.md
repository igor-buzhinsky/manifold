# Freesound: grab-item

The sound [grab-item](https://freesound.org/people/1bob/sounds/651515/) by 1bob, from
[Freesound](https://freesound.org/), played when items move between two inventories, those of the party, its characters,
a chest or a bag on the floor (`ITEM_MOVE_SOUNDS`), and when a bag on the floor is opened (`PILE_OPEN_SOUNDS`).

- **License**: CC0 1.0 Universal ([public domain](https://creativecommons.org/publicdomain/zero/1.0/)), as stated on the
  sound's page. Credit is not required. Freesound gives no license file with the download.
- **File taken**: `651515__1bob__grab-item.wav`, 0.63 s, mono, 44.1 kHz, 16 bits. It is not kept here.
- **Processing**: encoded as OGG Vorbis (`651515-grab-item.ogg`), since the game reads only OGG Vorbis, without its
  metadata, and otherwise unchanged (its loudest sample is at -4 dBFS, near those of the other sounds):

```sh
ffmpeg -i 651515__1bob__grab-item.wav -map_metadata -1 -c:a libvorbis -q:a 6 651515-grab-item.ogg
```
