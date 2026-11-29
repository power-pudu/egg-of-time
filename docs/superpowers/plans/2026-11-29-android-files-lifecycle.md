# Android files and resuming (phase 3) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Android keeps the player's files in a shared `EggOfTime/` folder and never loses play when it leaves or closes the app; every platform offers to resume where the player was.

**Architecture:** Save states are snapshotted to memory on the game thread and written by a writer thread (no stutter). A `resume` module owns the resume state (`rom/CT.resume`, `rom/CT.resume.sav-id`): when to write it (Android: leaving; PC: each game minute and on quit), and the start-up question. Android-only code picks the data folder (shared with permission, else the hidden one), asks for access, copies files across, and pauses the game in the background.

**Tech Stack:** C11 + SDL3 runtime (`runtime/`), Java (`android/java/org/eggoftime/EggActivity.java`), Android manifest, `android/build_apk.py`.

**Spec:** `docs/superpowers/specs/2026-11-29-android-files-lifecycle-design.md`

## Global Constraints

- J7 (Android 8.1, 32-bit) and S24 (Android 16, arm64) both tested; the J7 holds its 40 fps floor; PC play never slower (60 fps check).
- No frame missed at 60 fps on the PC across a resume write; the game thread's part (the snapshot) is logged and stays under 4 ms on the PC.
- The resume state never touches `CT.state` or the save-state slots, and is never offered as one.
- Resume written: Android, on leaving (background); PC, every minute of game time (not while paused or in System Settings) and on quit (Esc hold, window close, SDL_EVENT_QUIT).
- Start with `CT.resume` and a matching `.sav-id`: ask "Resume where you left off" / "Go to the title screen"; the latter warns "Going to the title screen deletes your resume point. Your saved games are not affected." with "Cancel" / "Delete and continue". `.sav` differs or state refused: start normally, rename the resume files `*.old`.
- "Quit to title" in System Settings on every platform: removes the resume files, RT_STATE_REBOOT.
- New strings in all 9 UI languages (`runtime/ui_text.c`); Japanese and CJK glyph sets regenerated (`tools/font/ui_font_ja.py`, `tools/font/ui_font_cjk.py`).
- Android folder `EggOfTime/` from Android's external storage directory (Java), never a hard-coded path; permission: `WRITE_EXTERNAL_STORAGE` (+ `requestLegacyExternalStorage`) up to Android 10, `MANAGE_EXTERNAL_STORAGE` from 11; screen choices "Allow" / "Not now" / "Don't ask again".
- The build kit and game library stay in internal storage. Commit only as the plan's commit steps say; push nothing.

## Review Focus

- A `.sav` imported while a resume state exists: the game must start from the imported save, never the resume state (the state restores the card image, which would overwrite it).
- The app killed while the resume file is being written: the previous resume state must survive (temporary file, then rename).
- Quitting on the PC while the writer thread still writes: the process must wait for it (bounded), so the file is whole.
- Access revoked on Android after files moved to `EggOfTime/`: fall back to the hidden folder with a message, no crash, no data deleted.
- Backgrounding during a state load or the first-start build: the resume write must not run before a game is running (no game library yet) and must not race the load.

---

### Task 1: State snapshots in memory, written by a writer thread

**Files:**
- Modify: `runtime/state.c`, `runtime/rt.h`
- Test: PC run with `EGG_AUTOKEYS` (`SAVESTATE`, then `LOADSTATE`) and the log

**Interfaces:**
- Produces: `extern char rt_state_save_path[1024];` (target for RT_STATE_SAVE; empty: `rt_rom.state_path`); `int rt_state_writing(void);` (1 while the writer thread has a file to finish); `int rt_state_wait_written(uint32_t timeout_ms);` (1 when nothing is left to write); logs `state: snapshot %u us` per save.

- [ ] **Step 1: Write the failing check:** a script `.superpowers/sdd/<plan>/test_state.sh` running the PC build from the fair state with `EGG_AUTOKEYS="3000:SAVESTATE:100,5000:LOADSTATE:100"` and `EGG_STATE_SAVE_TO=<scratch>/t.state` (a test switch read in main.c that sets `rt_state_save_path`), then asserting the log has `state: snapshot` and `state: loaded <scratch>/t.state`.
- [ ] **Step 2: Run it.** Expected: FAIL (no `state: snapshot` line; the save goes to `rom/CT.state`).
- [ ] **Step 3: Implement.** `RtStateIO` gains a growable buffer used in MODE_SAVE; `run(MODE_SAVE)` fills it on the game thread, logs the snapshot time, and hands it to a writer thread (one at a time; a new snapshot while one is written waits for it) that writes `<path>.tmp`, flushes, and renames over `<path>`. Loads read files as today.
- [ ] **Step 4: Run it.** Expected: PASS; snapshot under 4 ms on the PC; `git diff` shows `rom/CT.state` untouched.
- [ ] **Step 5: Commit** `State: save states snapshot in memory and write on their own thread`.

