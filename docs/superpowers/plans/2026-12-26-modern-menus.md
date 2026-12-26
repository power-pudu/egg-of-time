# Modern menus Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace the field menu, the Bestiary and System Settings with the approved modern menus, drawn by the port itself, with nothing of the DS menu loaded or rendered while they are up.

**Architecture:** The game enters its menus through one function, main `0x0202edf8`, which loads overlays 12 and 18 and runs the menu scene. We wrap it: with Modern UI On it loads neither overlay and only waits for VBlank, carrying out the menu's requests (equip, use, swap, save) with the game's own routines in the main program. The host thread takes the input and draws the menu in one batch of quads from one texture. With Modern UI Off the original runs, untouched.

**Tech Stack:** C11, SDL3 (`SDL_RenderGeometry`), the recompiler's `wrap` hooks, `gfx_rom.c`, `gfx_font.c`, `system_menu.c`'s row API, CMake.

**Spec:** `build/menu-mockup.html` (the eight approved pages; source `build/menu-mockup-src/mock10.html`, checks `chk1.js` to `chk10.js`). It holds ROM art: never commit it. Its layout, colours, words and key handling are what each page must match.

## Global Constraints

- **Nothing of the DS menu runs:** while a modern page shows, overlays 12 and 18 are not loaded, no menu scene exists, `video_render_line` is not called, and the DS screens are neither composed nor uploaded.
- **Cost.** Today, measured 2026-12-26 on this PC (16:9, 120 fps window, share of one core, all threads): field 86-137 %, DS menu 56-63 % (display thread 42-48 %). The modern menu must take **at most 30 %** in the same run, the game thread at most 3 %. With no menu open the field costs what it did.
- Opening: first picture within 100 ms on the PC, 250 ms on a mid-tier phone; later openings within two frames.
- `Modern UI` (`modernui` in eggoftime.ini) is Off until Task 12 turns its default On. The old menus and the old System Settings stay in the code and show when it is Off.
- Game art, texts and tables are read from the player's ROM or RAM at run time. The repo gets only our own drawings: category icons, seven stat icons, cogs, the outlines that cut the portraits.
- Text is the game's big font, with font mods applied. New words go through `ui_text.c` in every language.
- Numbers and rules come from the game's routines whenever the main program has them; never a second formula.
- Every address has its Japanese twin through `GAME_ADDR(usa, japan)`.
- Save states: no new field in any saved structure.
- Flat solid colours, no fades, no pop or zoom when a value changes. All 8 Window Designs, contrast as `con.py` checks it (fills at least 35 CIELAB apart, text at least 3:1).
- No test touches the player's saves, states or ini: a scratch copy, started only through `run_hidden.py`.
- Local commits only; never push. Comments and docs never name other projects.

## Decisions this plan makes

1. **Which screens:** main menu, Equipment, Inventory, Techs, Party, Settings, Save and Bestiary. Shops, name entry, the age selector and the title's file list keep the game's screens.
2. **Layouts:** one modern menu fills the main window in every layout, two-screen ones too. A second window or display shows plain background meanwhile. In portrait the 4:3 shape is fitted to the width.
3. **Options left out of the mockup** (Game Mode, Status Bars, Shortcut Assignments) appear in Settings > Game only in two-screen layouts, where they do something.
4. **The menu's first-time help pages** (menu numbers 9 and 10) are not shown; their "seen" bits are left alone, so they still show the first time with Modern UI Off.
5. **Save states inside a modern menu** are written as if the menu were about to open: loading one opens the menu with everything done so far kept.

## Review Focus

- Save state, resume point or the phone going to the background while a menu is open: it must load back into the menu, never stop with "returned to the runtime" (Task 1, `state_roundtrip`).
- A button held while the menu opens or closes: it must not choose an entry or make the character act (Task 1, `held_keys`).
- An action asked twice before the game thread did the first (fast A presses on the last potion): one use, one potion (Task 6, `test_double_use`).
- The card failing to write: the page says so and the old file stays as the game leaves it (Task 10, `save_failure`).
- Parties of one or two, a story party change, long translated names, Japanese: no empty card, no cut number (Task 8 `forced_party`, Task 11 `languages`).

## File Structure

