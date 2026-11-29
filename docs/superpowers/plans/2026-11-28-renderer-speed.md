# Faster 2D Renderer Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make `video_render_line` 3-5x cheaper with pixel-identical output, so the Android port can hold 60 fps on a Samsung J7.

**Architecture:** One renderer, sped up in place (`runtime/video.c`). A temporary reference copy of each changed function (`*_ref`) draws every line beside the new code under `EGG_RENDER_CHECK=1`, and a mismatch log proves each step changes no pixel and no renderer state. Work goes biggest share first: pixel mixing, BGs, sprites, clears and scans.

**Tech Stack:** C11, SDL3, CMake + llvm-mingw clang (Windows dev build), Git Bash for the check script.

**Spec:** `docs/superpowers/specs/2026-11-28-renderer-speed-design.md`

## Global Constraints

- Every output identical to today's: screen lines (`frame`), party, still, UI (`ui_frame`, `ui_stays`, `ui_placed`), shifted (`shifted_frame`, `shifted_sprite`), HD rows (`hd_frame`, `hd_party`, `hd_still`, `hd_ui`), `bottom_top`, marker arrays, and every `Engine` field and file static the line writes.
- One renderer at the end: no fast path beside the general one; the `_ref` copies and the check are removed in the last task.
- C11, the runtime's style and comment voice; existing comments kept (moved with their code, never dropped).
- No 64-bit-only assumptions: the file must compile for `armv7a-linux-androideabi26`.
- Timers through `SDL_GetPerformanceCounter` (portable; no `__rdtsc`).
- With `EGG_RENDER_CHECK` and `EGG_RENDER_PROFILE` unset, no measurable cost (one predictable branch per line at most).
- Save states unchanged: `video_state` keeps saving only `ref_x`, `ref_y`, `ref_reload`; new caches are rebuilt after a load, never saved.
- Build (Git Bash): `export PATH="/c/Users/sirgu/AppData/Roaming/Python/Python311/site-packages/cmake/data/bin:/c/Users/sirgu/AppData/Local/Programs/llvm-mingw-20261020-ucrt-x86_64/bin:$PATH" && cmake --build build --parallel`
- Never leave `build/eggoftime.ini` changed: the check script backs it up and restores it.
- Commit after each task (main branch, local; do not push).

## Review Focus

1. **A save state loaded mid-session** (caches built for the old frame): output must match from the first line after the load. Test: the check script's key list includes `LOADSTATE` (Task 1).
2. **Layout or aspect changing between frames** (margin and rows change, so span tables and sprite lists sized for the old width): no stale columns. Test: key list includes `LAYOUT` and `SWAP`, and a third settings set at 21:9 (Task 1).
3. **OAM written mid-frame** (battle effects, DMA to OAM between lines): sprite lists built at line 0 would go stale. Test: Task 4's rebuild check (OAM compared against the copy the lists were built from) and the battle states in the check.
4. **HD sources on** (font mods in `build/mods/graphics/CTFonts` make `hd_on` true with Mods on): the HD bookkeeping moved per span must keep every `VideoHd` field. Test: the "yours" settings set has `mods = on`; the snapshot compares `hd_*` rows.
5. **The text box start clearing rows above** (`memset(party_frame, 0, y * ...)` when the party layer starts mid-frame): a per-row snapshot misses it. Test: Task 1's snapshot copies whole `party_frame` / `hd_party` on lines where `!e->party` before the line.

---

### Task 1: Reference check, profiling switch, check script

**Files:**
- Modify: `runtime/video.c` (around `render_engine_line` 2357, `video_render_line` 2841, `video_end_frame` 2915)
- Create: `tools/render_check.sh` (removed in Task 6)