### Task 2: The resume module

**Files:**
- Create: `runtime/resume.c`, `runtime/resume.h`, `tools/resume_test.c`
- Modify: `CMakeLists.txt` (runtime source; host target `resume_test`, EXCLUDE_FROM_ALL, like `strips_test`)

**Interfaces:**
- Consumes: Task 1's `rt_state_save_path`, `rt_state_wait_written`.
- Produces:
  - `typedef enum { RESUME_NONE, RESUME_ASK, RESUME_SET_ASIDE } ResumeStart;`
  - `ResumeStart resume_decide(const char *resume_path, const char *sav_id_path, const char *sav_path);` (pure: files only)
  - `void resume_paths(char *resume, char *sav_id, size_t n);` (from `rt_rom.path`: `<rom>.resume`, `<rom>.resume.sav-id`)
  - `void resume_write(void);` (requests the save to the resume path and writes the `.sav-id` once the snapshot is taken)
  - `void resume_discard(void);` (deletes both), `void resume_set_aside(void);` (renames both to `*.old`)
  - `int resume_load(void);` (sets `rt_state_load_path`, RT_STATE_LOAD)
  - `.sav-id` format: one line, `<size> <fnv1a64 hex>` of `CT.sav`, or `none`.

- [ ] **Step 1: Write the failing test** `tools/resume_test.c`: with temp files, asserts `resume_decide` returns NONE without a resume file; ASK when the sav matches its id; SET_ASIDE when the sav changed (one byte), when the sav appeared after an id of `none`, and when the sav-id file is missing.
- [ ] **Step 2: Run** `cmake --build build --target resume_test && build/resume_test.exe`. Expected: build fails (no resume.c) or FAIL.
- [ ] **Step 3: Implement** `runtime/resume.c` (the decision reads only files, so it is testable on the host).
- [ ] **Step 4: Run it.** Expected: `resume PASS`.
- [ ] **Step 5: Commit** `Resume: the resume state's files and the start-up decision`.

### Task 3: Asking at start-up, and resuming on the PC

**Files:**
- Modify: `runtime/resume.c`, `runtime/main.c`, `runtime/game_build.c` (its text screens, for the question), `runtime/ui_text.c`, `runtime/ui_font_ja.inc`, `runtime/ui_font_cjk.inc` (regenerated)

**Interfaces:**
- Consumes: Task 2's API.
- Produces: `int resume_ask(void);` (shows the question and the warning; returns 1 to resume, 0 to start at the title; deletes the files on "Delete and continue"); `void resume_tick(void);` (main loop, PC: writes every 60 s of game time, counted from `rt_frame_count`, not while `sysmenu_is_open()`); `void resume_on_quit(void);` (writes and waits, bounded 3 s).

