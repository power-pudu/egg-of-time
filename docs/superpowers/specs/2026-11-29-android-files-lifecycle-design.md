# Android phase 3: files players can reach, and leaving and coming back (and resuming on the PC)

## Intent

Android players must be able to reach the ROM and the mods with any file manager or a PC over USB, because they bring
their own files: the ROM, and saves from the PC version or a DS (a `.sav` dropped beside the ROM). Today every file
lives in `Android/data/org.eggoftime/files`, which Android 11 and later hide from file managers and most apps.

A phone also leaves apps all the time (home, a call, the screen off) and closes them in the background when it needs
memory, the J7 often. A player must never lose play to that: the game pauses when they leave, goes on when they come
back, and if Android closed it meanwhile, the next start continues exactly where they were.

## Goals

- A folder `EggOfTime/` at the top of the phone's shared storage (`/storage/emulated/0/EggOfTime`, from Android's
  external storage directory, not a hard-coded path) holding:
  - `rom/`: the ROM (`CT.nds`), its save (`CT.sav`), the player's save state (`CT.state`), the resume state;
  - `mods/`: with its subfolders and their readme files, as the AppImage's data folder has them (make_mod_folders);
  - `eggoftime.ini` (settings), `eggoftime.log`, `egg_env.txt` (test switches), `local_achievements.ini` and the
    other files the runtime keeps in its data folder (`rt_data_dir()`).
- The data folder (`rt_data_dir()`) is that folder; nothing else in the runtime changes how it finds files.
- Storage permission asked on the first start, with a screen saying why first:
  - Android 10 and older (the J7): the normal storage permission prompt (`WRITE_EXTERNAL_STORAGE`;
    `requestLegacyExternalStorage` for Android 10).
  - Android 11 and later (the S24): `MANAGE_EXTERNAL_STORAGE`, "All files access", a switch in Settings the app opens.
- The screen before asking has three choices: "Allow" (the prompt, or the Settings switch), "Not now" (asked again
  next start) and "Don't ask again" (a flag in the hidden folder; never asked again).
- Refused, or not granted: the game runs from the hidden folder as today (`Android/data/.../files`), and says once
  where its files are and how to allow access later (Android's app settings).
- Access granted after playing from the hidden folder: on the first start with access, every file the hidden folder
  has and `EggOfTime/` lacks is copied across (rom/, mods/, the ini, achievements). Nothing is overwritten: where both
  have a file, `EggOfTime/`'s is used, the hidden copy stays, and the game says once which were left there. Access
  taken away later: the game falls back to the hidden folder and says that its files in `EggOfTime/` cannot be read.
- Leaving the app (it goes to the background): the game thread and the sound pause, and a resume state is written to
  `rom/CT.resume` before the app may be closed.
- Coming back to a live app: the game goes on; the resume state is not loaded.
- Starting when `rom/CT.resume` exists, and `CT.sav` is the save it was written with (see below): the game asks
  first, on the runtime's own screen, with two choices:
  - "Resume where you left off": the resume state is loaded and the game goes on where the player was.
  - "Go to the title screen": a warning follows, "Going to the title screen deletes your resume point. Your saved
    games are not affected.", with "Cancel" (back to the two choices) and "Delete and continue" (the resume files are
    removed and the game starts at its title screen as usual).
  When `CT.sav` is not the save it was written with, nothing is asked: the game starts normally (see below).
- The resume state never touches the player's own save state (`CT.state`, F5/F7) and is never offered as one.
- Swiping the app away from the recent apps sends it to the background first, so a resume state is written then,
  and the next start asks as above. The System Settings menu also has "Quit to title" (every platform): it removes the resume
  state and restarts the game at its title screen (RT_STATE_REBOOT), where the in-game save is loaded as usual.
- The new strings (the two choices, the warning, its buttons, "Quit to title", the permission screen) come in every
  language the runtime's own screens have (ui_text_in), as other UI strings do.

