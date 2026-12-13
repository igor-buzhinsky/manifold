# Retro Monster Roar

The sound [Retro Monster Roar](https://opengameart.org/content/retro-monster-roar) by greg300, on OpenGameArt
("Little Sound effect I made for an enemy"), played when a skeleton is hurt (`skeleton` of
`MONSTER_HURT_SOUNDS`).

- **License**: CC0 ([public domain](https://creativecommons.org/publicdomain/zero/1.0/)), as stated on the sound's
  page. Credit is not required. OpenGameArt gives no license file with the download.
- **File taken**: `Skeleton Roar.mp3`, 0.72 s, stereo, 44.1 kHz. It is not kept here.
- **Processing**: a fade out over the last 0.1 s, since the original stops while still audible. Scaled by +4.1 dB, to
  -16.5 LUFS (EBU R128 loudness, as `ffmpeg -af ebur128` measures it), as loud to the ear as the sound of Burning
  Hands, which plays along with it (-16.6 LUFS); its loudest sample is then at -4.1 dBFS. Encoded as OGG Vorbis
  (`skeleton-roar.ogg`), since the game reads only OGG Vorbis, without the original's metadata:

```sh
ffmpeg -i "Skeleton Roar.mp3" -af "afade=t=out:st=0.62:d=0.1,volume=4.1dB" \
    -map_metadata -1 -c:a libvorbis -q:a 6 skeleton-roar.ogg
```