**Interfaces:**
- Produces:
  - `static void render_engine_line_ref(Engine *e, int y, uint32_t *out);` — byte-for-byte copy of today's `render_engine_line`.
  - `typedef struct RenderSnap RenderSnap;` with `static void snap_save(RenderSnap *s, const Engine *e, int y);`, `static void snap_restore(const RenderSnap *s, Engine *e, int y);`, `static int snap_diff(const RenderSnap *ref_after, const Engine *e, int y, char *what, size_t n);` (returns 1 and describes the first difference: buffer name, column, both values).
  - `static int render_check, render_profile;` read once in `video_reset` from `EGG_RENDER_CHECK` / `EGG_RENDER_PROFILE`.
  - `static uint64_t prof[PROF_COUNT];` with `enum { PROF_BG, PROF_OBJS, PROF_MIX, PROF_LINE_A, PROF_LINE_B, PROF_FRAME_START, PROF_COUNT };` and `#define PROF(i, stmt)` that times `stmt` only when `render_profile` is set.
  - Log lines (`rt_log`), exact formats:
    - `render check: engine %d line %d: %s` (first 20 mismatches, then silent)
    - `render check: %d lines, %d mismatching` (once a second, from `video_end_frame` every 60 frames)
    - `render profile: us/s bg %d objs %d mix %d lineA %d lineB %d framestart %d` (every 60 frames)
  - `tools/render_check.sh [label]`: runs every case, prints one line per case `CASE <state> <set>: lines <n> mismatching <m>` and a final `RENDER CHECK PASS` or `RENDER CHECK FAIL`.

- [ ] **Step 1: Copy `render_engine_line` to `render_engine_line_ref`** (unchanged body, placed right after it, comment `/* Reference for EGG_RENDER_CHECK (removed once the speed-up is done). */`).

- [ ] **Step 2: List every non-local the line writes.** Read `render_engine_line` and every function it calls; write the list as a comment above `RenderSnap`. Known so far: both `Engine` structs, rows `FROW(e, y)` of `frame[e->id]`, `party_frame`, `still_frame`, `hd_frame[e->id]`, `hd_party`, `hd_still`; rows `y * VIDEO_LINE_MAX` of `shifted_frame`, `shifted_sprite`, `ui_frame`, `ui_stays`, `ui_placed`, `hd_ui`; `bottom_top` row `y`; `marker_now`, `marker_held`, `marker_left`, `marker_map`, `marker_seen`; `top_box_now`; `room_bld`, `room_bld_seen`; whole `party_frame` and `hd_party` above `y` when the party layer starts. Caches that only memoize (`hd_cache`) are left out.

- [ ] **Step 3: Implement `RenderSnap`, `snap_save`, `snap_restore`, `snap_diff`.** Row slices are `width` wide; whole arrays only for the party-start case and the marker arrays (only when `e->track_top`), so the check runs at a usable speed.

- [ ] **Step 4: Wire the check into `video_render_line`.** When `render_check`: `snap_save(&before)`, `render_engine_line_ref`, `snap_save(&ref_after)`, `snap_restore(&before)`, `render_engine_line`, `snap_diff(&ref_after, ...)`, count and log. Otherwise only `render_engine_line`. Add `PROF` around `bg_affine`/`bg_text`, every `render_objs` call, the pass loop, each engine's line and `engine_frame_start`.

- [ ] **Step 5: Write `tools/render_check.sh`.** Cases: states `rom/CT.state`, `rom/CT_gato_millenial_fare.state`, `rom/CT_blackOmen_MegaMutant.state`, `rom/CT_lavos_core.state`, `rom/CT_save_death_peak.state`, `rom/CT_save_times_end.state`, `rom/CT_bug_futureMetalThing.state` × settings sets:
  - `light`: `aspect = 4x3`, `zoomout = off`, `mods = off`, `minimap = off`, `resolution = 1`
  - `yours`: the ini as the user has it
  - `wide`: `aspect = 21x9`, `zoomout = 77`, `mods = on`

  Each run: `EGG_WINDOWED=1 EGG_MUTE=1 EGG_RENDER_CHECK=1 EGG_LOAD_STATE=<state> EGG_AUTOKEYS="1000:RIGHT:1500,3000:LEFT:1500,5000:UP:1000,6500:DOWN:1000,8000:A:100,9000:A:100,10000:A:100,11000:X:100,12500:B:100,13500:LAYOUT:100,14500:LAYOUT:100,15000:LAYOUT:100,16000:SWAP:100,17000:SWAP:100,18000:LOADSTATE:100,21000:ESC:3500" timeout 40 "./Egg of Time.exe"`, from `build/`. Back up `eggoftime.ini` first, restore it on exit (`trap`). FAIL if any mismatch, or any case logged 0 checked lines.

