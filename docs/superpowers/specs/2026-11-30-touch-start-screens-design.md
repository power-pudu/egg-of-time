# Touch, step 1: start-up screens with touchable buttons (short design)

Approved 2026-11-30. First step of the Android touch plan (the order: start-up screens; touchable one-screen menus
and the Battle Mode row; the virtual pad; the one-screen DS-mode battle UI; System Settings by touch and the
keyboard; layouts). No release until the Android version is complete and playable.

## Intent

A phone player with no gamepad must get past the screens before the game: today they are text with the choice
marked `> Allow <`, picked with Up/Down and A only. The choices must look touchable and be touchable.

## Goals

- The choice screens (`game_build_choose`: the resume question and its warning, the storage ask, "turn on access,
  then come back", the notes with OK) draw each choice as a wide button stacked under the text: about 200 x 24 DS
  pixels (about 1.3 cm tall on the S24 in landscape), in System Settings' button look (grey panel, the highlighted
  one lit with a teal frame).
- A tap (a mouse click on the PC: Android makes taps clicks) on a button picks it at once. Up/Down and A on keys
  or a gamepad still work as now; B still picks the cancel choice.
- The ROM screens ("No ROM chosen", the wrong-ROM screen) become choice screens: "Choose ROM" and "Quit"; no Quit
  on Android (the system's Back or Home does that).
- Same on every platform: one code path.
- New strings ("Choose ROM", "Quit", if not already in ui_text.c) in the 9 languages, with their glyphs.

## Non-goals

- System Settings, the game's menus, the virtual pad, layouts (later steps).
- The progress screen while the game is built (nothing to choose).

## Approaches

One sensible way, chosen: share System Settings' panel drawing (panel, frame, the BUTTON styles) and draw the
buttons in game_build.c's own screen buffer. Rejected: new art for these screens (a second look to keep up), or
SDL's message boxes (not the game's look, and Android's are tiny).

## Decided

- Text above the buttons wraps as now: up to 7 lines with three buttons.
- A tap is mapped from the window to the shown screen's DS pixels by display.c (as `display_touch` does for the
  bottom screen, here for the screen the start-up screens are drawn on).

## Left to the builder

- Where the shared drawing lives (a small file both use), exact sizes and spacing within the stated button size,
  and how the highlight follows a tap (it may move to the tapped button for a frame before picking).
