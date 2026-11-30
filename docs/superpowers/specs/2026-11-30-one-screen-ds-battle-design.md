# One-screen DS-mode battle UI (Android touch plan, step 4)

## Intent

On one screen (the main screen shown alone: phones, and the PC's Top screen layout), a battle in DS Game Mode shows only
the top screen: the game's whole battle menu is on the bottom screen, which is not shown, so the battle cannot be
fought. Android players must be able to fight DS-mode battles by touch on one screen, with a layout like the mobile
release's (the user's reference video: party bottom left, commands bottom right, a bar at the top), drawn in the DS
game's own style: bevelled grey steel panels, the teal frame of the highlighted button, the game's own icons and font.

## Goals

- Every DS-mode battle menu works on one screen: commands (Attack / Tech / Item, Combo where the party has it), the
  tech and item lists with their scrolling, targets, the help text, running away and going back.
- Corners layout (mockup A, chosen by the user):
  - top left: Run (the game's L+R icon), held to run;
  - top bar: the help text (descriptions, enemy actions, "Blue Imp");
  - bottom left: the party panels (portrait, HP, MP, ATB bar), one per member, stacked;
  - bottom right: Attack / Tech / Item as a column of steel buttons;
  - lists (techs, items) and targets open as a grid above the bottom edge, with Back (the game's B icon) at their right.
- Touch everywhere; keys and gamepads keep working (they drive the same hidden menu, and the layout follows it).
- Every language the game has, in its own font (the text is the game's own pixels).

## Non-goals

- AUTO battle and the character swap button of the reference video: the DS game has neither.
- Tapping a monster on the battlefield to target it (needs each sprite matched to a target slot): a later addition.
  Targets are tapped in the target grid.
- Classic-mode battles (already playable on one screen, with the virtual pad) and the stacked / side layouts
  (the bottom screen is shown there).
- The PC's default: the PC holds Game Mode at Classic on one screen (`ss_classic_only`); this UI shows wherever a
  DS-mode battle is shown on one screen (Android; the PC when Classic is not held, e.g. `EGG_VPAD=1` tests).

## Anti-goals

- A rebuilt battle menu: the game keeps running its own DS menu; this UI never decides what a command does.
- Slower phones: the J7 must keep at least 40 fps in a battle with the UI shown; the PC must not get slower.
- Per-battle or per-enemy special cases: everything goes by the bottom screen's fixed layouts (global fixes).

## Approaches considered

1. Show the battle and the bottom screen side by side in battles. Cheapest, but the picture shrinks (2.5x on the J7)
   and it is not the layout the user wants. Rejected.
2. Relocate the bottom screen's own panels, at their own size, into a strip over the battle. The DS buttons are
   36 pixels tall: three of them take half the picture's height. Rejected.
3. A new layout of our own (chosen). Two ways to fill it:
   - from the game's data in memory (names, lists, descriptions), with our own menu logic: most work and risk;
   - **(chosen)** our own steel frames, small and placed in the corners, filled with the pieces of the hidden bottom
     screen (labels, numbers, portraits, help text) copied into them; a tap on a piece is a DS touch on the button it
     came from. The game's menu runs as on the DS, unseen.

## Design

### Where it runs

- `ss_compose` (single_screen.c, render thread) already knows the scene, the overlay (3 = battle) and the Game Mode
  (config byte 2 bit 7). A DS-mode battle on one screen is `ss_main_alone() && play scene && rt_overlay_resident(3)
  && !classic`. The main screen there is the wide picture (`SS_FROM_WIDE`, w x h with the zoom out's rows), drawn with
  its party / still / UI layers and HD art: the battle UI must not be pasted into it.
- The battle UI is a layer of its own: an ARGB buffer the size of the wide picture (w x h, transparent where empty),
  built by a new `battle_ui.c` from the bottom screen each presented frame, handed to the display beside the UI layer
  and drawn over the picture at the same scale (so its pixels are the game's pixels: the game-themed look). With
  zoom out on, the picture is taller than 192 rows; the layer is laid out in the picture's own rows, its pieces at
  their DS size (they shrink with the zoom like the world does).
- Hit regions: each placed piece records its rectangle in the layer and the DS point it came from (as `SsTaps` does
  for the menus). `video_main_tap` learns wide-picture coordinates while the battle UI is shown: a tap in a region is
  a touch at its DS point (the 60 ms press latch of the one-screen taps applies); outside every region, nothing.
- Run and Back are host actions, not touches: Run holds L+R while pressed; Back presses B.

### Reading the bottom screen

The bottom screen's battle states have fixed layouts (captured 2026-11-30 from the Blue Imp battle in DS mode):

| State | Bottom screen |
| --- | --- |
| Idle | party panels only (each 80 x 26 at x 8 / 92 / 176, y 0; ATB bar on the panel's last rows; the queued action's name under it, y 26-38) |
| Commands | under the ready member's panel: Attack / Tech / Item, steel buttons 76 x 36 at y 36 / 76 / 116, the highlighted one framed teal |
| Tech list | a tab ("Single Tech") under the panels, rows of techs (name, user portrait, MP) full width from y 64, a scroll arrow (y ~172) |
| Item list | two columns of items (name, count) from y 44, a scroll arrow |
| Targets | a header bar with the command ("Attack") at y ~36, a 2 x 3 grid of enemy names |
| Every state | the bottom bar: L+R icon (x 0-32), help text bar (x 32-224), B icon (x 224-256), rows 166-191 |

The state is told by pixel probes at those places (as `map_panel_shown` and the Arena's chooser already do): the
teal frame, the steel buttons' bevel colours, the list rows' frames. The highlighted command / row is the one with
the teal frame. Unknown states (a layout not in the table) show nothing new: the bottom screen's pieces are not
copied and the player still has the keys; the builder logs them (rate-limited) to find them.

Each piece copied is the label inside a frame, not the frame: the pixels of the game's text colours (white letters,
their black outline, the yellow / grey of a highlighted or unusable entry) and the portraits' rectangles, so they sit
cleanly on our own steel.

### Drawing

- Frames: `ui_panel` with `UI_BUTTON` / `UI_BUTTON_LIT` and `ui_frame(..., UI_TEAL)` (the start-up screens' buttons,
  made after the game's), at pixel scale, sized to the label plus a margin: about 18 rows per command button, so a
  command column is about a quarter of a 192-row picture (the reference video's proportions).
- Party panels: a frame per member, the panel's portrait and HP / MP numbers copied in, the ATB bar copied (its
  colour already says ready / filling).
- Layout per state as in mockup A: the command column in the bottom-right corner, lists and targets as a grid along
  the bottom edge (two columns, as many rows as the DS shows), the help bar along the top after the Run button, Back
  at the right end of an open list. Positions in the layer's own columns and rows (the wide picture's), so they reach
  the screen's corners whatever its shape.
- The virtual pad stays hidden in DS-mode battles (as now). The game's own target bracket and hand over the battle
  stay where the game draws them.

### Performance

- Built only in DS-mode battles on one screen; elsewhere nothing runs (no added work in the field or on the PC's
  other layouts).
- A few probes and some hundred small rectangles per frame on the render thread; measured on the J7 (40 fps floor,
  `EGG_LOG_FPS=1`) and on the PC.

## Testing

- PC with a DS-mode copy of a battle state (Game Mode bit cleared in the state's RAM; the scratch ROM as argv[1]),
  Top screen layout, `EGG_VPAD=1` so Classic is not held: `EGG_SHOTS` captures of every state, `EGG_AUTOKEYS` TOUCH at
  `EGG_TOUCH_POS` main-screen points to drive Attack -> target, Tech -> list -> target, Item -> list, Back, Run.
- S24 and J7: the same by `adb shell input tap`, fps on the J7.

## Calls made for the user (check these)

- Zoom out: the layer follows the existing "Zoomed out text" setting. Smaller: the pieces at the picture's scale.
  Original size: laid out on 192 rows and scaled up to the picture's height, as the text boxes are.
- While a list or the targets are open, the acting member's panel moves to the top left under the Run button (as in
  mockup A's tech list); the other panels are hidden until the list closes.
- A new layer drawn by the display (not the vpad's output-pixel drawing): the UI keeps the game's pixel look and
  follows the window's filter and scale like the picture.

## Left to the builder

- The exact probe points and colours, the text-colour mask, and the frame sizes (from captures).
- The states not captured yet: Combo techs (double / triple tabs), the tech list's other tabs, a member's commands
  when two or three are ready, Item used on the party (party as targets), and the scroll arrows at the list's top.
- How the layer's pieces carry HD fonts (the bottom screen's HD sources exist: `present_hd[1]`); pixels first.