| File | Responsibility |
|---|---|
| `runtime/modern_menu.h`, `modern_menu.c` (new) | The door hook, the game-thread loop, snapshot and requests, open/close, input |
| `runtime/mm_rules.h`, `mm_rules.c` (new) | Pure rules on a snapshot: lists, sort, who can wear or use, cursor moves. No SDL, no game memory |
| `runtime/mm_draw.h`, `mm_draw.c` (new) | The atlas, the quad batch, text, panels, cursor, clockwork |
| `runtime/mm_art.inc` (new) | Our icons, cogs and outlines as data |
| `runtime/mm_pages.c` (new) | The seven game pages: layout, drawing, keys |
| `runtime/mm_settings.c` (new) | Settings: the port's rows through `sysmenu_*`, and the Game category |
| `tools/modern_menu_test.c` (new) | Tests of `mm_rules.c` and of the pages on made-up snapshots |
| `tools/recomp/overrides.txt`, `runtime/sched.c`, `display.c`, `main.c`, `state.c`, `gfx_font.c`, `system_menu.c`, `ui_text.c`, `CMakeLists.txt`, `DESIGN.md` | The seams, each named in its task |

## What the game gives us (USA addresses)

| Need | Where |
|---|---|
| Menu asked for | byte `0x0207321c`: 0 main, 1 Equipment, 2 Inventory, 3 Techs, 4 Bestiary, 5 Settings, 6 Party (story change: byte `0x0207321d` is 0), 7 and 8 Save; 0xb to 0xd name entry, shop, ages |
| Game data `G` | `0x02072088`; character `c` at `0x02072914 + 0x60*c`; bag `G + 0xb2c`, 347 pairs of u16 item, u8 count |
| Party place to character | `0x0202a834(G, place)` (bit 0x80: nobody); write a place `0x0202a700(config, place, value)`, config `*(0x020708d4)` |
| Wear weapon, helmet, armor, accessory | `0x0202b478`, `0x0202b508`, `0x0202b4c0`, `0x0202b550` `(G, c, item)`: each also works the stats out. Match each to its slot by the item kinds in ov012 `0x0213e9bc` |
| Stats without wearing | `0x0202b5e8(G, c, item, out[0x10], slot)` |
| Add, take an item | `0x0202c278`, `0x0202c3bc` `(G, item, count, 0)` |
| Sort a kind | `0x0202c454(G, kind)` |
| Saving allowed | `0x0203f3ac()` |
| Play time brought up to date | `0x0202c95c(G)` |
| Menu sound | `0x020445f0(effect)`: 0 cursor, 1 refused |
| Wait for VBlank | `0x02008fa4()` |
| Only in ov012, so written again in C | menu healing `0x02133c40`; item effects `0x021339ac`, `0x021338fc`, applied by `0x02146968`; the save order `0x021471a4` |

Text numbers, item, tech and Bestiary tables: the constants in `mock4.py` to `mock10.py`, all checked against the game.

---

### Task 1: The door, the setting and the loop

**Files:** Create `runtime/modern_menu.h`, `runtime/modern_menu.c`. Modify `overrides.txt`, `sched.c:353`, `state.c` (`rt_state_poll`), `display.c` (setting, drawing), `main.c` (keys), `CMakeLists.txt`. Create `tools/mm_addresses.py`.

**Interfaces — Produces:**
```c
void rt_mm_door(CPU *cpu);          /* main 0x0202edf8, wrap */
int  mm_is_open(void);              /* any thread: a modern page covers the window */
uint32_t mm_input(uint32_t keys);   /* host: takes this frame's keys, returns what the game gets */
void mm_close(void);                /* host: leave the menu */
typedef enum { MM_REQ_NONE, MM_REQ_EQUIP, MM_REQ_PREVIEW, MM_REQ_USE, MM_REQ_TECH, MM_REQ_SWAP,
               MM_REQ_SORT, MM_REQ_CONFIG, MM_REQ_SAVE, MM_REQ_OLD_PAGE, MM_REQ_CLOSE } MmReqKind;
typedef struct MmReq { MmReqKind kind; int a, b, c; } MmReq;
int  mm_request(MmReq r);           /* host: 0 while one is pending */
int  mm_result(int *value, uint8_t preview[16]); /* host: 1 once, when the last request is done; MM_REQ_PREVIEW's stats */
extern uint32_t rt_state_menu_pc;   /* state.c: save requests wait while this is set */
```

