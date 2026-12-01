# System Settings steel screen Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** On Android, System Settings opens as a touch screen in the game's steel look (sections left, rows right), driving the same menu logic the PC's key menu uses.

**Architecture:** system_menu.c keeps owning all menu state and actions; its key handling is split so a press can be applied to any row, and a small row API exposes pages, rows, titles, values and questions. A new runtime/touch_menu.c lays out, draws and hit-tests the steel screen on the battle UI's layer (display.c's bui_px, slot 6; the two never show together) and turns touches into model calls. main.c routes touches to it while the menu is open.

**Tech Stack:** C11, SDL3, the runtime's ui_panel / ui_font, CMake; PC tests by pcrun.sh, phones by adb.

**Spec:** docs/superpowers/specs/2026-11-30-steel-system-settings-design.md

## Global Constraints

- Android only by default; PC keeps the key menu; `EGG_TOUCH_MENU=1` turns the steel screen on for PC tests.
- No new settings, no eggoftime.ini change, no portrait layout.
- Logic lives once: touch_menu.c never changes a setting or page by itself, only through system_menu.c calls.
- Look: ui_panel's UI_BAR / UI_BUTTON / UI_BUTTON_LIT, UI_TEAL frame on the chosen row, ui_font letters, dark striped backdrop (rows 16/24/24 grey as sysmenu_draw).
- Layer: battle_ui_size(cw, ch, SETTING(SET_ZOOM_UI)) sized, i.e. window-shaped, 192 rows tall at zoom-UI.
- Rows 24 layer pixels tall; a row's choice list opens when it has more than 5 choices.
- Costs nothing while closed; J7 ≥40 fps while open; PC never slower.
- Comments and docs follow the repo's style (plain prose, what and why); never mention other projects.
- Back up eggoftime.ini before each run (pcrun.sh does); restore phones' egg_env.txt.

## Review Focus

- The menu closing under the screen (the game moves on, F1, Quit) while a choice list or question is open: reopening must start clean (Task 3 test `expect_reset_on_close`).
- The finger that opened the menu (vpad menu button) still down when the screen appears: its release must not tap a row (Task 4 test: press begun before open is ignored).
- A window resize or turn while open: layout recomputed from w, h every compose (Task 3 test `expect_layout_sizes` at 340x192 and 256x192).
- Long or translated labels wider than the row: cut with ".." (Task 3 test `expect_labels_fit`).
- Typing, then Back or a tap elsewhere: typing ends and the keyboard hides (Task 5 PC run checks `display_text_input(0)` logged).

---

### Task 1: Row API in system_menu.c (key menu unchanged)

**Files:**
- Modify: `runtime/system_menu.c` (input() at 301-424; row_title/row_value at 514-547; cheevos rows 201-299)
- Modify: `runtime/system_menu.h`

