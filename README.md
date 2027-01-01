# Egg of Time

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/powerpudu)
<a href="https://recomplauncher.com/game/egg-of-time"><img alt="Get it on RecompStore" src="https://recompstore.com/assets/press/badge-dark.svg" height="30"></a>
[![Listed on PlayPorted](https://playported.com/badge.svg)](https://playported.com/ports/943-chrono-trigger/)

**A native port of *Chrono Trigger* DS** for Android, Windows, Linux and macOS: phones, dual-screen handhelds, TVs and
computers.

Egg of Time is not an emulator. It is a **static recompilation**: every function of the game's code is translated
into C and compiled into a native program, with a small runtime standing in for the DS hardware. You get the DS
version of the game running at native speed, with widescreen, high resolutions, high framerates, touch and gamepad
controls, and mods.

| Play on | Download | Screens |
|---|---|---|
| [Android phone or tablet](#playing-on-android) | `.apk` | One, or both upright (Portrait), by touch or gamepad |
| [Dual-screen handheld](#dual-screen-handhelds) | the same `.apk` | Top and bottom screens, each on its own |
| [Windows](#playing-on-windows) | `.zip` | One, both in a window, or a second monitor |
| [Linux, Steam Deck](#playing-on-linux) | `.AppImage` or `.tar.gz` | as Windows |
| [macOS](#playing-on-macos) (Apple Silicon) | `.zip` | as Windows |

> [!IMPORTANT]
> **You need your own copy of the game.** Egg of Time contains no ROM, no game code and no game assets. The game
> is built on your own device from your ROM dump of *Chrono Trigger*. See [Your ROM](#your-rom).

## Disclaimers

- This is an unofficial fan project, not affiliated with or endorsed by Square Enix or Nintendo.
  *Chrono Trigger* is a trademark of Square Enix.
- **No copyrighted game data is distributed.** You need your own copy of the game. Do not share the files made
  from it: `rom/`, `extract/`, `game/` and the generated code in `build/`.
- **AI assistance:** this project was developed with Claude (Anthropic) through Claude Code. Claude did the
  reverse-engineering analysis and wrote the recompiler, the runtime and the documentation, under the direction
  of the repository owner.

## Save Editor

To edit your in-game saves (`rom/CT.sav`), use **[EoT Save Editor](https://github.com/power-pudu/eot-save-editor)**.

## On a computer, the easiest: RecompLauncher

Install Egg of Time from **[RecompLauncher](https://recomplauncher.com/game/egg-of-time)**, pick your
*Chrono Trigger* ROM when it asks for your copy of the game, and press Play. The launcher checks the ROM, keeps
the game up to date, shows the settings on the game's page, and backs up your saves.

## Playing on Android

The game is built on the device itself from your ROM, so the APK is all you need: no computer involved. It needs
Android 8.0 or newer.

1. Download the latest `EggOfTime-<version>-android.apk` from the
   [Releases page](https://github.com/power-pudu/egg-of-time/releases) and install it (allow installs from your
   browser or file manager when Android asks).
2. Open it, give it access to files when it asks, and choose your ROM (a `.nds` file). Frontends can also open the ROM
   with Egg of Time.
3. Wait for the first-start build: a few seconds on a recent device.

Your ROM, saves, settings and mods go in the `EggOfTime` folder of the device's storage, laid out as in
[Where your files are](#where-your-files-are). **Updating:** install the new APK over the old one; everything is kept.

**Touch.** Menus, shops and lists are tapped and dragged directly. In the field a virtual pad appears, with an analog
stick wherever you put your thumb, and it hides as soon as you use a gamepad. System Settings > Touch pad sets its look,
size and opacity, adds buttons for Quick save, Quick load, System Settings and Fast forward (all off at first), and
Customize moves and resizes every button.

**Portrait.** System Settings > Layout > Portrait shows both DS screens one above the other, with the pad below.

### Dual-screen handhelds

On a device with a second screen, the game uses both, as the DS did: the world, battles and cutscenes on the top one; the
map, the menus and everything you touch on the bottom one. With the Modern menus, the main menu and the
Bestiary spread over both screens: lists and buttons under your fingers, stats and pictures above.

System Settings > Second display says what the other screen is for:

| Second display | What it does |
|---|---|
| Auto (default) | Bottom screen on a built-in second screen, Game (TV) on an external one |
| Bottom screen | The second screen is the touch screen. Choose it if your handheld's own second screen is taken for a TV |
| Top screen | For a screen added above the device: the top screen goes there, the bottom one stays on the device |
| Game (TV) | The game on a TV; the device shows the bottom screen and the pad |

## Playing on Windows

> [!WARNING]
> **Windows may block the first launch** with a blue or red "Windows protected your PC" screen. Egg of Time is
> not signed with a paid certificate, so Windows SmartScreen doesn't recognise it yet. Click **More info**, then
> **Run anyway**. Windows remembers your choice for this version.

1. Download the latest `EggOfTime-<version>-windows-x64.zip` from the
   [Releases page](https://github.com/power-pudu/egg-of-time/releases).
2. Unzip it into a folder you can write to, such as `Documents\Egg of Time`. Avoid `Program Files`.
3. Start **`Egg of Time.exe`** and choose your ROM (a `.nds` file) when asked.
4. Wait for the first-start build. Egg of Time translates the game from your ROM into native code. This
   takes a few minutes and shows a progress bar. Later starts take about two seconds.

> [!NOTE]
> Nothing is installed and nothing is downloaded: the tools the build uses (dsd, Python, clang) come in the zip's
> `kit\` folder. If the build fails, `game\build.log` has the details.

> [!TIP]
> **Updating:** unzip the new version over the old folder. Your ROM, saves and settings are kept. If the new
> version changed the recompiler, the game is built again on its first start.

## Playing on Linux

1. Install Python 3 if you don't have it (SteamOS and most distros do). The first-start build uses your
   system's `python3` and the C compiler bundled in the download (Zig), so no compiler or development headers
   are needed:
   - Debian/Ubuntu: `sudo apt install python3`
   - Fedora: `sudo dnf install python3`
   - Arch: `sudo pacman -S python`
2. Download the latest release from the [Releases page](https://github.com/power-pudu/egg-of-time/releases), either:
   - `EggOfTime-<version>-x86_64.AppImage`: make it executable (`chmod +x EggOfTime-*.AppImage`) and start it.
     The AppImage is read-only, so your ROM, game build, saves, settings and mods go in
     `~/.local/share/EggOfTime/` (or `$XDG_DATA_HOME/EggOfTime/`) instead of next to it.
   - `EggOfTime-<version>-linux-x64.tar.gz`: extract it (`tar xzf EggOfTime-*-linux-x64.tar.gz`) and start
     `Egg of Time` in the extracted folder. Your files go in the same places as on Windows, with `/`.
3. Choose your ROM, or pass it: `"./Egg of Time" path/to/rom.nds` (or `./EggOfTime-*.AppImage path/to/rom.nds`).
4. Wait for the first-start build (about two minutes), as on Windows.

> [!NOTE]
> The download runs on x86-64 distros with glibc 2.35 or newer (Ubuntu 22.04, Debian 12, Fedora 36 and later).
> The file dialog needs xdg-desktop-portal or zenity. On other systems, build from source (see
> [Building from source](#building-from-source)).

## Playing on macOS

Apple Silicon Macs, macOS 13 or newer. Tested on a real Mac: the first-start build and the game work.

1. Download the latest `EggOfTime-<version>-macos-arm64.zip` from the
   [Releases page](https://github.com/power-pudu/egg-of-time/releases), extract it and move `Egg of Time.app`
   to Applications. It bundles everything the first-start build needs (dsd, Zig, Python).
2. The app is not notarized by Apple, so clear the download's quarantine once:
   `xattr -cr "/Applications/Egg of Time.app"` (or allow it under System Settings > Privacy & Security).
3. Open it and choose your ROM, then wait for the first-start build, as on Windows.

> [!NOTE]
> The very first time you open the app, macOS may say that Egg of Time is not responding and could not be
> started. Wait: macOS is checking every file of the app (it is not notarized), and the app starts once that
> is done. Later starts are quick.

Your ROM, game build, saves, settings and mods go in `~/Library/Application Support/EggOfTime/`. To use
your Steam copy of the game, see [Your Steam copy on a Mac or Android device](#your-steam-copy-on-a-mac-or-android-device).

## Where your files are

Everything stays in one folder: Egg of Time's own on Windows (and with the Linux `.tar.gz`), `EggOfTime` in the device's
storage on Android, `~/.local/share/EggOfTime/` with the AppImage, `~/Library/Application Support/EggOfTime/` on macOS.

| What | Where |
|---|---|
| Your ROM (copied there on first start) | `rom/CT.nds` |
| In-game saves | `rom/CT.sav` |
| Save state | `rom/CT.state` |
| Settings | `eggoftime.ini`, `controls.ini` |
| Mods | `mods/cutscenes/`, `mods/music/`, `mods/sounds/`, `mods/translation/` |

Saves and save states work on every platform: copy them to go on playing on another device.

## Your Steam copy on a Mac or Android device

The Steam release is for Windows only, but its files work everywhere. Copy these from the game's folder on your PC
(Steam > Chrono Trigger > Manage > Browse local files) into one folder:

- `resources.bin` (about 440 MB): extended maps, translations, music and sound effects.
- `001.dat` to `008.dat` and `007-en.dat` (about 410 MB), only for the cutscenes.

Then:

- **macOS**: choose that folder in System Settings > Connect Steam version > Steam version path.
- **Android**: put the files in `EggOfTime/steam` on the device, and the game finds them when it starts. Or keep them in
  a folder of their own anywhere else, and choose it in System Settings > Steam version > Steam version path (Android
  does not let apps have the Download folder itself, only one inside it).

Keep the files there: they are read while you play. Steam achievements need Windows.

## Your ROM

Egg of Time builds the game from your dump of *Chrono Trigger* for Nintendo DS, in any of these versions:

| Version | Game code | Languages | SHA-1 |
| --- | --- | --- | --- |
| USA | `YQUE` | English, French | `11f9e8204e484eab42181b210c9f214584be75bf` |
| Europe | `YQUP` | English, French | `a6c69d789a6f2e31b27fba950423bea3c2f30a37` |
| Japan | `YQUJ` | Japanese, English | `afc91a3f1f6c1bd02845b76416239e4dabfae19f` |

The game is built for the version you choose. To change version, delete `rom/CT.nds` (or start the game with
another ROM as its argument): the game is built again. `rom/CT.sav` stays, so keep a copy of it if you go back and
forth. RetroAchievements only knows the versions the achievement set lists.

> [!CAUTION]
> Dump it from your own cartridge. The release refuses any other file (modified ROMs, other dumps). A source build
> is made for the version in `extract/`, and refuses a ROM of another version.

## Features

### One screen or two

The DS shows the game on two screens. Egg of Time makes it work on one, and still uses two where you have them:

- The boot logos, title screen, Game Settings and name entry are laid out on a single screen. Any button
  starts the game from the title screen.
- On one screen, new games on a computer use the game's own Classic battle mode, the layout of the original SNES game. On
  Android the DS mode can be chosen too (Game Mode), its battle buttons laid out for thumbs on the one screen.
- **Modern menus**: the game's menu, the Bestiary, the Extras and System Settings in one new design for wide screens, with
  keyboard, controller, mouse and touch. It follows the game's Window Design colours. System Settings > General >
  UI Style brings the original menus back (DS) or gives the main menu the look of the SNES version (SNES), its icons drawn
  like that version's or the DS ones; there, too, the clock can be stopped and the elements shown as kanji.
- The two-screen layouts are still there (System Settings > Layout, or F2): stacked, side by side, Portrait on Android, or swapped (F3).
- **Two screens on Android**: a handheld's second screen, an added one or a TV, see
  [Dual-screen handhelds](#dual-screen-handhelds).
- **Second monitor** (computers): System Settings > Second screen window shows the other DS screen in a window of its own.
  Drag it to your second monitor: it goes fullscreen there with the Window mode setting, and opens there again
  next time. The game then shows both DS screens as the DS does, without the one-screen layouts: the main
  window shows the top screen (widescreen in the field with the Aspect ratio setting), the second window the
  bottom one, and F3 swaps them.
  You can touch the bottom screen with the mouse in either window. Shaders apply to the main window only.
- **Minimap**: System Settings > Minimap shows the bottom screen's map at the top left of the one screen, in
  towns, dungeons and on the world map; hidden in battles and while a text box would be under it. Minimap size
  makes it big, medium or small; Minimap background adds the parchment, or a
  translucent black rounded square (Shadow), behind the map.

### Graphics

- **Widescreen**: 16:9 by default, also 5:3, 21:9 or the window's own shape. You see more of the world while
  exploring and in battle, with nothing stretched. Menus and text boxes stay in the centred 4:3 area.
  Rooms narrower than the screen show black at their sides, as in the original; System Settings > Fill screen
  sides fills them with the room's tiles instead. With it off, the view also stops at the ends of the room.
  If you own the game on Steam, rooms show the tiles the Steam release draws beside them (System Settings > Connect
  Steam version > Import extended maps). They are read from your Steam copy when the game starts; nothing is copied
  or saved. A copy in an unusual place can be picked on that page, or named with the `EGG_STEAM_DIR` environment
  variable.
- **Steam** (Windows, with your Steam copy connected and Steam running): Steam shows you playing Chrono Trigger
  while Egg of Time runs, and each ending you see unlocks its Steam achievement (Trigger Steam achievements).
  Endings your save had already seen unlock too, once it loads.
- **Steam cutscenes** (with your Steam copy connected): System Settings > Connect Steam version > Override
  cutscenes plays the Steam release's HD cutscenes in place of the DS movies it has (all but two), read from your
  copy as they play; nothing is copied or saved. Your own cutscene mods (`mods/cutscenes/`) still come first.
- **Steam music** (with your Steam copy connected): System Settings > Connect Steam version > Override music plays
  the Steam release's version of each music track it has (all but the DS-only ones), read from your copy into
  memory; nothing is copied or saved. Your own music mods (`mods/music/`) still come first.
- **Steam sound effects** (with your Steam copy connected): System Settings > Connect Steam version > Override sounds
  plays the Steam release's version of each sound effect it has (417 of the 512), read from your copy into memory and
  each brought to the loudness the DS plays it at; nothing is copied or saved. Your own effect files and sample files (`mods/sounds/`) still come first.
- **Steam translations** (with your Steam copy connected): System Settings > Connect Steam version > Use Steam
  translation shows the game's text in a language of the Steam release (Translation language), Chinese, Japanese and
  Korean included. System Settings > Language lists them too, after the game's own languages, as "<language>
  (Steam)", and System Settings itself is in that language. It changes at once, in game: text already on
  screen keeps its language until the game draws it again (a menu reopened, the next scene). Only the game's own
  languages (English, French, Japanese) still need a restart. Nothing is copied or saved. Letters the game's font lacks are drawn from a font mod's font file when it has them, else from
  your system's fonts (on Linux, install Noto Sans CJK for Chinese, Japanese and Korean). A few lines the Steam
  release writes with its own button prompts keep the game's text, and so does a file a translation patch changed.
- **Zoom out** (System Settings; Off by default, 85% or 77%, which is 80% above 60 fps): shows more of the world while exploring, in battle and
  on the world map, in single screen mode. Text boxes and battle menus keep their size and place. Very wide aspect
  ratios zoom out less. Pixel art looks best with a high internal resolution or the Sharp filter.
- **Pixel shape** (System Settings; Square by default): SNES (8:7) makes the picture's pixels a little wider than tall, as the
  SNES showed these sprites on a TV. Widescreen keeps its shape and shows a little less at the sides. With the Pixel
  filter some columns come out wider than others: Sharp looks more even.
- **Resolution**: 1x (256×192) up to 11x (2816×2112), or Auto.
- **Framerate**: 30 to 144 fps or unlimited. Above 60 fps, scrolling is smoothed: the camera glides between the
  game's frames. The game itself still runs at 60, so timing, animation, sound and input are unchanged.
- **Filters**: Pixel, Sharp (default), Smooth, or LCD (the DS screen's pixel grid).
- **Colour**: the DS version's colours look washed out on other screens. The SNES settings (light, the default;
  moderate; strong) bring them closer to the SNES look. Original keeps the DS colours.
- **Window** (computers): windowed, borderless (default) or fullscreen; V-Sync on or off.

### Mods

- **Cutscenes**: put an MP4 video (H.264 or H.265, up to 4K) in `mods/cutscenes/` to replace one of the anime
  cutscenes, for example `op_ds.mp4` for the opening. The `readme.txt` there lists the file names.
- **Music**: put an audio file in `mods/music/` to replace a music track, for example `BGM_18.ogg` for
  "Chrono Trigger". Use OGG, Opus, FLAC, MP3, WAV or M4A, looped with `LOOPSTART`/`LOOPEND` tags, or MSU-1
  `.pcm` files. The `readme.txt` there lists every track with its Music Box title.
- **Sounds**: put an audio file in `mods/sounds/` to replace a sound effect, for example `SE_0A3.wav`, or in a
  wave archive's folder to replace one of the instruments' samples wherever it plays, for example
  `WAVE_SE_01.wav` (the game still plays its notes on it). The same formats as music. System Settings >
  Dump audio saves every effect and sample as WAV files in `mods/sounds/dump`, under these names. The
  `readme.txt` there has the details.
- **Translations**: put a translation patch in `mods/translation/`: IPS (`.ips`), BPS (`.bps`), xdelta
  (`.xdelta`, `.vcdiff`, `.xdelta3`) or xdelta 1 (`.delta`). It is applied to your ROM when the game is built,
  so `rom/CT.nds` stays the unmodified dump. Patches apply in file-name order, so a translation split into
  several files works, and so does a base patch followed by a fix. A translation made for another version
  works on a USA or European game too: put your dump of that version next to it (`.nds`), and its text, fonts and
  graphics are carried over. That conversion needs a computer, not Android. The Japanese game takes only patches made for it. The `readme.txt` there has the details. Changing a patch rebuilds
  the game on the next start.
- Cutscene, music and sound mods can be turned off in System Settings > Mods.

### System Settings

Open it from Settings on the title menu or in the main menu, with **SELECT** on the title menu or the Game Settings
screen or while the game is paused (START), or with F1. By touch, the pad can have a button for it. Close it with B, SELECT
or the Back button on screen. Changes apply immediately and are saved in `eggoftime.ini`. Language (English or French on the USA
and European games, Japanese or English on the Japanese one, then the Steam release's languages with your Steam copy
connected) also sets the language of this menu, at once; the game
needs a restart for it: the menu asks whether to restart now (unsaved progress is lost) or keep the change for the
next start.

**Sound** (Audio settings with UI Style DS) has three sliders from 0 to 100%: Master volume, Music volume (music and cutscenes) and
Effects volume. Left/Right move them 5% at a time, faster while held; by touch, drag them. In `eggoftime.ini`
they are `volumemaster`, `volumemusic` and `volumeeffects`, in multiples of 5.

**Accessibility** has Battle flashes (On by default): Off keeps the background from flashing white on critical hits. Other
flashes, such as an enemy blinking white as it is hit, stay.

**Controls** remaps the buttons: each DS button, fast forward, Save state, Load state, System Settings and Exit game has a keyboard key and
a gamepad button. Left/Right pick the column, A waits for the new key or button (Escape cancels). Choosing one that
another button already uses swaps the two. Save state and Load state start empty and only ever get what you give
them: an empty slot refuses a key or button that a DS button or fast forward uses, and one taken from a slot leaves
it empty; System Settings works the same way. On Android the Back button (or gesture) opens System Settings by default:
to map it to something else, pick that row, tap or press A, then press Back. In the menus it goes back, unless it is mapped to a DS
button. Exit game quits when held for 3 seconds, so it can share a key or button with anything. The last row,
Reset to defaults, restores the table below and empties the slots. The mapping is saved in
`controls.ini`.

### RetroAchievements

Egg of Time supports [RetroAchievements](https://retroachievements.org): unlocks pop up in the window as
you play, and your profile shows what you are doing. Log in under System Settings > **Achievements**: A on Name
or Password types it with the keyboard (Enter when done), then Log in. Without a keyboard, write

```ini
username = <your name>
password = <your password>
```

into `retroachievements.ini`, beside `eggoftime.ini`: the next start logs in and replaces the password with a login token.
Only the token is ever saved. Achievements count as softcore (save states and fast forward stay usable). Your ROM
must be a dump the set knows; Egg of Time identifies it the way RetroAchievements' emulators do.

### Egg of Time achievements

While you are not logged in to RetroAchievements, Egg of Time keeps 31 achievements of its own, on this device
only: story milestones, the main side quests, the Black Omen and the 13 endings. They pop up like
RetroAchievements' unlocks, with badges drawn from the game's own art. Loading a save that is already further
along unlocks what it has done at once, in one summary popup. System Settings > **Achievements** lists them
while logged out; its Reset row forgets them all (A asks again first). They are kept in `local_achievements.ini`,
beside `eggoftime.ini`. Logged in, only RetroAchievements counts, so a scene never shows two popups.

### Fast forward

Hold **Left Shift**, the gamepad's right trigger (both remappable under Controls) or the touch pad's FF button to run the game at 2x speed. System Settings > Fast forward
music picks how the music sounds meanwhile: Sped up (the default) plays it faster and higher, as emulators do;
Normal speed keeps it at its own tempo and pitch. With Normal speed the music falls behind the game, so anything
that waits for a piece of music to end (a fanfare, say) still takes its usual time. Fast forward sound at Music only
mutes everything but the music while fast forwarding, sparing you the sped-up sound effects.

### Auto Battle

As in the Steam release, press **X** (the S key, or the gamepad's north button) in a battle to turn Auto Battle on or
off; on Android, in a DS-mode battle, tap the **AUTO** button above the party's HP/MP panels (framed in teal while it
is on; Classic battles use the virtual pad's X). While it is on, every party member whose turn comes attacks, at the
target the game picks first, and the battle runs at 2x speed. It only ever uses Attack: a tech or item list left open
is closed. It stays on from battle to battle until it is turned off, and works in both Game Modes (Classic and DS).

### Save states

**F5** saves and **F7** loads, as do the touch pad's Save and Load buttons, plus any key or gamepad button you assign under System Settings > Controls (none by
default; F5 and F7 keep working). A message says when the state is saved or loaded,
or that it could not be. There is one slot, `rom/CT.state`, next to your in-game saves. States keep working
after updates and move between platforms.

Apart from that slot, the game keeps a resume point (`rom/CT.resume`): written every minute of play, when the game
saves, and on quit, and offered at the next start. System Settings > Resume point Off writes none and always starts at
the title screen.

At the end of System Settings, Quit to title goes back to the title screen and deletes the resume point, and Exit game
closes the game, the resume point saved. Both ask first.

## Controls

Gamepads work out of the box, on Android too; for touch see [Playing on Android](#playing-on-android). The DS face buttons map by position: A is the right button, B the bottom one.
The defaults below can be changed in System Settings > Controls.

| DS | Keyboard | Gamepad |
|---|---|---|
| D-pad | Arrow keys | D-pad or left stick |
| A / B | X / Z | East / South button |
| X / Y | S / A | North / West button |
| L / R | Q / W | Shoulder buttons |
| START / SELECT | Enter / Backspace | Start / Back |
| Touch screen | Mouse or finger, when the bottom screen is shown | — |
| Fast forward (hold) | Left Shift | Right trigger |
| System Settings | Android's Back (computers: F1, always) | — |
| Exit game (hold 3 seconds) | Esc | Back |

| Key (computers) | Action |
|---|---|
| F1 | System Settings, anywhere (the game keeps running) |
| F2 | Layout: top screen only / stacked / side by side |
| F3 | Swap the screens |
| F4 | Filter |
| F11 | Windowed / fullscreen |
| F5 / F7 | Save / load state |

## Status

- Fully playable: a complete run from the opening to the ending has been played. Battles, sound, music and
  cutscenes work. Some minor issues may remain.
- Tested on Windows, Linux, macOS (Apple Silicon) and Android phones. Dual-screen modes were tested on a phone with a
  simulated second display, not on a real dual-screen handheld: reports are welcome.
- Not implemented: Wi-Fi, the microphone, and the 3D engine's textures, lighting and effects (the game's only 3D
  seen so far, the needle of the Epoch's ring of ages, uses none).

> [!TIP]
> Found a bug? Open an issue. A save state (`rom/CT.state`) taken just before the bug helps a lot.

## How it works

The release contains a runtime (the DS hardware, written for this project) and a toolkit, but none of the game.
On the first start (on Android, with versions of these tools that run on the device):

1. [ds-decomp](https://github.com/AetiasHax/ds-decomp) extracts the game's code from your ROM.
2. The recompiler (`tools/recomp/`) translates each of the game's ~9,000 ARM and Thumb functions into one C
   function.
3. A C compiler (clang on Windows, Zig on Linux and macOS, TinyCC on Android) builds them into the game library, which the
   runtime loads.

The runtime provides what the code expects from a DS:

- both 2D graphics engines;
- the sound driver, reimplemented so the game's own music and sound data play;
- threads, interrupts, saves, touch and the clock.

The game's anime cutscenes play through its own recompiled decoder.

[DESIGN.md](DESIGN.md) explains the architecture and the problems solved along the way.

## Building from source

For development. The steps are for a computer; for the APK see [Android](#android).

### Requirements

- CMake 3.25 or newer, and Ninja.
- A C11 compiler: clang (llvm-mingw on Windows) or gcc.
- Python 3 with Capstone (`pip install capstone`).
- SDL3:
  - Windows: the SDL3 development zip.
  - macOS: `brew install sdl3`.
  - Linux: your distro's package if it has one. Otherwise CMake builds SDL 3.4.18 from source; install the
    X11/Wayland and ALSA/PulseAudio development packages first.
- FFmpeg (libavformat, libavcodec, libavutil, libswscale, libswresample), for movie and music mods:
  - Windows: a shared build such as `ffmpeg-n8.1-latest-win64-lgpl-shared-8.1.zip` from
    [BtbN/FFmpeg-Builds](https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases). The build copies its DLLs next to the
    executable.
  - macOS: `brew install ffmpeg`.
  - Linux (Debian/Ubuntu): `libavformat-dev libavcodec-dev libswscale-dev libswresample-dev`.
- libcurl, for RetroAchievements:
  - Windows: `curl-*-win64-mingw.zip` from [curl.se/windows](https://curl.se/windows/), added to
    `CMAKE_PREFIX_PATH`. The build copies its DLL next to the executable.
  - macOS: the system's.
  - Linux (Debian/Ubuntu): `libcurl4-openssl-dev`.

  [rcheevos](https://github.com/RetroAchievements/rcheevos) is downloaded and built by CMake.
- [ds-decomp (dsd) v0.12.1](https://github.com/AetiasHax/ds-decomp/releases), in `tools/dsd/` or on your `PATH`.
- [xdelta3](https://github.com/jmacd/xdelta) only to bundle it in a release: `scripts/package.py --xdelta`
  puts it in `kit/xdelta3/` (the release workflow does).

### Steps

1. **Add your ROM** as `rom/CT.nds` (see [Your ROM](#your-rom)).
2. **Extract it.** This creates `extract/`, which the recompiler reads. It holds game data: it stays on your
   machine, **never commit it**.

   ```sh
   dsd rom extract --rom rom/CT.nds --output-path extract
   ```

3. **Build.** The build generates the C code from `extract/` and `config/` (the dsd analysis, included in this
   repository), then compiles it. The first build takes a few minutes.
   - Linux / macOS: `scripts/build.sh` (output in `build/`).
   - Windows (llvm-mingw, SDL3 zip, FFmpeg and curl builds):

     ```sh
     cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER=clang "-DCMAKE_PREFIX_PATH=<SDL3>/x86_64-w64-mingw32;<FFmpeg>;<curl>"
     cmake --build build
     ```

   For the European or Japanese game, extract its ROM to a folder of its own and add `-DEGG_EXTRACT=<folder>`.

4. **Run.** Copy your ROM to `build/rom/CT.nds`. Then run `Egg of Time` (`Egg of Time.exe` on Windows) from
   `build/`. You can also pass a ROM path: `"Egg of Time" path/to/rom.nds`. Saves go next to the ROM.

### Build options

- `-DEGG_SINGLE_SCREEN=OFF` keeps the DS's two-screen presentation and defaults, for devices with two screens.
- `-DEGG_RUNTIME_ONLY=ON` builds only the runtime, without the game, which needs no ROM. CI and the release
  use it.

### Android

Needs the Android SDK and NDK. Build FFmpeg once with `android/build_ffmpeg.sh`, configure and build one folder per ABI
with CMake and the NDK's toolchain file (`-DANDROID_ABI=arm64-v8a` or `armeabi-v7a`), then pack them:

```sh
python android/build_apk.py --out EggOfTime.apk <build folder>...
```

No ROM is needed: the APK never holds the game's code.

### Making a release

Pushing a `v*` tag runs `.github/workflows/release.yml`. It builds the runtime for Windows, Linux and macOS,
packages each with the toolkit (`scripts/package.py`) and publishes them. The APK is built with `android/build_apk.py`
and added by hand. The packager refuses ROMs, extracted files and generated code.

## License

Egg of Time's source code is MIT-licensed; the game itself is not covered, and third-party components keep
their own licenses. See [LICENSE.md](LICENSE.md).

## Credits

- [GDSeirya](https://github.com/GDSeirya), for all the hard work testing the game and reporting what they
  found.
- [ds-decomp](https://github.com/AetiasHax/ds-decomp) and [dsd-ghidra](https://github.com/AetiasHax/dsd-ghidra)
  by AetiasHax, for the analysis the recompiler builds on.
- [SDL3](https://libsdl.org), [FFmpeg](https://ffmpeg.org) (LGPL, linked dynamically),
  [rcheevos](https://github.com/RetroAchievements/rcheevos) (MIT) and [curl](https://curl.se) for RetroAchievements,
  [minicoro](https://github.com/edubart/minicoro) and [stb_truetype](https://github.com/nothings/stb) (font mods)
  (bundled in `runtime/third_party/`, under their own licenses),
  [xdelta3](https://github.com/jmacd/xdelta) (Apache 2.0, bundled in release kits for xdelta translation
  patches), [Capstone](https://www.capstone-engine.org), and [llvm-mingw](https://github.com/mstorsjo/llvm-mingw)
  and Python in the Windows release.
- Hardware details from GBATEK.
- The LCD filter is based on the [lcd3x shader](https://github.com/libretro/slang-shaders/blob/master/handheld/shaders/lcd3x.slang)
  by Gigaherz (public domain).