- [ ] **Step 1: Addresses.** Write `tools/mm_addresses.py`: for each USA address in the table above, find the Japanese one by the function's instructions with literals and branch targets masked, and print `GAME_ADDR` pairs. Exactly one match each, or it exits with an error. Run it; expected: every line has a pair.
- [ ] **Step 2: Setting.** `[SET_MODERN_UI] = {"modernui", "Modern UI", 2, 0, onoff_names, onoff_labels}`, in the General section. `EGG_MODERN_UI=1` forces it On for tests.
- [ ] **Step 3: Hook.** Add `main 0202edf8 rt_ct_menu_door wrap jp=<from step 1>` and implement it as `rt_mm_door`. Setting Off, or a number other than 0 to 8: `rt_call_wrapped(cpu, "main", GAME_ADDR(...))`. Else: copy the entry registers, open, and loop: one request, then the VBlank wait by `rt_call_game`. On `MM_REQ_CLOSE` restore the registers and return.
- [ ] **Step 4: States.** At the top of each loop turn, with the entry registers put back, set `cpu->poll_pc` to the door's address, clear `rt_state_menu_pc`, call `rt_state_poll(cpu)`, set it again. `rt_state_poll` leaves save requests pending while it is set; loads and reboots go through, and close the menu.
- [ ] **Step 5: No DS picture.** In `sched.c` skip `video_render_line` while `mm_is_open()`; keep every interrupt and line event. In `display.c`, when open, skip composing and uploading the screens, the minimap and the battle UI, and clear the window to the design's background.
- [ ] **Step 6: Keys.** `main.c` passes keys through `mm_input` before `sysmenu_input`. While open the game gets none; a key held at opening does nothing until released, and one held at closing reaches the game only after its release (as `sysmenu_input` does it). B closes.
- [ ] **Step 7: Test.** In the hidden copy with `EGG_MODERN_UI=1`: X opens a plain screen, B returns to the field, ten times. Log on open: overlays 12 and 18 `resident 0 0`, and lines rendered while open: `0`. `held_keys`: X held 2 s opens once. `state_roundtrip`: save state in the menu, load it: menu open; B: field walks. Same with a resume point. Music keeps playing and play time counts.
- [ ] **Step 8: Test Off.** With the setting Off, captures of the old menu are equal to those of the commit before.
- [ ] **Step 9: Commit** `Modern menus: the game's menus can be left out for our own`

### Task 2: Drawing

**Files:** Create `runtime/mm_draw.h`, `mm_draw.c`, `mm_art.inc`. Modify `gfx_font.c/.h`, `display.c`.

**Interfaces — Produces:** (units: DS pixels on a stage 360 high, 640 wide at 16:9, 480 at 4:3)
```c
typedef struct MmRect { float x, y, w, h; } MmRect;
int  mmd_begin(SDL_Renderer *ren, int win_w, int win_h, int design); /* stage width */
void mmd_fill(MmRect r, uint32_t color);
void mmd_panel(MmRect r, int lit);
int  mmd_art(int art, int frame, float x, float y, float scale, int dim);
float mmd_text(const uint8_t *msg, float x, float y, float max_w, uint32_t color); /* the game's text */
float mmd_label(const char *utf8, float x, float y, float max_w, uint32_t color);  /* the port's */
void mmd_cursor(float x, float y);
void mmd_clock(int running);
void mmd_end(void);     /* one SDL_RenderGeometry call */
void mmd_drop(void);    /* mods, font size, window scale or device changed */
/* gfx_font.c, any thread: glyph g of the big font as the font mods draw it, `scale` pixels to one */
int gfxfont_menu_glyph(int g, int scale, uint8_t *coverage, int stride, int *w, int *advance);
```