- [ ] **Step 1: Write the failing check** in the state script: run the PC build 70 s from the fair state (no autokeys); with the ROM given as the first argument from a scratch folder (`<scratch>/rom/CT.nds`, a copy; the resume files sit beside the ROM), assert `<scratch>/rom/CT.resume` appears with its `.sav-id`; a second run with `EGG_AUTOKEYS` pressing A at the question asserts `state: loaded ...CT.resume`.
- [ ] **Step 2: Run it.** Expected: FAIL (no resume file).
- [ ] **Step 3: Implement:** at start, `resume_decide`: ASK shows the question after the game library loads and before the game starts (choices with Up/Down and A, B = Cancel on the warning); SET_ASIDE calls `resume_set_aside()` and starts normally; a resume state the loader refuses (RT_STATE_LOAD's check) is set aside too, with a message; `resume_tick` in the main loop; `resume_on_quit` before `rt_stop_game` on every quit path; strings in all 9 languages; regenerate the JA and CJK fonts.
- [ ] **Step 4: Run it.** Expected: PASS. Then the 60 fps check with `EGG_LOG_FPS=1` over 3 minutes (three writes): every second 59-60.
- [ ] **Step 5: Commit** `Resume: ask at start, resume point every minute and on quit (PC)`.

### Task 4: Quit to title

**Files:**
- Modify: `runtime/system_menu.c`, `runtime/ui_text.c` (+ fonts)

- [ ] **Step 1: Write the failing check:** autokeys open System Settings (F1), move to "Quit to title", A, A (confirm); assert the log shows the reboot and `rom/CT.resume` is gone.
- [ ] **Step 2: Run it.** Expected: FAIL (no such row).
- [ ] **Step 3: Implement** a row "Quit to title" after the existing rows, confirmed like Reset (A, then A again; any other key keeps playing); on confirm `resume_discard()` and RT_STATE_REBOOT, menu closed.
- [ ] **Step 4: Run it.** Expected: PASS.
- [ ] **Step 5: Commit** `System Settings: Quit to title`.

### Task 5: Android: pausing in the background, resume on leaving

**Files:**
- Modify: `runtime/main.c`, `runtime/sched.c`, `runtime/rt.h`, `runtime/resume.c`

**Interfaces:**
- Produces: `void rt_hold_game(int on);` (sched.c: the game thread parks at its next poll while on, as park_on_quit does; audio paused with it).

- [ ] **Step 1: Write the failing check** `test_android_resume.sh <serial>`: app running from the fair state; `adb shell input keyevent HOME`; wait 3 s; assert `rom/CT.resume` and `.sav-id` exist and the log has no game frames while in the background; `am force-stop`; relaunch; tap the first choice (A via `input keyevent BUTTON_A` or `EGG_AUTOKEYS`); assert `state: loaded ...CT.resume`.
- [ ] **Step 2: Run on the J7.** Expected: FAIL.
- [ ] **Step 3: Implement:** an SDL event watch for `SDL_EVENT_WILL_ENTER_BACKGROUND` (runs even while SDL blocks the main loop): if a game runs, `resume_write()`, wait for it (bounded 3 s), `rt_hold_game(1)`; `SDL_EVENT_DID_ENTER_FOREGROUND`: `rt_hold_game(0)`.
- [ ] **Step 4: Run on the J7 and the S24.** Expected: PASS on both.
- [ ] **Step 5: Commit** `Android: pause in the background and keep a resume point`.

### Task 6: Android: the shared EggOfTime folder and its permission

**Files:**
- Modify: `android/AndroidManifest.xml`, `android/java/org/eggoftime/EggActivity.java`, `runtime/main.c` (find_dirs), `runtime/game_build.c` (the permission screen before the ROM), `runtime/ui_text.c` (+ fonts), `android/build_apk.py` (mods readme files as assets)

**Interfaces:**
- Produces (Java, called through JNI from main.c): `static String sharedFolder()` (Environment.getExternalStorageDirectory() + "/EggOfTime"), `static boolean storageAllowed()`, `static void askStorage()` (the prompt up to Android 10; the All files access settings page from 11).
- Produces (C): `int android_storage_screen(void);` (game_build.c: "Allow" / "Not now" / "Don't ask again"; flag file `ask_storage.no` in the hidden folder); `void android_use_shared(void);` (switches `rt_data_dir()`, copies across what is missing, reopens the log, says which files were left in the hidden folder).

- [ ] **Step 1: Write the failing check** `test_android_folder.sh <serial>`: fresh install (`pm clear`), grant with `adb shell appops set org.eggoftime MANAGE_EXTERNAL_STORAGE allow` (S24) or `pm grant ... WRITE_EXTERNAL_STORAGE` (J7), ROM in `/sdcard/EggOfTime/rom/`, start: assert the log is in `/sdcard/EggOfTime/eggoftime.log`, `mods/` has its readme files, and the game runs. A second case without the grant: the game runs from the hidden folder and logs where its files are.
- [ ] **Step 2: Run on the S24.** Expected: FAIL (log in the hidden folder).
- [ ] **Step 3: Implement:** manifest permissions; Java helpers; `find_dirs` asks Java first; the screen when not allowed and not refused for good; on "Allow", the system prompt/page, then `android_use_shared()` when granted; access taken away: hidden folder plus the message; readme assets copied where missing.
- [ ] **Step 4: Run on the S24 and the J7.** Expected: PASS on both; the J7 fair state still holds its fps (no change while playing).
- [ ] **Step 5: Commit** `Android: the player's files in a shared EggOfTime folder`.

### Task 7: Docs and wrap-up

**Files:**
- Modify: `DESIGN.md` (resume state, the shared folder, the writer thread), the top comments of `runtime/resume.c` and `runtime/main.c`'s Android part
- Memory: android-port.md (phase 3 done)

- [ ] **Step 1: Run every check once more:** resume_test, the PC state/resume/quit-to-title checks, the 60 fps check, the two Android checks on both phones, gen_test on the three ROMs.
- [ ] **Step 2: Commit** `Docs: resuming and the Android files folder`.
