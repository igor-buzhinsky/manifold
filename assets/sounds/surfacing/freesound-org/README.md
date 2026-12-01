# Freesound: Coming up from underwater

The sound [Coming up from underwater](https://freesound.org/people/adviseme333/sounds/679410/) by adviseme333, from
[Freesound](https://freesound.org/), played when the player's eyes come up out of the water (`SURFACING_SOUNDS`).

- **License**: CC0 1.0 Universal ([public domain](https://creativecommons.org/publicdomain/zero/1.0/)), as stated on the
  sound's page. Credit is not required. Freesound gives no license file with the download.
- **File taken**: `679410__adviseme333__coming-up-from-underwater.wav`, 10.8 s, stereo, 96 kHz, 16 bits. It is not kept
  here.
- **Processing**: 2.55 s cut from 3.45 s to 6.00 s of the original: the splash of rising out of the water, without the
  muffled part under water before it, which the sound of being under water covers, and without the end of its tail.
  It fades in over 5 ms and out over its last 0.5 s, since the tail is still audible where it is cut, is scaled so
  that its loudest sample is at -6 dBFS, as the footsteps are, resampled to 48 kHz, and encoded as OGG Vorbis without
  the original's metadata. From the repo root, with the original downloaded to `ORIGINALS`:

```sh
ffmpeg -i "$ORIGINALS"/679410__adviseme333__coming-up-from-underwater.wav \
    -af "atrim=start=3.45:end=6.0,asetpts=PTS-STARTPTS,afade=t=in:d=0.005,afade=t=out:st=2.05:d=0.5,
         volume=-5.9dB,aresample=48000" \
    -map_metadata -1 -c:a libvorbis -q:a 5 assets/sounds/surfacing/freesound-org/679410-surfacing.ogg
```
