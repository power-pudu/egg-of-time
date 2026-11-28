# Override sounds (Steam phase 6): design

## Intent

With the player's Steam copy connected, Override sounds (`steamsounds`) plays the Steam release's sound effects in
place of the DS's sequenced ones. Like every Steam feature, it reads the player's own copy and writes nothing of it
anywhere. Effects must start on the frame the game plays them, and the game must not run slower for it.

## What the copy has (checked 2026-11-28)

- `Sound/SE/SE_xxx.sab` in `resources.bin`: 419 files, `xxx` hex, named after the DS effect sequences
  (`SE_000` ... `SE_1FF` in `/sound/sound_data.sdat`, 512); about 30 MB unpacked in all. Against the player's audio
  dump (`mods/sounds/dump`), 277 of 419 correlate >= 0.7 by loudness envelope; most low ones loop (the dump stops at
  10 s). The DS's other 93 effects have no Steam file and keep the DS sound.
- The same SEAD banks as the music (`steam_music.c`), one material each, mono 48 kHz:
  - 386 codec 7: HCA, masked as the music is (categories "SE" and "Battle").
  - 33 codec 1 ("SE2"): 16-bit little-endian PCM, not masked, `stream size` bytes right after the material's 0x20
    bytes (extradata size 0).
  - 41 loop (27 of the PCM ones): the material's loop points, as for music (HCA: plus the encoder delay).
- The banks carry no per-sound volume (the `snd` entry's volume is 1.0 in every one), and the DS dump's level
  differs from Steam's by effect (quartiles -5.9, +1.5, +9.3 dB): the in-game level is measured, not read.

## Goals

- Order for an effect sequence: the player's `mods/sounds/SE_xxx.*` (Mods On), else the DS effect when the player
  has sample mods for it (Mods On and a file in `mods/sounds/<wave archive>/` for one of the wave archives of the
  effect's bank: the player's mods come before Steam's), else Steam's `SE_xxx` (Override sounds On, copy
  connected, file exists, unpacked), else the DS effect.
- Plays like an effect mod: once to its end, even past the game's effect (`music_end` tails); a looping one loops
  until the game stops the effect; the game's volume changes apply; fast forward (`effect_speed`) and muted effects
  as for mods.
- Effects never wait: a worker thread unpacks all of the copy's effects into memory (about 30 MB) once Override
  sounds is On with a copy connected (at the first effect played); until an effect is ready, the DS plays it. The
  game thread only opens a track already in memory.
- A fixed gain bringing Steam's effects to the DS's level, measured in game on field and menu sounds.
- Mono, centred: a DS effect's pan is lost.
- Nothing of the copy written to disk.
- The setting's footer: "Steam release's sound effects." in the menu's 9 languages. README and DESIGN describe it.

## Non-goals

- Panning Steam effects as the DS did; the DS's effects with no Steam file; the banks' `seq`/`trk` parts.
- Per-sample precision for the sample-mod rule: a file for any wave of a wave archive the effect's bank uses keeps
  the DS effect (the waves a sequence plays are not known without running it).

## Approach (chosen)

`steam_music.c` parses codec 1 too (`SteamTrack` gains whether it is PCM) and gets an effects store: a table of
the 512 effect tracks, filled by the same worker in one pass when first asked; `steam_sound_get(seq)` answers at
once (ready or not). `music.c`'s effect path asks it after the mod file and the sample-mod check; a track source
opens HCA as music does and PCM through FFmpeg's `s16le` demuxer (48000 Hz, mono) over the same memory AVIO.
`sound_mod.c` answers whether a wave archive has sample files.

Alternatives not taken: unpacking each effect when it first plays (late or missing the first time); decoding all
effects to PCM up front (hundreds of MB).

## Left to the builder

Store layout; signalling the worker; log lines; translations' wording; the gain's value after measuring.
