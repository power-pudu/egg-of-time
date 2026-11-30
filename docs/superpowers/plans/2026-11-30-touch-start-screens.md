# Touchable start-up screens Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The screens before the game draw their choices as wide, touchable buttons in System Settings' look, picked by a tap or click as well as by keys.

**Architecture:** System Settings' panel drawing moves to a small shared file; `game_build_choose` draws each choice as a button and hit-tests taps (mouse button events, which Android makes from taps) through a new display.c mapping from window to a shown screen's DS pixels. The ROM screens become choice screens. A test hook feeds taps from `EGG_AUTOKEYS` TOUCH entries.

**Tech Stack:** C11, SDL3; Git Bash test scripts; adb for the phones.

**Spec:** docs/superpowers/specs/2026-11-30-touch-start-screens-design.md

## Global Constraints

- Buttons about 200 x 24 DS pixels, stacked, in System Settings' BUTTON / BUTTON_LIT look with the teal frame on the highlighted one.
- A tap picks a button at once; Up/Down and A on keys or a gamepad still work; B picks the cancel choice.
- ROM screens: "Choose ROM" and "Quit"; no Quit on Android.
- One code path on every platform. New strings in all 9 UI languages, with their glyphs (fonts in the session scratchpad `fonts_dl/`; tools/font).
- PC play never slower; J7 40 fps floor (these screens run before the game: no effect expected, still checked once).
- Tests that run the game use a scratch ROM copy passed as argv[1]; never build/rom's files. Phone data: back up `CT.sav` before wiping.

## Review Focus

- A tap that lands between buttons or on the text: nothing happens (no pick, no crash).
- A tap on a screen in a layout where the start-up screen is not the one under the finger (two-screen layouts: the blank bottom screen): ignored.
- Keys held when a screen opens (A from the previous screen) still do not pick on the next one; a finger held from the previous screen does not either (a pick needs a new press).
- Text long enough to fill 7 lines with three buttons: buttons stay on screen (wrap limit lowered as needed).
- Window resized or the filter changed while a screen is open: taps still map to the buttons drawn.

---

### Task 1: Window to screen mapping

**Files:**
- Modify: `runtime/display.c`, `runtime/display.h`

**Interfaces:**
- Produces: `int display_screen_point(float wx, float wy, int screen, int *x, int *y);` (screen 0 top / main, 1 bottom; 0 if the point is not on that screen as shown) and `int display_window_point(int screen, int x, int y, float *wx, float *wy);` (the inverse, for test logs). `display_touch` becomes `display_screen_point(..., 1, ...)`.

- [ ] **Step 1:** Implement both by generalising `display_touch` (same view choice, `screen_slot`, `dest_rect`, `SDL_RenderCoordinatesFromWindow` / `SDL_RenderCoordinatesToWindow`).
- [ ] **Step 2:** Build; run the PC suite's touch check: `EGG_LOAD_STATE=<fair> EGG_AUTOKEYS=...` unchanged behaviour is covered by Task 3's test; here: build has no warnings. Expected: clean build.
- [ ] **Step 3: Commit** `Display: map a window point to a shown screen's pixels, and back`.

### Task 2: Shared panel drawing

**Files:**
- Create: `runtime/ui_panel.c`, `runtime/ui_panel.h`
- Modify: `runtime/system_menu.c`, `CMakeLists.txt`

**Interfaces:**
- Produces: `typedef struct UiRect { int x, y, w, h; } UiRect;`, `typedef struct UiStyle ...;`, `extern const UiStyle UI_BAR, UI_BUTTON, UI_BUTTON_LIT;`, `void ui_panel(uint32_t *s, UiRect r, const UiStyle *st);`, `void ui_frame(uint32_t *s, UiRect r, uint32_t color);`, `#define UI_TEAL ...` (the colour system_menu.c frames with). All on a SCREEN_W-wide buffer.

