# The SNES attract mode on the title

## Intent

Left alone, the SNES title plays a demo of the game's scenes between staff credit cards. The DS version shows an animated
movie there instead, but its files still hold the demo's rooms, scripts and credits, unused. The port brings the demo
back, played by the game itself, so it gains the port's widescreen, frame rates, filters and Steam assets.

## Goals

- The idle title plays the demo from Zeal to the Epoch over 1000 A.D., in the SNES order, then returns to the title.
- The parts the DS code lacks are rebuilt: the staff credit cards, the bike race and the Black Omen.
- It works from the DS ROM alone, USA/Europe and Japanese, in the Modern and the DS UI Style.
- System Settings gets **Title demo**: Both (default), Movie, SNES. Both plays the movie and the demo in turn, the movie
  first. With Skip intro movie on, the first intro stays skipped, as now.
- The Modern title menu (New Game, Load Game...) plays it on **Y**, whatever Title demo says, with a hint in the bottom bar
  that can be tapped.
- Any button, or a touch, ends the demo and shows the title at once.

## Non-goals

- The SNES title logo inside the demo (the title page already shows it) and an SNES UI Style.
- The Y button in the DS UI Style's title menu: there the demo plays from the idle title.
- Correcting the original cards' spelling ("DIRECTER").

## Anti-goals

- Any change to these scenes in the story. Every fix here (brightness, clouds, race, Black Omen) runs only while the demo
  does.
- Anything of the player's changed by the demo: save files, save states, the resume state, settings, achievements.
- Any cost outside the demo beyond one test of a flag.
- Demo art or text in the repository: all of it is read from the player's files at run time.

## What the game holds (checked)

- **Hub:** room 0x1B1 (script `Atel_0070`). $7F0062 is the step; bit 2 of $7F0057 marks the demo.

  | Step | Next |
  |---|---|
  | 0x01 | Zeal 0x1F5, Blackbird 0x16E, card, Dragon Tank 0x1C, courtroom 0x1B, Flea 0xAD, card, prehistory 0x112, Tyranno Lair |
  | 0x2C | card, Magus's castle 0xA5, Ozzie's hall 0x7D |
  | 0x38 | card, factory 0xE6, Robo on the shore |
  | 0x39 | bike race (command FF 60) |
  | 0x40 | card (FF 61) |
  | 0x48 | Black Omen, room 0x6B (FF 63) |
  | 0x4A | Zenan Bridge 0x87 |
  | 0x4C | Dactyls 0x1F3 |
  | 0x50 | Epoch 0x1B0, 1000 A.D., then the end |

- **Exit:** the demo's scripts watch the buttons themselves; a press sets step 0 and returns to the hub.
- **Cards:** the text is in `PS_BIN/SpecialEvent.bin` from 0x4250: five cards. FF 61 draws nothing on the DS.
- **Crashes:** FF 60 and room 0x6B ask overlay 11 (0x02133624) for SNES routines 0x424D and 0x67D4, which its table of
  87 lacks. Its search has no "not found" case, so it calls garbage.
- **Dark scenes:** 0xA5, 0xE6 and 0x87 show properly when entered directly and stay dark when entered from the hub.
- **Blackbird's clouds:** gaps at both sides in the demo and in a test save with blank story flags; right in the story.
- **Black Omen art:** room 0x6B uses tileset 23 and palette 33 in both versions; in the Steam files they are the ship, the
  planet and the moon. The DS copy of the tileset has not been drawn yet.
- **Race:** the DS has a working race (`CSpecialEventRace`, overlay 11) with its art in `special/`.

## Approaches

1. **The game's own scenes, the missing parts rebuilt in the runtime (chosen).** Closest to the original for what exists.
   The race and the Black Omen are most of the work.
2. The working scenes only. Quicker, but about 20 seconds of the demo would be missing.
3. Running the SNES code left in `SpecialEvent.bin`. It needs an SNES processor and graphics emulator, and the code may
   be incomplete.

## Design

### Start and end

- A new unit, `runtime/attract.c`, owns the demo: its flag, its start, its end and the rebuilt parts.
- When the title has idled, it asks `attract.c` what is next. For the demo the front end starts the field as New Game
  does, but with the demo's party and flags, in room 0x1B1 at step 1.
- The demo ends when the hub comes up at step 0 or past its last step, or on a button. The port then powers the game on again
  (System Settings' Quit to title does the same) and goes straight to the title, so nothing of the demo is left in RAM.
- The runtime watches for the button too, so the race, the cards and the scene changes can be left as quickly.

### Party

- The seven characters with their default names in the game's language. HP and MP as in the SNES demo (800 HP, MP 50 to 80).
- Set in RAM at the start. No save slot is read or written.

### Kept from the player's data

While the demo's flag is up:

- no achievement is counted, RetroAchievements or local (a test run unlocked a local one);
- save states, the resume state, the menus, cheats and fast forward are off;
- Discord keeps showing the title screen.

### The parts to rebuild

- **Hub:** restore the brightness when the hub sends the player to a room. One fix for the three dark scenes.
- **Cards:** at each FF 61, a black screen with the next card's text: small headings, names below, faded in and out as on the
  SNES, at its positions. Text from `SpecialEvent.bin`, letters from the game's font.
- **Race:** the game's own race scene, driven by a fixed run instead of the pad, with no laps, score or results.
  The runtime never draws a race of its own: if the scene resists, work on it stops and the user is asked.
- **Black Omen:** drawn by the runtime from room 0x6B's tiles: the planet turning below as a floor in perspective, the ship
  rising out of it, the moon above.
- FF 60 and FF 63 go to these parts only while the demo's flag is up. The game's own uses of them stay as they are.
- **Clouds:** find what the demo's Blackbird scene lacks that the story's sets up (the story shows it right). The fix is for room 0x16E while
  the demo runs; the Blackbird's rules in the story are not touched.

### Pace

Scene lengths are the scripts' own. The cards, the race and the Black Omen follow the SNES recording. The demo's music
is what its scripts ask for; whether it runs through the scene changes as on the SNES is to be checked by ear.

## Order of work

1. Start, party, end, protection and the hub's brightness: the demo runs through with the missing parts skipped.
2. The cards.
3. The Black Omen.
4. The race.
5. The clouds.
6. The Title demo setting in every UI language, `DESIGN.md`, phone test.

Each step leaves a demo that runs from start to end.

## Checks

- A full run at 60 and 120 fps, Zoom out off and 77, 16:9 and 4:3, USA/Europe and Japanese, Steam linked and not.
- A button press in every scene returns to the title; New Game and Load Game then start clean.
- The save, state, resume and achievement files are byte for byte the same before and after a full run.
- Side by side with the SNES recording: order, cards and lengths.
- The normal race, room 0x6B in the story, and a New Game's opening are unchanged.

## Left to the builder

The way into the field from the front end, how the race is driven, and the exact stats beyond HP and MP.
