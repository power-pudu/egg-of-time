# Android Layouts (Portrait, dual-screen devices) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A Portrait layout on Android (both screens stacked upright, the pad below) and the bottom screen on a second display when an Android device has one.

**Architecture:** Portrait is a fourth `SET_LAYOUT` value drawn as Stacked but pinned to the window's top; Java turns the activity upright. A second display is a Java `Presentation` whose surface native code draws with its own EGL/GLES2 context on its own thread; `display.c` hands it the bottom screen (Color, HD art, letters, Filter) each new frame and treats it as the PC's second window does.

**Tech Stack:** C11, SDL3, Android NDK (EGL, GLESv2, ANativeWindow, JNI), Java (SDLActivity).

**Spec:** `docs/superpowers/specs/2026-12-01-android-layouts-design.md`

## Global Constraints

- J7 (32-bit, Android 8.1) holds at least 40 game fps in every layout and with a second display on; report game and drawn fps (EGG_LOG_FPS). Check the S24 (arm64, Android 16) too.
- No cost without a second display: no thread, context or buffer of the second display unless Android reports a presentation display.
- The PC never gets slower; PC layouts and the PC second window unchanged; Portrait is not offered off Android (an ini with `layout = portrait` reads as Stacked).
- SDL's GL context stays on the display thread; the second display's EGL context lives only on its own thread.
- The display thread never waits on the second display (latest frame wins, frames skipped when it falls behind).
- Shaders do not apply on the second display; Filter (Pixel, Smooth, LCD), Color, HD art and HD letters do.
- Fix by general cause; never mention inspiring projects in code; phone env files (`egg_env.txt`) backed up and restored around tests; the S24 gets no eggoftime.ini (delete one you create); never distribute ROM-derived pixels.

## Review Focus

1. The app sent to the background and back with a second display on (surface destroyed, then recreated): drawing resumes, no crash, no leaked context.
2. A second display connected mid-game while Portrait is chosen: the app turns to landscape with the top screen alone; removed again: back to Portrait.
3. Layout changed to Portrait from System Settings (touch screen open): after the rotation the menu is still drawn full width and its touches land on what they show.
4. A rotation (or window resize) mid-battle in Portrait: bottom-screen touches and pad touches map to the new size on the first touch after it.
5. Swap screens (F-key / autokey SWAP) with a second display on: ignored (the bottom screen stays on the second display), nothing drawn twice or lost.

---

## File Structure

- Create `runtime/screen_fit.c` / `.h`: pure geometry (no SDL calls beyond types): the Portrait picture rectangle, aspect fit, point mapping. Unit-tested.
- Create `runtime/second_display.c` / `.h`: Android-only body (stubs elsewhere): the JNI entry points, the EGL thread, the frame buffer, the touch state.
- Create `tools/layout_test.c`: tests for screen_fit.c and the pad's portrait layout (`vpad_lay_out`).
- Modify `runtime/display.c` / `.h`: `LAYOUT_PORTRAIT`, `dest_rect` for Portrait, the second display as "the other screen elsewhere", the hand-over each frame.
- Modify `runtime/vpad.c` / `.h`: the strip layout.
- Modify `runtime/single_screen.c`: `pad_wanted` in Portrait and with a second display.
- Modify `runtime/main.c`: orientation hint, second-display touches into the DS touch path.
- Modify `runtime/android_files.c` / `.h`: `android_set_portrait`.
- Modify `android/java/org/eggoftime/EggActivity.java`: `setPortrait`, the display listener and `Presentation`.
- Modify `CMakeLists.txt`: new sources; `EGL GLESv2` linked on Android; `layout_test` target (EXCLUDE_FROM_ALL).
- Modify `DESIGN.md`.

---

### Task 1: Geometry (screen_fit.c) with its test

**Files:**
- Create: `runtime/screen_fit.c`, `runtime/screen_fit.h`, `tools/layout_test.c`
- Modify: `CMakeLists.txt` (screen_fit.c in the runtime sources; target `layout_test` EXCLUDE_FROM_ALL building tools/layout_test.c + runtime/screen_fit.c against SDL3)

