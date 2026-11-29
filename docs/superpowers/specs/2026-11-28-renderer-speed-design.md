# Faster 2D renderer — design

Date: 2026-11-28. Status: approved approach (B), awaiting design approval.

## Why

The Android version must hold 60 fps on a Samsung J7 (SM-J701M: 8x Cortex-A53 at 1.6 GHz, 32-bit Android 8.1,
1.8 GB RAM) and everything above it. The game thread does the game's code and the DS's 2D rendering
(`video_render_line`, called from `sched_update` once per line). On this PC (Core Ultra 7 258V) rendering alone is
~8 ms of every frame at light settings (4:3, no zoom out, mods off, 1x) and ~10 ms at the user's settings. A J7 core
is roughly 8-10x slower, so the renderer must get several times faster. PCs gain too: the user saw drops to
40-50 fps on that laptop when Windows put the game thread on an E-core (see the performance budget).

## Measured (rdtsc around the renderer's parts, light settings; world map, Millennial Fair, Black Omen battle)

| Part | Share of render time |
|---|---|
| Per-pixel mixing (`render_engine_line`'s pass loop: windows, priorities, blending, HD bookkeeping) | ~45% |
| BG layers (`bg_text` / `bg_affine`) | ~33% |
| Sprites (`render_objs`) | 5-12% (more in battle) |
| The rest (margin fill, Steam edges, buffer clears, master brightness, `engine_frame_start`) | ~15% |

About 350 cycles per output pixel. Engine B (bottom screen) is about a third of it, also when it is hidden.

## Goals

- The same pixels: every output of the renderer (screen lines, party, still, UI and shifted layers, HD source
  rows, the bottom screen's tracked top layer, the engine state it updates for widescreen) identical to today's,
  in every scene, setting and save state tested.
- 3-5x less render time on PC at light settings; at the user's settings too.
- One renderer: no second "fast path" to keep in step (fixes go to the general cause).

## Non-goals

- Changing what anything looks like, or any setting.
- Rendering on other threads (approach C): only if the J7 still falls short after this, as its own design.
- Skipping the hidden bottom screen: its pixels feed one-screen composition (`ss_compose`), the minimap and the
  tracked top layer; a separate change if measurements show it is worth it.
- The 3D engine (`gx.c`), the display side (`display.c`), the game code.

## Anti-goals

- Any visual regression, however rare (a battle effect, a room edge, an HD texel): the renderer encodes many
  scene-specific behaviours found over weeks; losing one silently is worse than no speed-up.
- Making the code harder to follow: speed-ups keep the existing comments and structure where they can.

## Approaches considered

- **A. Fast path beside the current renderer** — fast and safe, but two renderers to maintain. Rejected (user's
  "global fixes" rule).
- **B. Speed up the one renderer, checked pixel for pixel against today's** — chosen.
- **C. Render on worker threads** — uses the J7's 8 cores but does not cut total work, and the renderer's side
  effects feed widescreen logic as it draws. Kept for later if B is not enough.

## Design

### 1. Reference check (built first, removed at the end)

- A temporary copy of today's line renderer stays in `video.c` under `_ref` names (`render_engine_line_ref` and the
  helpers it calls that change), sharing the file's state.
- `EGG_RENDER_CHECK=1`: for each engine line, save the renderer's mutable state (the `Engine`, the line's rows in
  `frame`, party, still, UI, shifted, HD buffers, `bottom_top`, marker arrays, and other statics the line writes),
  draw it with the reference, keep its outputs, restore the state, draw it with the new code, compare outputs and
  state. The first mismatches are logged (engine, line, column, which buffer, both values, the scene id), then
  counted per second.
- The check runs over the save states in `build/rom/` (world map, Millennial Fair, Black Omen, Lavos core,
  Death Peak, End of Time, Future) with key scripts that walk, open menus, start battles and cast techs, in both
  setting sets (light, and the user's: 16:9, zoom out 77, mods on, minimap). Zero mismatches is the bar for every
  step.
- Timing: the same rdtsc section counters as the measurement, behind `EGG_RENDER_PROFILE=1`, kept only while the
  work goes on.

### 2. Per-line work hoisted out of the pixel loop

In the pass loop, most of what is worked out per pixel depends only on the line and on which span of columns the
pixel is in (left margin, screen, right margin; inside or outside the room; inside or outside each window span).
The loop becomes: build the line's spans once (window control `ctl` per span, `side`, `beyond`, `bgs`, the
priority table and blend registers for that span), then mix each span with its invariants fixed. Per-pixel tests
that stay per pixel: OBJ window, ring and ray spans and radial windows (already per-column shapes), sprite alpha,
3D alpha.

The layer search ("top two or three opaque layers by priority") gets a per-span list of the enabled BGs in
priority order, so each pixel walks only that list.

HD bookkeeping (`hd`, `below`, `weight`, `added`) runs only while `hd_on`; the `track_top` and `void_now` paths only
on the lines and columns that use them, as now, but tested once per span.

### 3. BGs read a tile at a time

`bg_text_cols` reads the map entry, flips, palette and tile row once per 8 pixels instead of per pixel, and the VRAM
page lookup (`vr8` / `vr16`) once per tile row. `bg_affine` keeps per-pixel sampling (each pixel moves in the map)
but resolves the page per pixel only when the address crosses a page. HD source lookups (`hd_tile`) once per tile.

### 4. Sprites

`render_objs` builds, at the frame's start and when OAM changes, a per-line list of the sprites that cover each line,
so a line visits only those (today each call walks all 128). The up to four calls per line (picture, party, shifted,
UI) share that list.

### 5. Buffer clears and per-line scans

Per-line `memset`s of whole `VIDEO_LINE_MAX` buffers clear only the columns used (`width`). Per-line scans that
read a whole map (`solid_256`, `half_256`, `picture_256` and the like) are checked for cost; where one is per line,
it is cached per frame and per register value.

### Order of work

1. Reference check and profiling switch; confirm zero mismatches with the reference against itself.
2. Pixel loop (largest share), then BGs, then sprites, then clears and scans. After each: check run (zero
   mismatches) and profile.
3. Measure light and user settings on PC: report the per-part numbers before and after.
4. Remove the reference copy and the check switch (kept in git history); keep or drop the profile switch (the
   user's call).

## Constraints

- C11, the runtime's style; no SIMD intrinsics needed for this (may follow later, ARM NEON and x86 differ).
- Must build and run the same on 32-bit ARM (the J7): no 64-bit-only assumptions.
- Save states unchanged: `video_state` saves only the affine reference points (`ref_x`, `ref_y`, `ref_reload`),
  which keep their meaning; any new cache (sprite line lists, span tables) is rebuilt after a load, not saved.
- The performance budget: the check and profiling cost nothing when their switches are off.

## Left to the builder

- Exact span representation and which helpers get `_ref` copies.
- Whether a part's speed-up is worth its complexity once measured (report it; skip if small).
