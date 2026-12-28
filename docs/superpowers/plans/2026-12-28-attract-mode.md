# SNES attract mode Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The title plays the SNES demo, from the game's own rooms, when left alone or on Y.

**Architecture:** One new unit, `runtime/attract.c`, holds the demo's flag. The front end leaves as New Game does, then the
unit sets the demo's room, step and party in RAM. It leaves by the port's reboot, which comes up at the title. The three
special events the demo asks for (race, card, Black Omen) are caught where the game runs special events, main `0x0202eda4`.

**Tech Stack:** C11, SDL3, the recompiler's `wrap` hooks, the modern menus' drawing (`mm_draw.c`), `gfx_rom.c`, CMake.

**Spec:** `docs/superpowers/specs/2026-12-28-attract-mode-design.md`

## Global Constraints

- Every change to a scene is inside `if (attract_running())`. With the demo off, no scene of the story differs by a pixel.
- The race is the game's own race scene. Never draw one: if it resists, stop and ask the user.
- Nothing of the player's changes: `.sav`, states, resume state, settings, achievements.
- Outside the demo the cost is one flag test per hook.
- Art and text come from the player's files at run time; none in the repository.
- Every address has its Japanese twin: `GAME_ADDR(usa, japan)`, `jp=` in `overrides.txt`. RAM is +0x20; look functions up by code.
- No new field in any saved structure. The demo's flag is a plain static, never in a state.
- New words go through `ui_text.c` in every language.
- Tests run on a scratch copy, hidden (`go.sh`). Never the player's files in `build/`. Local commits only.
- Comments and docs never name other projects.

## Known addresses (USA)

| What | Where |
|---|---|
| Scene to run next: 0 world map, 1 field, 2 special event, 0xFF front end | `0x020708ec` |
| After the front end, r0 its choice; 0 is New Game's reset of the game's RAM | main `0x0202fc30` |
| Location id | `0x020720a0` |
| Event flags `$7F0000` | `*(0x0207b50c)` |
| Special event number: 0x60 race, 0x61 card, 0x63 Black Omen | `0x0207b450` |
| Runs a special event (loads overlay 11) | main `0x0202eda4` |
| Special event factory: low digit 0 and 1 are the race, 3 the fall into Lavos | ov011 `0x0213e290` |
| Race scene, its mode at +0x4d40 (0 full, 1 without the display) | ov011 `0x0213ec90`, vtable `0x02148574` |
| Runs a missing SNES routine in the race and room 0x6B | ov011 `0x02133624` |
| Party, stats | `0x020728fc`, `0x0207291c` |

## Review Focus

- A button held or pressed as the demo starts (Y itself, A): it must not end the demo at once, and the button that ends it
  must not choose an entry on the title (Task 1, `held_y`).
- Quitting, or the phone going to the background, during the demo: the next start offers the earlier resume state, untouched
  (Task 2, `resume_kept`).
- System Settings or a second window opened during the demo: it ends first, and the settings then open over the title
  (Task 2, `settings_key`).
- New Game right after the demo: Crono alone, level 1, no demo flags (Task 1, `new_game_after`).
- Someone leaves the title alone for an hour: movie and demo keep alternating, memory does not grow (Task 7, `loop`).

---

### Task 1: The demo starts, plays its working scenes and returns to the title

**Files:** Create `runtime/attract.c`, `runtime/attract.h`, `tools/attract_test.c`. Modify `CMakeLists.txt`,
`tools/recomp/overrides.txt`, `runtime/patches.c`, `runtime/mm_title.c`, `runtime/mm_pages.c`, `runtime/ui_text.c`,
`runtime/main.c`, `runtime/sched.c` (its VBlank hook, beside `la_frame`).

**Interfaces — produces:**
- `void attract_ask(void)` any thread: the front end's next leave starts the demo.
- `int attract_running(void)` any thread.
- `void attract_leave(void)` any thread: ends it.
- `void attract_frame(void)` game thread, each VBlank.
- `int attract_step(int arrival, int step)` pure: the step the hub must play, or -1 when the demo is over.
- `rt_ct_scene_next(CPU *)`: main `0x0202fc30`, `wrap`. `rt_ct_special_event(CPU *)`: main `0x0202eda4`, `wrap`.
- `EGG_ATTRACT=<hex step>`: starts the demo at power-on at that step, for tests.

- [ ] **Step 1: Write `tools/attract_test.c`**

  ```c
  /* The hub is reached again after each group. Its own scripts leave step 1 as it is, so the second arrival moves on. */
  assert(attract_step(0, 0x01) == 0x01);
  assert(attract_step(1, 0x01) == 0x2C);
  assert(attract_step(1, 0x38) == 0x38);
  assert(attract_step(3, 0x50) == 0x50);
  assert(attract_step(5, 0x58) == -1);
  assert(attract_step(2, 0x00) == -1); /* a button, by the scripts' own check */
  ```

