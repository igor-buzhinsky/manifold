# ZombiePackSFX: attack

The sound `zombieattacksfx.mp3` of [ZombiePackSFX](https://opengameart.org/content/zombiepacksfx) on OpenGameArt
("Good for zombie thingies"), played when a zombie's attack hurts the party (`zombie` of `MONSTER_ATTACK_SOUNDS`). The
sound of a hurt zombie, from the same pack, is in `../../monster_hurt/opengameart-org-zombiepacksfx/`.

- **Author**: Colodical, as the page states.
- **License**: [CC-BY 3.0](https://creativecommons.org/licenses/by/3.0/), as stated on the page. OpenGameArt gives no
  license file with the download. The file was changed as described below.
- **File taken**: `zombieattacksfx.mp3`, 1.6 s, stereo, 44.1 kHz. It is not kept here. The pack's other sounds
  (wandering, defeated, brains, and damaged, which is used for hurt zombies) are not in this directory.
- **Processing**: cut from 0.55 s, where the growl starts after quiet noise, so that it plays at once with the attack,
  to 1.56 s, where the sound ends before 0.07 s of silence, with a fade in over 0.02 s and a fade out over the last
  0.15 s, since the sound stops abruptly there, though quietly (about -44 dB). Scaled by -1 dB, to -17.5 LUFS (EBU R128
  loudness, as `ffmpeg -af ebur128` measures it), a little quieter than the roar of a hurt skeleton (-16.5 LUFS), the
  other voice of a monster, and about 2 dB louder than the strike of a skeleton's sword (-19.3 LUFS), which was scaled
  by its peak; its loudest sample is then at -6.4 dBFS. Encoded as OGG Vorbis (`zombie-attack.ogg`), since the game
  reads only OGG Vorbis, without the original's metadata:

```sh
ffmpeg -i zombieattacksfx.mp3 \
    -af "atrim=start=0.55:end=1.56,asetpts=PTS-STARTPTS,afade=t=in:d=0.02,afade=t=out:st=0.86:d=0.15,volume=-1dB" \
    -map_metadata -1 -c:a libvorbis -q:a 6 zombie-attack.ogg
```