- [ ] **Step 1: Atlas.** One 2048x2048 texture, filled as things are first needed: portraits, sprites and icons at 1x, glyphs at the window's whole scale rounded up, plus a white pixel for fills. Two pixels of space around each. When full, drop it and start again.
- [ ] **Step 2: Batch.** Fixed arrays for 4096 quads, no allocation in a frame. The whole menu is rebuilt each frame: no cached page, so nothing can go stale.
- [ ] **Step 3: Art.** Paths, cells and palettes as in `art.py` and `beastart.py`. Convert the seven outlines (`cov0.png` to `cov6.png`) to run lengths in `mm_art.inc` with a small script in `tools/ui/`; a graphics mod's picture is cut by the same outline.
- [ ] **Step 4: Colours.** The mockup's per-design table, as an array of 8 in `mm_draw.c`. Design from bits 0-2 of `0x02072909`.
- [ ] **Step 5: Clockwork.** Cogs and hands are four textures drawn as turned quads. Place, sizes and tick timing are `mock10.html`'s `#cogs`, `tick()`, `small` and `clock`. Hands start at the play time. `running` is 0 in rooms `0x1d0`, `0x1d1`, `0x1d9`; look at room `0x054` in the game and add it only if it is The End of Time.
- [ ] **Step 6: Test.** `EGG_MM_DEMO=1` draws every icon, the font and the clock. Captures at 1920x1080, 1440x1080, 1280x720 and 2400x1080 in the 8 designs: no bleeding edges, no jagged portraits, sharp text. `con.py` on them passes. A font mod changes the letters.
- [ ] **Step 7: Cost.** `EGG_LOG_FPS` also logs the menu's build time: at most 0.3 ms a frame here.
- [ ] **Step 8: Commit** `Modern menus: drawing from one texture`

### Task 3: Main Menu

**Files:** Create `runtime/mm_pages.c`, `mm_rules.h`, `mm_rules.c`, `tools/modern_menu_test.c`. Modify `modern_menu.c`, `CMakeLists.txt`.

**Interfaces — Produces:**
```c
typedef struct MmChar { uint8_t id, level, learned, stats[9]; uint16_t hp, hp_max, mp, mp_max, gear[4];
                        uint32_t exp, exp_next; uint16_t tp_next; uint8_t name[16]; } MmChar;
typedef struct MmBag { uint16_t item; uint8_t count; } MmBag;
typedef struct MmData { MmChar ch[7]; uint8_t place[7]; int members; MmBag bag[347]; uint32_t gold, seconds;
                        uint16_t location, chapter; uint8_t config[16], keys[4], can_save, start_page, forced; } MmData;
void mm_snapshot(CPU *cpu, MmData *out); /* game thread: at opening and after each request */
typedef struct MmPage { void (*enter)(void); void (*key)(uint32_t pressed, uint32_t repeat); void (*draw)(void); } MmPage;
void mm_go(int page);
```

- [ ] **Step 1: Tests first:** `test_main_wrap` (down from the last entry is the first), `test_save_dimmed` (`can_save` 0: Save refuses with sound 1), `test_members` (1, 2, 3 and 7 members give that many cards).
- [ ] **Step 2: Snapshot.** Copied under a lock by the game thread; the host only ever reads its copy, never game memory.
- [ ] **Step 3: Page** as `mock10.html` draws it, entries, footer words and animations included. X or B leaves.
- [ ] **Step 4: Old pages for now.** An entry not built yet sends `MM_REQ_OLD_PAGE`: write its number to `0x0207321c`, `mm_is_open()` 0, call the wrapped original, take a new snapshot, show ours again.
- [ ] **Step 5: Verify** against the mockup, side by side, 16:9 and 4:3; every old page opens and returns; numbers match the old menu for three saves.
- [ ] **Step 6: Commit** `Modern menus: Main Menu`

### Task 4: Settings

**Files:** Create `runtime/mm_settings.c`. Modify `system_menu.c`, `touch_menu.c`, `display.c`, `ui_text.c`.

**Interfaces — Consumes:** `sysmenu_rows`, `sysmenu_row`, `sysmenu_press`, `sysmenu_pick`, `sysmenu_question`, `sysmenu_answer`. **Produces:** `void mm_settings_draw(void); void mm_settings_key(uint32_t pressed, uint32_t repeat);`

- [ ] **Step 1:** The categories left, rows right, for every row kind of `SmRow`. All changes go through the `sysmenu_*` calls, so both designs keep the same rows and rules.
- [ ] **Step 2:** The "Game" category: values from `MmData.config`, changed by `MM_REQ_CONFIG`, which writes the bits that ov012 `0x021342ec` writes (list its stores first and copy the masks into the code). The window design changes at once. The port's old Game section is titled General in both designs.
- [ ] **Step 3:** Opened from the title, the pause and F1 there is no door: it draws the same way over the stopped picture. "Game" is left out where no game is loaded (the title).
- [ ] **Step 4:** Battle Gauges' footer lines: Type A "Name, HP, MP, ATB bar.", Type B "HP, MP, name, ATB bar.", Type C "Name, HP, max HP, MP."
- [ ] **Step 5: Verify:** each game setting changed in ours reads the same in the old menu and back; `touch_menu_test` still passes; turning Modern UI Off inside the page closes to the old design; login fields, capture of buttons and Yes/No questions work.
- [ ] **Step 6: Commit** `Modern menus: Settings`