- [ ] **Step 2: Add the target as `resume_test` is added, build it.** Expected: link error, `attract_step` missing.
- [ ] **Step 3: Write `attract_step`; run the test.** Expected: exit 0.
- [ ] **Step 4: The way in.** `rt_ct_intro` returns 7 (leave) in place of playing the movie when the demo is asked for. In
  `rt_ct_front_end`, R[0] is then 0 (New Game). `rt_ct_scene_next` calls the game's function, then writes: location 0x1B1,
  step 1 at flags+0x62, 4 at flags+0x57, the party (Step 5), and raises the flag.
- [ ] **Step 5: The party.** All seven join by the game's own join routine, found from the event command that adds a member
  (0xD0), at level and equipment as they join; then HP 800/800 and MP 80/80 each. Names stay the ones New Game sets.
- [ ] **Step 6: The way out.** `attract_frame` calls `attract_step` when the location becomes 0x1B1, writes the step back,
  and ends the demo at -1 or at location 0. `attract_leave` sets `rt_state_request = RT_STATE_REBOOT`; the front end's next
  entry then goes from the save check to the title (state 3): no logos, no movie.
- [ ] **Step 7: Input.** In `main.c`, while the demo runs, `rt_keys` is 0 and touches are dropped; a new key or touch, not
  one held since before, calls `attract_leave`, and stays held for the title.
- [ ] **Step 8: Y on the title.** In `title_key`, phase MENU: `KEY_Y` plays the cursor sound, `attract_ask()`,
  `leave(TO_MOVIE, 0)`. `ui_foot_key` learns "X" and "Y" (label and touch key). `title_menu` draws
  `ui_foot_key("Y", "Attract mode", ...)` left of Accept. The new words in every language of `ui_text.c`.
- [ ] **Step 9: Until their tasks,** `rt_ct_special_event` returns at once for 0x60, 0x61 and 0x63 while the demo runs, and
  `attract_step` skips 0x48 (room 0x6B).
- [ ] **Step 10: Runs, in parallel.** From Y at 60 fps; from the 30 s idle; `held_y`; `new_game_after`. Expected: log line
  `attract: over` after the 1000 A.D. map, no `fatal`, the title's menu shown; New Game shows Crono's room, party of one.
- [ ] **Step 11: Commit** `Attract mode: the SNES demo's scenes from the title`.

### Task 2: The player's data is out of reach

**Files:** Modify `runtime/cheevos.c`, `runtime/local_achievements.c`, `runtime/discord_presence.c`, `runtime/state.c`,
`runtime/resume.c`, `runtime/main.c`, `runtime/cheats.c`.

**Interfaces — consumes:** `attract_running()`, `attract_leave()`.

- [ ] **Step 1: Write the check** `data_kept`: hash every file of the scratch copy, run the whole demo with keys for quick
  save, quick load and fast forward pressed, hash again. Run it. Expected: FAIL, the local achievements file differs.
- [ ] **Step 2: Return early while it runs:** `cheevos_frame`, `la_frame`, `dp_frame` (the title stays posted),
  `resume_write`, `resume_tick`'s minute, the cheats' hooks. `rt_state_poll` drops every request but the reboot.
- [ ] **Step 3: The settings key** ends the demo and opens System Settings once the title is up (`settings_key`).
- [ ] **Step 4: Run** `data_kept`, `resume_kept`, `settings_key` in parallel. Expected: equal hashes; the resume question
  shown at the next start; the settings open over the title.
- [ ] **Step 5: Commit** `Attract mode: saves, achievements and Discord left alone`.

### Task 3: The dark scenes

**Files:** Modify `runtime/attract.c`.

- [ ] **Step 1: Find the cause.** In one run through the hub and one straight into 0xA5, log each frame both screens' master
  brightness, blend registers and the event VM's brightness target (commands 0xF0 0x0212ee31, 0xF2 0x0212eead). The first
  value that differs on entry names the cause. Write it in `DESIGN.md`.
- [ ] **Step 2: Put that value right** as the hub sends the player to a room, in `attract_frame`. One fix, no room list.
- [ ] **Step 3: Run** steps 2C, 38 and 4A in parallel. Expected: 0xA5, 0xE6 and 0x87 lit within 1 s, as when entered directly.
- [ ] **Step 4: Commit** `Attract mode: the scenes after the hub are lit`.

### Task 4: The credit cards

**Files:** Modify `runtime/attract.c`, `runtime/main.c` (draws it where the modern menus are drawn), `tools/attract_test.c`.

**Interfaces — produces:** `typedef struct AttractLine { int x, y, small; char text[33]; } AttractLine;`
`int attract_card(const uint8_t *file, size_t size, int card, AttractLine out[], int max)`: its lines, 0 if the file is not as expected.
`void attract_draw(SDL_Renderer *ren, const SDL_Rect *area)`.

- [ ] **Step 1: Test on the player's file** (path as argument): five cards; card 0's small lines are two and its first is
  `PRODUCER`; every x is within 0-255, every y within 0-223; a file cut at 0x4260 gives 0. Expected: FAIL.
