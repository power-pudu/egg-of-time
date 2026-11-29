# Render Strips Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Split each renderer line's column work (mixing loop, text BG columns) across a pool of helper threads,
pixel-identical to one thread, to bring the J7 to about 60 fps.

**Architecture:** `runtime/strips.c` holds a spinning, then sleeping, helper pool. `strips_run` splits a column range
into strips aligned to 8 columns and runs strip 0 on the caller. `render_engine_line`'s per-pass pixel loop and
`bg_text`'s `bg_text_cols` calls become strip functions over `[x0, x1)`. Writes shared across columns are kept per
strip and merged in strip order after the join.

**Tech Stack:** C11, SDL3 (atomics, semaphores, threads), CMake, NDK 27 for Android.

**Spec:** `docs/superpowers/specs/2026-11-29-render-strips-design.md`

## Global Constraints

- Identical output for any thread count: `EGG_RENDER_CHECK` zero mismatches; with `EGG_RENDER_THREADS=1` behaviour
  as today.
- `EGG_RENDER_THREADS` overrides the helper count (1 = no helpers). The default is
  `SDL_GetNumLogicalCPUCores() - 2`, clamped to 0..5 helpers, so 6 strips at most.
- Strip edges on multiples of 8 columns from `x0`; ranges under 64 columns run as one strip on the caller.
- Helpers sleep after about 200 us without work.
- SDL3 threading only. Builds for Windows (llvm-mingw), Android armeabi-v7a and arm64-v8a.
- Never slower on PC (performance budget): measure with `EGG_RENDER_PROFILE` and the check's timing.
- Save states unchanged.
- Work on branch `android` (it carries the renderer-speed commits); commit only the files each task names.

## Review Focus

- A data race on a write the merge list missed (any static or `Engine` field written inside the pixel loop): the
  check with threads 2, 3 and 6 must show zero mismatches. Task 2 lists every write.
- `void_now` and `void_now_col` order semantics across strips: the leftmost strip's first side pixel decides the
  colour. Covered by the check's Engine comparison in widescreen cases.
- A helper still running when the caller reuses the static line buffers (`bgline`, `ol`): `strips_run` must not
  return before every strip is done. Covered by the pool test's per-column write counts.
- Helpers never sleeping (battery and heat on phones): the pool test checks that helpers are asleep 1 ms after the
  last run.
- `EGG_RENDER_THREADS=1` on PC no slower than before: compare `render profile` totals with Task 5 numbers.

---

### Task 1: Strip pool

**Files:**
- Create: `runtime/strips.h`, `runtime/strips.c`, `tools/strips_test.c`
- Modify: `CMakeLists.txt` (add `runtime/strips.c` to RUNTIME_SOURCES; add an `EXCLUDE_FROM_ALL` executable
  `strips_test` from `tools/strips_test.c` + `runtime/strips.c`, linked to SDL3)

**Interfaces:**
- Produces:
  - `typedef void (*StripFn)(void *ctx, int strip, int x0, int x1);`
  - `void strips_init(void);` (idempotent; reads `EGG_RENDER_THREADS`)
  - `int strips_count(void);` (strips a run uses: helpers + 1, at most `STRIPS_MAX` = 6)
  - `void strips_run(StripFn fn, void *ctx, int x0, int x1);`
  - `int strips_sleeping(void);` (helpers asleep now; for the test)

- [ ] **Step 1: Write the failing test** in `tools/strips_test.c`. Its `main` sets `EGG_RENDER_THREADS` with
  `SDL_setenv_unsafe` for each of 1, 2, 3 and 6, calls `strips_init`, then runs ranges `(0,256)`, `(0,342)`,
  `(-43,299)`, `(0,40)` and `(5,13)`. The strip function adds 1 to a per-column counter and records
  `(strip, x0, x1)`. Assertions:
  - every column of the range was counted exactly once;
  - no strip index is at or above `strips_count()`;
  - every strip edge, except `x1` of the last, is `x0 + 8k`;
  - ranges under 64 columns ran as a single strip with `strip == 0`;
  - 10000 back-to-back runs on `(0,342)` keep every count at 10000;
  - `strips_sleeping()` equals the helper count after `SDL_Delay(5)`.

  Prints `strips test PASS` or the first failure, and returns 0 or 1. (Thread count changes need a re-init: give
  `strips.c` a test-only `void strips_shutdown(void);` declared in `strips.h`.)

- [ ] **Step 2: Run it to verify it fails**
  Run: `cmake --build build --target strips_test`
  Expected: a build error (no `strips.c` yet).

- [ ] **Step 3: Implement `runtime/strips.c`**
  - The job sits in statics: `fn`, `ctx` and strip bounds.
  - `SDL_AtomicInt gen` and `SDL_AtomicInt left`.
  - Helper loop: spin on `gen` with `SDL_CPUPauseInstruction()`. Past about 200 us (`SDL_GetTicksNS`), set a
    sleeping flag and wait on an `SDL_Semaphore`. `strips_run` signals each sleeper.
  - Memory order: SDL atomics are sequentially consistent, so they serve as release and acquire.

- [ ] **Step 4: Run the test to verify it passes**
  Run: `cmake --build build --target strips_test && build/strips_test.exe`
  Expected: `strips test PASS`

