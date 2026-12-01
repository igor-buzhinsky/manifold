# Freesound: Water Splash in Lake 05

The sound [Water Splash in Lake 05](https://freesound.org/people/vero.marengere/sounds/524524/) by vero.marengere, from
[Freesound](https://freesound.org/), whose splashes are played when the player wades or swims at the surface
(`SPLASH_SOUNDS`).

- **License**: CC0 1.0 Universal ([public domain](https://creativecommons.org/publicdomain/zero/1.0/)), as stated on the
  sound's page. Credit is not required. Freesound gives no license file with the download.
- **File taken**: `524524__veromarengere__water-splash-in-lake-05.wav`, 15.4 s, stereo, 48 kHz, 24 bits. It is not kept
  here.
- **Contents**: `524524-splash-01.ogg` to `524524-splash-05.ogg`, the 5 splashes of the recording, each with the first
  drips after it, 0.70 s to 0.90 s long.
- **Processing**: cut from the original with `scripts/cut_sounds.py`, which gives each splash a short fade in and out,
  scales it so that its loudest sample is at -6 dBFS, and encodes it as OGG Vorbis. The times are seconds in the
  original. From the repo root, with the original downloaded to `ORIGINALS`:

```sh
scripts/cut_sounds.py "$ORIGINALS"/524524__veromarengere__water-splash-in-lake-05.wav \
    assets/sounds/splashes/freesound-org/524524-splash \
    0.33-1.08 3.32-4.12 5.68-6.52 7.72-8.62 10.25-10.95
```