- The PC versions (Windows, Linux, macOS) resume too. There the resume state is written:
  - every minute of play (game time, not while paused or in the System Settings menu);
  - when the game is closed: the Esc key's quit, the window's close button, or the system ending it as a normal quit.
  The next start asks the same question, with the same choices, warning and rules (the `.sav` check, "Quit to
  title"). A crash loses at most the last minute.
- Writing the resume state never makes play stutter, on any platform: the game thread only copies its state to
  memory at a poll (as a save state does today), and a separate thread writes the file. Measured on the PC (no frame
  missed at 60 fps across a write) and on the J7 (the 40 fps floor).

## Non-goals

- Moving files from the old hidden folder: no player has them (no release yet). The developer's test files move by
  hand.
- The build kit and the game library: they stay in internal storage (game_build.c's kit_path/game_path), never in
  the shared folder; they must not be shared.
- Touch, the virtual pad, menus and layouts (phases 4-7). Rotation is phase 7.
- Google Play: the APK is installed by hand; Play's rule on "All files access" does not apply.

## Anti-goals

- Losing a player's imported save: a resume state written before a `.sav` was dropped in must not bring back the old
  session over it (loading a state restores the card's backup image, which the game then writes back to `CT.sav`).
- A resume state that loads every start forever after the player meant to start fresh from their imported save.
- Any slowdown while playing: the J7 must hold its 40 fps floor; work happens on leaving and starting only.

## Approaches

1. **A real folder in shared storage, broad storage permission (chosen).** Every file manager and a PC over USB see
   it; the runtime keeps plain file paths. Costs one permission ("All files access" on Android 11+).
2. A DocumentsProvider showing the private folder as a location in the Files app. No permission and no runtime
   change, but only the Files app and apps using the system picker see it; many file managers and PC USB do not.
3. A folder the player picks once (Storage Access Framework tree). No broad permission, but every file access in the
   runtime would go through Android's document API instead of paths: a rewrite of all file handling.

## The resume state

- Written on `SDL_EVENT_WILL_ENTER_BACKGROUND`/`DID_ENTER_BACKGROUND` (whichever comes first) through the state
  machinery (`rt_state_request`, state.c), to its own path (`rom/CT.resume`; today RT_STATE_SAVE always writes
  `rt_rom.state_path`, so the save gets a target path like loads have `rt_state_load_path`). The host waits for the
  game thread to finish writing it (bounded: a few seconds), then pauses the game thread and the audio. Written to a
  temporary file and renamed, so a kill mid-write leaves the last good one.
- Beside it, `rom/CT.resume.sav-id`: the size and a hash of `CT.sav` as it was when the state was written (or "none").
- On start, after the game library is loaded: if `CT.resume` exists and `CT.sav` matches its `.sav-id`, the player is
  asked (Goals); on "Resume where you left off" the state is loaded (`rt_state_load_path`, RT_STATE_LOAD, which checks
  it first). If `CT.sav` differs (an
  imported save), or the state is refused (another format version), the game starts normally and the resume files
  are renamed `CT.resume.old` (kept once, not loaded again); a refused one is said in the log and on screen.
- Coming back to a live app: the game thread and audio resume; the resume files stay (the next leave rewrites them).
- "Quit to title" removes `CT.resume` and its `.sav-id` before the game restarts.

## Constraints

- J7 (Android 8.1, 32-bit) and S24 (Android 16, arm64) both tested; J7 40 fps floor unchanged.
- On the PC, only the resume state and "Quit to title" are new; the folder, permission and background handling are
  Android-only. PC play must not get slower (the 60 fps check, as every change).
- minSdk 26, targetSdk 35 (manifest today).

## Start-up order

- `find_dirs` checks the permission first. Granted: the data folder is `EggOfTime/` from the first moment, and
  `egg_env.txt` and the log are read and written there.
- Not granted: start in the hidden folder (its `egg_env.txt`, its log), and once the window exists show the
  permission screen, before the ROM is looked for. On "Allow" and access given, the data folder switches to
  `EggOfTime/` (copying across as above, the log reopened there); `egg_env.txt` is read on the next start.
- `rt_install_dir()` stays equal to the data folder on Android. The mod folders' readme files come in the APK's
  assets (build_apk.py) and are copied to `mods/` where missing, as make_mod_folders does on Linux/macOS.

## Left to the builder

- How the permission screen and the "where your files are" note look (the runtime's own text screens, as the ROM
  picker uses).
- The hash for `.sav-id`.
- How the game thread is paused (it must be at a poll, as state saves are).
- Whether the ROM picker (SDL's dialog, the system file picker) needs a fix on Android; it must work, but it may
  already.
