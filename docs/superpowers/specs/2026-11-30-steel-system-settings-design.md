# System Settings by touch: the steel screen (touch plan step 5)

## Intent

On Android the System Settings menu is the PC's 256x192 key menu: Up/Down/Left/Right/A/B only, eight small rows,
one long list. Step 5 of the touch plan makes it usable by finger, with the Android keyboard for its text fields.
The user chose a new screen laid out for phones (option B) over making the old menu touchable (option A), and the
game's steel look (A) over a native phone look (B), from mockups (2026-11-30).

## Goals

- A phone-shaped System Settings screen on Android: sections on the left, the section's rows on the right, rows
  big enough for a thumb, the whole width of the window used.
- The look of the one-screen battle UI: steel bars with bevelled rims, the teal frame for the chosen row, the
  game's pixel letters (ui_font), a dark striped backdrop.
- Every row the key menu has, with the same effect: settings, Connect Steam version, Controls, Cheats,
  Achievements (RetroAchievements login, Egg of Time's own), Dump graphics / audio, Quit to title, the confirm
  questions (language restart, dumps, quit, reset achievements).
- Touch: tap a section; drag and fling the rows (as the battle lists); On/Off rows toggle on a tap; rows of a few
  choices step with ◀ ▶ (or a tap on the value: the next); rows of many choices (Shader, Language, font sizes,
  Steam translation language) open a choice list over the rows; questions are Yes / No buttons; a Back button
  (and the phone's Back) goes back a page or closes.
- Text fields (RetroAchievements name and password): a tap opens the Android keyboard; the field shows the text
  as typed; the keyboard's Done ends it.
- A gamepad or keyboard still works in the screen: Up/Down move the teal frame, Left/Right change, A acts, B goes
  back, L/R change section.
- New settings show up by themselves: rows come from the settings table (display.c) and the menu's page logic, as
  Frame skip (a5e5a1a) does.

## Non-goals

- The PC keeps the key menu as it is (it can be opened on PC only by a test switch, for tests).
- No new settings, no change to what a setting does or to eggoftime.ini.
- No portrait layout yet (step 6, layouts).
- No native Android views (no Java UI).

## Anti-goals

- A second copy of the menu's logic: the old and new screens must not drift. Rows, their values and their actions
  live once.
- Slower play: the screen costs nothing while closed; while open, the J7 keeps its 40 fps floor (the game runs on
  behind the menu, as today).

## Approaches considered

1. **Touchable key menu** (A of the first question): hit-test the 256x192 menu. Least work, one look everywhere,
   but rows are small and one long list. Not chosen by the user.
2. **New steel screen sharing the menu's model** (chosen): system_menu.c's page logic (which rows a page has, a
   row's title, value and description, what A / Left / Right do) becomes callable by row; the key menu keeps
   drawing as now; a new file draws the steel screen and turns touches into those calls.
3. **New screen with its own logic**: simplest to write, but every page twice, the drift the user was warned of.

## Design

### Shared model (system_menu.c)

The key menu's pages already compute their rows (page_rows, ch_rows), titles and values (row_title, row_value)
and actions (input's switch). These become small functions taking a row, used by both screens:

- `sysmenu_rows(page, rows)`: the rows of a page (Settings, Steam version, Cheats, Controls, Achievements).
- a row's title, value text, description, and kind: *choice* (a display setting: count and current value),
  *switch* (a choice of two, On/Off or Yes/No), *action* (Controls, Cheats, Achievements, dumps, Quit, Log in,
  Log out, Reset, Steam path), *text field* (name, password), *capture* (a Controls cell), *heading*,
  *achievement* (badge, title, points, description).
- `sysmenu_row_set(row, value)`, `sysmenu_row_act(row)`: what Left/Right and A do now, confirms included (the
  questions stay the model's state: confirm, quit_asked, reset_asked).
- typing state, open/close and the place it opened from stay as they are.

The key menu's input() is rewritten over these calls, with no change in behaviour (its tests: the existing PC
checks of the menu, by keys).

### Sections (new: system_screen.c)

The settings page is split into sections, each a list of rows, empty sections not shown:

| Section       | Rows |
|---------------|------|
| Game          | Language, Connect Steam version, Skip intro logos, Skip intro movie, Quit to title |
| Screens       | Window, Layout, Second screen, Aspect ratio, Zoom, Zoom UI, Fill, Minimap, its size and backdrop |
| Picture       | Resolution, Framerate, V-Sync, Frame skip, Graphics filter, Shader, Color, font sizes |
| Sound         | Mods, Fast forward music, Fast forward sound |
| Touch pad     | Pad: Quick save, Quick load, System Settings, Fast forward |
| Steam version | the Steam page's rows (path, then once connected what the copy is used for) |
| Cheats        | the Cheats page's rows |
| Controls      | the Controls page (gamepad column first on Android; keyboard keys still listed) |
| Achievements  | the Achievements page |
| Tools         | Dump graphics, Dump audio |

A setting missing from the table (a new SET_ row) falls into Game, so it is never lost; the section table lives
next to the descriptions in system_menu.c.

### Drawing

- A layer like the battle UI's (battle_ui_size): window-shaped, 192 pixel rows tall, scaled up like the battle
  UI; drawn by display.c over the whole window while the menu is open on Android, in place of the 256x192 menu.
- Left column (~30% of the width): Back, then the sections as steel buttons, the chosen one teal-lit. Right:
  the section's rows, 24 pixel rows each (label left, description under it in grey when it fits, value right),
  4 to 6 rows visible depending on the window; a row partly shown at the edges, as the battle lists.
- A choice: ◀ value ▶ in a framed box; a switch: an On/Off steel toggle; an action: its value text and ›.
- The choice list: a steel panel over the rows listing the choices, the current one lit, scrolling the same way.
- Questions: a bar panel with the question and Yes / No buttons, as the key menu's dialog, bigger.
- Footer: the chosen row's description when it did not fit under the label; messages (display_message) as now.
- Drawn again only when something changed (a touch, a scroll step, a value, the dump's progress), not every frame.

### Input

- main.c: while the menu is open on Android, touches go to the steel screen (system_screen_touch), not to the
  game or the virtual pad; keys still go through sysmenu_input.
- A tap is a press that moves less than BUI_DRAG_START rows; more drags the list (BuiScroll, fling as the battle
  lists).
- Android Back (SDL_SCANCODE_AC_BACK): back a page / close the choice list / close the menu.
- Text fields: tap → typing = that field, display_text_input(1) (the Android keyboard); the field's text shown
  with a caret; Done/Enter or a tap elsewhere ends it (typing_end), as now.

### Testing

- PC: the steel screen behind a test switch (EGG_STEEL_MENU=1) so pcrun.sh can tap it (EGG_TOUCH_POS points of the
  layer, as the battle UI's "b" points); a unit test in the battle_ui_test style for section/row hit-testing and
  scroll limits; the key menu checked unchanged by keys.
- J7 and S24: open the menu from the pause and from Game Settings, change a choice, a switch, open the choice
  list, log-in field with the keyboard (no real login: no credentials typed), Back; fps while open on the J7.
- Frame skip (a5e5a1a) on: the battle lists still gather right (their settle counts drawn frames).

## Left to the builder

Exact pixel sizes, colours from ui_panel's steel set, the choice-list threshold (my call: more than 5 choices), and
the file split within the model refactor.
