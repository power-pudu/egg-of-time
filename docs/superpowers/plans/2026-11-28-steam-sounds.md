# Override sounds Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** With a Steam copy connected and Override sounds On, each DS effect sequence that has a Steam version
plays it, after the player's own effect and sample mods.

**Architecture:** `steam_music.c` learns codec 1 (PCM) and keeps an effects store that its worker fills with all of
the copy's `Sound/SE/SE_xxx.sab` in one pass; `steam_sound_get` never waits. `music.c`'s effect path opens a ready
track (HCA as music, PCM through `s16le`), after the mod file and a sample-mod check from `sound_mod.c`.

**Tech Stack:** C11, SDL3, FFmpeg (`hca`, `s16le` demuxers over a memory AVIO).

**Spec:** `docs/superpowers/specs/2026-11-28-steam-sounds-design.md`

## Global Constraints

- Nothing of the Steam copy written to disk (scratchpad analysis copies deleted at the end).
- Order: `mods/sounds/SE_xxx.*` (Mods On) > DS when the effect's bank's wave archives have sample files (Mods On) >
  Steam (`SET_STEAM_SOUNDS` On, `se_available()`, file exists, ready) > DS. Override sounds does not depend on Mods.
- Effects never wait: a not-yet-ready Steam effect plays the DS's; the game thread never unpacks or unmasks.
- PCM: codec 1, s16le, 48000 Hz mono, `stream size` bytes at material + 0x20 + extradata size, not masked; loop
  points as the material gives them (no delay).
- Footer text: "Steam release's sound effects." in the 9 menu languages.
- Never mention inspiring projects in code or docs.

## Review Focus

- An effect played many times a second (battles): no game-thread hitch from opening sources (fps log stays 60).
- An effect asked for before the store is filled, then after: DS first, Steam once ready, no race on the store.
- A looping Steam effect stopped by the game (music_stop) and one whose sequence ends by itself (music_end tail):
  stops, or plays to its end, as effect mods do.
- Override sounds turned On mid-game (copy already connected): the store starts filling then.
- A PCM bank with an odd stream size (82538 bytes): the last half-sample is dropped, no over-read.

---

### Task 1: The Steam effects (`steam_music.c`)

**Files:**
- Modify: `runtime/steam_music.h`, `runtime/steam_music.c`

**Interfaces:**
- Consumes: `se_read`, `se_has` (`steam_edges.h`).
- Produces:
  ```c
  typedef struct SteamTrack { ...; int pcm; } SteamTrack; /* pcm: s16le 48000 Hz mono, else an HCA file */
  /* Never waits: 1 and *out (kept for the program's life, needs no release) when the copy's effect seq ("SE_0A3")
   * is in memory; 0 while the store is being filled (asking starts it); -1 none or damaged. */
  int steam_sound_get(const char *seq, SteamTrack **out);
  ```

- [ ] **Step 1:** `parse()` accepts codec 1: `pcm = 1`, data at material + 0x20 + extradata size, `stream size & ~1`
  bytes, bounds-checked like HCA; loop points without delay (`end + 1`, both 0: -1).
- [ ] **Step 2:** Effects store: 512 entries (data, track, state) indexed by the effect's number; the worker, on a
  "fill effects" request, unpacks every `Sound/SE/SE_xxx.sab` the copy has (`se_has`) in order, publishing each under
  the lock as it is done. `steam_sound_get` parses the number from `SE_xxx`, starts the fill once, answers the
  entry's state.
- [ ] **Step 3:** `EGG_STEAMMUSIC_CHECK` also waits for the effects store and logs
  `steam sound: SE_xxx <len> bytes, hca|pcm, loop <s>-<e>` per effect (HCA: sync check; looping ones: the
  `music_loop_check` seek, which takes a track pointer it does not own here: give it a flag or a copy) and a total
  line with the fill time. Build; run. Expected: 419 effects, 0 bad, 386 hca and 33 pcm, fill time logged.

### Task 2: Playing them (`music.c`, `sound_mod.c`)

**Files:**
- Modify: `runtime/music.c` (`open_source`, `close_source`, `open_replacement` / `music_prepare`, header comment),
  `runtime/sound_mod.c`, `runtime/sound.h`

**Interfaces:**
- Consumes: `steam_sound_get`; `SteamTrack.pcm`; `display_setting_get(SET_STEAM_SOUNDS)`; `sdat_banks`.
- Produces: `int sound_mod_arc_has_files(int arc);` (sound.h: Mods On, a file in `mods/sounds/<arc's name>/`; scans
  the folder once as `sound_mod_sample` does).

- [ ] **Step 1:** A track source with `pcm` opens with `av_find_input_format("s16le")` and options `sample_rate`
  48000, `ch_layout` mono; an effects track is not released on close (a source flag). Effect track sources get
  `STEAM_SOUND_GAIN` (first 1.5).
- [ ] **Step 2:** `music_prepare`: for an effect with no mod file, unless Mods is On and one of
  `sdat_banks()[q->bank].wave_arcs` has sample files, `steam_sound_get` == 1 opens the track as an effect source
  (`effect = 1`, `once` when it has no loop). Build. Expected: no warnings.
- [ ] **Step 3:** Test in game (back up the ini, windowed, `EGG_LOG_FPS=1`, `EGG_WAV`, save state copied to the
  scratchpad): field from `rom/CT.state` with the game's menu opened and its cursor moved (`EGG_AUTOKEYS`): the log
  shows Steam effects (`... (hca|pcm_s16le, 48000 Hz ...)`), fps stays 59-60; the same run with
  `steamsounds = no` for the DS level; set the gain to the measured difference (effects only, `volumedetect` on
  the windows with sound). A test `mods/sounds/SE_xxx.wav` (silence, removed after) wins for its effect. Restore the
  ini.

### Task 3: Footer, docs, memory

**Files:**
- Modify: `runtime/system_menu.c`, `runtime/ui_text.c` (`ui_font_cjk.inc` regenerated only if a glyph is new),
  `README.md`, `DESIGN.md`, `res/mods/sounds/readme.txt`

- [ ] **Step 1:** `[SET_STEAM_SOUNDS] = "Steam release's sound effects."` and its row in 9 languages; Japanese from
  glyphs in `ui_font_ja.inc`.
- [ ] **Step 2:** README "Steam sound effects" bullet; DESIGN: the Connect Steam bullet has nothing left to come,
  the music mods paragraph covers Steam effects (PCM codec, store, sample-mod rule, gain); sounds readme: effect and
  sample files come before Override sounds.
- [ ] **Step 3:** Build; capture the footer in es and ko (System Settings > Connect Steam version > Override sounds).
  Expected: text shows, no missing glyphs. Restore the ini.
- [ ] **Step 4:** Memory: `steam-version-phases.md` phase 6 done; index "phases 1-6 done".
