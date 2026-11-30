# One-screen DS-mode Battle UI Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** DS-mode battles fought by touch on one screen, in the corners layout (mockup A), built from the hidden bottom screen.

**Architecture:** A new `runtime/battle_ui.c` reads the presented bottom screen (pure functions: state from pixel probes, then a layer of steel frames with the bottom screen's labels copied in, plus hit regions mapping layer rectangles to DS touch points). `video.c` builds the layer at present time when `ss_compose` says a DS-mode battle is shown on one screen; `display.c` draws it over the picture at the picture's scale; `main.c` turns taps on it into DS touches (and Run / Back into L+R / B).

**Tech Stack:** C11, SDL3; tests as an `EXCLUDE_FROM_ALL` executable like `tools/resume_test.c`.

**Spec:** `docs/superpowers/specs/2026-11-30-one-screen-ds-battle-design.md`

## Global Constraints

- Shown only when `ss_main_alone() && play scene && rt_overlay_resident(3) && !classic` (classic: config byte 2 bit 7, guarded by `cfg >> 24 == 0x02`); nothing runs elsewhere.
- J7 holds at least 40 fps in a battle with the UI (`EGG_LOG_FPS=1`); the PC no slower.
- The game's menu decides everything; the UI only copies pixels and sends DS touches, L+R (Run) and B (Back).
- No per-battle / per-enemy cases: only the bottom screen's fixed layouts.
- Never commit ROM-derived pixels: test fixtures are captured locally into the scratchpad, never into the repo.
- Never touch the user's files in `build/rom`; captures use the scratch ROM (`<scratchpad>/rr/rom/CT.nds`) as argv[1] and copies of states; back up and restore `build/eggoftime.ini`.
- Strings shown by the runtime go through `ui_text` (9 languages).

## Review Focus

1. A bottom-screen layout not in the table (Combo tabs, party targets, a fade): the layer shows only what it recognises and keys still work; no stale hits answer taps.
2. A tap while the battle UI is shown but outside every region: no touch reaches the game (no stray "Defaults"-like touches on the hidden screen).
3. The battle ending (overlay 3 leaving) or a state load mid-battle: the layer and its hits are gone the same frame.
4. Zoom out at 77% with "Zoomed out text" both ways: the layer stays inside the picture and its hits match where it is drawn.
5. The window resized or rotated mid-battle: taps still land on the drawn pieces.

---

### Task 1: Fixtures and state detection

**Files:**
- Create: `tools/ds_mode_state.py` (copies a state with Game Mode set to DS: main RAM block = the 0x400000-byte block after the header; config pointer at RAM 0x708d0; clears bit 7 of byte 2)
- Create: `runtime/battle_ui.h`, `runtime/battle_ui.c`
- Create: `tools/battle_ui_test.c`; Modify: `CMakeLists.txt` (target `battle_ui_test`, EXCLUDE_FROM_ALL, after `resume_test`; `runtime/battle_ui.c` also in RUNTIME_SOURCES)

**Interfaces:**
- Produces:
  - `typedef enum { BUI_NONE, BUI_IDLE, BUI_COMMANDS, BUI_TECHS, BUI_ITEMS, BUI_TARGETS } BuiState;`
  - `BuiState battle_ui_state(const uint32_t *bottom);` (bottom: 256 x 192 ABGR)
  - `int battle_ui_lit(const uint32_t *bottom, BuiState s);` index of the teal-framed command / row / target, -1 if none

- [ ] **Step 1: Capture fixtures** (scratchpad, not the repo): `python tools/ds_mode_state.py build/rom/CT_before_imp_battle.state <scratch>/imp_ds.state`; run with `layout = stacked`, `EGG_SHOTS`, the keys used on 2026-11-30 (`2000:A`, `4000:B`, `5500:DOWN`, `6500:A`, ... `9500:DOWN`, `10500:A`). Save one bottom screen per state as `<scratch>/fx/{idle,commands,commands_tech,techs,items,targets}.bmp` (rows 192-383 of `shot_*.bmp`).
- [ ] **Step 2: Write the failing test** in `tools/battle_ui_test.c` (fixture dir from argv[1]; SDL_LoadBMP, convert to ABGR8888):
  - `idle.bmp` -> `BUI_IDLE`; `commands.bmp` -> `BUI_COMMANDS`, lit 0; `commands_tech.bmp` -> `BUI_COMMANDS`, lit 1; `techs.bmp` -> `BUI_TECHS`, lit 0; `items.bmp` -> `BUI_ITEMS`, lit 0; `targets.bmp` -> `BUI_TARGETS`, lit 0.
  - An all-black screen -> `BUI_NONE`; a field-map bottom screen (from the fair state) -> `BUI_NONE`.
- [ ] **Step 3: Run it to see it fail:** `cmake --build build --target battle_ui_test && build/battle_ui_test.exe <scratch>/fx` -> link error / FAIL lines.
- [ ] **Step 4: Implement** probes at the spec's table positions: panels' steel at (x 8..88, y 0..25); command buttons' bevel at (10..85, 36/76/116..+35); teal `UI_TEAL`-like (24,198,173) ±24 on a button's 2-pixel border = lit; tech rows full width from y 64; item rows two columns from y 44; target header bar at y ~36 then the 2 x 3 grid. Order the checks most specific first.
- [ ] **Step 5: Run the test:** expect `battle_ui: all passed`.
- [ ] **Step 6: Commit** `battle_ui: DS battle menu states from the bottom screen`.

### Task 2: The layer and its hit regions

**Files:** Modify `runtime/battle_ui.c/.h`, `runtime/ui_panel.c/.h`, `tools/battle_ui_test.c`

**Interfaces:**
- Consumes: Task 1's `battle_ui_state`, `battle_ui_lit`.
- Produces:
  - `typedef struct BuiHit { short x0, y0, x1, y1; short action; short bx, by; } BuiHit;` with `action` one of `BUI_HIT_TOUCH` (DS touch at bx, by), `BUI_HIT_RUN`, `BUI_HIT_BACK`.
  - `int battle_ui_compose(uint32_t *layer, int w, int h, const uint32_t *bottom, BuiHit *hits, int max_hits);` fills the w x h layer (0 = transparent) and returns the hit count (0 and a clear layer for `BUI_NONE`).
  - `void ui_panel_in(uint32_t *s, int stride, UiRect r, const UiStyle *st); void ui_frame_in(uint32_t *s, int stride, UiRect r, uint32_t color);` (`ui_panel` / `ui_frame` become stride `SCREEN_W` calls of these).

- [ ] **Step 1: Write the failing tests** (w x h = 341 x 192 and 248-row 441 x 248):
  - commands: a `BUI_HIT_TOUCH` whose (bx, by) is inside the DS Attack button (10..85, 36..71), its rectangle inside the bottom-right quarter of the layer; Tech and Item likewise (76.., 116..); the lit one's frame has `UI_TEAL` pixels.
  - every state: a `BUI_HIT_RUN` at the top left (x0 < w/8, y0 < h/8); the party panel's portrait pixels (bottom 11..26, 3..18) found unchanged somewhere in the bottom-left quarter (idle, commands).
  - techs / items / targets: one touch hit per non-empty row / cell, each (bx, by) inside its DS row / cell; a `BUI_HIT_BACK`; the acting member's panel at the top left under Run.
  - help bar: the bar's text pixels (DS rows 170..188, x 36..220) found in the layer's top 1/6.
  - `BUI_NONE`: returns 0, layer all 0.
- [ ] **Step 2: Run** -> FAIL.
- [ ] **Step 3: Implement** the corners layout (spec "Drawing"): command buttons ~18 rows tall, 2-pixel gaps, 4-pixel margin from the layer's edges; list grid two columns along the bottom edge; copy only text-coloured pixels (white, black outline, yellow, greys) inside each source label rectangle, and portraits / ATB bars as rectangles.
- [ ] **Step 4: Run** -> `all passed`.
- [ ] **Step 5: Commit** `battle_ui: corners layer and hits`.

### Task 3: Shown in the game

**Files:** Modify `runtime/single_screen.c/.h`, `runtime/video.c/.h`, `runtime/display.c/.h`, `runtime/main.c`

**Interfaces:**
- Consumes: `battle_ui_compose`, `BuiHit`.
- Produces:
  - `int ss_battle_ui_wanted(void);` (atomic, set in `ss_compose` with `pad_wanted`).
  - `video_copy_frame` gains `uint32_t *bui_px, int *bui_on, int *bui_w, int *bui_h` (layer of the last presented frame); video.c keeps `BuiHit present_hits[32]`, `present_hit_n` under `present_lock`.
  - `int video_battle_tap(int lx, int ly, int *bx, int *by);` returns `BUI_HIT_*` or 0.
  - `display_frame` gains `const uint32_t *battle_ui, int bui_w, int bui_h`; texture slot 6 drawn after `draw_ui` over the picture's rect (not slid). `int display_battle_point(float wx, float wy, int *lx, int *ly);` window -> layer pixel.
  - Layer size: "Zoomed out text" Smaller: the picture's visible columns x rows; Original size: (columns * 192 / rows) x 192, drawn stretched to the picture's height (as `draw_ui` does).

- [ ] **Step 1: Capture before:** PC, Top screen layout, `EGG_VPAD=1`, `imp_ds.state`, `EGG_SHOTS`: window shots show the battle with no menu.
- [ ] **Step 2: Implement** the plumbing above; the layer built in video.c's present step only while `ss_battle_ui_wanted()`; `bui_on = 0` otherwise (and on a state load: `rt_threads_restart` clears it with the next present).
- [ ] **Step 3: Capture after:** window shots show Run, the help bar, the party panel bottom left and Attack / Tech / Item bottom right; zoom out 77% both text settings; stacked layout unchanged (no layer); fair scene unchanged; F7 (load state) mid-battle into the fair state: no layer from the first frame after (Review Focus 3).
- [ ] **Step 4: Commit** `One screen: DS-mode battle UI shown`.

### Task 4: Touch, Run and Back

**Files:** Modify `runtime/main.c`, `runtime/vpad.c` (no pad in these battles: unchanged check), `runtime/main.c` test touches

**Interfaces:**
- Consumes: `display_battle_point`, `video_battle_tap`.
- Produces: `EGG_TOUCH_POS` entries prefixed `b` (`b120,170`) are layer points while the battle UI is shown (tests).

- [ ] **Step 1: Write the test run:** `EGG_AUTOKEYS` TOUCH entries + `EGG_TOUCH_POS` layer points at the drawn Attack, then the first target cell: expect (captures) the target grid after the first tap, Crono's attack ("Miss!" or damage) after the second.
- [ ] **Step 2: Run** -> nothing happens (taps not wired).
- [ ] **Step 3: Implement** in the main loop: while the layer is on, a pressed tap maps through `display_battle_point` + `video_battle_tap`: TOUCH latches a DS touch at (bx, by) for `TAP_MS`; RUN holds `KEY_L | KEY_R` while pressed; BACK presses `KEY_B` for `TAP_MS`; no region: nothing (Review Focus 2). Taps outside the layer during these battles go nowhere.
- [ ] **Step 4: Run** the step 1 test, plus Tech -> Cyclone -> target, Item -> Potion -> Crono, Back from each list, Run held 3 s (the party flees): all as expected in captures; a window resized mid-battle (F2 / windowed resize) and a tap on a drawn button still hits it (Review Focus 5); a tap on empty battlefield sends no touch (log the DS touches, Review Focus 2).
- [ ] **Step 5: Commit** `One screen: DS-mode battles by touch`.

### Task 5: Uncaptured states, phones, docs

**Files:** Modify `runtime/battle_ui.c`, `tools/battle_ui_test.c`, `DESIGN.md`, memory `android-port.md`

- [ ] **Step 1: Capture** Combo techs (a state with two members: `CT_save_death_peak.state` or `CT_save_lavos_core.state` via `ds_mode_state.py`), two members ready, the tech tabs, an item used on the party; add each as a fixture and a failing test case; extend the states until they pass.
- [ ] **Step 2: Phones:** APK on the S24 and the J7, a DS-mode battle (state via `egg_env.txt`), fight by `adb shell input tap`; J7 fps with `EGG_LOG_FPS=1` >= 40; PC fps unchanged in the fair scene.
- [ ] **Step 3: Docs:** DESIGN.md section "One-screen DS-mode battles"; memory: step 4 done, step 5 next.
- [ ] **Step 4: Commit** `One screen: DS battle states completed; docs`.
