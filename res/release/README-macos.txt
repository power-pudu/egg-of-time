Egg of Time
===========

A native PC port of Chrono Trigger (Nintendo DS), made by static recompilation.

This download contains no part of the game. You need your own dump of Chrono Trigger for the
Nintendo DS, one of:
  USA     YQUE  SHA-1 11f9e8204e484eab42181b210c9f214584be75bf
  Europe  YQUP  SHA-1 a6c69d789a6f2e31b27fba950423bea3c2f30a37
  Japan   YQUJ  SHA-1 afc91a3f1f6c1bd02845b76416239e4dabfae19f

Getting started (macOS, Apple Silicon)
--------------------------------------
Tested on a real Mac: the first-start build and the game work.
1. Extract the zip and move "Egg of Time.app" to Applications (or anywhere).
2. The app is not notarized by Apple, so macOS blocks it at first. In Terminal, run once:
     xattr -cr "/Applications/Egg of Time.app"
   (or open it, then allow it in System Settings > Privacy & Security > Open Anyway).
3. Open "Egg of Time" and choose your ROM file (.nds). It is copied to rom/CT.nds.
   The very first time, macOS may say that Egg of Time is not responding and could not be started.
   Wait: macOS is checking every file of the app (it is not notarized), and the app starts once that
   is done. Later starts are quick.
4. The first start builds the game from your ROM: a few minutes, with a progress bar. Later starts
   begin at once. A new version of Egg of Time builds it again when it needs to.

The build uses the app's own dsd, Zig (its C compiler) and Python; nothing is installed and nothing
is downloaded. Everything the app writes goes in ~/Library/Application Support/EggOfTime/: rom/
(your ROM, saves rom/CT.sav and save states rom/CT.state, F5 / F7), game/ (the built game; if the build
fails, game/build.log has the details), mods/, eggoftime.ini and eggoftime.log (messages and errors).
To update, replace the app with the new version.
The Steam release of Chrono Trigger is for Windows only, so the Connect Steam version page is not shown.

Controls: arrows = D-pad, X = A, Z = B, S = X, A = Y, Q = L, W = R, Enter = Start, Backspace = Select,
F2 layout, F3 swap screens, F4 filter, F11 fullscreen, hold Esc for 3 seconds to quit. Gamepads work too
(hold Back for 3 seconds to quit).
Mods: replacement cutscenes and music go in mods/cutscenes and mods/music, and translation patches
(.ips, .bps, .xdelta, .delta) in mods/translation (see the readme files there). A translation
patch is applied to your ROM when the game is built, in memory: rom/CT.nds stays the unmodified
dump. Patches made for Chrono Trigger (Japan) or (Europe) work too, with your dump of that version
beside them. RetroArch shaders go in mods/shaders/glsl (.glslp, .glsl) and mods/shaders/slang
(.slangp, .slang), and are chosen in System Settings > Shader.
RetroAchievements: log in under System Settings > Achievements, or write "username = <name>"
and "password = <password>" into retroachievements.ini, beside eggoftime.ini: the next start logs
in and keeps only a login token. Achievements count as softcore.
System Settings > Dump graphics saves the game's sprites, backgrounds and text fonts as PNG files
in mods/graphics/dump, for making graphics mods: edited copies in mods/graphics replace them, at the
original size or in HD (see the readme there).

This is an unofficial fan project, not affiliated with or endorsed by Square Enix or Nintendo.
Chrono Trigger is a trademark of Square Enix. Third-party licenses are in kit/licenses.
