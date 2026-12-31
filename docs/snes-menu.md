# The SNES version's menu program

Where the original menu lives in the SNES ROM and how it behaves, as the reference for the SNES UI Style
(`runtime/mm_snes.c`). The DS ROM does not contain this program (see [rom-files.md](rom-files.md)).

- **ROM:** USA SNES, SHA-1 `de5822f4f2f7a55acb8926d4c0eaa63d5d989312`. HiROM: file offset = address - `$C0:0000`.
- **How it was read:** by disassembling the code. Nothing was run in an emulator. What is marked (guess) was not settled
  by the code. The shop and name entry were only read in part.
- Addresses with four digits are in bank `$C2`; tables written `$FF:xxxx` or `$CC:xxxx` are data in those banks.
- Times are in frames of 1/60 s. Places are pixels of the 256 x 224 screen.

## Program

| Address | What |
|---|---|
| `8000` | Opens the menu. A = what to open, X = its argument. |
| `8002` | Reads the controllers. |
| `8004` | Window and text service. |
| `808F` | What to open -> screen: 0 load, 1 menu, 2 shop, 3 name entry, 4 exit screen (guess), 5 forced party change, 6 save. |
| `81B9` | Scheduler: 8 small tasks at `$B0`; `8249` starts one, `821E` waits a frame, `822B` waits A frames, `8255` ends those in A's bits. |
| `826F` | Main task: each frame runs step `$68` of screen `$67`, from the table at `8292`. |
| `8472` | Frame interrupt's input part; the repeat times are at `84D0`. |
| `E984` | Cursor and buttons of a frame. `$54` is the cursor's place, `$81` where it was. |
| `ED31` | Draws a layout: a list of fill, copy, window, text and upload commands in bank `$FF`. |
| `EAC2`, `EACC` | Sounds: cursor and confirm (the same one), refused. `EABA` plays the one in A: `$B5` equip, `$55` buy and sell. |
| `83B2`, `83CA` | Fade in, fade out. |

### Screens

| Screen | Table of steps | Steps |
|---|---|---|
| 0 Icons | `99CA` | `99CE` open, `9A1B` choose |
| 1 Status and equipment | `9C29` | `9C39` members, `9C70` slots, `9CA5` pieces |
| 2 Items | `AA34` | `AA4A` bar, `AA86` list, `AAC8` one taken up, `AB4A` organize, `AC1D` who can use it |
| 3 Techs | `B353` | `B36D` members, `B3AE` list, `B48E` used on |
| 4 Config | `BF35` | `BF45` icons, `BF6D` buttons, `BF9F` the setting with three choices |
| 5 Exchange | `C621` | `C65D` first member, `C6B9` second |
| 6 Save | `CED4` | `CEFD` files, `CF61` erase question; `CF92` only waits for A or B, and what leads to it was not found |
| 7 Forced party change | `C7A6` | `C7E0`, `C6B9` |
| `0B` Save, opened by itself | `D4F0` | `D506`, then as 6 |
| `0C` Shop | `D519` | `D546` buy, sell or equip; `D58B` buy list; `D645` sell list; `D618`, `D690` how many; `D6C3`, `D715`, `D778` equip |
| `0D` Name entry | `E1E3` | `E21E` letters, `E236` battle mode |
| `0E` Load | `E60B` | `E61B` files, `E6AE` New Game + file, `E705` erase question |

### Cursor places

Six bytes a place: x, y, and the place it goes to by up, down, left, right. Bit 7 set means "the list moves here".
The byte before each table is its length.

| Table | `$FF:` | Table | `$FF:` |
|---|---|---|---|
| Icons | `B518` | Techs | `B7A5` |
| Members | `B71E` | Config | `B59F` |
| Slots and pieces | `B731` | Exchange | `B77A` |
| Items | `B53D` | Save | `B61E` |
| Shop | `B63D` | Load | `B6F9` |

## Input

- **Repeat:** a direction held repeats after 32 frames, then every 5. While a list scrolls, every 4, so it moves without stops.
- **L and R repeat too**, at the same times. In lists they turn a page: **R goes up a page and L down**. The cursor keeps
  its row; at the first or last page it goes to the first or last row. With the slots of the equipment, R is the next
  member and L the one before.
- **Lists that fit** go around from the last row to the first. **Lists that scroll stop at the ends.**
- **Start held** makes lists and members scroll at once, without the slide.
- Buttons go through the player's assignment at `$7E:2993` (confirm, cancel, menu, dash, map, warp, then R and L);
  the defaults are at `FCA9`.
- L + R + Start + Select resets the game (`8523`).

## Screens in use

### Icons

- Six, left to right: status, items, techs, config, exchange, save. Left and right go around; up and down do nothing.
- The page behind is the chosen entry's own page, drawn anew at each move.
- The chosen icon has its own colors (`$FF:CC24` + 16 x entry); the others are gray (`$FF:CC14`). An arrow above and the
  same one flipped below; places at `$FF:BD5E`.