- [ ] **Step 6: Build and run the check.**
  Run: `bash tools/render_check.sh baseline`
  Expected: every case `mismatching 0`, lines > 0, `RENDER CHECK PASS`.

- [ ] **Step 7: Prove the check catches a difference.** Temporarily make `render_engine_line` write `out[0] ^= 1` on line 100; build; run one case. Expected: `render check: engine 0 line 100: frame col 0 ...` and `RENDER CHECK FAIL`. Revert, rebuild.

- [ ] **Step 8: Record the baseline profile.** Run `light` and `yours` on `CT_gato_millenial_fare.state` with `EGG_RENDER_PROFILE=1` (no check); keep the `render profile` lines for Task 6.

- [ ] **Step 9: Commit** — `Renderer: a pixel-for-pixel check against today's renderer, and section timers`.

### Task 2: Pixel mixing by spans

**Files:**
- Modify: `runtime/video.c` (`render_engine_line`'s pass loop, ~2576-2777)

**Interfaces:**
- Consumes: Task 1's check and profile.
- Produces: `typedef struct MixSpan { int x0, x1; uint32_t ctl; int side, beyond, bgs; } MixSpan;` and `static int mix_spans(const Engine *e, int pass, int y, ..., MixSpan *out);` (exact parameters the implementer's choice); later tasks do not depend on them.

- [ ] **Step 1: Split each line into spans.** A span is a run of columns with the same `side`, `beyond`, `bgs`, and window result for WIN0/WIN1 (from `in_window` / ring / ray / radial tests). Columns where a test is per-column by nature (OBJ window `o->win[x]`, ring and ray spans, radial windows, `ext0`/`ext1` per-column window edges) are still resolved per pixel inside the span, through the same code as today.

- [ ] **Step 2: Per span, fix the invariants:** `pr`, `bldcnt`, `bldalpha`, `eva`, `evb`, `effect`, and the list of BGs that can show (enabled, in `bgs`, allowed by the span's `ctl`) sorted by priority then BG number. The per-pixel layer search walks that list plus the sprite.

- [ ] **Step 3: Gate per-pixel extras once per span:** `track_top` work, `SIDE_COLS` shown/void tracking, still layer, HD bookkeeping (`hd != NULL`).

- [ ] **Step 4: Build and run the check.** Run: `bash tools/render_check.sh mix` — Expected: `RENDER CHECK PASS`.

- [ ] **Step 5: Profile** (as Task 1 Step 8) and note `mix` before/after.

- [ ] **Step 6: Commit** — `Renderer: mix pixels by spans of a line`.

### Task 3: BGs a tile at a time

**Files:**
- Modify: `runtime/video.c` (`bg_text_cols` 361, `bg_affine` 688)

**Interfaces:**
- Consumes: Task 1's check. Before changing them, copy `bg_text_cols` and `bg_affine` to `bg_text_cols_ref` / `bg_affine_ref` and make the `_ref` chain (`render_engine_line_ref`, and `bg_text_ref` / `fill_bg_ref` / other callers on that chain as needed) call the copies.

- [ ] **Step 1: `bg_text_cols`:** per 8-column tile: one map entry read, flips, palette, and the tile row's 4 (4bpp) or 8 (8bpp) bytes read once through one VRAM page lookup; inner loop over the tile's columns within `[x0, x1)`. HD: `hd_tile` once per tile.

- [ ] **Step 2: `bg_affine`:** keep per-pixel sampling; resolve the VRAM page only when the address leaves the last page.

- [ ] **Step 3: Build and run the check.** Run: `bash tools/render_check.sh bg` — Expected: `RENDER CHECK PASS`.

- [ ] **Step 4: Profile;** note `bg` before/after.

- [ ] **Step 5: Commit** — `Renderer: BG lines a tile at a time`.

### Task 4: Sprites by line

**Files:**
- Modify: `runtime/video.c` (`render_objs` 809, `engine_frame_start` 2075, `video_reset` 320)

**Interfaces:**
- Consumes: Task 1's check. Copy `render_objs` to `render_objs_ref` for the `_ref` chain first.
- Produces: per engine, `uint8_t obj_lines[VIDEO_ROWS_MAX][128]` and counts (or a compact equivalent), plus `uint8_t obj_built_oam[0x400]`: the OAM they were built from.

- [ ] **Step 1: Build the per-line lists** from OAM: each sprite (in OAM order, so priority ties stay as today) goes on every row it covers, with the same Y wrap, affine double-size and `obj_rows` / `obj_dy` offsets `render_objs` applies today. All rows the frame draws (`-rows .. 191 + rows`).

- [ ] **Step 2: Rebuild when stale:** at each line, `memcmp` the engine's 1 KB OAM against `obj_built_oam` (and the registers the row mapping depends on); rebuild on any difference. After `video_reset` and a state load the copy is cleared, forcing a rebuild.

- [ ] **Step 3: `render_objs` visits only the line's list;** its up to four calls per line share it.

- [ ] **Step 4: Build and run the check.** Run: `bash tools/render_check.sh objs` — Expected: `RENDER CHECK PASS`.

- [ ] **Step 5: Profile;** note `objs` before/after (battle state too).

- [ ] **Step 6: Commit** — `Renderer: sprites listed by line`.

### Task 5: Buffer clears and per-line scans

**Files:**
- Modify: `runtime/video.c` (`render_engine_line` clears; `solid_256` 424, `half_256` 483, `picture_256` 406 and other whole-map scans called per line)

**Interfaces:**
- Consumes: Task 1's check.

- [ ] **Step 1: Clears to `width`:** the per-line `memset`s of `bgline`, `bghd`, `ol`, `ol_all`, `ol_ui`, `under` clear only `[0, width)` of each array.

- [ ] **Step 2: Find per-line whole-map scans** with the profile (add a `PROF` slot temporarily if needed). Cache any that run per line per frame and per register value (as `solid_key` / `half_key` already do); skip a scan whose measured cost is under 2% of render time and say so in the commit message.

- [ ] **Step 3: Build and run the check.** Run: `bash tools/render_check.sh clears` — Expected: `RENDER CHECK PASS`.

- [ ] **Step 4: Commit** — `Renderer: clear only the line's columns; per-frame caches for map scans`.

### Task 6: Measure, remove the reference, finish

**Files:**
- Modify: `runtime/video.c`, `DESIGN.md` (the "Video, enhanced" bullet)
- Delete: `tools/render_check.sh`

- [ ] **Step 1: Final check:** `bash tools/render_check.sh final` — Expected: `RENDER CHECK PASS`.

- [ ] **Step 2: Final profile** on the same state and sets as Task 1 Step 8; table of before/after per part for the user. Also `EGG_LOG_FPS=1` game-thread idle check: game 60 fps in both sets.

- [ ] **Step 3: 32-bit ARM compile check:**
  Run: `/c/Users/sirgu/AppData/Local/Android/Sdk/ndk/27.1.12297006/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe --target=armv7a-linux-androideabi26 -std=c11 -fsyntax-only -Wall -Wextra -I/c/Users/sirgu/AppData/Local/Programs/SDL3-3.4.18/x86_64-w64-mingw32/include runtime/video.c`
  Expected: no errors, no new warnings.

- [ ] **Step 4: Remove** `render_engine_line_ref` and every `_ref` copy, `RenderSnap` and the check, and `tools/render_check.sh`. Ask the user whether `EGG_RENDER_PROFILE` stays; remove it if not.

- [ ] **Step 5: `DESIGN.md`:** one or two sentences in the video bullet on how lines are drawn now (spans, tiles, sprite lists), in the document's voice.

- [ ] **Step 6: Build, run the game once** on `rom/CT.state` with `EGG_LOG_FPS=1` (60 fps, no errors in `eggoftime.log`).

- [ ] **Step 7: Commit** — `Renderer: remove the reference check`.