- [ ] **Step 5: Commit**
  `git add runtime/strips.h runtime/strips.c tools/strips_test.c CMakeLists.txt` (CMakeLists.txt holds uncommitted
  Android changes: stage only the strips hunks with `git add -p`), then
  `git commit -m "Renderer: a pool of helper threads for a line's column strips"`.

### Task 2: Mixing loop in strips

**Files:**
- Modify: `runtime/video.c` (`render_engine_line`, the per-pass `for (int x = 0; x < width; x++)` loop;
  `video_reset` calls `strips_init`)

**Interfaces:**
- Consumes: `strips_run`, `strips_count`, `StripFn` (Task 1).
- Produces: `typedef struct MixCtx {...} MixCtx;` and `static void mix_strip(void *ctx, int strip, int x0, int x1);`
  (file-local).

- [ ] **Step 1: List every write in the loop body** (lines from `uint32_t ctl = 0x3F;` to the end of the `if (hd)`
  block) in the ledger, each tagged per-column or merged. Merged ones and their merge:
  - `e->shown_now` (OR);
  - `e->void_now` and `e->void_now_col` (leftmost strip's first colour; bit 1 if any strip saw another);
  - `marker_seen` (OR).

  Anything else written beyond column `x` is a stop: rule on it in the ledger before going on.
- [ ] **Step 2: Make the check fail on purpose.** Run `render_engine_line`'s loop through `strips_run` with one
  merge left out (`marker_seen` not merged), under `EGG_RENDER_THREADS=3`, on the bottom-screen tracked map state.
  Run: `bash tools/render_check.sh` (with `EGG_RENDER_THREADS=3` exported)
  Expected: mismatches reported ("line statics …" or "Engine byte …").
- [ ] **Step 3: Finish `MixCtx` and `mix_strip`.** Line-constant locals go into `MixCtx`; per-strip results go into
  `MixCtx.acc[STRIPS_MAX]` (`shown`, `void_bits`, `void_col`, `marker_seen`), merged after `strips_run` in
  strip order. Existing comments move with their code unchanged.
- [ ] **Step 4: Run the check at 1, 2, 3 and 6 threads**
  Run: `for t in 1 2 3 6; do EGG_RENDER_THREADS=$t bash tools/render_check.sh; done`
  Expected: `RENDER CHECK PASS` 4 times (21/21 cases with 0 mismatching each).
- [ ] **Step 5: Profile**: `EGG_RENDER_PROFILE=1` on the fair state at threads 1 and 6. Ledger the mix times.
  Expected: threads 1 no worse than cf45a43's numbers (within noise); 6 clearly lower.
- [ ] **Step 6: Commit** `runtime/video.c`: `"Renderer: mix a line's pixels in column strips"`.

### Task 3: Text BG columns in strips

**Files:**
- Modify: `runtime/video.c` (`bg_text`'s `bg_text_cols` calls; `hd_tile` and `hd_cache` get a strip index)

**Interfaces:**
- Consumes: `strips_run` (Task 1).
- Produces: `static HdCache hd_cache[STRIPS_MAX][2][2][2];` and `hd_tile(e, obj, addr, bpp8, strip)`, with sprites
  passing strip 0.

- [ ] **Step 1: Write the strip function** `bg_cols_strip` (ctx: the arguments of one `bg_text_cols` call). Every
  `bg_text_cols` call in `bg_text` goes through `strips_run`. `bg_text_cols` takes a `strip` argument for its HD
  lookups. The `_ref` copies are unchanged and use strip 0.
- [ ] **Step 2: Run the check at 1, 2, 3 and 6 threads**, plus the 21 cases at 6 threads with the HD mod on (the
  "yours" set has mods on).
  Expected: `RENDER CHECK PASS` each time.
- [ ] **Step 3: Profile** as in Task 2, Step 5, with bg times. Expected: threads 1 no worse; 6 lower.
- [ ] **Step 4: Commit** `runtime/video.c`: `"Renderer: text BG columns in strips, an HD memo per strip"`.

### Task 4: Measure on the J7

**Files:**
- Modify: none (measurements only; results go in the ledger)

- [ ] **Step 1: Build the 32-bit APK**
  Run: `cmake --build build-android-v7a && python android/build_apk.py --sdl <SDL3 src> --out .superpowers/egg-v7a.apk build-android-v7a`
  Expected: `built .superpowers/egg-v7a.apk`
- [ ] **Step 2: Measure fps** on the fair state (egg_env.txt `EGG_LOG_FPS=1`), with `EGG_RENDER_THREADS` set to 1,
  4 and 6, 30 s each. Expected: 6 threads about 60 fps or close to it (single thread was 23).
- [ ] **Step 3: Run the check on the J7** (`EGG_RENDER_CHECK=1`, 6 threads, fair and battle states).
  Expected: `render check: … 0 mismatching`.
- [ ] **Step 4: Profile with simpleperf** (as before). If `render_objs` is 10% or more of the game thread, rule in
  the ledger whether to put sprites in strips (spec section 2.3) as Task 4b with the same check gates. Otherwise
  ledger "sprites stay serial".

### Task 5: Record

**Files:**
- Modify: `DESIGN.md` (renderer section: the strip pool and `EGG_RENDER_THREADS`)

- [ ] **Step 1:** Write the DESIGN.md paragraph (what runs in strips, the merge rule, the env var).
- [ ] **Step 2: Commit** `DESIGN.md`: `"Design: the renderer's column strips"`.
