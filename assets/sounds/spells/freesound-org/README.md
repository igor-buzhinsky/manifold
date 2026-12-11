# Freesound: spell sounds

Four sounds from [Freesound](https://freesound.org/), each cut and processed into the casting sound of one spell
(`SPELL_SOUNDS` of `assets/asset_mapping.json`). Candlelight keeps "Shimmer glitter magic" of
`../opengameart-org-shimmer-glitter-magic/`. Freesound gives no license file with a download.

| File | Spell | Sound | Author | License |
|------|-------|-------|--------|---------|
| `563536-burning-hands.ogg` | Burning Hands | [Fire 3 - Rpg](https://freesound.org/people/colorsCrimsonTears/sounds/563536/) | colorsCrimsonTears | CC0 1.0 |
| `529411-levitate.ogg` | Levitate | [f_Synth_Wind_Whoosh_6.wav](https://freesound.org/people/cyclonek/sounds/529411/) | cyclonek | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `672392-waterbreathing.ogg` | Waterbreathing | [Bubbles2_Zoom.wav](https://freesound.org/people/Greener_Sounds/sounds/672392/) | Greener_Sounds | CC0 1.0 |
| `853303-mass-heal.ogg` | Mass Heal | [Magic Healing Spell SFX - Fantasy RPG Restore Effect](https://freesound.org/people/TommasoMotteran/sounds/853303/) | Coghezzi - Freesound.org (TommasoMotteran there), as the author asks to be credited | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |

The licenses are as stated on the sounds' pages. CC0 1.0 is [public
domain](https://creativecommons.org/publicdomain/zero/1.0/), and credit isn't required. The two CC BY 4.0 sounds
were changed as described below.

## Files taken

None of them is kept here.

- `563536__colorscrimsontears__fire-3-rpg.wav`: 1.96 s, stereo, 96 kHz, 16 bits.
- `529411__cyclonek__f_synth_wind_whoosh_6.wav`: 9.67 s, mono, 48 kHz, 24 bits.
- `672392__greener_sounds__bubbles2_zoom.wav`: 10.3 s, stereo, 44.1 kHz, 24 bits.
- `853303__tommasomotteran__magic-healing-spell-sfx-fantasy-rpg-restore-effect.wav`: 2.5 s, stereo, 44.1 kHz,
  24 bits.

## Processing

Each sound is cut as follows. Its end fades out where the cut leaves it still audible. It is then scaled so that its
loudest sample is at -3 dBFS, as in `shimmer_1.ogg`, or less where that would make it louder on average than
`shimmer_1.ogg` (-19 dB). It is encoded as OGG Vorbis, without the original's metadata.

- **Burning Hands**: the whole sound, 1.96 s, with a fade in over 5 ms and a fade out over the last 30 ms. It is
  scaled by -7.5 dB, since it is loud throughout (-7.5 dB on average), and resampled to 48 kHz, since 96 kHz would
  only double the size of the file. Unlike the others, at -15 dB on average, it is louder than `shimmer_1.ogg`
  (-19 dB), since most of it is a low rumble, which sounds quieter: as scaled, it is at -16.6 LUFS (EBU R128
  loudness, as `ffmpeg -af ebur128` measures it), as loud to the ear as Mass Heal (-16.4) and the roar of the monster
  it hurts, which plays along with it (`../../monster_hurt/`, -16.5), within the range of the spell sounds, from -21.7
  (Waterbreathing) to -15.5 LUFS (`shimmer_1.ogg`).
- **Levitate**: 2.4 s, cut from 0.6 s to 3.0 s of the original, with a fade out over the last 0.3 s. It is scaled
  by +1.0 dB.
- **Waterbreathing**: the first 2.0 s, with a fade in over 5 ms and a fade out over the last 0.7 s. It is made
  louder by +20.8 dB, since the original is quiet (its first 2 s peak at -24 dBFS).
- **Mass Heal**: the first 2.1 s, with a fade out over the last 0.3 s. It is made louder by +6.4 dB.

To recreate the files, run these commands from the repo root, with the originals downloaded to `ORIGINALS`:

```sh
D=assets/sounds/spells/freesound-org
ffmpeg -i "$ORIGINALS"/563536__colorscrimsontears__fire-3-rpg.wav \
    -af "afade=t=in:d=0.005,afade=t=out:st=1.929:d=0.03,volume=-7.5dB,aresample=48000" \
    -map_metadata -1 -c:a libvorbis -q:a 6 $D/563536-burning-hands.ogg
ffmpeg -i "$ORIGINALS"/529411__cyclonek__f_synth_wind_whoosh_6.wav \
    -af "atrim=start=0.6:end=3.0,asetpts=PTS-STARTPTS,afade=t=out:st=2.1:d=0.3,volume=1.0dB" \
    -map_metadata -1 -c:a libvorbis -q:a 6 $D/529411-levitate.ogg
ffmpeg -i "$ORIGINALS"/672392__greener_sounds__bubbles2_zoom.wav \
    -af "atrim=start=0:end=2.0,asetpts=PTS-STARTPTS,afade=t=in:d=0.005,afade=t=out:st=1.3:d=0.7,volume=20.8dB" \
    -map_metadata -1 -c:a libvorbis -q:a 6 $D/672392-waterbreathing.ogg
ffmpeg -i "$ORIGINALS"/853303__tommasomotteran__magic-healing-spell-sfx-fantasy-rpg-restore-effect.wav \
    -af "atrim=start=0:end=2.1,asetpts=PTS-STARTPTS,afade=t=out:st=1.8:d=0.3,volume=6.4dB" \
    -map_metadata -1 -c:a libvorbis -q:a 6 $D/853303-mass-heal.ogg
```