**Interfaces:**
- Produces (system_menu.h):
  ```c
  enum { SM_PAGE_SETTINGS, SM_PAGE_STEAM, SM_PAGE_CHEATS, SM_PAGE_CONTROLS, SM_PAGE_ACHIEVEMENTS };
  enum { SM_ROW_CHOICE, SM_ROW_SWITCH, SM_ROW_ACTION, SM_ROW_FIELD, SM_ROW_HEADING, SM_ROW_ACHIEVEMENT, SM_ROW_BINDING };
  typedef struct SmRow {
      int kind;                 /* SM_ROW_* */
      const char *title, *value, *description; /* ui_text'd; value "" when none */
      int count, current;       /* a choice's or switch's (display_setting_count/get); else 0 */
      int lit;                  /* the menu's cursor is on it */
  } SmRow;
  int sysmenu_page(void);                          /* the page shown */
  void sysmenu_go(int page);                       /* to that page, as A on its row (SM_PAGE_SETTINGS: back) */
  int sysmenu_rows(int *rows, int max);            /* the page's row ids, in order (settings/steam/cheats: ROW ids; controls: 0..ROW_RESET, the pad cell as id | 0x100; achievements: ch entries) */
  SmRow sysmenu_row(int row, int value_w);         /* value fitted to value_w pixels */
  void sysmenu_press(int row, uint32_t keys);      /* the cursor put on row, then keys (KEY_A/LEFT/RIGHT/B) pressed once, as from a pad */
  void sysmenu_pick(int row, int value);           /* a choice set to value (display_setting_set path, language question included) */
  int sysmenu_question(const char **lines, int max, int *yes); /* an open question's lines (0: none); yes: Yes chosen */
  void sysmenu_answer(int yes);                    /* answers it (A with yes, else B) */
  int sysmenu_section_of(int row);                 /* the steel screen's section of a settings row (SM_SEC_*) */
  ```
  plus `enum { SM_SEC_GAME, SM_SEC_SCREENS, SM_SEC_PICTURE, SM_SEC_SOUND, SM_SEC_PAD, SM_SEC_STEAM, SM_SEC_CHEATS, SM_SEC_CONTROLS, SM_SEC_ACHIEVEMENTS, SM_SEC_TOOLS, SM_SEC_COUNT };` and `const char *sysmenu_section_title(int sec);`

- [ ] **Step 1: Record the key menu's pictures before the change.** Build HEAD, run pcrun.sh on `m3/ds.state` (pre-battle field) with `EGG_AUTOKEYS` opening the menu (`MENU`) then Down×3, Right, Down×10, A on Cheats, Right, B, A on Achievements, B, A on Controls, B, Down to Quit, A (asks), B; shots every 400 ms into `<SP>/menu_before`.
Expected: one PNG per step showing the menu.

- [ ] **Step 2: Split input().** Move everything after the `act` computation into `static void apply(uint32_t act, uint32_t keys, int left)`; input() calls it. Add the row API above, each a thin wrapper: `sysmenu_press` sets the page's cursor (cursor / ctl_cursor+ctl_pad / ch_cursor) to row, then `apply(keys, 0, 0)`; `sysmenu_row` reuses row_title, row_value, field_value, descriptions, cheevos_footer; `sysmenu_section_of` is a table next to `descriptions` (rows as the spec's Sections table; anything not listed: SM_SEC_GAME); `sysmenu_question` covers confirm (its three line sets in sysmenu_draw), quit_asked ("Quit to title?", "Deletes the resume point.") and reset_asked ("Reset all Egg of Time achievements?").

- [ ] **Step 3: Same pictures after.** Rebuild, rerun Step 1's run into `<SP>/menu_after`, compare every PNG pixel for pixel.
Expected: identical (python PIL `ImageChops.difference(a, b).getbbox() is None` for each pair).

- [ ] **Step 4: Commit**
```bash
git add runtime/system_menu.c runtime/system_menu.h
git commit -m "System Settings: row API for a second screen; key menu unchanged"
```

### Task 2: touch_menu.c layout and hit-testing (pure, unit-tested)

**Files:**
- Create: `runtime/touch_menu.c`, `runtime/touch_menu.h`
- Create: `tools/touch_menu_test.c` (stubs the Task 1 API with a fixed fake menu)
- Modify: `CMakeLists.txt` (runtime source; `touch_menu_test` EXCLUDE_FROM_ALL target like battle_ui_test, linking touch_menu.c, battle_ui.c (BuiScroll), ui_panel.c, ui_font.c)

