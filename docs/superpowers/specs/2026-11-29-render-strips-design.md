# Rendering lines in column strips on several threads — design

Date: 2026-11-29. Status: approach C1 chosen by the user, awaiting design approval.
Follows `2026-11-28-renderer-speed-design.md` (approach B, single thread: render time about 1.5x lower).

## Why

The target is 60 fps on a Samsung J7 (SM-J701M: 8x Cortex-A53 at 1.6 GHz, 32-bit). Measured there with simpleperf
(the Millennial Fair save state, 16:9, default settings, 23 fps), the game thread is busy all the time. The renderer
takes about 76% of it, about 33 ms of a 43 ms frame:

| Part | Share of the game thread |
|---|---|
| `render_engine_line` (mixing pass loop) | 54% |
| `bg_text_cols` | 16% |
| `render_objs` | 5% |
| everything else (game code, timers, sound, memcpy) | ~24% (~10 ms) |

60 fps leaves about 6-7 ms for rendering, so it needs about 5x less wall time. The game uses about 1.5 of the
J7's 8 cores. A spike on the J7 shows that helper threads can join each line cheaply: spinning helpers sync in about
1 us per line, and 1, 2, 4 and 6 threads took 63, 32, 16 and 11 us for the same work.

## Goals

- The same pixels and the same renderer state as with one thread, for any number of threads: every output that
  `EGG_RENDER_CHECK` compares stays identical.
- On the J7, render wall time 4-5x lower than single-threaded rendering at the same settings; the fair at 16:9
  reaching 60 fps or close to it.
- PCs no slower in any setting (the performance budget), and faster where they have the cores.
- One renderer: the code that runs with one thread is the code that runs with six.

## Non-goals

- Rendering at another time than now (C2, C3). Each line is still drawn when `sched_update` reaches it, from the
  live registers, VRAM, palette and OAM.
- The 3D engine, `display.c`, the game code.
- Saving any of this in save states.

## Anti-goals

- A data race, however rare: a wrong pixel now and then on one phone is worse than slower rendering.
- Burning the phone's cores while nothing renders: helpers sleep outside a frame's 192 lines, and when the game is
  paused or waiting.

## Approaches considered

- **C1. Column strips (chosen).** Each line's column work is split into strips. The game thread takes the first
  strip, and helper threads take the others, then all join before the line goes on. It reads the same state at the
  same moment, so there is no timing risk.
- **C2. An engine per thread, drawn behind the game.** It needs snapshots of registers, palette and OAM, and a sync
  before VRAM writes and before widescreen code reads renderer results. Engine A alone (~22 ms) caps it at about
  45 fps. Rejected for now; it could be combined with C1 later.
- **C3. A whole frame later on a pool.** It needs a snapshot of everything, and widescreen logic reads the renderer as
  it draws. Rejected.

## Design

### 1. Strip pool (`runtime/strips.c`, `runtime/strips.h`)

- `void strips_init(void)` starts the helpers once, at the first video reset. Their count comes from
  `EGG_RENDER_THREADS` if set (1 = no helpers, the old path), else `SDL_GetNumLogicalCPUCores() - 2`, clamped to
  0..5. That leaves a core for the display thread and one spare.
- `void strips_run(void (*fn)(void *ctx, int strip, int x0, int x1), void *ctx, int x0, int x1)` splits
  `[x0, x1)` into one strip per thread. Strips are equal and their edges fall on multiples of 8 columns from `x0`,
  so a tile is never split. A range too narrow to be worth it (under 64 columns) runs as one strip on the caller.
  The game thread runs strip 0 and returns once every strip is done. `strip` (0..n-1) is the strip's index, so
  callers can keep per-strip results.
- `int strips_count(void)` gives the number of strips `strips_run` uses, so callers can size per-strip arrays
  (the most is 6).
- Handing off: a generation counter (SDL atomics) that helpers spin on with a CPU pause hint; a done counter the
  caller spins on. A helper that has spun about 200 us with no work sleeps on a semaphore, and the next
  `strips_run` wakes it. Lines come every ~60 us while a frame draws, so helpers spin through the frame and sleep
  through VBlank and pauses.
- The memory order is release on hand-off and acquire on join, so each strip sees everything the caller wrote
  before, and the caller sees every strip's writes after.

### 2. What runs in strips

The pieces of a line that write only their own columns:

1. **BG columns:** the `bg_text_cols` calls in `bg_text` (screen and margin ranges). Column copies that read other
   columns (mirror, repeat into the margins, edge columns, `fill_bg`, `steam_line`) stay after the join, in today's
   order.
2. **The mixing pass loop:** the body of `for (x = 0; x < width; x++)` in each pass becomes a function over
   `[x0, x1)`. Its line-constant locals go in a context struct, filled once per pass.
3. **Sprites (only if measured worth it):** `render_objs` over a column range, each strip walking all sprites and
   writing only its own columns. The order of sprites per pixel stays as it is, so the result is the same.

Everything else in a line stays on the game thread as it is: setup, windows, affine BGs, radial BGs, the 3D line,
master brightness, `track_top`'s last copy, and `advance`.

### 3. Shared writes inside strips

What a strip writes beyond its own columns is kept per strip, then merged after the join in strip order (left to
right), which is the order one thread would have done it in:

- `e->shown_now |= ...`: OR of the strips' bits.
- `e->void_now` and `e->void_now_col`: the line's first side pixel's colour is the leftmost strip's first one; bit 1
  is set if any strip saw a colour other than that one (its own first, or any after it).
- `marker_seen |= ...`: OR.
- `hd_tile`'s memo (`hd_cache`): one per strip, so lookups never share a slot. The memo only caches what the line
  reads, so the results are the same.

Per-pixel writes (`dst`, `hd`, `still_frame`, `hd_still`, `ui_stays`, `ui_placed`, `shifted_sprite`,
`marker_now[y][wx]`, `bottom_top`'s row) are each column's own, as now.

Implementation rule: before a loop goes into strips, every write in it is listed as per-column or as merged.
Anything else stays out of the strip.

### 4. Checking

- `EGG_RENDER_CHECK=1` keeps working with threads on. The reference renderer stays single-threaded, and the new
  one runs with strips, so a mismatch means a merge or race bug.
- The 21-case `tools/render_check.sh` run must have zero mismatches with `EGG_RENDER_THREADS` set to 1, 2, 3 and 6
  on PC.
- On the J7: the check over the fair and one battle state, then fps with threads 1, 4 and 6 (`EGG_LOG_FPS`), and
  simpleperf once more.

### 5. Order of work

1. The strip pool, with a test that runs a strip function over ranges and thread counts and checks coverage
   (every column once, edges on 8s).
2. The mixing loop in strips, with merges. Then the check (zero mismatches) and profile.
3. BG columns in strips, with one `hd_cache` per strip. Then the check and profile.
4. Measure on the J7. Sprites in strips only if they still show up.
5. Renderer plan Task 6 (removing the reference copy) after this, as planned.

## Constraints

- C11 with SDL3 atomics, semaphores and threads, so there is no platform-specific threading code. It must build for
  32-bit ARM, 64-bit ARM and Windows.
- With `EGG_RENDER_THREADS=1`, the cost is a function call per pass: never slower than today by a measurable amount.
- Save states unchanged.

## Left to the builder

- The exact layout of the mixing context struct.
- Spin length and pause hint per platform.
- Whether the sprites step is worth doing, once measured.