**Interfaces:**
- Produces:
  - `SDL_FRect fit_portrait(float ww, float wh, int integer)`: the 256 x 384 picture in a ww x wh window: full width at the top when `wh >= ww * 1.5`, else as tall as the window, centred across; `integer` (Pixel filter) floors the scale to a whole number when it is at least 1, centred across, still at the top.
  - `SDL_FRect fit_aspect(float ww, float wh, float cw, float ch, int integer)`: cw x ch aspect-fit, centred both ways (the second display).
  - `int fit_point(SDL_FRect r, float cw, float ch, float x, float y, int *px, int *py)`: 1 and the content pixel when (x, y) is inside r.

- [ ] **Step 1: Write the failing tests** in `tools/layout_test.c` (CHECK macro as in tools/touch_menu_test.c):
  - `expect_portrait_tall`: `fit_portrait(1080, 2340, 0)` → `{0, 0, 1080, 1620}`.
  - `expect_portrait_short`: `fit_portrait(1600, 2000, 0)` → `h == 2000`, `w == 2000 * 256 / 384`, `x == (1600 - w) / 2`, `y == 0`.
  - `expect_portrait_integer`: `fit_portrait(1080, 2340, 1)` → `w == 1024` (scale 4), `h == 1536`, `x == 28`, `y == 0`.
  - `expect_aspect`: `fit_aspect(1920, 1080, 256, 192, 0)` → `{240, 0, 1440, 1080}`.
  - `expect_point`: in `{240, 0, 1440, 1080}`, `(240, 0)` → `(0, 0)`; `(1679.9, 1079.9)` → `(255, 191)`; `(239, 500)` → returns 0.
- [ ] **Step 2: Run** `cmake --build build --target layout_test && build/layout_test.exe`. Expected: build FAIL (screen_fit.h missing).
- [ ] **Step 3: Implement** `runtime/screen_fit.c`.
- [ ] **Step 4: Run** the same. Expected: `layout: all passed`.
- [ ] **Step 5: Commit** `screen_fit: Portrait and aspect-fit geometry, tested`.

### Task 2: The Portrait layout

**Files:**
- Modify: `runtime/display.c`, `runtime/display.h`, `runtime/android_files.c`, `runtime/android_files.h`, `runtime/main.c`, `android/java/org/eggoftime/EggActivity.java`

**Interfaces:**
- Consumes: `fit_portrait` (Task 1).
- Produces:
  - `LAYOUT_PORTRAIT` (after `LAYOUT_SIDE`; name `"portrait"`, label `"Portrait"`).
  - `int display_portrait(void)`: Portrait is what the main window shows (Android, chosen, no second display); atomic, any thread.
  - `float display_pad_strip(void)`: the window y (render pixels) where the strip below the screens starts; -1 when not Portrait.
  - `void android_set_portrait(int on)` (android_files.c; nothing off Android) calling `EggActivity.setPortrait(boolean)`, which runs `setRequestedOrientation(SCREEN_ORIENTATION_SENSOR_PORTRAIT or SENSOR_LANDSCAPE)` on the UI thread.

