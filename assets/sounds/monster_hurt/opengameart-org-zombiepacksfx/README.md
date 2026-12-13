# ZombiePackSFX: damaged

The sound `zombiedamagedsfx.mp3` of [ZombiePackSFX](https://opengameart.org/content/zombiepacksfx) on OpenGameArt
("Good for zombie thingies"), played when a zombie is hurt (`zombie` of `MONSTER_HURT_SOUNDS`). The sound of a zombie's
attack, from the same pack, is in `../../monster_attack/opengameart-org-zombiepacksfx/`.

- **Author**: Colodical, as the page states.
- **License**: [CC-BY 3.0](https://creativecommons.org/licenses/by/3.0/), as stated on the page. OpenGameArt gives no
  license file with the download. The file was changed as described below.
- **File taken**: `zombiedamagedsfx.mp3`, 1.0 s, stereo, 44.1 kHz. It is not kept here. The pack's other sounds
  (wandering, defeated, brains, and attack, which is used for the attacks of zombies) are not in this directory.
- **Processing**: cut from 0.45 s, where the groan starts after quiet noise, so that it plays at once with the hurt, to
  0.98 s, where the original ends, with a fade in over 0.02 s and a fade out over the last 0.15 s, since the original
  stops while still audible. Scaled by +1.4 dB, to -16.5 LUFS (EBU R128 loudness, as `ffmpeg -af ebur128` measures
  it), as loud as the sound of a hurt skeleton, which also plays along with Burning Hands; its loudest sample is then
  at -4.9 dBFS. Encoded as OGG Vorbis (`zombie-hurt.ogg`), since the game reads only OGG Vorbis, without the original's
  metadata:

```sh
ffmpeg -i zombiedamagedsfx.mp3 \
    -af "atrim=start=0.45:end=0.98,asetpts=PTS-STARTPTS,afade=t=in:d=0.02,afade=t=out:st=0.38:d=0.15,volume=1.4dB" \
    -map_metadata -1 -c:a libvorbis -q:a 6 zombie-hurt.ogg
```
