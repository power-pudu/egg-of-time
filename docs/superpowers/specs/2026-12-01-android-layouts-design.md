# Android layouts: Portrait and dual-screen devices (touch step 6)

## Intent

The last step of the Android touch plan. Android players need nothing but the APK and their ROM, and should get the
ways of holding the game that phones and Android handhelds offer:

- a phone held upright shows both DS screens, as a DS held open, with the touch pad below them;
- a dual-screen Android device (AYN Thor, Retroid Pocket Dual and the like) shows the bottom screen on its second
  display, as a DS does.

One screen in landscape (Layout Top) stays the default when there is no second display.

## Goals

- **Portrait** is a fourth Layout value, chosen in System Settings > Screens > Layout. Choosing it turns the app
  upright and locks it there; choosing another layout turns it back to landscape (either way up, as now).
- In Portrait the top screen and the bottom screen are stacked at the window's full width, pinned to the top of the
  window; the virtual pad goes in the strip below them.
- In Portrait the bottom screen is touched directly, as on a DS (the game's menus, DS-mode battles); the pad shows
  where it shows on one screen (the field, the world map, Classic-mode battles; `ss_pad_wanted`'s scenes).
- **Second display**: when Android reports a display that can show a presentation, the bottom screen goes there at
  once, with no setting. The main display then shows the top screen alone with the pad, the layout of the PC's
  "Second screen window". When that display goes away, the game returns to the Layout setting.
- Touches on the second display reach the game as DS bottom-screen touches.
- The second display draws with its own GPU renderer and the main screen's Filter (Pixel, Smooth, LCD), Color, HD art
  and HD fonts.

## Non-goals

- Shaders on the second display.
- Telling a built-in second screen from a TV or a cast screen (the user accepted that a cast screen also gets the bottom
  screen).
- Portrait on PC (no orientation there): the value exists on Android only.
- Changes to the PC's layouts or second window.

## Anti-goals

- Any cost on phones and handhelds without a second display: the second-display code starts only when such a display
  is found, and nothing of it runs or allocates otherwise.
- The J7 below 40 fps in any layout (Portrait draws the bottom screen every frame: measure it).
- The PC slower in any way.

## Constraints

- J7 (32-bit, Android 8.1) must hold at least 40 fps; check the S24 (arm64, Android 16) too.
- SDL gives an Android app one window. The second display is reached through Android's `Presentation` (Java), not a
  second SDL window.
- SDL's GL context lives on the display thread; a second context is made current on its own thread, never on SDL's.
- Testable without a dual-screen device: Android's developer option "Simulate secondary displays" (overlay display)
  on the J7 and S24 is a presentation display.

## Approaches

Portrait:
1. **A fourth Layout value, Portrait (chosen).** Reuses Stacked's drawing; the screens pinned to the top and the pad laid
   out in the strip below. Choosing it asks Android to turn upright with `setRequestedOrientation` (Java, by JNI):
   SDL's orientation hint is read at start only.
2. Stacked plus an Orientation setting. Two settings for one choice, and meaningless pairs (Top + portrait). Rejected.

How portrait is chosen: by turning the phone (the sensor picks) was offered and rejected; the user picked the Layout
choice, so lying down never flips the screen.

Second display:
1. A Java `Presentation` with a plain surface, the game writing the 256x192 bottom screen into it (`ANativeWindow`),
   the display hardware scaling it. Cheapest; no filters.
2. **A second GPU renderer on the second display (chosen).** EGL + OpenGL ES 2 on the presentation's surface, on a
   thread of its own; the main screen's Filter applies. More code; runs only on devices with a second display, so
   older phones pay nothing.
3. Java drawing a bitmap handed over each frame. Every frame through Java; slower than 1 with no gain. Rejected.

What a second display does: automatically take the bottom screen (chosen) rather than through the "Second screen"
setting, because on the devices meant the second screen is part of the device.

## The design

### Portrait

- `display.c`: `LAYOUT_PORTRAIT` after `LAYOUT_SIDE` (`"portrait"`, label "Portrait"). Off Android the value is not
  offered (the Layout row and F2 skip it; an ini with it reads as Stacked).
- Drawn as Stacked (content 256 x 384), the destination rectangle at the window's full width and at its top instead of
  centred. The strip below it belongs to the pad.
- Orientation: `EggActivity.setPortrait(boolean)` calls `setRequestedOrientation(SENSOR_PORTRAIT or
  SENSOR_LANDSCAPE)`; the runtime calls it at start and whenever the Layout setting changes (and when a second display
  comes or goes, below). The manifest's `sensorLandscape` stays the start-up default; the SDL orientation hint in
  main.c allows both while Portrait is chosen.
- Pad (`vpad.c`): shown also in Portrait (today `ss_pad_wanted` needs the main screen alone): the field, world map and
  Classic battles, not the game's menus or DS-mode battles (the bottom screen is there to touch). In Portrait the pad is
  laid out in the strip below the screens: the stick zone the strip's left half, A/B/X/Y its right, L and R at the
  strip's top corners, SELECT/START its bottom centre, the extra buttons its top centre. A strip shorter than the pad
  needs lets the pad overlap the bottom screen's lower part.
- A window too short for both screens at full width (under 1.5 times as tall as wide: tablets, foldables, split
  screen): the screens shrink to fit its height, centred, and the pad overlaps them. *Builder's call, ruled at review.*
- Touches on the bottom screen go to the game as now in Stacked (`display_touch`). The pad's fingers keep priority
  where the two overlap, as the pad has over the picture today.
- System Settings by touch: over the top screen, the window's full width (already `layer_rect` / `menu_rect`).
- One-screen features (`ss_*`: wide field, the one-screen battle UI, taps traced to the bottom screen) are off in
  Portrait, as in Stacked: both screens are shown as the DS has them.

### Second display

- Java (`EggActivity`): a `DisplayManager.DisplayListener`; at start and on changes, the first display in
  `DISPLAY_CATEGORY_PRESENTATION` gets a `Presentation` holding a `SurfaceView`. Its surface's life (created, changed,
  destroyed) and its touches are passed to native code (JNI).
- Native (`runtime/second_display.c`, Android only): on a surface, a thread with an EGL context on its
  `ANativeWindow`, OpenGL ES 2: the bottom screen as the main view would show it (the Color setting applied; with
  Mods or HD fonts on, its HD art and HD letters too, at the second display's own scale: the user chose A at review),
  drawn aspect-fit and centred with black bars, with
  the Filter (Pixel: nearest; Smooth: the scale2x picture the main view already makes, or linear; LCD: the grid as the
  main view draws it). It draws each new game frame: the display thread hands it the latest bottom screen through a
  buffer under a mutex, and the thread waits on a condition, so the display thread never waits on the second display.
- While a second display is on: the main view shows the top screen alone (as with the PC's second window:
  `view_layout` gives Top, one-screen features off, `ss_set_enabled(0)`), the Layout row is hidden, the pad shows on
  the main display in play scenes and battles where the DS would use buttons, and the orientation is landscape.
- Touches on the presentation map to the 256 x 192 bottom screen through the same aspect-fit rectangle and reach the
  game as `display_touch` touches do today.
- The display removed (or its surface destroyed): the thread stops and frees its context; the main view returns to
  the Layout setting.
- Nothing above starts without a presentation display: no thread, no context, no buffer.
- The J7's 40 fps floor holds with a second display on too (standing rule for every Android feature): the second
  display's thread skips frames when it falls behind and never slows the game. *Ruled at review from the standing rule.*

### Tests

- PC: `LAYOUT_PORTRAIT` cannot be chosen; the key-menu and one-screen paths unchanged (existing pixel regression).
- J7 and S24: Portrait screenshots (field with the pad, a menu, a DS-mode battle touched on the bottom screen), fps in
  Portrait on the J7 (fair state, at least 40 game fps).
- J7 and S24 with "Simulate secondary displays": the bottom screen on the overlay display with each filter, touches on
  it, the display removed and added back mid-game, fps on the J7 with it on and with it off (unchanged from today).

## Left to the builder

- Exact pad positions and sizes in the portrait strip.
- How the LCD grid is drawn on the second display (shader or tiled texture).
- Where in `EggActivity` the JNI entry points live and their names.