**Interfaces:**
- Consumes: Task 1's API; `BuiScroll`, `battle_ui_scroll`, `BUI_DRAG_START` (battle_ui.h).
- Produces (touch_menu.h):
  ```c
  typedef struct TmLayout { int w, h; UiRect back, sections[SM_SEC_COUNT], list; int rows_shown; } TmLayout;
  void tmenu_layout(int w, int h, TmLayout *l);
  enum { TM_HIT_NONE, TM_HIT_BACK, TM_HIT_SECTION, TM_HIT_ROW, TM_HIT_LEFT, TM_HIT_RIGHT, TM_HIT_CHOICE, TM_HIT_YES, TM_HIT_NO };
  typedef struct TmHit { int what, index; } TmHit;  /* index: section, row id, or choice value */
  TmHit tmenu_hit(int x, int y);           /* against the last tmenu_compose */
  int tmenu_compose(uint32_t *layer, int w, int h); /* draws the open menu; 1 if drawn; 0 when closed */
  int tmenu_wanted(void);                  /* Android, or EGG_TOUCH_MENU=1 */
  ```

- [ ] **Step 1: Write the failing tests** in tools/touch_menu_test.c:
  - `expect_layout_sizes`: for (340,192) and (256,192): back and all shown sections inside x < w*0.32, list from there to w-4, `rows_shown == (192-list.y-4)/24`, nothing overlaps.
  - `expect_row_hits`: fake page of 12 rows; tap the centre of row 2 → `{TM_HIT_ROW, id2}`; tap the ◀ box of a choice row → TM_HIT_LEFT; ▶ → TM_HIT_RIGHT; the Back box → TM_HIT_BACK.
  - `expect_scroll_limits`: after a drag of 1000 rows down the offset equals `12*24 - rows_shown*24`; up, 0.
  - `expect_choice_list`: a row with 24 choices tapped on its value → list open; a tap on choice 7 → `{TM_HIT_CHOICE, 7}`; a row with 4 choices tapped on its value → TM_HIT_RIGHT (steps).
  - `expect_question`: fake question open → only TM_HIT_YES / TM_HIT_NO / TM_HIT_NONE returned.
  - `expect_labels_fit`: a 60-character title draws inside its row (no pixel written past the row's right edge).
  - `expect_reset_on_close`: choice list open, fake menu closed, reopened → no list open, offset 0.

- [ ] **Step 2: Run to see it fail.**
Run: `cmake --build build --target touch_menu_test` then `build/touch_menu_test.exe`
Expected: build fails (touch_menu.h missing).

- [ ] **Step 3: Implement touch_menu.c** layout, compose (backdrop, Back, sections lit by `sysmenu_section_of(cursor row)` or the page, rows per SmRow kind: choice `◀ value ▶` framed box, switch On/Off toggle, action value + ›, field framed text, heading centred, achievement two rows tall with badge as sysmenu's), choice list panel, question dialog with Yes/No, footer with the lit row's description when it did not fit), hit table filled while composing, drag/fling through BuiScroll. Choice list threshold: count > 5.

- [ ] **Step 4: Run the tests.**
Expected: `touch_menu: all passed`; `build/battle_ui_test.exe <SP>/fx` still `battle_ui: all passed`.

- [ ] **Step 5: Commit**
```bash
git add runtime/touch_menu.c runtime/touch_menu.h tools/touch_menu_test.c CMakeLists.txt
git commit -m "touch_menu: the steel System Settings screen's layout, drawing and hits"
```

### Task 3: Shown and touched in the game

**Files:**
- Modify: `runtime/display.c` (battle_ui_frame 1291-1305: when `sysmenu_is_open() && tmenu_wanted()` compose tmenu into bui_px instead; display_battle_tap's window→layer mapping shared as `int display_layer_point_from_window(float wx, float wy, int *lx, int *ly)`)
- Modify: `runtime/display.h`
- Modify: `runtime/main.c` (touch block 657-722; sysmenu_draw at 765; event loop 561)

**Interfaces:**
- Consumes: Tasks 1-2.
- Produces: `void tmenu_finger(int down, int lx, float ly, uint64_t ms)` (touch_menu.h): press/drag/release on the layer; a release that moved less than BUI_DRAG_START is a tap acted on by tmenu_hit → model calls: SECTION → `sysmenu_go` or cursor to the section's first row; ROW on a switch → `sysmenu_press(row, KEY_RIGHT)`; ROW on an action/field → `sysmenu_press(row, KEY_A)`; LEFT/RIGHT → `sysmenu_press(row, KEY_LEFT/KEY_RIGHT)`; CHOICE → `sysmenu_pick`; YES/NO → `sysmenu_answer`; BACK → `sysmenu_press(cursor, KEY_B)`.

- [ ] **Step 1: Wire it.** main.c: while `sysmenu_is_open() && tmenu_wanted()`: skip sysmenu_draw into main_px (the main screen shows the game, the layer covers it); feed `tmenu_finger` with the layer point (test taps: EGG_TOUCH_POS "b<x>,<y>" points as the battle UI's); no touch reaches the game or the virtual pad; a press that began before the menu opened is ignored until released; SDL_SCANCODE_AC_BACK = KEY_B for the menu; L/R pressed move to the previous/next shown section. display.c composes and uploads the layer only when the menu's state or the scroll changed (a counter tmenu bumps), else reuses the uploaded texture.

- [ ] **Step 2: PC run.** `EGG_TOUCH_MENU=1` (add to pcrun.sh env pass-through) on ds.state: `MENU`, then taps: section Picture, Frame skip's ▶, V-Sync switch, Shader value (list opens if >5 shaders, else steps), Back; section Cheats, Infinite MP; Tools, Dump graphics (question) → No; Back closes.
Expected: shots show each change; eggoftime.ini after the run equals the backup (pcrun restores; the log shows `frameskip`, `vsync` written during the run).

- [ ] **Step 3: Key run.** Same build, no EGG_TOUCH_MENU: Task 1's Step 1 run → pictures identical to `menu_after`.

- [ ] **Step 4: Commit**
```bash
git add runtime/display.c runtime/display.h runtime/main.c
git commit -m "System Settings: the steel screen on Android, by touch"
```

### Task 4: Text fields and the keyboard

**Files:**
- Modify: `runtime/touch_menu.c`, `runtime/system_menu.c` (`int sysmenu_typing(void)`; `void sysmenu_stop_typing(void)`: typing_end for a tap elsewhere)

- [ ] **Step 1:** A tap on the Name or Password field → `sysmenu_press(row, KEY_A)` (typing starts, display_text_input(1) shows the Android keyboard); the field shows its text with "_" (field_value); a tap anywhere else or Back → typing ends (`sysmenu_stop_typing()`); the list scrolls so the field stays above the keyboard's half of the window while typing (offset so the field's row is in the top half).
- [ ] **Step 2: PC run** with EGG_TOUCH_MENU=1: Achievements, tap Name, `EGG_AUTOKEYS` typing is not available, so check by log: `text input on` then a tap on the list → `text input off` (add rt_log lines to display_text_input).
Expected: both log lines, in order; no login attempted.
- [ ] **Step 3: Commit** `git commit -m "System Settings steel screen: text fields open the keyboard"`

### Task 5: Phones, frame skip check, docs

- [ ] **Step 1: J7 and S24.** Build the APK, install (`--user 0` on the S24). On each: open the menu from the pause (pad menu button on via egg_env test ini? use the game's pause + SELECT tap), change Frame skip, toggle a switch, open the Shader/Language choice list, Achievements name field → keyboard shows (screencap), Back ×n closes. J7: `EGG_LOG_FPS=1`, fps while open ≥40.
- [ ] **Step 2: Frame skip and the battle lists.** J7 with frame skip Auto: frogdown run (j7frog.sh) → Dual tab rows correct.
- [ ] **Step 3: Docs.** DESIGN.md: System Settings section gets the steel screen (model API, sections, touch, keyboard); memory android-port.md: step 5 done.
- [ ] **Step 4: Restore phones** (egg_env.txt backups; S24 ini deleted if created), commit DESIGN.md.