- [ ] **Step 1: Write the failing check**: a PC run with `layout = portrait` in the test ini (`LAYOUT=portrait` in pcrun.sh) logs the layout used: add a test expectation that the log shows `layout: stacked` (the line is added in Step 3, logged once at start and on change: `rt_log("layout: %s", layout_names[...])`).
- [ ] **Step 2: Run** `LAYOUT=portrait EGG_TOUCH_MENU=1 bash pcrun.sh <ds.state> <out> 4600 500 "3000:MENU:100"`. Expected: no `layout: stacked` line (FAIL).
- [ ] **Step 3: Implement**:
  - the enum value, names, labels; off Android the Layout choice steps (System Settings and F2) skip it and a loaded value reads as Stacked;
  - `content_size` and `screen_slot`: as Stacked; `dest_rect`: `fit_portrait(ww, wh, pixel_integer)` for Portrait;
  - `display_portrait`, `display_pad_strip` (dest's bottom);
  - orientation: at start and on every `SET_LAYOUT` change (and, Task 4, when a second display comes or goes): `SDL_SetHint(SDL_HINT_ORIENTATIONS, portrait ? "Portrait PortraitUpsideDown" : "LandscapeLeft LandscapeRight")` then `android_set_portrait(portrait)`; main.c's start-up hint stays the landscape default;
  - the `layout:` log line.
- [ ] **Step 4: Run** Step 2 again. Expected: `layout: stacked`; `build/touch_menu_test.exe`, `build/battle_ui_test.exe <fx>`, `build/layout_test.exe` pass; key-menu regression (`menu_same.py` against `menu_before`, menu frames identical by content).
- [ ] **Step 5: Phone check (J7, S24)**: choose Layout > Portrait in System Settings: the app turns upright, the two screens fill the width at the top, the menu stays drawn full width over the top screen and its taps land (Review Focus 3); the game's menus answer bottom-screen taps; Layout back to Top: landscape again. J7: fps in the fair state in Portrait (at least 40 game fps). Screenshots kept in the scratchpad.
- [ ] **Step 6: Commit** `Layout Portrait on Android: both screens upright`.

### Task 3: The pad in the Portrait strip

**Files:**
- Modify: `runtime/vpad.c`, `runtime/vpad.h`, `runtime/single_screen.c`, `tools/layout_test.c`, `CMakeLists.txt` (layout_test also builds vpad.c with stubs)

**Interfaces:**
- Consumes: `display_portrait`, `display_pad_strip` (Task 2).
- Produces:
  - `void vpad_lay_out(float w, float h, float u, float strip_y)` (was static `lay_out`): `strip_y < 0` lays out over the picture as today; else in the strip from `strip_y` to `h`: the stick zone its left half, A/B/X/Y its right, L/R its top corners, SELECT/START its bottom centre, the extra buttons its top centre; a strip shorter than the pad needs moves the pad up over the picture (never off the window).
  - `int vpad_shape(int b, SDL_FRect *r)` (tests): button b's box, 0 when not shown.
  - `pad_wanted` = `(ss_main_alone() || display_portrait() || display_second_display()) && play && (!battle || classic)` (`display_second_display` is Task 4's; until then declare it returning 0).

- [ ] **Step 1: Write the failing tests** in `tools/layout_test.c` (stub `display_setting_get` returning 0, i.e. no extra buttons, and 1 for one run with all four):
  - `expect_strip_inside`: `vpad_lay_out(1080, 2340, 152, 1620)`: every shown button's box inside `y >= 1620`, `y + h <= 2340`, `x >= 0`, `x + w <= 1080`.
  - `expect_strip_no_overlap`: no two shown boxes overlap (with the extras on too).
  - `expect_strip_short`: `vpad_lay_out(1080, 1700, 152, 1620)`: every box inside the window; A's box above `1700`.
  - `expect_landscape_unchanged`: `vpad_lay_out(2340, 1080, 152, -1)`: boxes as today's `lay_out` (A at `(w - 2u + 1.05u, h - 2u)`).
- [ ] **Step 2: Run** `cmake --build build --target layout_test && build/layout_test.exe`. Expected: build FAIL (`vpad_lay_out` undefined).
- [ ] **Step 3: Implement** the strip layout, `vpad_draw` passing `display_pad_strip()`, the stick's zone limited to the strip's left half in Portrait (a touch elsewhere above it is the bottom screen's), and `pad_wanted`.
- [ ] **Step 4: Run** the tests. Expected: `layout: all passed`; touch_menu_test, battle_ui_test pass; PC one-screen pad run (`EGG_VPAD=1`, field state) shows the pad as before (window shots identical by content to a run on the previous commit).
- [ ] **Step 5: Phone check (J7, S24)**: Portrait in the field: pad in the strip, walking and A work; a game menu: no pad, bottom screen taps; a DS-mode battle: no pad, bottom-screen battle by touch; a Classic battle: pad. Rotate mid-battle (Layout back and forth) and touch at once (Review Focus 4). J7 fps in the fair state with the pad (at least 40).
- [ ] **Step 6: Commit** `Portrait: the pad in the strip below the screens`.

### Task 4: The second display: surface, thread, picture

**Files:**
- Create: `runtime/second_display.c`, `runtime/second_display.h`
- Modify: `android/java/org/eggoftime/EggActivity.java`, `runtime/display.c`, `runtime/display.h`, `CMakeLists.txt` (second_display.c in the sources; `EGL GLESv2` in Android's `target_link_libraries`)

**Interfaces:**
- Consumes: `fit_aspect` (Task 1); `LAYOUT_PORTRAIT`, orientation calls (Task 2).
- Produces:
  - Java: `DisplayManager.DisplayListener` registered in `onCreate`, unregistered in `onDestroy`; the first `DISPLAY_CATEGORY_PRESENTATION` display gets a `Presentation` with a `SurfaceView`; `static native void nativeSecondSurface(Surface s)` (null when destroyed or the display removed).
  - C (Android body, stubs elsewhere):
    - `JNIEXPORT void JNICALL Java_org_eggoftime_EggActivity_nativeSecondSurface(JNIEnv *, jclass, jobject)`.
    - `int second_display_on(void)`: a surface is held (atomic).
    - `void second_display_submit(const uint32_t *px, int w, int h, int linear)`: copies into the back buffer under a mutex, marks it new, signals; never waits for the drawing thread.
  - `int display_second_display(void)` (display.c): `second_display_on()`; while on, `view_layout(&primary)` gives `LAYOUT_TOP`, `display_setting_shown(SET_LAYOUT)` 0, `ss_set_enabled(0)`, the bottom screen counted as seen (`video_set_bottom_shown`), the orientation landscape; on the change back, the Layout setting returns (orientation included) and `ss_set_enabled(1)`.
  - The thread: created on a surface, joined and its EGL context, surface and textures freed on null; draws only when a new frame is marked; `fit_aspect` with black bars; Pixel: nearest, others linear. Movies: the display thread submits black while a movie plays.
  - Swap screens is ignored while a second display is on (Review Focus 5).

- [ ] **Step 1: Write the failing test**: in `tools/layout_test.c`, `expect_second_display_off`: with the PC stubs, `second_display_on() == 0` and `second_display_submit` callable without effect (links `second_display.c`). Expected now: build FAIL (no such file).
- [ ] **Step 2: Run** `cmake --build build --target layout_test`. Expected: FAIL.
- [ ] **Step 3: Implement** Java, second_display.c, the display.c integration (submit `screens[1]` plainly here; HD and Color are Task 6).
- [ ] **Step 4: Run** layout_test, touch_menu_test, battle_ui_test, key-menu regression, a PC second-window run (Settings > Second screen window On, both windows shot) unchanged. Expected: all pass.
- [ ] **Step 5: Phone check (J7 then S24)**, with Developer options > Simulate secondary displays (e.g. 1280x720): the bottom screen shows on the overlay display; the main display shows the top screen alone with the pad; Layout row hidden. Turn the overlay off mid-game: back to the Layout setting. Choose Portrait, then turn the overlay on: landscape, top alone; off: Portrait again (Review Focus 2). Home then back (Review Focus 1). With the overlay off: J7 fps unchanged from Task 3's; with it on: at least 40.
- [ ] **Step 6: Commit** `Android: the bottom screen on a second display`.

### Task 5: Touches on the second display

**Files:**
- Modify: `android/java/org/eggoftime/EggActivity.java`, `runtime/second_display.c`, `runtime/second_display.h`, `runtime/main.c`, `tools/layout_test.c`

**Interfaces:**
- Consumes: `fit_point`, `fit_aspect` (Task 1); the thread's picture rectangle (Task 4).
- Produces:
  - Java: the `SurfaceView`'s `OnTouchListener` → `static native void nativeSecondTouch(int down, float x, float y)` (first pointer; down 0 on UP/CANCEL).
  - `int second_display_touch(int *x, int *y)`: 1 while a finger is down inside the picture, with the 256 x 192 point (mapped by `fit_point` on the rectangle last drawn; atomic).
  - main.c: when the main window has no touch for the DS this frame and `second_display_touch` gives one, it is the DS touch (`rt_touch_x/y/down`), as `display_touch`'s are.

- [ ] **Step 1: Write the failing test**: `expect_second_touch_maps` in layout_test.c calling a pure helper `int sd_map_touch(SDL_FRect pic, float x, float y, int *px, int *py)` exported by second_display.c (all platforms): `pic {240,0,1440,1080}`, `(960, 540)` → `(128, 96)`; `(100, 540)` → 0. Expected: build FAIL.
- [ ] **Step 2: Run** layout_test. Expected: FAIL.
- [ ] **Step 3: Implement**.
- [ ] **Step 4: Run** layout_test, touch_menu_test, battle_ui_test. Expected: pass.
- [ ] **Step 5: Phone check (J7)** with the overlay display: a game menu answered by taps on the overlay; a DS-mode battle played by taps there; the pad on the main display still works at the same time.
- [ ] **Step 6: Commit** `Second display: its touches reach the DS touch screen`.

### Task 6: Color, HD art, letters and filters on the second display

**Files:**
- Modify: `runtime/display.c`, `runtime/second_display.c`, `runtime/second_display.h`

**Interfaces:**
- Consumes: `second_display_submit` (Task 4); display.c's `color_corrected`, `hd_source`-style sources, `hd_part`, `compose_hd`, `scale2x`.
- Produces:
  - `void second_display_submit(const uint32_t *px, int w, int h, int linear, const uint32_t *hd, int k, SDL_Rect hd_rect, int lcd)` (replaces Task 4's): base picture (Color applied; Smooth: the scale2x x2 picture), the HD layer at scale k over `hd_rect` (premultiplied, drawn over the base, linear) when Mods or TrueType letters give one, `lcd` drawing the LCD grid over the picture.
  - k: the scale the main window's letters use (the value last passed to `gfxfont_view_scale`), so letters on the second display are those already drawn.
  - The HD and Smooth work run on the display thread only while a second display is on.

- [ ] **Step 1: Write the failing check**: a J7/S24 screenshot of a game menu on the overlay display with Font: HD on (or a Steam translation's TrueType letters) shows pixel letters (the Task 4 path). Expected now: pixel letters (FAIL).
- [ ] **Step 2: Implement** the submit with Color, HD, Smooth and LCD.
- [ ] **Step 3: Run** layout_test, touch_menu_test, battle_ui_test, key-menu regression. Expected: pass.
- [ ] **Step 4: Phone check**: the same menu with HD letters on the overlay display; each Filter (Pixel, Smooth, LCD) and Color (one non-Original choice) looks as on the main display. J7 with the overlay on, HD letters and Smooth: at least 40 game fps.
- [ ] **Step 5: Commit** `Second display: Color, HD art, letters and filters`.

### Task 7: Docs

**Files:**
- Modify: `DESIGN.md` (Layout: Portrait; the second display), memory `android-port.md` (step 6 done, what was checked)

- [ ] **Step 1: Write** the DESIGN.md paragraphs next to the Layout and Second screen window ones, and the System Settings touch paragraph's note on Portrait.
- [ ] **Step 2: Run** the whole suite: layout_test, touch_menu_test, battle_ui_test, key-menu regression. Expected: pass.
- [ ] **Step 3: Commit** `Docs: Portrait and the second display`.