**Tasks 5 to 10 share these files.** Modify `mm_pages.c` (the page), `mm_rules.c/.h` (its rules), `modern_menu.c` (its requests), `tools/modern_menu_test.c` (its tests). Run the tests with `cmake --build build --target modern_menu_test` and then `build/modern_menu_test`: each new test fails before its step and all pass after it. Each task ends its page's use of `MM_REQ_OLD_PAGE`, and its page is compared with the mockup at 16:9 and 4:3.

### Task 5: Equipment

**Interfaces — Produces:** `int mmr_wearable(const MmData *d, int c, int slot, uint16_t *items, int max);` `MM_REQ_EQUIP` and `MM_REQ_PREVIEW` take a = character, b = slot, c = item (0: take off).

- [ ] **Step 1: Tests first:** `test_wearable_order` against the order ov012 `0x0213e5d0` makes (kind, then number of the item, its rule at `0x0213e7ec`), `test_wearable_empty`, `test_locked_member`.
- [ ] **Step 2:** Equip on the game thread: the slot's routine, the old piece to the bag, the new one out of it, in the order of `0x0213e9bc`.
- [ ] **Step 3:** The preview is `0x0202b5e8` on the game thread (`MM_REQ_PREVIEW`), asked when the cursor rests on a piece; the arrows show when it answers, a frame later.
- [ ] **Step 4: Verify:** the same ten changes made in the old and the new menu leave `G` byte for byte equal (save state compare), for all seven members, Ayla too.
- [ ] **Step 5: Commit** `Modern menus: Equipment`

### Task 6: Inventory

**Interfaces — Produces:** `int mmr_items(const MmData *d, int tab, MmBag *out, int max);` `int mmr_item_target(uint16_t item); /* 0 none, 1 one member, 2 the party */`

- [ ] **Step 1: Tests first:** `test_tabs` (six, each item in one), `test_targets` for every consumable, `test_double_use` (a second request while one is pending is refused; the count drops by one).
- [ ] **Step 2:** Port `0x021339ac`, `0x021338fc` and the "would do nothing" check of `0x02146780` into `mm_use_item(CPU *, uint16_t item, int place)`, game thread, random numbers from `0x0202e778` as there. An item that would do nothing is kept and sounds 1.
- [ ] **Step 3:** SELECT sorts with `0x0202c454`.
- [ ] **Step 4: Verify:** from one state, every consumable used in both menus gives equal `G` (random items: the frame counter `0x027ffc3c` set equal first). Only visible rows are drawn.
- [ ] **Step 5: Commit** `Modern menus: Inventory`

### Task 7: Techs

**Interfaces — Produces:** `int mmr_techs(const MmData *d, int c, int group, uint8_t *ids, int max);` `int mmr_tech_usable(const MmData *d, int c, int id);`

- [ ] **Step 1: Tests first:** `test_usable` (only Aura, Cure, both Cure II, Cure Beam, Heal Beam, Slurp, Heal, Kiss; learned, in the three, enough MP), `test_no_dual_tab`, `test_half_and_quarter_mp` (Silver and Gold Stud).
- [ ] **Step 2:** Port `0x02133c40` and the way `0x0214e850` pays the MP into `mm_use_tech(CPU *, int c, int id, int place)`.
- [ ] **Step 3: Verify** equal `G` in both menus for the nine, one and all targets; captures against the mockup.
- [ ] **Step 4: Commit** `Modern menus: Techs`

### Task 8: Party

**Interfaces — Produces:** `void mmr_swap(uint8_t place[7], int a, int b); int mmr_swap_ok(const MmData *d, int a, int b);`

- [ ] **Step 1:** Read ov012 `0x02140610` and `0x02141ccc`: members the story holds in the party (flag `0xeff - id`), and what `0x0207321d` = 0 forbids. Write both rules as a comment above `mmr_swap_ok`.
- [ ] **Step 2: Tests:** `test_swap`, `test_held_member`, `test_forced_party`, `test_two_members`.
- [ ] **Step 3:** Swap by `0x0202a700` on the game thread; the combo boxes preview from the snapshot.
- [ ] **Step 4: Verify** (`forced_party`): a story change on a real save opens our Party page and the scene goes on; the followers in the field are the new ones after closing.
- [ ] **Step 5: Commit** `Modern menus: Party`

