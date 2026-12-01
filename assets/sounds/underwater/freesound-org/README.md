# Freesound: Underwater [Loop] AMB

The sound [Underwater [Loop] AMB](https://freesound.org/people/DCSFX/sounds/366159/) by DCSFX, from
[Freesound](https://freesound.org/), played over and over while the player's eyes are under water
(`UNDERWATER_SOUNDS`).

- **License**: CC0 1.0 Universal ([public domain](https://creativecommons.org/publicdomain/zero/1.0/)), as stated on the
  sound's page. Credit is optional. Freesound gives no license file with the download.
- **File taken**: `366159__dcsfx__underwater-loop-amb.wav`, 4 min, stereo, 48 kHz, 24 bits. It is not kept here.
- **Processing**: 15 s cut from 60 s to 75 s of the original, a calm part without loud bubbles, and made to loop
  without a seam: its first second is a constant-power crossfade of 60 s to 61 s, fading in, with 75 s to 76 s, which
  follows the end of the cut in the original, fading out. So the end of the loop goes on into its start as the
  original did, and the start comes back to the original by 61 s. The level is unchanged (loudest sample at -8 dBFS,
  about -23 dB on average); the game plays it more quietly than other sounds. Encoded as OGG Vorbis, stereo, 48 kHz,
  without the original's metadata. From the repo root, with the original downloaded to `ORIGINALS`:

```sh
ffmpeg -i "$ORIGINALS"/366159__dcsfx__underwater-loop-amb.wav -filter_complex \
    "[0]asplit=3[x][y][z];[x]atrim=61:75,asetpts=PTS-STARTPTS[body];
     [y]atrim=60:61,asetpts=PTS-STARTPTS,afade=t=in:d=1:curve=qsin[in];
     [z]atrim=75:76,asetpts=PTS-STARTPTS,afade=t=out:d=1:curve=qsin[out];
     [in][out]amix=inputs=2:normalize=0[head];[head][body]concat=n=2:v=0:a=1" \
    -map_metadata -1 -c:a libvorbis -q:a 4 assets/sounds/underwater/freesound-org/366159-underwater-loop.ogg
```