- A: the icons go away and the page behind stays, now in use. B on a page's first step brings the icons back over it.
  B on the icons leaves the menu.
- **Cursor memory** (Config, `$0D88`): on, the menu opens at the last entry, and each page at its last member, item, tech
  group and setting. Off, opening the menu goes to the first entry, and moving over the icons forgets the pages' places.
- No page slides in or out. Only opening and closing the menu fade.

### Status and equipment

- Members: up and down; the right side follows at once. Three show; more scroll 48 pixels in 12 frames.
- **A or right** goes to the slots: 24 frames, 6 pixels each. The member goes to the top while the piece list rises.
- Slots: up and down go around. What can be worn is listed below at once, strongest first. **B or left** goes back.
- A opens the list, which moves up 4 pixels a frame while the description rises from below. With nothing to wear it is refused.
- Pieces: 8 rows of 12 pixels. All nine numbers and the totals show what they would be: one color for better, one for
  worse. A wears it, with its own sound, and goes back to the slots; so does B.

### Items

- The bar has Use/Move and Organize; left and right. The list shows 10 rows and scrolls 12 pixels in 4 frames.
- A takes an item up. A second hand stays on it, two pixels to the right.
- **A on another** swaps the two places. **A on the same** depends on what it is:
  - usable: the windows of those it can be used on;
  - a weapon, armor, helmet or accessory: a page with **who can wear it and its numbers**, until A or B;
  - anything else: put down, no sound of refusal.
- The items keep the order the player gave them. Organize puts them by kind: consumables, key items, weapons, armor,
  helmets, accessories. The cursor then goes back to Use/Move.
- Used on: members of the party only, up and down go around. One that needs nothing is refused. When all are healed, three
  hands blink in turns. After use it stays there until B, or until there are no more.

### Techs

- At the members' step, up and down choose a member and **left and right the group** (single, dual, triple).
- A goes to the list, refused if it is empty; 8 rows. In the list left and right do nothing.
- The member windows show who takes part and each one's MP cost; not enough MP has another color.
- A on a tech that cannot be used in the menu, or without enough MP, is refused. The effect comes 10 frames after
  the A that uses it, and the cursor stays on the targets.

### Config

- Two columns of five icons, `x` 8 and 56. Up and down go around within a column; left and right change column in the same row.
- A flips a setting that is on or off. One with more choices is entered with A and changed with left and right (they go
  around); A or B leaves it.
- Buttons: right gives the action the next button, and the action that had it takes the other. Up, down and left keep the
  change; left also goes back. B goes back without the last change. Start sets all to the defaults.
- The settings' names and what each value does are written below, letter by letter.

### Exchange

- Three of the party at the left, up to four of the others at the right (48 pixels each); more scroll 8 pixels x 6 frames.
- Refused from the icons when there are fewer than two members who can move.
- A takes one, A on another swaps them; B lets go. A second hand blinks on the one taken. The one under the
  cursor walks in place; the one taken has another pose.
- Members the story fixes are dark, and the cursor skips them.

### Save

- Where saving is not allowed the entry is refused.
- Up and down over three files, around. Below: the file's members, time and gold.
- **An empty file is saved at once, without a question.** One in use asks "Erase old save?" with **Yes** already chosen.
- After it, the cursor is back on the file.

## Sprites

The members' pictures play the field's own animations, facing down, all over and over but the tech. The DS has them with the
same numbers in `Chara_Trans/Chara_%04d.NANR` (group "facing down"); its cells are drawn from `Chara/Chara_%04d`.

| Animation | Where |
|---|---|
| standing | everyone else |
| 1, walking | Exchange, the one under the cursor |
| 11, celebrating | Exchange, the one taken |
| 16, a tech | Techs, the caster, once at each use |
| 18, on the knees | the windows of who an item or tech is used on, with HP at a tenth or less |

## Our SNES style next to it

`runtime/mm_snes.c`, `ui_snes_move` and `ui_list_rows` (`runtime/mm_pages.c`), the repeat in `mm_input`
(`runtime/modern_menu.c`) and `mmd_does` (`runtime/mm_draw.c`) follow all of the above, but for these:

- "Overwrite existing data?" starts on No, not on Yes: a wrong press must not lose a file.
- Items change places only with others of their kind: the DS keeps each kind in its own part of the bag.
- "Can be used by:" is in English only; the other languages show the item's name there, as the DS has no such text.
- Bestiary and System Settings are ours, and the texts are the DS's.
- With touch the rows are taller, so fewer fit.
- The icons are 16 x 16 as there, one more (the Bestiary) in the strip; the DS's own in their squares, a choice of "Menu
  icons", are 22 x 22.
- Beside the face goes the word's plate, or with "Element symbols" on Kanjis the kanji of the Japanese version.
- The title has a menu, which that version did not (it went on to its files): a stone window under the logo.
- What has no page of this style is the DS's, not the Modern one's: text boxes, battles, shops, the Epoch's eras, the
  Arena, the Extras, New Game's settings, name entry and the page after the credits (`mm_modern`, `mm_snes`).