- [ ] **Step 1: Capture before:** System Settings opened over the fair state (scratch ROM, windowed captures as save-state-testing describes), `shot_*.bmp` kept.
- [ ] **Step 2:** Move the code; system_menu.c uses the shared names.
- [ ] **Step 3: Capture after** the same way. Expected: the shots identical byte for byte (`cmp`).
- [ ] **Step 4: Commit** `UI: System Settings' panels in a shared file`.

### Task 3: Buttons and taps on the choice screens

**Files:**
- Modify: `runtime/game_build.c`, `runtime/game_build.h`, `runtime/main.c`
- Test: `<workspace>/test_tap.sh`

**Interfaces:**
- Consumes: Task 1, Task 2.
- Produces: `void game_build_test_touch(int (*fn)(Uint64 now, int *x, int *y));` (main.c registers its EGG_AUTOKEYS TOUCH / EGG_TOUCH_POS reader, factored out of the main loop into `static int auto_touch(Uint64 now, int *x, int *y)`, used by both). `game_build_choose` keeps its signature. Its log line gains each button's window centre: `choose: <text> (at N ms) buttons: x,y x,y ...`.

- [ ] **Step 1: Write the failing test** `test_tap.sh`: scratch ROM; run 1 writes a resume state (fair state, Esc held); run 2 starts with no keys for 8 s and its log gives the question's buttons; run 3 taps (TOUCH with EGG_TOUCH_POS at the DS-pixel centre of button 2, "Go to the title screen") then, on the warning, the centre of "Delete and continue". Assert the log shows `resume: deleted` and the file is gone. Positions in DS pixels come from a second log field `ds x,y` per button.
- [ ] **Step 2: Run it.** Expected: FAIL (taps do nothing).
- [ ] **Step 3: Implement:** buttons (Global Constraints sizes), drawn after the wrapped text, highlighted one lit and framed; a tap (SDL_EVENT_MOUSE_BUTTON_DOWN mapped with `display_screen_point(..., 0, ...)`, or the test hook's touch starting) inside a button picks it; a finger or button already down when the screen opens picks nothing until lifted. Text wrap limit leaves room for the buttons.
- [ ] **Step 4: Run it**, and the earlier key-driven checks (resume question by A, Down/A/Down/A). Expected: PASS.
- [ ] **Step 5: Look:** capture the resume question and the storage-style three-button screen (PC); buttons within the screen, text not overlapping.
- [ ] **Step 6: Commit** `Start-up screens: choices as touchable buttons`.

### Task 4: ROM screens as choice screens

**Files:**
- Modify: `runtime/game_build.c`, `runtime/ui_text.c`, `runtime/ui_font_ja.inc`, `runtime/ui_font_cjk.inc`

- [ ] **Step 1:** "No ROM chosen" and the wrong-ROM screen use `game_build_choose` with "Choose ROM" and (not on Android) "Quit"; their texts go through `ui_text` with the 9 languages (new rows), glyphs regenerated with tools/font from `fonts_dl/`.
- [ ] **Step 2: Check on the S24:** move the hidden/shared `rom/CT.nds` aside (test phone files only, restored after), start, cancel the system picker: the "No ROM chosen" screen shows the button; `adb shell input tap` at its logged window centre opens the picker again. Expected: log shows the picker reopened.
- [ ] **Step 3: Commit** `Start-up screens: the ROM screens with buttons`.

### Task 5: Phones and wrap-up

- [ ] **Step 1:** On the S24 and the J7: storage screen (access reset, as before) tapped with `adb shell input tap` at the logged centres: "Not now", then the note's OK; the game starts from the hidden folder. Resume question: tap "Resume where you left off" after a HOME + force-stop. Expected: both pass; screenshots look right.
- [ ] **Step 2:** J7 fair fps once (40 floor), PC 60 fps check.
- [ ] **Step 3:** DESIGN.md (the start-up screens), memory (touch step 1 done). Commit `Docs: touchable start-up screens`.
