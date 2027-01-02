# Freesound: Sword sound 1

The sound [Sword sound 1.wav](https://freesound.org/people/Merrick079/sounds/568170/) by Merrick079, from
[Freesound](https://freesound.org/) ("The sound of the sword striking the armor"), played when a skeleton's attack hits
the party (`skeleton` of `MONSTER_ATTACK_SOUNDS`) and when a character strikes a monster (`STRIKE_SOUNDS`).

- **License**: CC0 1.0 Universal ([public domain](https://creativecommons.org/publicdomain/zero/1.0/)), as stated on the
  sound's page. Credit is not required. Freesound gives no license file with the download.
- **File taken**: `568170__merrick079__sword-sound-1.wav`, 0.72 s, stereo, 192 kHz, 24 bits. It is not kept here.
- **Processing**: cut from 0.03 s, where the strike starts, to 0.5 s, after which the ringing is below -60 dB, with a
  fade out over the last 0.07 s. Scaled by +2.9 dB, so that its loudest sample is at -3 dBFS, as in the spell sounds
  (it stays quieter on average than they are), and resampled to 48 kHz, since 192 kHz would only make the file larger.
  Encoded as OGG Vorbis (`568170-sword-sound-1.ogg`), without the original's metadata:

```sh
ffmpeg -i 568170__merrick079__sword-sound-1.wav \
    -af "atrim=start=0.03:end=0.5,asetpts=PTS-STARTPTS,afade=t=out:st=0.4:d=0.07,volume=2.9dB,aresample=48000" \
    -map_metadata -1 -c:a libvorbis -q:a 6 568170-sword-sound-1.ogg
```