- [ ] **Step 2: Write `attract_card`** from the pointers and positions that precede the text at 0x4250. Run. Expected: pass.
- [ ] **Step 3: Show it.** `rt_ct_special_event` on 0x61 waits VBlanks with the card up: fade in, hold, fade out, timed on
  the SNES recording. Black window, 256x224 fitted to its height, the game's big font for names and its small one for
  headings. `mmd_begin` draws it in either UI Style.
- [ ] **Step 4: Run** the whole demo; compare the five cards with the recording. Expected: same order, text, places.
- [ ] **Step 5: Commit** `Attract mode: the staff credit cards`.

### Task 5: The race

**Files:** Modify `runtime/attract.c`, `tools/recomp/overrides.txt`.

- [ ] **Step 1: Find the story's number.** Enter Lab 32's race on a scratch save, log `0x0207b450` and the race's mode.
- [ ] **Step 2: Start it.** On 0x60, write the story's number in place of it, then call the game's function: the crash
  comes from the number's high digit choosing routine 0x424D, which only the SNES has.
- [ ] **Step 3: Drive it.** A fixed list of {frame, keys} given as `rt_keys` while the race runs: accelerate, a boost, two
  lane changes, as in the recording. It ends after the recording's length: the scene is left as its own finish leaves it,
  back to the hub at step 0x40.
- [ ] **Step 4: Hide its display** (laps, meter): mode 1 if it still shows both bikes, else its own show flags.
- [ ] **Step 5: Run** step 39 at 60 and 120 fps, and the story's race before and after. Expected: race, then card, then
  0x6B's place; the story's frames equal by hash.
- [ ] **Step 6: If any step fails for a reason in the scene itself,** stop, report what it needs, ask the user.
- [ ] **Step 7: Commit** `Attract mode: the bike race`.

### Task 6: The Black Omen

**Files:** Create `runtime/attract_omen.c`. Modify `runtime/attract.c`, `runtime/attract.h`, `CMakeLists.txt`.

**Interfaces — produces:** `int omen_load(void)` (0 if the room's art is missing: the scene is skipped);
`void omen_draw(float seconds)`; `void omen_free(void)`.

- [ ] **Step 1: See the art.** Dump the DS tileset 23 with palette 33 through `gfx_rom.c` to the scratch folder. Expected: the
  ship, planet and moon that the Steam sheet has. If not, stop and ask the user.
- [ ] **Step 2: `omen_load`** builds three textures once, on the display thread: planet, ship, moon. From the Steam sheet when
  linked, else the DS tiles.
- [ ] **Step 3: `omen_draw`** is a function of time only, so it is smooth at any rate: planet as a floor in perspective
  (one `SDL_RenderGeometry` grid of 32 rows), turning; the ship rising; the moon above. Places and speeds from the recording.
- [ ] **Step 4: Step 0x48 is played again:** the hub's GO to 0x6B is replaced by this scene, then step 0x4A.
- [ ] **Step 5: Run** at 16:9, 4:3, Zoom out 77, 60 and 120 fps, Steam linked and not. Expected: the floor reaches every
  edge; `EGG_LOG_FPS` no slower than the field.
- [ ] **Step 6: Commit** `Attract mode: the Black Omen`.

### Task 7: Blackbird's clouds, the setting, the last checks

**Files:** Modify `runtime/attract.c` or `runtime/widescreen.c`, `runtime/display.c`, `runtime/display.h`,
`runtime/system_menu.c`, `runtime/ui_text.c`, `runtime/patches.c`, `runtime/mm_title.c`, `DESIGN.md`.

- [ ] **Step 1: Clouds.** Compare room 0x16E in the demo with a story save there: map size, scroll, layer flags. Give the demo's
  the story's values, in 0x16E while the demo runs only. Expected: no gaps; the story's room equal by hash.
- [ ] **Step 2: Setting.** `SET_TITLE_DEMO`, ini `titledemo`, "Title demo": `Both`, `Movie`, `SNES`; 0 is Both. Beside Skip intro
  movie. At the idle title `rt_ct_intro` plays the movie, the demo, or the two in turn from the movie. All UI languages.
- [ ] **Step 3: The matrix, in parallel runs:** 60 and 120 fps; Zoom out off and 77; 16:9 and 4:3; Steam linked and not; UI
  Style Modern and DS; the Japanese game. Expected: every scene shown, `attract: over`, no `fatal`.
- [ ] **Step 4: A button press in every scene,** and `loop` (two rounds, memory equal within 5 MB).
- [ ] **Step 5: Story unchanged:** 0x1F5, 0x16E, 0xA5, 0xE6, 0x87 and the race against captures made before Task 1.
- [ ] **Step 6: The S24:** the hint tapped, a full run; delete `egg_env.txt`.
- [ ] **Step 7: `DESIGN.md`:** the demo's hub, the way in and out, the caught events. Commit
  `Attract mode: Title demo setting, the Blackbird's clouds`.