### Task 9: Bestiary

- [ ] **Step 1: Tests:** `test_percentage` (163 of 246 is 67 %), `test_jump_12`, `test_immune_199` (shows "---").
- [ ] **Step 2:** The 246 records come from overlay 18's file in the ROM, unpacked once as `discord_presence.c`'s `read_table` does with overlay 12; the overlay is never loaded into the game.
- [ ] **Step 3:** One enemy picture at a time goes into the atlas, when its row has been chosen for 80 ms, so holding Down reads none.
- [ ] **Step 4: Verify** 20 enemies against the old screen; opening within two frames.
- [ ] **Step 5: Commit** `Modern menus: Bestiary`

### Task 10: Save

- [ ] **Step 1:** Port the order of `0x021471a4` into `mm_save_step(CPU *, int slot)`, run once a frame until done:
  1. `*(0x020708dc)+0x1f = slot`; play time `0x0202c95c(G)`; save count `0x0202c8d8(G)`.
  2. Buffers of 0x2800 and 0x7d8 bytes by `0x02023cf4`; filled by `0x0202cca0(G, a)` and `0x0202d76c(G, b)`; if bit 1 of `0x02074599` is set, `0x0202da74(G, a)`.
  3. Card object (built by `0x020455cc`, freed by `0x02045608`; take it from the game's heap): `0x020451ac(card, slot, a)`, then `0x020451f4(card, 1)` each frame until it ends; then the same with slot 4 and `b`.
  4. The read-back `0x02045490`, `0x0202d7a0`, `0x0202db28`, the writes at `0x02148220` to `0x02148290`, and both buffers freed (`0x02023d9c`).

  Before writing it, disassemble `0x021471a4` whole and note each branch in the comment above the function: which slot indexes the card table uses, and which branch is for saving after the ending (menu 8).
- [ ] **Step 2:** File list from `0x02045354` (its result 0: good; else shown as the game does). No first when overwriting, Yes first for an empty file.
- [ ] **Step 3:** No save state is taken from step 1 to the end of step 4.
- [ ] **Step 4: Verify** with a scratch .sav: from the same state, saving in the old and the new menu gives equal files but for time and checksum; the file loads from the title; all three slots; menus 7 and 8. `save_failure`: with writing refused by a test switch in `card.c`, the page shows the game's own message and the old file still loads.
- [ ] **Step 5: Commit** `Modern menus: Save`

### Task 11: Touch, layouts and languages

- [ ] **Step 1:** Each drawn row, tab, card and button records its `MmRect`; `int mm_touch(float x, float y, int phase)` chooses on press and acts on release, drags lists as `BuiScroll` does, and ignores a press begun before the menu opened. Phone Back is B.
- [ ] **Step 2:** The Android pad keeps its place beside the stage; portrait fits 4:3 to the width; two-screen layouts and second displays as decided above.
- [ ] **Step 3: Verify** `languages`: English, French, Japanese, and Steam's longest (German) plus Korean and Chinese, on every page: no text outside its box, no missing letter. Glyph tables regenerated from `tools/font/fonts`.
- [ ] **Step 4: Verify** on the S24 (`--release test` APK, `egg_env.txt` deleted after): touch on every page, rotation, background and return.
- [ ] **Step 5: Commit** `Modern menus: touch and languages`

### Task 12: Prove it and turn it on

- [ ] **Step 1: Cost.** The run the baseline came from (field 7 s, X, menu 8 s, per-thread share of a core), three times each, old and new. Pass: menu at most 30 %, game thread at most 3 %, field unchanged within the runs' spread. On the S24: 60 fps in the menu.
- [ ] **Step 2: Matrix.** Every page at 60 and 120 fps, zoom off and 77, 16:9 and 4:3, 8 designs, USA and Japanese ROMs, one-screen and stacked. Fast forward on.
- [ ] **Step 3: Long run.** 500 random keys in the menu, 20 times, by `EGG_AUTOKEYS`: no crash, then a save that loads.
- [ ] **Step 4:** Default On; a line in `README.md`; a "Modern menus" part in `DESIGN.md` (door, loop, states, drawing, addresses). An existing ini without `modernui` gets On.
- [ ] **Step 5: Commit** `Modern UI on by default`
