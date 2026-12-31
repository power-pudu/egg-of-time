# EggOfTime — static recompilation design

Goal: native Windows/Linux/macOS build of Chrono Trigger DS (USA `YQUE`, Europe `YQUP`, Japan `YQUJ`) by translating
the game's ARM9 machine code to C11 ahead of time, linked against a runtime that emulates
the DS hardware the code talks to. Rendering is enhanced (GPU, higher resolution), and the
game starts in Classic (one-screen) mode with the second screen hidden by default.

## Pipeline

```
ROM ──dsd rom extract──> extract/          (decompressed ARM9, overlays, ITCM/DTCM, assets)
    ──dsd init/delink──> config/arm9/       (function bounds, ARM/Thumb mode, relocations)
extract + config ──tools/recomp──> gen/*.c  (one C function per game function + dispatch tables)
gen/*.c + runtime/*.c ──CMake + clang──> Egg of Time(.exe)
```

The original ROM is still required at run time (assets, card reads, overlay loading).
Nothing derived from the ROM is meant to be committed or distributed: `extract/`, `config/`,
`gen/` stay local.

## Why dsd output drives the recompiler
- **Function boundaries and mode:** `symbols.txt` gives every function's address, size, and ARM/Thumb mode.
  Static recompilation needs exactly this, and dsd's analysis already handles constant pools,
  jump tables and DS Protect ranges.
- **Overlay-correct call targets:** ARM9 overlays share addresses (e.g. 0x020fd800 is used by ov000,
  ov001, ov002). `relocs.txt` records which overlay each call/load targets (`module:overlay(3)`),
  or several candidates (`module:overlays(7,13)`), which the recompiler turns into direct calls or
  runtime dispatch.

## Generated code model
- `CPU` context struct: `r[16]`, flags `n z c v q` as separate words, CPSR control bits,
  banked `sp/lr/spsr` for IRQ/SVC modes.
- One C function per game function: `void f_<module>_<addr>(CPU *cpu)`. Any game function can be
  called through the address-keyed dispatch table, so the signature is uniform.
- Intra-function branches become `goto`. Backward branches emit `RT_POLL(cpu)` (pending IRQ / frame
  pacing check).
- `bl`/`blx` to a known function: set `lr`, direct C call. Ambiguous overlay targets and register
  calls go through `rt_call(cpu, addr)`.
- Returns (`bx lr`, `pop {...,pc}`, `ldm ...,{...,pc}`, `mov pc, lr`) become C `return`. A shadow
  return-address stack in debug builds catches code that doesn't return to its caller.
- Branch to another function's start: tail call (`f(cpu); return;`). Branch into the middle of another
  function (dsd external labels): the target function gets an extra entry copy that starts with
  `goto` to that label.
- Computed jumps inside a function (`ldr pc, [pc, rN, lsl #2]`, `add pc, ...`): `switch` over the
  function's labels; unknown target → `rt_jump`.
- Literal pool loads (`ldr rX, [pc, #imm]`) are folded into constants at recompile time.
- Conditional ARM instructions → `if (COND_xx(cpu))`. Flag-setting ops call inline helpers;
  barrel-shifter carry-out is computed only when the instruction needs it.
- Memory: `rt_read8/16/32`, `rt_write8/16/32`. Fast path for main RAM, ITCM and DTCM; slow path
  dispatches to I/O, VRAM, palette, OAM and the card. ARMv5 rotated unaligned `ldr` semantics are kept.
- `tools/recomp/overrides.txt` routes calls to a game function to a runtime C function instead. With `wrap`, the
  game function is still recompiled under its usual name, for the runtime function to call (hooks).
- `swi` → `rt_swi` (HLE BIOS: Div, Sqrt, CpuSet, LZ77/Huffman/RLE, IntrWait, VBlankIntrWait, Halt, CRC16).
- `mcr/mrc p15` → `rt_cp15_*` (TCM setup, cache ops as no-ops, wait-for-interrupt).
- An instruction's scratch values (`m`, `ad`, `v`, `o2v`...) are assigned, not declared, in its block; each
  function declares the set once (`RT_SCRATCH`, recomp.h). TinyCC, which builds the game on the phones, gives every
  block declaration a stack slot of its own: 31 KB a frame in the Mobiclip decoder (`m_mobiclip_itcm_any`), whose
  deep nesting overflowed the 8 MB game-thread stack in the intro movie. Clang's code is the same either way.

## Overlay dispatch
Overlays are loaded by the game's own code (recompiled crt0/FS functions reading the card), so the
runtime doesn't track them through hooks. When a call can land in more than one overlay, the runtime
picks the resident one by comparing the first instruction words in RAM against each candidate's
original bytes, and caches the result per region until the region is written.

## Runtime (C11 + SDL3)
- **Boot:** emulate the post-firmware state. Load the ARM9 binary (still compressed, as on the
  cartridge) at 0x02000000, set the cartridge header copy at 0x027FFE00, then call the entry
  function 0x02000800. The recompiled crt0 decompresses itself and copies autoloads (ITCM 0x01ff8000,
  DTCM 0x027e0000).
- **Hardware emulated at register level:** IRQ controller (IE/IF/IME), timers, DMA, IPC FIFO,
  divider/sqrt units, card bus (KEY2 `0xB7` reads from the `.nds` file), keypad, 2D engines A/B,
  3D geometry/rendering engine, VRAM banking, sound channels.
- **IRQs:** delivered at `RT_POLL` points, `swi` waits and `cp15` WFI. Delivery mimics the BIOS:
  switch to IRQ mode banks, call the handler pointer at DTCM+0x3FFC, restore.
- **OS threads:** NitroSDK switches threads via `OS_SaveContext`/`OS_LoadContext`, which cannot be
  expressed as C calls. Each game thread runs on its own host coroutine (minicoro); these two SDK
  functions are replaced by coroutine switches. They are found by byte signature, as dsd does for
  `FS_LoadOverlay`.
- **ARM7:** phase 1 uses HLE of the ARM7 side of the IPC FIFO protocol (PXI): sound (SND), touch
  screen/RTC/firmware (SPI), power management. Recompiling `arm7.bin` with the same pipeline is
  phase 2 if the HLE grows too large. Its function bounds would have to come from Ghidra, since dsd only covers ARM9.
- **Video, threads:** a line is still drawn when the scheduler reaches it, from the live registers, VRAM and OAM,
  but on several threads (`runtime/strips.c`). The bottom screen's engine draws its line on a side thread while the
  game thread draws the top one's, on frames where the two write nothing in common: each has its own line buffers,
  and the outputs only one engine writes (margins, party, still, UI and shifted layers, the tracked top layer) belong
  to it while the other has none. Lines with rows drawn as another line (`ws_hdma_line` writes registers) are drawn
  one engine after the other. Within a line, the pixel mixing and the text BGs' column fetches (all of a line's in
  one batch, `bg_batch_run`) are split into chunks of 16 or more columns that the helpers, and each caller while it
  waits, take as they are free. What a chunk adds up across columns (BGs seen at the sides, the side colour, the map
  marker) is kept per chunk and merged in column order, so the pixels do not depend on the thread count. Sprites stay
  in one go: in chunks, each walking all 128, they cost more than they saved. `EGG_RENDER_THREADS` sets the threads
  (1: none but the game's); by default 2 on a PC (more were no faster on a laptop with low-power cores, where Windows
  then moved the game thread to one now and then) and the cores less one on Android (the J7, 8 cores: 7 best). On a
  phone where reading the clock is a system call (the J7: 1.3 us, a thousand times a frame), the side thread
  publishes the time as it waits and the scheduler reads that (`strips_ticks_ns`), falling back to the clock when it
  stops moving. While no window shows the bottom screen and the main screen is the top one's (the field, the world
  map, a battle), the bottom engine draws no row at all (`bottom_rows`): they keep the last pixels drawn, their affine
  BGs moved on, and the side thread that draws them is not woken, line by line, for nothing. The map of the
  touch screen, for the minimap and the modern touch screen, is drawn alone (`map_draw`): its panel's text BGs and
  sprites, and only when their registers, entries, tiles, colours or places have changed (some 40 to 70 us a frame
  to know, on a PC). Its picture is prepared for the window (colours, `minimap_cutout`, upload) only then too. On
  the world map at 120 fps this halved the process's CPU time (some 2,700 to 1,350 million cycles a second), most of
  it the side thread's; so it did in a battle.
- **Video, enhanced:** both 2D engines render per scanline in software at native 256×192; `runtime/display.c`
  enhances and presents them: each window frame draws the shown screens into an internal target of N times
  the layout's native size (Auto: the next integer multiple of the size on screen; up to 11x = 2112 rows, the
  largest within 4K), then fits that target into the window, pixels kept square (but for Pixel shape). Filters (F4): Pixel (nearest
  throughout, integer scaling), Sharp (nearest to the internal size, then a smooth fit), Smooth (Scale2x applied
  twice for 4× edge-smoothed art, then smooth scaling), LCD (DS) (Sharp, with the DS screen's pixel grid
  multiplied in: Gigaherz's lcd3x shader, public domain, whose factors depend only on the place within a screen
  pixel, so one pixel's worth at the internal scale is a small texture tiled over each screen with
  SDL_BLENDMODE_MOD; no shader pipeline needed, and the GPU does it on any renderer).
- **Pixel shape** (Square (DS), the default, or SNES (8:7), `pixel_width`): the sprites were drawn for the SNES, whose
  pixels a TV showed 8:7. Only the last fit into the window stretches (`dest_rect`), so text boxes, HUD and minimap
  in the picture widen too; the modern menus and replacement movies do not. The wide views ask for fewer columns (16:9:
  298), never under 256 (Original comes out 1.52:1). The bottom screen alone in a window or on a second display keeps
  square pixels; sharing the window with the top one, it widens with it, the modern touch page as a 4:3 picture.
- **Widescreen** (Aspect ratio: Original (4:3), 5:3, 16:9 (the default), Ultrawide (21:9), Fit screen = the window's shape): shows
  more of the world instead of stretching. The display asks the renderer for margins (`video_set_wide_margin`,
  up to 96 columns a side: 5:3 = 320 columns, 16:9 = 340, 21:9 = 448); the top screen's engine draws text and affine BGs,
  sprites (X wraps at 512: beyond the left margin is the right one) and windows (their edge columns extended;
  edges the game sets line by line through its software HDMA, such as the rays of Lightning II, carried on along
  their slope, or drawn from the two straight edges fitted to the window where it is a ray shape; their bolts, a
  256-wide SNES picture, reflected at the screen sides; only unscrolled: the ice of Ice II, one picture on such a
  map slid onto the enemy by the scroll, landed at scroll 0, 464 and was reflected beside itself) across them. Single screen mode uses the wide picture in
  the field (current scene: ov000 vtable 0x02115558), the warp (ov010), the world map (ov002), the race (ov011) and the Epoch's cockpit over the lava (ov011,
  vtable 0x02148d3c);
  other scenes stay 4:3, centred.
  - A 256x256 text BG whose on-screen map is one fully opaque tile throughout (`solid_256`) is a flash of colour:
    the field's red flash when the party takes damage switches BG0 to such a map (BG0CNT 0x0e00) blended over the
    rest (BLDCNT 0x1e41). It fills the margins and the zoom out's rows with that tile, beyond the room's ends too,
    unless it is blended over the room there (with Fill screen sides off, beyond the room stays black): the
    Mammon Machine's hall keeps such a map on BG0 as a steady glow. Its text box switches BG0 from that map to the
    box's, which counts as a box layer like a switch from a 512-wide map (`frame_solid`), so the box goes to the
    zoom out's UI layer and the glow goes on beside and under it.
  - The field keeps each BG in a 512x256 map used as a ring and only keeps the 34 columns around the 4:3 view
    current (scroll handler ov004 0x0213bcb0: per layer, generator 0x02137144 / 0x02137734 / 0x02137c4c into a
    staging buffer, uploaded into the ring at origin-1 / origin+32 by ov004 0x02137e2c and main 0x02046754).
    `runtime/widescreen.c` writes the margin columns itself before each frame, from the room map (metatile ids
    at `*(0x0207b518)` + 0x1000 + 0x40 * layer, rows 0x100 apart, 9th id bit at +0x10c0), the metatiles
    (`*(*(0x020708d4) + 0xc / + 0x10)`, 2x2 tiles of 3 bytes) and the scroll state `*(0x020708e0)` (camera column
    +4, row +8, map masks +0x1a, ring origins +0x8e); layer 2 goes to BG0 (palette through the table at
    0x02058714), layers 0 and 1 to BG2 and BG3, their priority tiles to BG1. That model reproduces every cell the
    game itself drew in the Millennial Fair. A layer is filled only while its BG scroll is within a tile of its ring
    origin (walking, the origin in RAM is a tile ahead of the scroll for a frame at each tile, and that frame's entering
    column shows too; without hidden guard columns, at 60 fps, a stale one was seen at the view's edge;
    the margins take the tiles every filled layer shows at its own fine scroll; on Zenan Bridge BG0
    stays at 0, 0 while BG2 and BG3 sit 6 rows lower and show a 25th tile row).
    A layer is also filled only while the model reproduces what the game itself drew in the 4:3 view (9 cells in
    10, priority tiles left out; `bg_holds_layer`; a view of priority tiles alone, location 0x178's lights in the dark
    all on BG1, goes by those being empty, as the fill leaves them: not filled, the zoom out's rows above the view
    showed lights from the BGs' old rows, gone as the camera brought them into the 4:3 view): some rooms put a picture of their own on BG0 or BG3 that never
    scrolls, so its ring origin stays 0, 0 and agrees with its scroll. The prison bridge: BG3 holds a fixed
    256-wide sky (tiles 0x199.. in order), BG0 is mostly empty, the room on BG2 pans; filled from the room map,
    the margins showed that map scrolling with the camera beside the still sky. Such a BG at scroll 0
    (`ws_picture_bgs`) shows the screen reflected in its margins (`mirror_bg`, as the battle bolts), so the sky
    and its mountains go on at both sides and hold still. A shaking screen (the Dragon Tank's charge: HOFS 0-1, VOFS
    0-3 on every BG) moves it a few pixels: it still counts, reflected at the picture's own sides; at any scroll but
    0 the margins had shown the map's other half, which blinked. Both scrolls count: the elevator ride's shaft walls
    (location 0x1a2, BG3 at HOFS 0 scrolling down its own ring against the camera) were taken for one, held still by
    camera smoothing and gone from the screen, the platform alone in the dark.
  - Rooms narrower than the view: the margins show what the map holds beside the room, its tiles repeated (the
    map wraps at its masks) or neighbouring rooms (a house's map holds several). Fill screen sides (System
    Settings, shown with a wide aspect ratio): Yes keeps that; No (the default) draws black beyond the room
    (`ws_room_span`: the room's bounds in metatiles at `*(0x020708e0)` + 0x16 left, + 0x17 right, inclusive, the
    ones the camera stays within, against the camera's x at 0x020760f8; BG0's scroll is no measure, since some
    rooms animate it, e.g. the Geno Dome's, whose edge then wobbled and let sprites show beside the room), so the
    room shows as the original. That camera is already the next frame's, so `video.c` moves the bounds to the frame's
    own: when a shake stepped it, a column beyond the room stayed unclipped, and with camera smoothing the prison
    bridge's sky (still layer) showed through it.
  - Connect Steam version (System Settings, after Language, a page of its own): Steam version path says Connected!
    once a Steam copy of the game is found, else A opens the system's folder picker (`SDL_ShowOpenFolderDialog`)
    and the folder chosen is tried and kept as `steampath` in eggoftime.ini. Only `resources.bin` is needed there, so a
    Mac or phone can use files copied from a PC. On Android `EggOfTime/steam` (made at start) is tried first; SDL
    has no folder picker there, so `EggActivity.pickFolder` opens the system's, and `steampath` is the folder's
    content:// tree URI, its read access kept across starts. `resources.bin` is then held open, and a file beside it is
    looked up by `EggActivity.folderFile`, on a thread of its own (`se_open`): the game thread runs on a coroutine's
    stack, where a call into Java aborts the app. Rows that can do nothing are hidden: achievements off Windows;
    cutscenes, music and sounds in a build without FFmpeg (`EGG_MEDIA=OFF`). Once connected the page lists what the copy is used for, each Yes by default: Import extended maps (`steamedges`, below), Trigger Steam achievements,
    Override cutscenes (Movie mods, below), music (Music mods, below) and sounds, Use Steam translation and, with
    it, Translation language (the copy's `Localize/<code>/msg/` folders).
  - Steam presence (`runtime/steam_presence.c`, Windows): with a Steam copy connected, Steam shows the player in
    the game while Egg of Time runs. The copy's `steam_api.dll` is 32-bit, so `egg-steam.exe`
    (`tools/steam_helper/egg_steam.c`, built 32-bit by the same llvm-mingw with `--target=i686-w64-mingw32`, shipped
    next to the executable) loads it, sets `SteamAppId` from the copy's `steam_appid.txt` (613830) and calls
    `SteamAPI_Init`, then runs callbacks until its standard input closes; a job object (kill on close) ends it with
    Egg of Time. Its answer line (`ok <app id>`, or why not: Steam not running, game not owned) goes to the log.
    Nothing of Valve's is shipped: the DLL is the player's.
  - Trigger Steam achievements (`steamachievements`): the Steam release's 13 achievements are the 13 endings, in the
    order of the Extras' Ending list (`ChronoTrigger_achievement001` = ending 1, Beyond Time, ... 013 = the
    epilogue; the Steam copy's ending titles list them so). The game keeps the endings seen in its system data, a
    bit each: u16 at 0x02074558 (JP 0x02074578; object 0x02072088 + 0x24d0, read by main 0x0202dfc0 for the Ending
    list; loaded with the system data, all set in a completed save). Each frame (`sp_frame`, at VBlank) the bits not
    yet sent go to the helper as `unlock <api name>` lines on its standard input, so endings a save had already seen
    unlock once it loads. The helper asks for the player's stats (`RequestCurrentStats`), keeps unlocks until they
    arrive (GetAchievement fails until then), then `SetAchievement` for each one not yet unlocked and `StoreStats`
    (Steam shows its notification), answering `unlocked <name>` to the log. Flat API (`SteamAPI_SteamUserStats_v012`
    and `SteamAPI_ISteamUserStats_*`) through GetProcAddress.
  - Use Steam translation (`steamtext`, No by default) in Translation language (`steamlang`: a code of the copy's
    `Localize/<code>/msg/` folders, every one listed), `runtime/steam_text.c`: the game's text in that language. The
    game reads its 75 text files (`msg/big/*.msg`, `msg/small/*.msg`) from the card as a scene needs them and drops
    them after, except 3 it keeps from boot (the title menu, the load screen; 107, 107 and 347 strings at
    0x02235cdc, 0x022369b8, 0x02237664). The language is served before the game starts (`st_init`, after the graphics
    mods), and changed at once in game (`st_frame`, at VBlank on the game thread, about 80 ms): the files are rebuilt
    and served, then every copy of a text file in main RAM that is still byte for byte the file as served before
    (a 4-aligned `"\0\0\0\0TEXT"` and its whole served length: a changed copy, or a freed block reused, no longer
    matches and is left alone) is written over with the new one and zeros after it, when the new one fits in it.
    Every file is served at its own size, no larger: the game keeps the text files it reads in a 256 KB heap
    (0x0224e808) that a battle fills to its last 20 KB (the first Blue Imp battle in Guardia Forest: 14 files and
    msg/big/monster.msg). Served with room for any language (+30% each, once done while a Steam copy was connected),
    monster.msg found no room and the battle waited for it forever. Text already drawn keeps its language until
    drawn again; a copy that does not match, or that the new file does not fit in (a longer language), takes the new
    language when the game reads the file again. The extra letters below are a fixed function of the character, so
    text in RAM keeps meaning the same letters.
    System Settings > Language lists the copy's languages after the game's own (`display_setting_count/get/set`):
    choosing one sets `steamtext` and `steamlang`, served at once; the restart prompt asks only for a change of
    the game's own language. The menu's text follows the Steam language chosen (`display_ui_language`), the
    game's screens' runtime texts the one served (`ui_game_language`); the firmware language stays the game's own.
    A `.msg` file: `"\0\0\0\0TEXT"`, u8 slots, u24 strings, u32 file size, then a u32 offset per slot, string by
    string (the last slot ends at the file's end). USA and Europe have 4 slots (1 English, 3 French, 0 and 2 empty:
    their end code alone), Japan 2 (0 Japanese, 1 English). A slot is UTF-8 over the game's codes (decoder main
    0x0203d800: 1-3 bytes, 16-bit codes), ended by the file's end code (2 big, 0 small). A code below the font's glyph
    count (big 366, small 359, numbered differently: `e` 0 in the big one) is a glyph, 0x16E-0x19C are controls (0x11
    line break, 0x16F number, 0x178-0x17E names, 0x17F page, 0x180 CT, 0x195/0x196 wait, 0x198 auto end), and any
    other is passed to the glyph routines (draw main 0x0203d518, advance 0x0203d4fc) as a glyph number, unchecked
    (0x800 reached them and drew blank).
    The Steam text is `Localize/<code>/msg/<name>.txt` (BOM, CRLF), a line per string, some files keyed
    (`MSG_...,`, `FLD_KMES0_002,`), with tags (`<CT>`, `<PAGE>`, `<NAME_LUC>`, `<WAIT>0a</WAIT>`, `\` a line
    break). No table of the codes is kept: they are learned from the game's own files, each font apart, by lining up
    the Steam lines of the game's languages with their slots (USA and Europe: English with 1, French with 3; Japan:
    Japanese with 0, English with 1). Files with as many lines as strings first, then the others, paired by a longest
    common subsequence of what they already encode to; a letter or tag takes the code that 90% of its votes give
    (up to 2 codes in front of a line skipped: an item's icon). The English lines then encode to the ROM's own bytes
    for 15859 of 15956 strings; `<BTN_CONF>` (3 lines) and `<ICON_DEF>` (1) have no DS code.
    A file is rebuilt from the chosen language's lines (paired with the reference language's by key, else by place
    when the counts match: Korean `start.txt` has 124 lines to English's 98), each slot holding text taking its
    string's line, after the codes its own text has in front (icons). A string whose line is empty, or does not
    encode (a tag with no code, Korean `<SHARP>`), keeps the game's text: de 132, ja 560, ko 528, zh-Hans 532. The
    rebuilt files are copied to a buffer of their own (4-aligned) that card reads find past the ROM's end
    (`rt_rom.more` from a 0x200-aligned address: `rt_rom.data` never moves, `sdat.c` keeps pointers into it) and their
    FAT entries (header 0x48) pointed there, so the game's card reads find them: 190-280 ms in all
    (learning included), the files 109 KB larger in German at most (both of the game's slots take the language: the
    menus and the load screen checked), smaller in Chinese, Japanese and Korean. A file whose bytes differ from the
    dump's (`rt_rom.path`: a translation patch changed it) keeps its own.
    Letters the game's fonts lack get glyph numbers from 0x1000 (`gfxfont_extra`; the Japanese big font has 1501
    glyphs): the character itself, or 0xE000 + it below 0x1000 (the private use characters get none), up to 0xFFFD,
    three UTF-8 bytes. A fixed function of the character: the text in RAM, a save state's included, means the same
    letters whatever order a session met them in. Both glyph hooks always take a number from 0x1000 up (the game's
    own routines would read past its glyph table), and one this session has no letter for draws nothing. They are
    drawn from TrueType (`gfx_font.c`): the font mod's .ttf when it has the letter, else the language's system font
    (Windows: Yu Gothic, then MS Gothic for ja, Malgun Gothic ko, Microsoft YaHei zh-Hans, Microsoft JhengHei
    zh-Hant; elsewhere Noto Sans CJK), then Segoe UI, YaHei and Malgun (DejaVu Sans). The glyph hooks run while any
    extra letter exists, Mods on or off, and the screens draw in HD (`hd_source`): at 1x Korean was blobs. A
    fullwidth letter (U+FF01-FF5E, U+3000) the font lacks is its plain one: Japanese and Chinese write digits and
    Latin letters fullwidth, the tables the game builds numbers and names from included, and "Frog" and "199" came
    out spaced in wide system-font letters. Nothing of the Steam text or the system fonts is written to disk.
    `EGG_STEAMTEXT_CHECK=1` checks the codec against the ROM (every file rebuilt identical, every slot's codes round
    trip, the alignment) and exits; `=<code>` also counts that language's letters the fonts can draw and its lines
    that encode.
  - Import extended maps: beside a room, the tiles the game's Steam release draws there (`runtime/steam_edges.c`),
    in widescreen. It is read at start-up from the player's own copy (`steampath`, else `EGG_STEAM_DIR`, else Steam's
    registry key or home folders and every library in `libraryfolders.vdf`; a folder picked in the menu while none
    is connected is read then): its `resources.bin`, blocks XORed with an LCG keystream and gzipped (`runtime/inflate.c`,
    no zlib), keeps per location (the game's ids, the DS rooms' too: 635 of them, up to 668) the cells past the room's
    sides (`Game/field/mapext_bin/mapext_<location>.bin`: four planes of 16-px cells, layers 1 and 0 below the sprites
    and the tiles over them). Nothing of it is written to disk. A room's edges are a grid of 8x8 tiles per BG (layer 0
    BG2, layer 1 BG3, priority tiles BG1, as the margins' fill lays them out), built (1-13 ms) on the frame its
    location, bounds, metatile table or BG2 tiles change, from the Steam release's pixels alone, and again once they
    have held 8 frames (the room's tiles in VRAM) with the room's own tiles where they are the same: built only then,
    the sides were black through the fade into a room (the Millennial Fair into Gato's room). A cell names one of the
    room's metatiles 0-511, defined as the DS game defines them (`ChipTable`: the same 3 bytes a corner; equal to the
    DS RAM's in every room tried), so where they match and the DS tile in VRAM has pixels it is the DS map entry,
    drawn from the BG's own tiles: animated, with HD art and the room's fades. Leaving a room, the game sets the next scene's location
    some frames before its room (the Telepod's room read the fair's 0x1b7 for 15 frames): a location whose edges do not
    fit the room on screen (their width the room's and up to 8 columns a side) is not taken, and the room keeps its
    edges; taken, the fair's map was laid against the Telepod's 16 columns and the sides went black until the fade. A redefined metatile, a tile the DS does not load, and the pictures
    the Steam release added (pages 2 and up, `cgext*` sheets) are drawn from its pixels (its chip sets, `cg<set>.bin`)
    in the room's palette (`se_picture`). Two cells on one BG tile are merged into a picture. `steam_line` draws them
    into the BG lines past the room's columns, at the world pixel each BG shows there (`ws_steam_bg`: the fill's
    column and row on that layer, with the view's shift), and the room's span for the view's shift and the black
    beyond it widens to the edges' outermost cells (`ws_view_span`), so the view stays centred where Steam's edges
    go on. Not beside a radial picture (Lavos's core), nor where a layer they are drawn on (BG1-3) repeats into the
    margins (the Epoch's flight, BG3's clouds): those keep their own sides. A layer they leave alone may repeat: the
    Telepod's room (0x8) has its warp swirl drifting on BG0 under the room. Where the edges are is beyond the room for
    the BGs they are not drawn on (BG0): they show there only what they show beyond the room (an effect's own map, a
    layer repeating into the margins, not one repeating behind all of theirs). Shown as the room, BG0's ring beside
    the screen, which the game never writes, showed through the holes of the Steam release's trees (the swirl, single
    pixels moving every 16 rows) and as teal strips at the cave 0x1da's far sides. With zoom out, a text box's lines draw BG1 from the room as the frame started (under the box while the field slides); its margins are the BG's own line there, edges included: rebuilt from the frame's map, Guardia Forest's (0x13) right side showed the room's trees beside "Obtained Strength Capsule!". Checked in the Millennial Fair's Gato room (0x6: the forest on both sides), the cave 0x1da (rendered
    from the Steam data alone, the same cliffs), the Black Omen's battle room (0x134) and 2300 A.D.'s 0x10c.
    Beyond the room is black unless the screen's own side columns (8 each side, sprites left out) showed one
    colour alone the frame before (`void_col`): the Blackbird's halls are one screen wide, their map dark grey around
    them within the room's bounds, and the screen showed a grey box between black margins.
  - Rooms one screen wide with a layer scrolling on its own (the Epoch in flight: a 16-metatile room, the Epoch on
    BG2, the clouds on BG3 scrolling down while the camera stays; BG3's 512-wide map holds a sea of fire in its
    right half. The Epoch parked, location 0x1d9 with Take off / Get off: the water on BG0 drifting both ways):
    such a layer (BG0 or BG3 off its ring origin while BG2, the room's own, is on it, so a shaking screen does
    not count; `ws_repeat_bgs`) is a 256-wide picture (one screen wide by the room's width, wherever the camera
    is: Lavos's room shaking as the party falls, location 0x1d3, put the camera at x 1, and taken for a room
    spanning -1..255 that frame forgot what repeated, the margins blinking black and the view narrowing), so its screen columns repeat into the margins, and beyond
    the room the other BGs are left out, with Fill screen sides on or off; BG0 or BG3 alpha-blended onto such a
    layer repeats with it (the parked Epoch's water is lit by a grey BG3 added onto it, BLDCNT 0x014a, 16/16;
    without it the sides were dimmer), and keeps repeating while the room stays: as the Epoch warps the game
    brightens instead (BLDCNT 0x00bf, BLDY up to 8), the opaque grey then covers the water, and the sides had kept
    the bare water). The clouds tile without a seam; the
    water shows a faint one, its map not quite periodic. A layer once seen off its origin keeps repeating while
    the room stays: in passing, its scroll meets the origin (the clouds at VOFS 0 and 256, a frame each), which
    blanked the sides. So did BG2's own steps: walking, the ring origin in RAM is a tile ahead of the frame's scroll
    for one frame at each tile, so what already repeats carries on through a BG2 a tile off. A layer within a tile of its own
    origin counts as on it: the shaft walls, a tile every 4 frames, repeated into the margins at each step and blinked. It starts repeating once off its
    origin two frames running: Dalton's beam (location 0x19e) moves BG0 to its effect map, scroll and ring origin a
    frame apart, and the one frame they disagreed latched BG0, BG3 blended onto it with it, and BG3's map showed
    beside the room until it was left. Only a layer the screen shows at its sides repeats (seen in the 4:3 picture's 8 side
    columns the frame before, on top or blended under the top, text box lines left out): at location 0x71 (Marle
    back, beside the gate) BG0 holds bubbles drifting at priority 3 under the opaque room, seen only through the
    time gate's hole mid-screen, and they had filled the sides.
    BGs that are not the room's (its rings are 512x256 text maps) go on as drawn beyond the room, with Fill screen
    sides on or off: a battle effect on a 512x512 map (an enemy's "Rainbow Storm: Poison Cloud" over the starry
    one-screen room: BG0's black bubbles, scrolled line by line, over the stars of BG3 coloured line by line through
    palette entries 0xc1-0xc3) had stopped at the 4:3 picture's sides.
    Rooms whose repeating layer holds a picture wider than the screen in its own 512-wide map (`wide_picture_rooms`,
    by location id; `ws_wide_picture_bgs`): Lavos's room (0x1d3), the ripples around him on BG3, whose map goes on
    with the rings on both sides. Its 256 columns repeated showed seams at the 4:3 picture's sides, and in the room's
    first frames (the fade to him), before the layer was seen scrolling on its own, the margins were black: a box. Such
    a layer is drawn as it is beyond the screen's sides and the room's ends (as `own_bgs`), from the room's first frame,
    and never filled from the room map. So is BG0 there, which BG3 is blended onto (BLDCNT 0x014a, 16/16): left out
    beyond the room, the sides were darker than the 4:3 picture through the fade.
  - The parked Epoch (location 0x1d9, `parked_epoch`): its bounds are metatiles 0-31, but its map's right half holds
    a second Epoch (its wing showed in the right margin), so the room ends at 15. It has no Steam edges: they lie past
    that Epoch, and the view widened to them showed the wing. Both go by this room alone, never by what its layers are
    found doing: the wing came back each time that changed for another room (#119). It is told by the room itself
    (`room_print`) once seen: taking off, the location reads the destination (0x1f7) for a few frames before the scene
    changes. While its age selector is open, the shifts kept for its layers (`bg_shift`) are left alone: the selector's
    had spoilt BG3's, a dark strip in the white fade.
  - Rooms looked at from one end (`end_rooms`): the view stops at that end of the room alone, the scene at that
    border of the view. The Blackbird's right wing (0x16c) is one screen wide, the plane's side and door at its left
    end, and its left wing (0x16d) the same the other way round; centred, the party stood out of the door mid-screen
    with clouds beyond the plane too.
  - With Fill screen sides on, a layer repeating into the margins (`ws_repeat_bgs`: the clouds there, the Epoch's
    flight) leaves the rest black beyond the room (room_clip) all the same, so the view stops at the room's ends as
    with it off (the rows above the wing were black once the text box no longer covered them).
  - A 4:3 view that has stayed outside the room's bounds for 8 frames (`view_outside`) has no room ends: the
    Blackbird seen from above (0x16e) is a cutscene the game pans by scrolling the BGs, its camera held below the
    bounds, whose ends had shifted the view 85 and 232 pixels off and cut the plane at them. A room loading has the
    camera outside the new bounds for a few frames only (after the Lab 32 race), so the view's shift holds then; a
    camera beyond the map itself (the Blackbird's, row 528 of a 512-row map) has none at once, or the scene's first
    frames had them.
  - Characters: two culls kept them inside the 4:3 view. (1) The field object loop (ov004 0x02130a10) draws an
    object only while ov004 0x02130dbc finds its tile within the camera columns `*(0x020708e0)+4 - 4 ..
    +6 + 4` (and rows); those fields are the camera's own, used by map streaming too, so the wrapper
    `rt_ws_object_visible` (`wrap` override) widens them by the margins only for the call. (2) NitroSDK's G2D
    renderer culls sprites to its view (top screen surface at 0x02058070: x, y, width, height in 20.12; normally
    0, -1, 256, 192) and places them relative to its top-left; in the field it is set to -margin, 256 + 2 *
    margin, so sprite X counts from the left margin (the renderer reads the view back, `ws_sprite_origin`), and
    put back elsewhere (also after loading a state saved with it widened).
    Both go with the view's shift at a room's ends: the object cull is widened to the shown view (the margins moved
    by the shift), and the game places an object's cell at its X from the camera in 9 bits (-128..383, the DS
    screen's middle +-256), so `rt_ws_draw_cell` takes, of X and X +- 512, the one nearest the view's middle. At a
    room's left end the shift (85 px) and the right margin reached past 383: creatures there wrapped to the left,
    culled, until the camera came closer.
  - Battle UI: battles run in the field scene, and their menus are sprites in screen coordinates (boxes with
    their text, the command cursor), while gauges, damage numbers and characters are world sprites. The scene's
    draw (main 0x02041940) uses one renderer surface (scene secondary base `*(0x0207088c)` + 0xd748): it saves
    the surface's own view (0, 0, 1024 wide: screen space, no culling), draws world sprites with the G2D view
    above, and puts the own view back for the screen-space ones. In the field the runtime starts that own view
    at -margin too (`set_screen_view`), so the UI keeps its 4:3 place, centred, lined up with the world sprites
    (found with a write watch on the OAM buffer at 0x0224a418, `EGG_WATCH_WRITE`).
  - Battle margins: a battle keeps the room on screen but reuses the room map (0x0207b518 -> + 0x1000, the
    metatile rows) for its own data, so filling the margins from it showed tiles from elsewhere. The runtime copies
    the room map's rows each frame while the field runs and fills from that copy while ov003 is resident, and after
    the battle until the field has put the map back (it matches the copy again; or the room changes, or 600 frames
    pass). Save states keep the copy in an optional last block (`ws_room_copy`, `rt_state_optional`): states
    saved before it load without it, and a battle loaded from one of those shows the reused data in the margins.
  - World map (ov002, scene vtable 0x02120a68): its own streaming (ov002 0x0211ac64, writers such as 0x0211af10,
    found with a write watch on a BG3 map cell) keeps 17 of the 32 metatile columns of each 512x256 BG1-3 ring
    current. The world object `*(0x0207088c)` + 0xddc0 has per layer the view's world position (+0x22a4 / +0x22ac),
    the 96 x 64 metatile map (+0x22b4) and the 2x2 metatile sheet (+0x2a4 + 0x800 * layer); the runtime fills the
    margins' columns from them (checked against every cell the game drew). Its sprites go through the game's
    SNES-style code (ov005 0x0212bcdc), which keeps a piece while X + 15 < 0x10f, writes a SNES OAM table with
    9-bit X (`*(0x0207b520)` + 0x700, high bits + 0x900), and ov002 0x0211cb44 / 0x0211cbb4 turn it into DS
    sprites reading X 256-511 as negative. The SNES 16-bit compare (main 0x020305ac) is replaced by
    `rt_ws_snes_cmp`, which widens that one test (return address 0x0212c0e4) by the margins, and the wrapper
    `rt_ws_world_sprite` (ov002 0x0211cc20) puts an X below -128 back at 256 and up: the right margin. Objects
    also keep an on-screen flag (ov002 0x0210cd24: X - camera + 16, negative values wrapped at 0x600, below
    0x120; the birds go away once it clears), widened the same way at its compare (return address 0x0210ce50).
    Maps smaller than the world's 96 x 64 (the cutscene of the Epoch over the dome island in 2300 A.D.: layer 3 holds
    metatiles in columns 0-50 and rows 0-37 only, id 0 beyond, a flat green in the right margin with the camera near
    that end): the view stops at the map's ends as at a room's in the field (`world_shift`, the extent being where
    layer 3's ids are not 0; only when it is smaller than the whole map, so the world maps are left as they were). The
    shift is the frame's own (the BG scroll is the camera's): the margins are filled around the shifted view, the BGs
    moved by all of it, the sprites (in 4:3 screen coordinates) too, and the sprite tests above and the choice of X
    or X + 512 (Y or Y - 256) go from the shifted view. The camera smoothing's camera (`ws_camera`) has the shift in
    it: it pairs the camera read the frame before with this frame's shift, and the explosion's shake (the camera a
    pixel either way every few frames) slid a column past the map's end into view, green.
  - Text boxes: for the box lines the game switches BG0/BG1 mid-frame to one-screen (256-wide) maps (BG0CNT
    0x0818, BG1CNT 0x0914, VOFS 384), which would repeat in the margins; the renderer draws a 256-wide text BG
    in the screen columns only. In the margins of those lines it keeps the layer as the frame started (BGxCNT,
    scroll, priority and BLDCNT/BLDALPHA from line 0, `margin_bg`), so the room goes on beside the box.
  - Race against Johnny (Lab 32, ov011, scene vtable 0x02148574): mode 1, the road an affine BG3 (1024x1024,
    wraparound) shown below line 57 through WIN0/WIN1 (left and right halves), so its margins are drawn as they
    are. Above it, outside the windows, BG0 (skyline), BG1 (sky) and BG2 (mountains) are 256-wide text maps that
    tile seamlessly; in the race they repeat into the margins (`repeat_256`) instead of staying empty. Sprites
    (bikes, HUD) keep their 4:3 place, centred: logged OAM showed the game keeps Crono's bike at X >= 5 and
    Johnny well inside the screen, so no cull needed widening.
  - The Epoch's cockpit over the lava (ov011, scene vtable 0x02148d3c, location 0x1da): mode 1, the sky and lava an
    affine BG3 (512x512, wraparound) set line by line by the software HDMA (pa..pd and the reference point, BLDY for
    the white horizon), so its margins are drawn as they are, the top-down tunnel phases too. BG0 is the cockpit, a
    256-wide text map; under its dashboard the game zeroes the lava's perspective (pa 0: one colour a line), which the
    margins showed beside it in flat white, grey, red or olive. The cockpit's side columns go on across the margins
    instead (`edge_bgs`): transparent above the dashboard (the sky shows), the rail and the dark cockpit beside it.
  - **Zoom out** (System Settings, Off / 90% / 85% / 77%; `video_set_zoom`): the field and the world map draw more rows and
    columns into the same place in the window: 214 (89.7%, the nearest to 90%), 226 or 248 rows at the aspect ratio's
    shape, in the layouts that show the wide picture; other scenes keep 192 rows.
    - Limits: BG maps are 32 tile rows tall, and a picture at a fine scroll shows one tile row more than rows / 8, so
      248 rows (77%) is the most that does not show a tile row at both edges (256 would be 75%). They are 512 wide, so
      a ratio beyond 496 columns (21:9 at 212 rows) zooms out less.
      Camera smoothing's 4 guard rows each side go past that (256 lines, 33 tile rows at a fine scroll): a guard row
      sharing its ring row with a shown one 32 rows away is left out of the fill, or written last it stood in the
      shown row.
    - Rows: `video_render_line` draws the rows above the screen with line 0 and those below with line 191 (`Engine.rows`,
      `FROW`), using the registers those lines have, the frame's BG0 / BG1 where the text box switched them, and the
      windows of the nearest line; affine references are stepped back to match. A reflected picture
      (`mirror_bg`) reflects at the top and bottom too.
    - Maps: `ws_fill_margins` writes every ring cell outside the game's own (its 32 columns, the 4:3 view's rows and the
      25th), so the ring holds the taller view; the world map fills by tile row, since a metatile row can show at both
      ring edges. The object cull is widened in rows too. Rows beyond a layer's map top or bottom, which the camera
      never reaches, repeat its first or last row instead of wrapping round (`map_row`: the sky behind Azala's tower,
      layer 1 on its own camera near its map's top, had the canyon's rocks above it); a layer whose own 4:3 rows
      cross its map's end wraps as before.
      Layer 1 drifting on its own (BG3's scroll moving while the camera and BG2's hold still) is not filled while the
      room holds: past the Blackbird's wing the clouds loop through BG3's own map, which wraps seamlessly, and the fill
      took it over only for the ~30 frames a loop its scroll passed near the layer's place, the rows beyond the screen
      jumping then (clamped at the map's last row).
      A layer 1 whose ring the game never scrolls (scroll structure +0x37, bit 1), once seen off the ring's origin,
      counts so for as long as the room holds (`free_bgs`), also while the camera moves, and shows beside the room
      wherever the Steam edges are empty: the clouds over the Blackbird's deck (0x16b), a room wider than the screen.
      Blended, it is not extended from the room's last column as the room's own blended layers are (the sea under
      the falling Blackbird, 0x1e1, was mirrored there). Such a room's place is layer 0's where CAMERA never agrees
      with it (`room_view`): that scene pans the plane with CAMERA at 0, 0, and the view, moved as at a room's left
      end, went past the map's right end, a second wing tip there.
      A layer 1 held at the map's origin as a picture fixed to the screen (`fixed1`) has its Steam edges at its own
      place, in a room one screen wide (`l1_fixed`): the hangar behind Dalton's ship (0x16f), rows 0-11 of the map with
      the camera at row 19. Its priority tiles go with it (`se_layer1_hi`), not on BG1 at layer 0's place.
      Past its map's ends a layer 1 on its own camera has its first or last row go on in the edges too, as `map_row`
      has it in the room (`l1_rows`): the snow under the landed Epoch (0x1d8), whose layer 0 is 16 lines further down.
      Layer 2 the same with BG0: the Blackbird seen from above (0x16e) scrolls BG0's clouds 4 rows a frame over
      BG3's, and every 64 frames, for 3, the fill wrote the room into them, the clouds jumping.
      Drifting is BG3's or BG0's scroll moving against BG2's with the camera still, a few rows a frame, twice
      (`DRIFT_STEPS`): the Blackbird seen from above pans every BG, the clouds faster than BG2. No repeating layer
      starts in a room's first 8 frames (`ROOM_SETTLE`), and layers 1 and 2 are not filled before then: entering
      the Blackbird's hall from its wing, BG3 kept the wing's VOFS 403 for 3 frames and then went to 0 in one step
      with the camera still, taken for both, so BG3 was not filled for as long as the room held (the floor slid up
      over the walls as the camera went down, black blocks above the room); filled in those frames, the clouds seen
      from above kept the room's rows in VRAM as streaks. So layers 1 and 2 are filled with each cell's old entry kept
      (`fill_put`), given back (`give_back`, unless the game has written the cell since) as soon as the layer turns out
      to drift or to be a picture, or is not filled while the room settles. Drifting can show only after the room has
      settled: Lavos's ripples (location 0x1d3), BG3 a 16-row picture looping down a 256-row map at a row every 4
      frames, were filled for good first, and the rows above the room (map row 0, clamped) stayed in the loop as 5
      repeated rows. Not filled at all, the view's shift at a room's
      end showed their ring rows unwritten: location 0x19f entered at its bottom end, 24 rows up, BG3 there held
      tile 0, and BG0's blue, blended away (BLDCNT 0x1e41, EVA 0) only over a second target, came through for a frame;
      after a state load, corners of cyan or black. The room is told by its map and its four bounds
      (`room_bounds`; read as one word at +0x16, the aligned read had only left and right, the wing's and the hall's
      alike). A layer that repeated goes on repeating through a
      room's first frames while it stays off its ring origin, and the bounds alone changing in the same map is no
      new room for it (Lavos's room, 0x1a7: the scene narrows the bounds to rows 3..14 with BG3's ripples going on,
      and the margins went black for 8 frames); back on its origin it takes repeating up again only once the room
      has settled. A loaded state's room counts as settled at once. Rooms whose layer scrolls on its own from the
      start (`repeat_rooms`, by location id: 0x1b0, the Epoch's flight, BG3's clouds) repeat it from the room's first
      frame: the clouds start at VOFS 0, their ring origin, and for 6 frames of the fade-in back from Lavos the margins
      were black around the 4:3 picture.
    - Sprites: the G2D view is widened in rows too (`ws_sprite_rows`), and 8-bit Y no longer tells a sprite at the
      bottom from one above the view, as the DS's 64 unused rows did. `rt_ws_draw_cell` (main 0x02019fd4) knows the cell's
      place, and `rt_ws_enter_oam` (main 0x02048098) marks each sprite while it is entered, in attribute 1 bits that
      sprites without rotation do not use: `WS_OAM_ABOVE`. That entry also picks a priority from Y against a threshold
      (0x020fd618, when 0x020fd614 is set), in DS rows, so the threshold is moved for the call. World map sprites
      are not marked: Y from `SCREEN_H + rows` up counts as above.
    - Actors parked off the DS screen: the game leaves an actor it is done with just past the screen's edge (the
      dactyls flying off with the party, 16 rows above it until the fade), hidden on the DS but in the extra rows
      here, where they hung at the view's top. `rt_ws_draw_cell` follows each actor's sprite instance (its r1, when
      the call returns to 0x020482d4; `drift_by`): one that was on the DS screen, moved off it and stopped there
      (6 frames without a move) is drawn going on at its speed over its last 8 moves until it leaves the view, the
      drawing only. One pacing beyond the screen without having been on it stays put; moved again, it is drawn where
      the game has it. Its moves are counted in the room (its place from the camera plus the camera), and only in the
      dactyls' scene (location 0x127, `DRIFT_LOCATION`): elsewhere, a woman in a castle room (0x191) left beyond
      the screen as the camera stopped at the room's left end had moved with the scroll, and flew off to the right.
    - Battle effects drawn line by line (windows from the game's software HDMA, `ws_window_lines`): the game blanks
      them on the lines under the menu and the text box, so the rows above and below, drawn as lines 0 and 191,
      showed none of them (Rainbow Storm's clouds stopped at the 4:3 picture's top and bottom). An effect is made for
      its lines alone (per-line scroll, palette entries and windows; its map's other rows empty), and repeated beyond
      them it looked wrong, so the band of lines it is on is stretched over the whole picture, the screen's rows and
      those under the menu and the text box included (`effect_rows`, at least 48 lines; a few at its start streaked):
      each row is drawn as the band's line at the same height, its windows and the rows of the BGs that are not the
      room's (the effect's 512x512 map), with what the HDMA writes for that line put in place for the row and then
      put back (`ws_hdma_line`); sprites and the room's BGs keep their own rows (the stars, stretched with the rest,
      had streaked; their colours come with the line's palette entries). Between the battle menu and the text box
      the stretch is from those lines (46-165) whatever the effect fills of them: from the effect's own lines, the
      clouds slid as their oval opened from the middle and jumped when the text box closed. The band spans this
      frame's lines and the last one's (`Engine.lines_top`): Lightning II's rays alternate frame by frame between two
      sets, one clear of the top lines, and stretched from each in turn the bolts jumped up and down.
      Rays are not stretched (their centre, on the target, moved with the stretch: Lightning II's met below Crono):
      once a window fits rays (`fit_rays`), the band stays unstretched while the effect lasts (`Engine.rays_seen`;
      Lightning II's fit on some frames only, and switching between the two the bolts jumped). The rows beyond its
      lines take each fitted window's span from its two edges carried on, the part of the nearest line
      (`Engine.rays`, `ray_fit`), a window that fits none that frame its nearest line's; the effect's BGs keep their
      own rows (the bolts' SNES picture has 16 more above the DS's 192 and below). They go on only past band ends
      the game blanks (the screen's edge, under the top menu from line 46, the bottom menu from 146, the text box from
      166: `rays_up`, `rays_down`; the bottom menu's only when the lines start above 46, the menu then not at the top,
      as the pillar passed 145 while growing and was drawn to the bottom); elsewhere the effect ends on its lines (Azala's red pillar, a WIN0 column from
      under the menu down to just below Marle, went on to the picture's bottom). An effect hanging from the battle
      menu's line 46, or rising from the text box's 165, that ends short of the other is unstretched the same way from
      its first frame: the pillar, before its rounded end fit as rays, was stretched from lines 46-165 and reached
      lower than its end.
      A window with no rays of its own goes on there along its sides' slopes on its last lines, until they meet
      (`window_tail`). An end whose windows' outer sides together lie on half an upright oval (`fit_oval`: least
      squares of the half width squared by line, an eighth of the lines at most left out) goes on as that oval instead:
      Luminaire's orb is an egg cut at the top by the battle menu, and carried on along its sides its top came to a
      point. The orb opens from the top as the effect ends, Lavos's head showing through, its two horns then WIN0 and
      WIN1: fitted window by window, neither was an oval, and each horn went up to a point (one beside the menu, a
      green bar in the right margin). Only the sides on the outer edge take the oval (`tail_oval`); the opening's
      sides are carried on.
      Where the effect ends on its lines, a row beyond them is drawn as its own screen line, with what the HDMA
      writes for it (`row_line`): Lavos's room (location 0x1a7) lights Schala with WIN0 from line 97 down, and the
      text box above took line 97's BG0 scroll, its text sliding out of the box in a zig-zag, and BG0's glow lit a
      band under it.
      An effect's map that repeats down it (`map_period`) goes on beyond the line its windows end on as its pattern
      does, from the line the map shows on the row: with the view shifted at a room's end, the row's line plus the
      BG's shift, as the windows have it. Tested at the screen's row, a triple tech's rotating pyramid (BG0 in a
      WIN0 polygon ending at line 145, the view 16 rows down in Lavos's battle) showed the map's empty rows down
      to line 161, cut flat above the battle panel; with the panel at the top (Y) the game does not cut it.
      The pattern is looked for on the effect's own lines only (down to the line its windows end on): the map is empty
      under them, and taken whole the pyramid's texture was a picture on some frames, ending flat. Its straight faces
      fit as rays on some frames; rays go on below line 145 only with the battle menu at the bottom, which is ov003's
      flag (`ws_battle_menu_bottom`, 0x021de0ec, 1 at the bottom, 0 at the top, found by toggling it with Y): guessed
      from the effect's top being above line 46, the pyramid (lines 56-145) ended flat there. A face narrowing to its
      point above line 145 is not carried on past that point: its edges, crossed, opened as a second wedge under it
      (the band's lines from the frame before reaching 145), and a window's sides found inward of the band's end that
      meet before it are not carried on either (`window_tail`).
      The game draws an effect's window table for all 192 lines and only then blanks the 44 under the menu (ov000
      0x0210da58, overridden as `rt_ws_window_blank`): the table is kept as built for the two tables it takes turns
      with, and with the menu at the bottom `ws_window_lines` gives those lines back as drawn (marked so the render
      takes them from the table, the registers holding the blanked values). Carried on from line 145 along its
      slopes, the pyramid's corners under it went on to the end of the view.
      A ring is not stretched (its circle would turn into an ellipse), nor are its edges carried on beyond the
      screen's sides (its arcs became straight bars): an enemy's "Rainbow Beam: Blind" grows a ring made of WIN0
      (the left arc) and WIN1 (the right arc), coloured line by line through the backdrop. When the window edges
      that do not stop at a screen side lie on one circle or two concentric ones (`fit_ring`: RANSAC over triples,
      then least squares), its windows in the margins and on the rows beyond its band are drawn from the circles
      (`ring_spans`), and those rows take the HDMA's line one period of its tables away (`ws_hdma_period`), so its
      colours go on. As it grows past the screen's sides only its hole's edge shows: which side of the edge the
      window is on tells a hole from a disc, and the ring keeps the width it last had. A ring just shown keeps its
      centre, its radii alone fitted from however few edges show (a corner as it leaves). A fit counts only when
      the circles give the game's windows on the band's lines (not some edges of another shape), are centred on
      the screen and fit two frames running: the clouds' oval passed for one now and then.
      The portal Magus opens in his castle sets the windows with one halfword channel each (`ws_window_lines` takes
      those too): WIN0 a disc growing from (128, 112) with BG0 in it, its scroll set line by line (the ripples),
      WIN1 a frame with rounded corners showing the room. Where the two windows show different layers the ring is
      WIN0 alone (`ring_wins`), WIN1 drawn as the game has it around it; without that the disc's bottom, past
      line 191, went on as a straight bar. A BG whose scroll the HDMA changes line by line (`ws_hdma_bgs`) is the
      effect's, not the room's, so it goes on beyond the room's ends; battles write BG1-BG3's scroll through the HDMA
      too, the same on every line, and taken for the effect's, the room was stretched with its band (a zoom in).
    - UI: the text box and sprites in screen coordinates zoom out with the rest, on the screen's own rows in the
      middle of the picture, but are not slid by camera smoothing: `ui_frame`, 192 rows, composed in a third pass
      (`draw_ui`). Kept at the original scale over the whole picture, as they first were, their pixels fell between
      the picture's and the text was scaled unevenly (worse at 77%), and the boxes did not shrink with the world; that
      stays a choice (Zoomed out text: Original size), for screens where the smaller text is too small. With the smaller text the layer is as tall as the picture (`ui_to_edges`): a band of UI rows in the DS screen's upper half goes to the view's top, one in its lower half to its bottom, where the DS screen has them (the battle's message and panels, the field's text box with the hand of its choices); a band across the middle stays. Left on the screen's own rows in the middle, the boxes covered the room around the party with the view's edges empty. The numbers placed at an actor (`WS_OAM_PLACED`, from `cell_world`) stay over it. Sprites drawn with the surface's own view are marked `WS_OAM_UI`, as is the battle HUD, which uses
      the G2D view: in a battle, one-sprite cells on the rows of the panel, at the top (above 60) or the bottom (from
      132), of the list the scene's draw calls returning to 0x02041a34 (gauges, HP / MP, the menu's hand; found by
      logging cells while fighting). That list's target bracket (4 sprites) and the hand over a target (the next cell
      in the table) stay in the world, with the actors. The HUD is also put back with zoom out off: the view's shift at
      a room's ends (Fill screen sides off) is not its own. The battle's numbers over the actors ("Miss!", damage) are
      the other way round: UI objects (the scene's layer-1 list, main 0x0203ce98) that ov003 0x0214a2a2 places at the
      actor's screen place (main 0x0203cf4c, wrapped: `rt_ws_place_ui` marks the slot), so the view's shift is theirs:
      their cells are moved by it while one of the slot's entries is drawn (main 0x020345dc, `rt_ws_draw_ui_entry`); at
      a forest's west end "Miss!" stood ~50 px right of its target. The field's draw (main 0x0204171c) has such a list too, its
      widgets drawn returning to 0x02041800: the hand of a text box's choices, also UI and put back. Under the box,
      the picture has the room (the frame's BG0 / BG1, as camera smoothing's box). UI pixels have no HD sources. The
      world map's labels (year, place name) are in the world's sprites, so they zoom. The UI layer's windows are
      its own line's and column's (the HDMA table's spans, `win_lines`), not those of the line the view's shift or
      an effect's band draws the row as: in Lavos's room (view 16 rows down) the battle panel's line 146 took line
      130's windows, and his lasers cut holes in the panel's top rows. Moved with that shift, the battle's numbers
      fall onto the bottom menu's rows (146 on), where the menu's sprites cover them in the UI layer; taken to the
      view's bottom (`ui_to_edges`), the menu left the numbers cut off at the characters' waists. So each line keeps
      its placed sprites' pixels whatever covers them (`ObjLine.placed`), and those covered (`ui_placed`) are laid
      over the moved boxes in their own place.
    - The world map's sprites: the game's tests of Y go as those of X (`rt_ws_snes_cmp`): a piece's Y + 15 below 0xef
      (return address ov005 0x0212c178), an object's on-screen flag at Y - camera + 16, wrapped at 0x400, below 0x110
      (ov002 0x0210ce80). Widened by the rows, the Epoch and the birds go on to the view's edge. Y stays 8 bits in the SNES
      table and in OAM, too few for 248 rows and a piece above them, so `ws_world_sprite_limit` splits them: from that
      row up it means 256 less, for the test, `rt_ws_world_sprite` and `render_objs` alike. At 77% a few rows of a
      piece at the top and bottom edges are lost.
    - The room's ends: with Fill screen sides off, a view wider than the 4:3 one (widescreen too, not only zoomed out)
      stops at them instead of passing them, and a room smaller than the view stays centred in it. With it on, the view
      stops at the ends beyond which the map is the void over the rows shown (`void_beyond_ends`, `void_column`; above
      and below, `void_row`), with nothing to fill: a forest's west end, tile 0 on every layer where its map
      wraps round, showed black there. Above and below the bounds, layer 2 may hold stray tiles on under half the
      row: the Millennial Fair's south end has specks under the black, and the view passed the trees. Bounds at the
      map's own first or last row end there too (beyond, row -1 wraps to the last, and the fill repeats the edge
      row): a Zeal building whose roof is row 0 showed rows above it. The game's own 4:3 rows are never beyond, though: in a
      room taller than the screen the camera may pass its bounds (the elevator ride, location 0x1a2, ends 162 px past its
      bottom), and moved up by as much, the view's fill spanned more than the 32-row ring and wrote over the platform the
      game draws, its top gone; the view moves no further than its rows then (`room_rows`). The game clamps
      its camera for 256 x 192 and is left alone (`ws_fill_margins`, `view_shift`, `ws_view_shift`): the picture is
      shown shifted from the camera, by the BG scroll of the BGs on their ring origin (`Engine.view_bgs`; not a
      picture layer such as the prison bridge's sky, not a box's 256-wide map; each by its share of the shift, its
      scroll's rate to the room's, measured by axis since the room was entered (`measure_rates`, `ws_bg_shift`,
      `Engine.bg_dx`): the sky behind Azala's tower scrolls at half, and moved by the whole shift it crept the wrong way
      while the view held still at the room's bottom end), the G2D view's top-left (OAM X and Y
      already count from it, so `ws_sprite_origin` and `ws_sprite_rows` now read its size), the fills and the room's
      clip. The camera in RAM is a frame ahead of the BG scroll, and the game moves it after the sprite view is set:
      a frame's sprites have the view of two frames' starts ago, its BGs that of the last one, so the renderer moves the
      sprites by the difference while the shift changes (`ws_sprite_lag`, `Engine.obj_dx`, also in `find_party`), or
      they shake as the view reaches an end. Camera smoothing follows the shifted view, so the party walks on a still
      picture at the ends. A battle effect on a 512x512 map (the room's BGs are 512x256 rings) moves with it too, and
      the windows are tested at the game's screen column the shifted picture shows: Frog's Water (BG0, blended, shown
      in WIN0 only) is placed on its target in the game's screen, and at a forest's east end, with the shift left out,
      it fell 85 px left of the enemy, on Marle. It moves by the whole shift, never by a measured share: Frog Squash's
      frog (BG0, its scroll bouncing while the room's shook) was measured at a rate near 0 and stood up to 16 rows off
      its eyes (sprites), the room showing through their holes. Those eyes are a battle effect's sprite object, which
      the game shows only while its Y is within the DS screen and the 64 rows above (ov000 0x0210efe4,
      `rt_ws_effect_sprite`); at the top of each bounce they went, the frog's BG held 20 rows lower, and its holes
      showed in the rows above the screen. One leaving that range from where it was shown, within the view's reach,
      stays shown at the range's edge, which keeps the eyes within a few rows of the holes. Lavos's flames (BG0, 512x512, blended, its X scroll set by line) fill map rows 480-511 in columns 0-255 alone: the rows above the screen and the screen's top 16 lines, in the margins, wrapped onto the empty right half and were cut to black, the middle column alone filled (and notched at its edges where a line's scroll reached that half). A 256-row half whose right block is blank while its left one and the other half's right one are not is drawn 256 wide (`half_256`), and so is one whose left block is a fill (each row of tiles drawn in every tile or none) and whose right one is blank, whatever the other half holds: the yellow wall that rises as the flames begin, the right half not drawn yet. A figure alone in its block, Frog Squash's frog, is not repeated. Screen coordinates stay: the text box and the UI; the battle HUD, in
      the G2D view, has the shift taken out as it enters OAM (`rt_ws_enter_oam`).
    - Rooms: with Fill screen sides off, the rows beyond the room are black (`ws_room_rows`: bounds +0x18 top, +0x19
      bottom). Bounds can hold several rooms one above the other (the prison towers, location 0x1d: metatile rows
      0-32 with others stacked), which the camera never shows on the DS; the rows also end at the void between them:
      a metatile row that is one black metatile on layer 0 across the bounds and empty on the others (`void_row`),
      looking out from the view's middle, never inside the 192 rows the game draws, over the whole bounds (looked for
      only within the view's reach, a void row coming into it cut the rows at once, and the view centred on a room
      smaller than it jumped: the camera wiggled walking down a hall, location 0x1e8). Beyond the bounds the rows go on
      while the map does (not the void), the view still stopping at the bounds: Lavos's room (location 0x1a7) has the
      camera at its top bound and Lavos's top spikes in the map rows above, cut by the screen's edge on the DS; the
      rows above the screen showed the water there.
    - Text box lines: the room drawn under the box takes the BGs, blending and windows as the frame started. Lavos's
      room hides BG0's glow outside an empty WIN0, which the box's lines turn off; it lit a band over Lavos's top.
  - Not handled: rooms smaller than the wide view show what lies beside them in the map (other rooms of the same
    building, or void); the room's camera bounds were not found yet (the limits 0x02143fb0 the object cull clamps
    to hold the whole map, 0-255), so the margins are not masked.
- **3D** (`runtime/gx.c`): the game draws little in 3D. Elsewhere the SDK sends a few housekeeping GX commands a
  frame and the 3D BG is off (title, intro, world map, towns, the first time warp's affine BG3 tunnel). The age
  selector's needle on the ring of ages is one: a white triangle at alpha 16/31 each frame (polygon attribute
  0x341000c0, no texture), through an orthographic projection to screen pixels, each vertex placed by MTX_TRANS
  from an identity matrix. The 32-bit writes to 0x04000400-0x040005FF go to gx.c (packed FIFO commands and the
  command ports): position and projection matrices and their stacks (vector and texture ones not kept), the
  vertex formats, colour, polygon attribute, BEGIN/END (triangles, quads, both strips), viewport. SWAP_BUFFERS
  rasterizes the frame's polygons into a 256x192 layer (CLEAR_COLOR, depth less or equal, front/back culling,
  Gouraud colour, opaque ones first then translucent ones blended in sent order, alpha 0 as wireframe; polygons
  with a vertex behind the eye are dropped, textures are logged once and not drawn, no lighting, fog, edge marking,
  anti-aliasing or toon), shown from the next frame's line 0. `video.c` reads it as engine A's BG0 in 3D mode, at
  BG0's priority and horizontal scroll; a translucent pixel blends with a second target under it (BLDCNT's bits
  8-13) by its alpha, as on hardware, whatever BLDCNT's effect. In the single screen age selector the shifted
  picture shifts the layer with the ring's sprites.
- **Screens:** layouts (F2, or System Settings > Layout, for gamepads; hidden with the second screen window): top screen only (the default in single screen mode; it shows the main screen
  below), stacked (the default with single screen mode off), side by side; F3 swaps the screens
  (with top-only: bottom screen alone); F11 toggles between windowed and the last full-screen mode
  (`EGG_WINDOWED=1`, or a size such as `1560x720`, starts windowed without changing the setting, for automated runs). Each change shows a short message in the window; Sharp is the default filter. Holding Escape shows
  "Exiting..." and quits after 1 s (releasing cancels). The mouse is the stylus wherever the bottom screen is
  shown. Layout, swap and the System Settings persist in `eggoftime.ini` next to the executable.
- **Minimap** (System Settings, on by default): in single screen mode, the bottom screen's map panel (x 26-229,
  y 26-165; ov016's `cFieldMenu`, `cWorldMenu`) in the top left of the main window, at 1/2, 3/8 (the default) or 1/4 size (Minimap
  size). With the touch pad shown over the picture, it moves clear of the buttons, wherever Customize put them: right of
  them within the left half, else below (`minimap_at`, `vpad_clear`). `runtime/display.c`
  draws it into the internal target after the picture, not into the main screen: the picture slides with camera
  smoothing and the map must not, and with enough internal resolution no pixel of the map is lost (nearest at a whole
  multiple of its pixels, else linear). Minimap background (Shadow by default) keeps the map's parchment, or (Shadow) puts the map alone on a black
  rounded square at 55% around its pixels, 6 of the panel's pixels beyond them (`minimap_shadow`); Off and Shadow:
  `runtime/minimap.c` cuts it out with what is at each pixel of the map (`video_bottom_top`, drawn by `map_draw`): the game has
  the parchment baked into BG3, so it goes by BG1 and by BG3's pixels in the plain parchment's colour (`minimap_000`). `ss_compose` decides whether it may show: the field or world map, no battle
  (ov003) and the panel there (by the map's pixels, `video_map_drawn`); the display also needs its rows free of the text box
  (`video_box_top`). The display takes the panel from `video_bottom_top`, not from the bottom screen: while a choice's
  buttons cover the panel (a sprite wider or taller than 16 within it, `panel_has_ui`) the game also takes the player's
  marker away, so the renderer gives BG1 and BG3 alone with the marker as it last was. HD art does not apply to it.
- **Second screen window** (System Settings, `runtime/display.c`): the screen the main window does not show,
  in a window of its own (a `View`: window, renderer and the screen textures it draws with, since SDL
  textures belong to one renderer). While it is open single screen mode is off at run time
  (`ss_set_enabled`): the main screen is the top screen, the keys reach the game unchanged, Game Settings
  defaults are the game's and its SELECT stays "Defaults"; scenes are still told apart, so SELECT opens System
  Settings on the title menu and while the field is paused, and the widescreen scenes (the field, the warp, the
  world map, the race) keep their margins in the main window while it shows the top screen. The
  main window then uses the top-only layout; the second is top-only
  with the swap inverted, so F3 exchanges the windows' screens and F2 does nothing. Each screen is uploaded to the window showing it, through the same
  pipeline (internal resolution, filter, HD art); shaders run on the main window only. The second window has no
  V-Sync (the main window's paces both) and is black while a cutscene plays. It follows Window mode on a monitor
  of its own and stays windowed on the main window's monitor (re-checked when either window changes monitor);
  its windowed place is saved as `secondplace` and reused while it is mostly on a monitor; the first time it
  opens centred on another monitor, or beside the main window. Closing it turns the setting off; closing the
  main window quits (SDL itself quits only on the last window). Touch maps through the window under the
  pointer. While it is open, `SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS` is 0, so exclusive fullscreen survives
  the focus moving between the windows.
- **Portrait** (Android only; the fourth Layout value, `LAYOUT_PORTRAIT`): both screens stacked upright, drawn as
  Stacked but at the window's top (`runtime/screen_fit.c` `fit_portrait`: the full width when the window is at least
  1.5 times as tall as wide, else as tall as it, centred; the Pixel filter keeps a whole-number scale), the activity
  turned upright through `EggActivity.setPortrait` (`android_set_portrait`) and SDL's orientation hint, both set at start
  and on every change (`apply_orientation`, which logs `layout: <name>`). Off Android it is not offered and an ini
  with it reads as Stacked. The bottom screen is touched as in Stacked; the virtual pad shows where it does on one
  screen (`ss_pad_wanted`: the field, the world map, Classic battles) and is laid out in the strip below the screens
  (`vpad_lay_out` with `display_pad_strip`: L/R in the strip's top corners, the extra buttons between them, A/B/X/Y on
  the right, SELECT/START bottom left; the stick only from the strip). A strip shorter than the pad (16:9 phones such
  as the J7) moves the pad up over the bottom screen. `tools/layout_test.c` checks the geometry and the strip.
- **Modern menus with both screens shown** (Portrait, a second display, the PC's second window; `draw_menu` in
  display.c): every modern page, the age selector and the Arena's battle are on the bottom screen, the touch screen, 4:3
  as on any narrow window; the other has the cover (`mm_cover_draw`): the backdrop with its clockwork, still, and the
  menu's name (`mm_pages_name`; black for the logos). The cover is drawn once into a texture, again only when its key
  changes (name, Window Design, size, the settings of its look). Swapped screens swap them too. A touch screen outside
  SDL's window gets its menu drawn into a target of whole pixels a unit (2 at most on Android, 3 on a PC), read back at
  most every 15 ms and sent (`send_target`: `second_display_submit`, or a texture of the second window's renderer): the
  menus' textures belong to the main renderer. `display_modern_finger` finds the finger on whichever has the menu. A
  touch on another display gives the menus their touch look without bringing up the pad (`vpad_touched_away`). The
  title demo's scenes and staff credits stay on the main screen, and the bottom screen, not drawn meanwhile, has the
  cover with "Playing demo mode", whatever the UI Style (`demo_on`; in Stacked and Side by side too, `both_here`); its
  battles are in Classic, whose windows are on the main screen (`hold_mode`), and no layout shows the minimap. TV mode, Stacked and Side by side keep menus over the whole window.
  The logos and the title are such pictures too, over black (`mm_pages_black`), drawn each frame while they move; the
  touch screen has the title's menu alone (`title_buttons`), and a tap on either goes on. Cutscenes are on the main
  screen (`draw_movie`), also where that is the second window; with the modern menus the other is black meanwhile
  (`movie_on`).
  A page may have its own picture there instead (`Page.above`, drawn again only when its `above_key` changes): the Main
  Menu's has the party, the time and the gold, its touch screen the entries alone, two a row; the Bestiary's has all
  about the enemy, its touch screen the list, with a wide bar to drag. That screen has a scale of its own, so its
  pictures are kept in a second texture (`mmd_other`). Every page's list follows the finger and goes on after a swipe
  (`scroll` in mm_pages.c). System Settings alone has a Toggle (Y) that moves it to the other screen and back
  (`SET_MENU_SCREEN`, kept in the ini as `settingsscreen`; `menu_moved` in display.c), and a small one on its cover, for
  touch (`mm_pages_toggle`).
- **Second display** (Android, `runtime/second_display.c`): a display Android lists as a presentation display (a
  dual-screen device's second screen, a cast screen, Developer options' simulated displays) gets the bottom screen at
  once, with no setting. `EggActivity` shows a `Presentation` with a `SurfaceView` there and passes its surface
  (`nativeSecondSurface`) and its first finger (`nativeSecondTouch`, the DS touch through `second_display_touch`);
  a thread of the runtime owns an EGL/OpenGL ES 2 context on that surface and draws each new picture the display
  thread submits (`second_display_submit`, copied under a mutex, the latest wins: the display thread never waits),
  fitted with black bars. The picture is the bottom screen as the main window would show it (`submit_second`: Color,
  Smooth's enlarged copy, HD art and letters at the main window's letter scale, drawn premultiplied over it, the LCD
  grid as a shader; Sharp and LCD enlarge it with hard pixels to the Internal resolution, Auto for this display's size,
  before smoothing, in one shader); shaders do not apply. Meanwhile the main window is as with the PC's second window (`screen_elsewhere`:
  top screen alone, single screen mode off, the Layout row hidden, swap ignored) in landscape, with the pad; the display
  or its surface gone (removed, the app in the background), the thread stops and the Layout setting is back. Nothing
  of it starts without such a display. Unlike the PC's second window the main screen keeps no wide field.
- **System Settings menu** (`runtime/system_menu.c`, settings in `runtime/display.c`): SELECT opens it on Game
  Settings, in the title screen's menu (phase 7; a small SELECT button sits bottom right, above the copyright)
  or while the field is paused
  (`ss_menu_place`), B or SELECT closes it (closed from the pause, START is held for the game for 100 ms, which
  ends the pause), and so does the game leaving that place (the title idling into the intro); Up/Down choose, Left/Right change (held: repeat
  after 400 ms, then every 110 ms); changes apply at once. While it is open the game gets no keys, and keys
  still held when it closes reach the game only after they are released (B would otherwise leave Game
  Settings). It is drawn over the main screen at native resolution, so the filter and internal resolution
  apply to it, in the look of Game Settings re-created by the runtime (bevel profiles and colours measured
  there: light bars, dark buttons, lit label and teal frame on the cursor row, striped backdrop, B sign),
  so it looks the same from the pause; text in the runtime's small font (`runtime/ui_font.c`).
  - It is drawn in the player's Window Design (save data 0x02072909, bits 0-2): each design's panels and backdrop cut from the game's Settings screen by `tools/ui/window_designs.py` into `runtime/ui_designs.inc`, drawn by `ui_design_panel_in` (corners 16x8, the fill repeated) and `ui_design_back` (the design's two backdrop stripes).
  - It is drawn only as the steel screen (`runtime/touch_menu.c`, on every platform; the old 256x192 key screen was removed; keys and mouse steer it too; keys and gamepads start on the sections: Up/Down choose one, A or Right enter its rows, where Up/Down wrap within the section and B returns to the sections; B there, SELECT anywhere and the header's "Back to game" close it,
    on the battle UI's layer over the screen's rows the whole window wide, phones being wider than the picture,
    `display_menu_point` mapping touches): a header with Back, the sections
    on the left (the settings page split by what its rows change: Game, Screens, Picture, Sound, Accessibility, Touch pad, Tools;
    and the pages Steam version, Cheats, Controls, Achievements), the section's rows on the right, dragged and flung
    like the battle lists, a footer with the chosen row's description. Settings of up to 5 values step with the arrows
    at their value (or a tap on the row), more open a list of their values, Off/On ones are switches; the questions
    (language restart, dumps, quit, reset achievements) are Yes / No panels, the only thing touchable meanwhile. It
    changes nothing itself: `system_menu.c`'s row API (`sysmenu_rows`, `sysmenu_row`, `sysmenu_press`,
    `sysmenu_pick`, `sysmenu_go`, `sysmenu_question` / `sysmenu_answer`) applies a touch as the keys' path does, so the
    keys still move its cursor, the frame follows, and new settings show up in both. The phone's Back is Back (trapped
    only while the menu is open); L/R change section; a press begun before the menu opened is not a tap. A text field
    tapped opens the phone's keyboard and stays at the top; a tap elsewhere, or the keyboard closing, ends the typing.
    `tools/touch_menu_test.c` checks its layout and touches on a fake menu.
  - Audio settings (after Language, a page of its own): Master, Music and Effects volume (`volumemaster`, `volumemusic`,
    `volumeeffects`: 0 to 100, steps of 5) as sliders, 5% a press, 10% a repeat while held, stopping at the ends. The touch
    menu lists them in its Sound section instead, dragged (`SM_ROW_SLIDER`). `snd_frame` gives the mixer a gain for the
    music (the channels in `music_ch`, marked as a BGM's note starts them, so a note still releasing after its track
    ended keeps its volume; and the music mods) and one for the rest; Fast forward sound at Music only is the second at
    0. Movies play at the music's gain (`movie.c`). Save states hold no volume, and the audio dump plays at full.
  - Controls (last row, A): the button mapping (`runtime/controls.c`), one keyboard key and one gamepad input
    (button or trigger) per DS button, for fast forward and for Save state and Load state, saved in `controls.ini` (SDL key and gamepad button
    names). A on a cell takes the next key or gamepad press from the event loop (`controls_capture`, before the
    hotkeys; function keys are refused, Escape or 5 s cancels); an input another action had swaps with this
    one's, so no action is left without one. The two state slots start unbound and stay optional: one taken from
    a slot leaves it unbound, and an unbound slot refuses (and keeps waiting on) an input in use, as the swap would
    unbind that action. They act on the press, outside the menu, beside F5 and F7, which capture cannot take. Exit game (Esc, the gamepad's
    Back) quits after 3 s held, also in the menu; being held, it shares its input with any action, outside the swap.
    Afterwards the menu ignores input until every key is released.
  - Pause (field, ov000 func 0x0210155c, START): the game dims both screens (MASTER_BRIGHT darken 4) and loops
    waiting for START, with the byte at `*(0x0207b520) + 0x407` set to 0xff; single screen mode then writes
    "Press SELECT to open System Settings" at the bottom of the main screen (the modern style's: `mm_hint.c`).
  - Window mode: windowed; borderless windowed (SDL fullscreen at the desktop mode, the default); fullscreen
    (exclusive, at the closest mode to the desktop's). Android: not listed, always borderless (system bars hidden).
    Second screen window: not listed on Android (a second display takes the bottom screen by itself), always off.
  - Framerate paces only the host loop's presentation (`display_frame_ns`, `SDL_DelayPrecise`): the game thread
    keeps its emulated 60 Hz clock. Measured with `EGG_LOG_FPS=1`: 30/60/90/144 exact, unlimited ~1000-2000 with
    V-Sync off, the display's rate with it on; the game stays at 60 in every case.
  - Frame skip (`video_set_frameskip`, `frame_skipped` in `video.c`): a skipped frame runs the game, its lines'
    events and interrupts, but draws and presents nothing. Without it a phone too slow to draw 60 frames a second
    ran the game slower than the clock (`sched_now` drops time beyond `VIDEO_MAX_LAG`): the J7 at 36-47 game frames a
    second, slow motion. Auto (the Android default; Off on a PC) skips a frame begun 96 lines or more behind the host
    clock (`sched_video_lag`), up to 3 in a row; 1-3 skip that many of every 2-4. `EGG_LOG_FPS` logs drawn frames
    beside the game's: the J7's fair scene at 1586 MHz, Auto, 30 drawn and 60 game.
  - On a CPU of several core types (Windows), the game thread is kept on the fastest (`keep_on_fast_cores` in
    `main.c`: an affinity to the highest `EfficiencyClass` of `GetSystemCpuSetInformation`). Drawing the lines takes
    most of a core with HD art and zoom out, and the thread sleeps between them, so Windows took it for light work and
    ran it on the efficiency cores for minutes at a time, until quitting: on a Core Ultra 7 258V on battery the game
    went at 40-50 frames a second there (`EGG_LOG_FPS`), 60 on the performance cores. Opting out of power
    throttling and preferring the fast cores (CPU sets) did not move it; an affinity does.
  - At 60 fps the host loop presents each game frame as it arrives (`display_follows_game`), up to a quarter frame
    late, not on a timer of its own: the game's 59.83 Hz against 60 Hz drifted through each other every 5.8 s, a burst of
    repeated and skipped frames each time, seen as a camera stutter. A state load moves the next burst to about 1.6 s
    after it. Fast forward and the menu keep the timer.
  - Camera smoothing (framerates above 60): each published frame carries how far the field camera moved
    (`video_frame_serial`; camera at 0x020760f8, steps over 8 pixels, and frames outside the field and the world
    map, count as cuts). In the world map the camera is the view's place in the world, layer 3's (world object
    +0x22a4 / +0x22ac + 6, x wrapping at 0x600, y at 0x400; read a frame early like the field's; layers 1-3 share it
    unless one scrolls on its own: Zeal's layers 1 and 2 are clouds drifting a pixel every few frames over its still
    land, and following layer 1 the picture shook): without it the
    world map moved a whole step on every other refresh and none between (walking 2 px a frame). The game moves that camera a frame before the BG scroll and OAM that show it (written at the next
    VBlank: in the trial's pan, camera y 23 to 24 one frame, VOFS 7 to 8 the next), so a frame's camera is the one
    read a frame earlier; taken from the same frame, every step slid a picture that had not moved yet, back a
    pixel then forward. The host keeps the view's lag behind the shown frame's camera per axis (main.c `Glide`): a camera step
    leaves the view where it was (the lag grows by the step), then the lag glides linearly to 0 over the time the
    camera took for its previous step, in whole game frames (measured period) up to `VIDEO_GLIDE_FRAMES` (8;
    longer: the camera was at rest, one frame), timed from the frames' arrival; a cut drops the lag. Both the frames'
    arrival and the presents are taken on an even beat (main.c `beat`: each tick pulls it an eighth of the way to
    itself, a tick off by a quarter period or more restarts it): the game thread's frames come 15.7-17.5 ms apart and
    the presents are composed 7-9.5 ms apart while the screen refreshes every 8.3 ms, and timed from the raw ticks the
    view's steps while walking at 144 fps (120 Hz screen) ranged 0.85-1.14 px a refresh instead of 1, a judder; on the
    beats, 0.98-1.02. So the view
    moves on every window frame at even pace whatever the refresh rate, in sub-pixel steps of the internal
    resolution: walking (2 px every frame) glides each step over one frame (one game frame of extra delay), and
    slow scripted pans glide over their own cadence (the trial's pan down moves 1 px every fourth frame: gliding
    over one frame showed a quarter-second rhythm of 1 px moves and three-frame stops; now 0.125 px every
    refresh at 120 Hz, stdev 0.02, at up to four frames of delay). Background
    and sprites slide together (nothing is blended or redrawn), except the party layer: sprites the camera follows
    (the party) hold still on screen while the world moves, so sliding them would shake them back and forth. A
    sprite counts as followed when, matched to the previous frame's OAM (same tile and palette, shape and size,
    nearest), its screen step is smaller than its step in the room (screen step plus camera step); in frames
    without a camera step within `VIDEO_GLIDE_FRAMES` of the last one (the view still gliding), when its match
    was followed. The renderer
    leaves those out of the field picture and composes them a second time into a transparent layer (only where
    they win the top layer, so backgrounds in front still cover them, or are seen blended under a translucent
    top layer: dark rooms lay a darkness BG0 at priority 0 over
    everything, alpha-blended, and without this the party vanished whenever it counted as followed while
    running), and the host draws it over the slid
    picture without the slide (`video_copy_frame`'s party output). The text box is screen-fixed too: on its
    lines (BG0/BG1 switched to one-screen maps, see Text boxes; in every frame of a glide) its pixels go to the party layer, and the slid
    picture shows the room under it (those layers as the frame started), so the box holds still while walking
    with it open. BGs that hold still on screen while the room pans (`ws_picture_bgs`, the prison bridge's sky:
    see Widescreen) get a still layer the same way: where such a BG or the backdrop is on top, not blended with a
    layer that slides, the pixel goes to the still layer and the main picture is transparent there; the host draws
    the still layer without the slide under the slid picture (all main textures blend), so the sky no longer
    moves a fraction of a pixel with the bridge and jumps back each game frame. The renderer draws 8 hidden
    columns each side for it (`VIDEO_SLIDE_MAX`, part of the widescreen margins) and `VIDEO_SLIDE_ROWS` (4) hidden rows
    above and below (part of `Engine.rows`, not zoomed out too); a vertical slide beyond those repeats the edge row. The BG
    maps' 256 rows leave no room for them at 77%, so with smoothing that setting shows 240 rows, and the menu calls it 80%; 85% keeps its rows. Measured at 144 Hz while walking: the view advances ~0.83 px per window
    frame (the game's 2 px per frame over 2.4 refreshes), the game at 60. (Frame interpolation, blending
    sprites between frames, was tried first and dropped: it did not look right.)
  - Color (`color` in the ini: ds, light, moderate, strong): raises each channel of every uploaded screen to
    1.0, 1.1 (default), 1.2 or 1.4 through a 256-entry table, before the filters; black and white stay.
    (The full 2.4 / 1.5 ratio of the SNES on a CRT to the DS screen, 1.6, was tried: it crushes shadows.)
  - Language (`language` in the ini: english, french): the game picks its language from the firmware user
    settings (language bits of offset 0x64, 1 English, 2 French), which `rt_boot` writes from the setting, so a
    change needs a reboot. Choosing a language other than the running one asks "Restart the game now?" (Yes / No,
    No by default); Yes requests `RT_STATE_REBOOT`, which the game thread takes at its next poll like a state
    load: `rt_threads_restart(1)` drops every thread, the scheduler clears what a save state holds (main RAM,
    TCMs, shared WRAM, palette, OAM, VRAM, I/O; CP15) and starts a new boot thread, and `rt_boot` resets the
    hardware modules (hw, video, widescreen, pxi with snd and spu, card, sched with the frame count) and boots
    again. The save memory stays as it is, as a cartridge's would. Verified from the title menu and mid-cutscene
    (autokey `REBOOT`): the logos, title and a loaded save play in the new language. The runtime's own texts in the game's screens (title prompt, relabelled
    SELECT, pause hint) follow the language in RAM (`rt_french`), so a save state keeps its own; the System
    Settings menu stays English. `ui_font.c` reads UTF-8 and has è and é for them. (Since then: the menu and those
    texts are in every language of the Steam release too, `ui_text.c`; see Use Steam translation.)
  - Mods: replacement cutscenes on (the default) or off (movie mods, below).
  - Battle flashes (On by default; `battleflash`; `rt_ct_battle_flash` in `patches.c`): a critical hit's animation has a
    step (ov003 0x02180560, the same in Japan) that fills two palette fades (room memory +0xacc1 and +0xaccd) and asks
    for them with bit 0 of +0xace5; ov003 0x021764e4 starts them in slots 8 and 9 of the fades' table (0x02075ce8), over
    the background's palettes. Off takes the request back. Bit 7 of +0xace5 (slot 10) is another effect, left alone.
  - Skip intro logos / Skip intro movie (both Off by default; `patches.c`): the front end (main 0x0204bfcc, JP
    0x0204bffc) runs its scenes by a state in r0: 0 the save check (ov007, nothing shown unless the save needs a
    question; it reads the save, so without it the title offers New Game only), 1 the logos, 2 the intro movie
    (main 0x0204c668, JP 0x0204c698, returning the next state, 3), 3 the title; power-on enters at 0. A scene's
    result (first byte: the next state) is read by ov007 0x02121704. Skip intro logos turns the save check's 1
    into 2; Skip intro movie returns 3 from the front end's first intro without playing it. The title idling
    into the intro plays what Title demo says.
  - Title demo (Both, Movie, SNES; `attract.c`): the SNES version's attract mode, whose rooms, scripts and special
    events are still in the DS game's files, though the DS game never goes there. Y on the title's menu plays it too.
    - Way in: the front end ends with state 7 and choice 0, as for a New Game, then `rt_ct_scene_next` writes the
      hub's location (0x1B1), its step (`$7F0062`) and the demo's flag (`$7F0057` bit 2). The party has 800 HP and 80
      MP, whole again in each room as on the SNES, Frog 50 HP in Magus's castle (`heal`). The hub's script plays each
      scene and comes back; `attract_step` gives it its step again. Way out: the end
      of its last step, or any button, powers the game on again up to the title. Saves, states, the resume state,
      achievements and Discord do nothing meanwhile.
    - Special events (main 0x0202eda4, the number at `*0x0207b520 + 0x384`): 0x61, a staff credit card, is not in the
      DS program: its lines are read from `PS_BIN/SpecialEvent.bin` (the SNES bank whole, address = offset + 0x2A00)
      and drawn by the runtime. 0x60, the bike race, and 0x63, the Black Omen, are the game's own scenes. They
      stopped at two routines of the SNES's ragged black wipe (0x424D, 0x67D4), missing from the DS's table: they
      are left out. The race's laps, points and distance are hidden.
    - The wipe between scenes: the DS lost the rooms' and the events', and has the world maps' with its window table's
      bytes the wrong way round (two frames of scrambled map). `attract_wipe` draws all of them over the window, at the
      host's rate, with the sides, moments and length measured on the SNES (`WIPES`; the scenes not in it fade there
      too). Over a scene the game stands still for its 0.45 s; off one, the wipe waits for the scene, which goes on
      under it, the characters moving and the camera panning as on the SNES. Only the Dragon Tank's stands still from its
      first light till the wipe is over (`opening`): Crono stands before it, then draws. Its sprites keep the view they
      were placed with meanwhile (`ws_fill_margins`), or they were off the room till it went on. The Guardian's layer has
      leftover tiles beside and over its head, above the DS screen: emptied, and the view ends under the rest. The game's
      own fades are not shown during a wipe (`attract_bright`).
    - The three demo battles end after one turn, whose tech the SNES chose by the number at `$7E09AC`; the DS lost
      that. It is chosen as the battle's own window would (`rt_ct_command_open`), Ice Sword on Zombor's upper half (his
      halves are the first and the last of the battle's enemies). The numbers over Flea and over the castle's enemies
      are the SNES's, 271 and 3455, put where a hit leaves its number (`rt_ct_hit`): what they lose is the DS's.
    - Music: the DS's `BGM_18` only loops, with no ending: none of its 609 sequences has the SNES track's last 46 s.
      The Steam release has the SNES demo's whole track (`BGM_61`, 150.5 s, its ending with the last scene); it
      plays there with Override music on. Without it the driver ends `BGM_18` itself
      (`song_step`, snd.c), with nothing but that sequence: after its third pass, where the SNES's ending starts (104
      s), its tracks go back to its first bars, the theme comes once more, and a chord it passes in each loop is left
      to ring (146 s), as `BGM_50` does, the same song a semitone lower that ends there. The sound player it is on
      depends on the way in: 0 with `EGG_ATTRACT`, 3 from the title. A music mod's `BGM_18` fades
      out over the last 3 seconds. The scenes are as long as on the SNES, but load at once, and ran up to 9 s ahead of
      the music: each waits, black and with no VBlank for the game, for its time in the track (`SCENES`).
      1999's map is black for less than a frame: a fade that turns back just short of it counts too (`turned`), or that
      scene was missed and all after it came early.
    - The DS hides the enemies as the battle in Magus's castle ends; each is shown again as it is drawn
      (`attract_object`), as on the SNES, till the scene does. Once a frame was not enough: they were gone for one.
      The first frame of the room after the battle has the party's sprites alone; it shows the last one's
      (`attract_sprites`).
    - Zeal (0x1F5): the camera crosses only 30 metatiles of map, so a wide view stopped at one side, went on at the
      camera's speed and stopped at the other. It crosses the room it has at one speed (`world_shift`). There the land
      and the clouds are shown between their whole pixels from their exact places and speeds (`ws_world_pan`), not from
      the camera's steps, against which the clouds shook; at 60 fps a slow view steps with the clouds.
    - The map of 1999 (0x1F7): the SNES takes a colour off it all for the night and adds one for the flash; the DS does
      both with its brightness effect, by proportion and inside a window left empty, so it was a plain day with a
      crater like sand. The effect goes over all of it there, by steps (`shade`). The snow of 2300 AD (0x1F2) stood
      still: its switch is a bit of the world maps' wipe's table, which the map's load fills with leftovers of the
      earlier scenes; the bit is cleared each frame there.
    - What the wide view needs there is done while the demo runs only, the same rooms in the story as they were: no
      fill before a room is loaded, the world maps without window 0 (their wipe, in the lines beyond the screen too),
      the Black Omen as the story's, with no layer filled as a room's (`omen_layers`), its moon's cut top at the view's
      (`omen_moon`: over it the map has that row twice more), the
      Dragon Tank's sky a picture fixed to the screen, no Steam room edges over Flea's stars, and the climb up Magus's
      castle 2 lines under its sky's top all the way, 240 lines tall at most, the sky's rows as in its map, and Zenan
      Bridge the SNES's 224 lines tall at most: over them its sky's map holds other rows.
    - Most of its rooms never set the camera in RAM (CAMERA), which stays an earlier scene's: after the Guardian it is
      304 rows down for the rest of the demo. The view and the camera smoothing go by BG2's scroll there (`room_view`,
      `ws_shown_place`), except in the Guardian's room, whose BG2 is the machine falling, and the sprites go with the
      BGs. A demo begun at a later step (`EGG_ATTRACT`) has another camera left over: test the whole one.
    - A scene sets the next location while its room is still on screen: that room's bounds, edges and caps hold till
      black (`attract_leaving`), the first frames of the next one's light are kept black till its view is in place
      (`settling`), and a character's parts slide whole (`whole_characters`).
    - On a phone the demo's battles are in Classic, as on the PC, with no virtual pad nor minimap; a tap ends it.
- **Fast forward**: holding Left Shift or the gamepad's right trigger (autokey `FF`) runs emulated time at 2x the
  host clock (`rt_set_speed`; the game thread rebases `sched_now` when it sees the change). Everything on emulated
  time speeds up; the window keeps presenting at its own rate. The sound driver's frames halve in host time and
  the mixer steps the channels (and the music mods) twice as fast, so the output stays at the device rate, an
  octave higher. System Settings > Fast forward music at Normal speed (Sped up is the default) instead runs the
  players whose sequence is a BGM (`music_is_bgm`) and the channels their tracks hold one driver frame per frame
  of host time, at their own pitch; the game then sees those players advance slower than itself. The output then
  goes by the host's clock too (`snd_frame`): the game reaches less than 2x when busy (`ff_hold` drops the time it
  holds; 1.86x walking in a forest), and output by emulated time fell short of the device's rate, the queue running
  dry every 0.6 s, which stuttered the music. The other channels still step at 2x. System Settings >
  Fast forward sound at Music only (All is the default) mixes every other channel at zero volume while fast
  forwarding: they still play, so the driver sees them end on time. The music mods play either way. Only 2x: from about 3x the host cannot keep up in busy scenes (a Zenan Bridge battle) and the
  game freezes, its lower priority threads starved, while VBlanks go on.
- **Single screen mode** (CMake option `EGG_SINGLE_SCREEN`, default ON; `runtime/single_screen.c`): the game laid
  out for one screen. `video_end_frame` builds a third output, the main screen, which the top-only layout shows;
  the other layouts show both DS screens as they are. The running scene is the game's: `Scene::run`
  (main 0x0202514c), the loop every scene runs in, stores the scene's secondary base (scene + 8) at 0x0207088c
  (func 0x02025d30) for the VBlank handler. Its vtable names the scene (ov007: 0x0212ad68 logos, 0x0212aed4
  title, 0x0212b300 Game Settings). Being game memory, it is also right after loading a save state. The front
  end (main 0x0204bfcc) creates the scenes in turn: logos, intro movie (ov017), title, Game Settings; all of
  them are allocated at the same heap address.
  - Logos: "Licensed by Nintendo" is on the bottom screen alone (shown as it is while the top screen is blank);
    then Square Enix (top rows 85-107) and Mobiclip (bottom rows 50-141) on one backdrop, shown stacked.
  - Title: the scene's state is the halfword at scene + 0x4a (+0x48: requested state): 8 = "Touch to Start",
    0x1e = menu. The copyright is engine B BG2, which the game turns on once the logo has formed. The main
    screen is the top screen plus the copyright (bottom rows 156-185, moved down 6 rows) and, in state 8,
    "Press any button to start" in a small built-in font, blinking with the game's prompt (its sprites are
    turned off and on) and following the bottom screen's fade; in the menu, the bottom screen's buttons
    (whatever rows they use above the copyright) are moved into the space left of the pendulum. In phase 7 a
    small SELECT button (`sysmenu_draw_select_button`, the System Settings menu's button look) sits at the
    bottom right, right above the copyright: SELECT opens System Settings there. In state 8
    any button pressed after the title started also presses START (`ss_game_keys`, applied to KEYINPUT and
    the X/Y buffer), which opens the menu, as a touch does.
  - Game Settings (after New Game): options on the bottom screen (rows: 0 Game Mode, 1 Battle Mode, 2 Movies;
    cursor row at scene + 0x3f00, the row shown +0x3f01, the column +0x3f02), the highlighted option's title and
    description box on the top screen. The main screen stacks full-width bands: UI Style (below), Battle Mode and
    Movies with the description box (top rows 119-184) under the highlighted one, the SELECT/START buttons and
    the footer. Game Mode is left out, since single screen mode plays Classic: while the cursor is on row 0
    the game gets a pulsed Down, and Up/Down go around through rows 1, 2 and UI Style (the direction is decided when a
    press starts). SELECT, the game's "Defaults", is withheld from the game and its button reads "System settings"
    (painted over with the button's own texture, built-in font, on the bottom screen, so in every layout): it opens
    the System Settings menu. On Android Game Mode is the player's (the one-screen DS-mode battle interface comes
    with the touch work): its row is shown and the footer left out; Game Mode's own description, a taller box beside a
    picture of a DS-mode battle, is shown from top row 93 to 177. The field menu's Settings page likewise keeps the row there.
  - Name entry (ov012, vtable 0x02156880, built only at 0x021224cc): the character on a patch of grass on the
    top screen; the name, portrait, keyboard and buttons fill the bottom screen. The word at scene + 0x4e48 is
    the scene's state: 0 while the character, the floor and the keyboard fade in, 1 entering the name, 2 after
    START (the keyboard and floor fade out while the character animates). The main screen shows the bottom
    screen in state 1, the top screen otherwise.
  - Shops (ov012, vtable 0x021575f0): every member's attack and defense (now and with the highlighted item) on
    the top screen (the party at the left, the others at the right, up to four each), everything else on the
    bottom one, the item's description in its help bar. The main screen shows the bottom screen moved up into the gap
    under the tabs and, in place of the help bar, a 3 x 3 grid of text lines (the party first): each member's name and
    only the stat the item changes (defense when only defense values are coloured, else attack), old -> new. The
    item's panel is packed (its text lines 8 rows apart, not 16) to make room for a box under it with the description,
    the help bar's pixels in up to two lines of 110, broken at word gaps; a longer text would be cut.
    The shop's Equip opens the field menu's Equipment page.
  - Age selector (time travel; ov012, vtable 0x02158290): the chosen age's map on the top screen; on the bottom
    one the ring of ages, the age's name with a line to it, A Warp and B, all sprites over a swirl (affine BG3
    with wraparound). The main screen centres the ring and a half-size map (box-filtered) side by side: in this
    scene the renderer composes the bottom engine's lines a second time, with the sprites that start above row
    148 (ring, line and name; the buttons start below) drawn 44 columns left (`ss_bottom_shift`), the swirl
    and buttons in place, and the main screen is that picture with the map put under its sprites (the renderer
    marks them). The DS bottom screen of the other layouts stays as it is. The map takes rows 53-122, centred on
    the ring (rows 40-135), 10 columns right of it; the name sits above the ring, beside it (Present rows 37-42,
    Middle Ages rows 112-118, whose end then lies on the map's edge) or under it (rows 131-147).
    Widescreen: in this scene the bottom engine is drawn with the top screen's margins too, so the second
    picture is as wide as the field's, the swirl (wrapping) filling the sides and the rest centred.
    (Shifting whole rows instead, from a bottom screen drawn with margins, needed a shear between the moved
    rows and the buttons, and the names under the ring fall in it.)
  - Classic battles by default, below.
- **Classic mode default** (single screen mode): the game's own "Game Mode: DS / Classic" option (New Game
  settings scene, ov007) defaults to Classic. `func_ov007_0212a3f0`, which resets the options when the scene opens and on
  "Defaults", is wrapped by `rt_ct_settings_defaults` (`runtime/patches.c`, `tools/recomp/overrides.txt`),
  which calls the original when single screen mode is off, and on Android (`ss_classic_only` is 0 there: the
  game's own default, DS, and Game Mode not held at Classic).
- **Taps on the one-screen main screen:** with the main screen shown alone, a tap (a left click; Android makes taps
  clicks) is traced back to the bottom screen and given to the game as its own touch, so every menu the DS answers
  by touch answers on one screen too. `ss_compose` keeps each main pixel's origin (an index into the top or bottom
  screen, the same map HD art follows) whenever it puts the main screen together from pieces; a straight copy of the
  bottom screen maps as it is; the top screen and the field's wide picture take no touch. `video_main_tap` takes the
  nearest pixel within 10 that came from the bottom screen and is still that colour, and moves the tap as that pixel
  was moved (a finger between a label's letters touches its button). The runtime answers some taps itself
  (`SsTaps`): the SELECT buttons ("System settings" in Game Settings and the Settings page, whose own touch would be
  the game's "Defaults", and the title menu's SELECT) open System Settings; before the title's menu, any tap is the
  DS's "Touch to Start" (on the bottom screen, not shown). A press holds the touch at least 60 ms, so a tap shorter
  than a game frame still reaches the game. As on the DS, a first tap on a menu button highlights it and a second
  one picks it. No origins are kept for straight copies (the field, battles): no added work while playing.
- **Virtual pad** (`runtime/vpad.c`; Android, or `EGG_VPAD=1` on the PC, where the mouse then touches): touch
  controls drawn by the display over the picture, only while the main screen is shown alone in play
  (`ss_pad_wanted`, set by `ss_compose`: the field, world map, warp, race, Epoch, and battles in Classic mode; not
  in menus, the title, movies or DS-mode battles). A floating stick (8 ways, a dead zone of 0.3 of its radius) where
  a finger lands on the left half; A/B/X/Y as a diamond at the bottom right, L and R in the top corners,
  SELECT/START at the bottom centre; each finger is followed on its own (multi-touch). Its unit is 58 dp (the display's content scale),
  at most a sixth of the window's height. Buttons size (50% to 150%) scales it, 100% being three quarters of that (`display_pad_size`), up to what still fits (a 4.8th of the
  height; upright, a 6.5th of the width; the extra buttons never taller than wide); Buttons opacity (10% to 100%)
  scales every part's alpha. A press holds at least 60 ms, as the main screen's taps do. Four extra
  buttons, each with a System Settings row shown only where the pad is and off by default: Quick save (F5), Quick
  load (F7), System Settings (F1) and Fast forward (held). Quick load asks first (a thumb may land on it in a battle): the System Settings menu opens on
  "Load the quick save?" alone, over the whole screen (`sysmenu_ask_load`; the game paused as in the menu); Yes
  (A) loads, No (B, Back) keeps playing. In a one-screen DS-mode battle (the battle UI's) the pad shows only Quick save,
  Quick load and Fast forward (`vpad_lay_out_battle`: a column in the top-right corner); a finger elsewhere is the
  battle UI's. A key or gamepad press hides the pad until the screen is
  touched again. Pad: Layout chooses its look, whatever the UI Style (the battle UI's own buttons do not change):
  Classic is grey with words; Modern, the default, is the menus' style (`mm_pad.c`): flat panels in the Window Design's colours with a thin edge, L and R with their outer corner round, the held
  button in the chosen panel's colour with the menus' edge around it, icons on the extra buttons (floppy and arrow, cog,
  double arrow) and the menus' letters on the rest. The faces are small textures of their own, not the menus' atlas: the
  TV mode's phone has another renderer. The letters come from the game's files, so until a menu or text has had them read
  the pad asks for them (`mm_want_letters`) and shows its panels alone for that frame.
  Customize, the last row of the Touch pad settings, shows the pad alone (`vpad_edit_start`): a finger drags a button
  anywhere, or the dot at its corner to resize it (50% to 250%); Reset puts the places of this orientation back, Done
  or Back saves them. The menu stays open underneath and gets no touch or key until the last one there is released.
  eggoftime.ini keeps them as `padplaces` (across) and `padplacesup` (Portrait), a button's centre as a share of the
  window and its size in %, so they hold on another screen; Buttons size still scales them all, and a changed button is
  kept inside the window. The battle column and the stick, which appears under the thumb, are not changed by it. `main()` sets SDL's orientation hint to the two landscapes on Android (without it the S24 opened
  in portrait).
- **Battle messages over the one-screen battle UI** (`battle_list.c` `place_messages`): the top screen's battle
  messages sit at its bottom, under the UI's party panels and commands. While the UI is on, the byte the game's Y
  button turns over (0x02075e30, Japan 0x02075e50: 0 bottom, 1 top; the game also moves it when fighters stand under
  it) is held at the top, written every VBlank (Y does nothing then), and once the UI is off the byte gets back the
  value found when it came on. A ready member's card (its HP/MP panel) commands that member: one touch on its top
  command (bright, or dimmed while another member is commanded), as the DS does (BUI_HIT_SWITCH; no second touch,
  which would pick the command). The DS itself ignores touches on the cards.
  Attack, Combo and Item of the member being commanded take no touch: the game's cursor byte for that member's column
  (0x0211af72 + member, Japan 0x0211af92: 0 Attack, 1 Combo, 2 Item) is written at VBlank, then A is held as a touch
  would be (again while the commands stay, up to SECOND_TRIES), so the next menu opens without the chosen-first step.
- **One-screen DS-mode battles** (`runtime/battle_ui.c`; Android, or `EGG_VPAD=1` on the PC): the DS battle menu
  lives on the bottom screen, which one screen hides. While `ss_battle_ui_wanted` (main screen alone, play, a battle,
  Game Mode DS; set by `ss_compose`), `video.c` draws the whole bottom screen every other frame (its menu at 30 fps;
  every frame cost the J7 its 40 fps floor), and the display builds a layer over the picture from it each frame
  (`battle_ui_compose`, texture slot 6, not slid). It is pure: it finds the game's own buttons by their pixels (a
  bright rim a row below a button's top edge, a dark rim for an unusable slot, the cyan frame of the chosen one, a
  short cyan run for an arrow), tells the menu's state by their sizes and places (idle, commands, techs, items,
  targets; no help bar: none), and copies the pieces it needs whole into the corners: Run (L+R) top left, the help
  text and the acting member's panel at the top, the party's panels bottom left, the commands bottom right (with
  three members, a column per ready member, side by side in the game's order: a ready member's commands have white
  letters, a waiting one's grey), lists as a grid along the bottom with Back (B) at the bottom right and the list's
  tabs above it in a row inside the right edge (Combo: Single, Dual, Triple Tech). An item's party targets (a
  portrait card per member, 80 high) become a row of their names. Buttons get
  the runtime's panels (teal frame when chosen); only their ink is copied, pulled together. A button found by its
  rim reaches the backdrop's first column on its right (the rim stops 4 pixels in there, 2 on the left). Taps on it
  (`display_battle_tap`) touch the bottom screen at the button's centre on release, held 60 ms and 10 game frames
  (the J7's game ignored 6), hold L+R or press B; elsewhere a tap does nothing. The game takes a first touch on a
  button not yet chosen as choosing it, so if 20 game frames later the menu is the same and that button chosen, a
  second touch follows there (again, up to 6 times: the game drops touches while a monster acts). The tech and item
  lists scroll like a phone's (`runtime/battle_list.c`): the game draws only the entries it shows (3 techs, 8 items,
  as sprites), but its list's place is two bytes of ov000 (the first entry shown, the chosen one among them: techs
  0x0211af7e / 0x0211af75 + the acting member's slot at 0x0211af6b, their count at 0x0211b0a2 + slot; items 0x0211af7c
  / 0x0211af7b), and written they show at once. So when a list opens, the first entry shown is written further and
  further on, each entry the bottom screen then shows (not the chosen one: its frame glows) is copied whole, and the
  place is put back. The bytes are written on the game thread at VBlank (`battle_list_vblank`, sched.c): written
  mid-frame, the J7's busy game drew names from one place and portraits from the other. The game draws a new place
  in pieces (names, the chosen one, then portraits and shading), 2 frames after the write on a PC, 11 and more on the
  J7, the pieces as far apart; so the entries shown (the chosen one's white letters included) are taken once they
  changed since the place did and then held still as many frames as the game took to begin (at least 4), and only
  once an entry copied already, shown again (the gathering puts the chosen one on the row before the first missing),
  matches its copy. Shaded techs (unusable now, a partner down) are copied too and a tap on one does nothing. The
  tech tabs filter: the layer shows only the techs of the chosen one's kind, counted from the portraits on each
  (one, two, three members). The items' end is their empty cells (the game's arrows do not follow a written place). The layer shows 4 rows of the copies at a fixed height, no arrows: a press that
  moves 6 rows drags them (`battle_ui_scroll`), let go moving they fling on and slow down; a tapped entry is written
  as the chosen one, and once shown chosen it is touched. The game's own moves (a tab) bring its chosen entry into
  view. When the bytes disagree with the screen (the chosen entry shown elsewhere), the game's rows and arrows stay.
  The battle UI ends as the last enemy falls (ov003's
  won flag at 0x02119520): the results' texts are not covered, and a tap anywhere is the A button
  (`ss_battle_results`), hurrying them. `tools/battle_ui_test.c` checks it on bottom
  screens captured locally (never committed).
  The options are bits of the save configuration at `*(0x020708d0)`: Game Mode byte 2 bit 7 (1 = Classic),
  Battle Mode byte 0 bit 6 (1 = Wait), Movies byte 2 bits 3-4 (0 = On).
- **Auto Battle** (`runtime/auto_battle.c`), as the Steam release has it. Found in the Steam executable (Chrono
  Trigger.exe): its battle menu's Auto toggle (the menu button; kept from battle to battle in its battle data) makes
  the menu, every frame it runs, put the commanding member's cursor on Attack (none in the target choice) and set A
  in the game's virtual pad (a callback that ORs 0x80 into it); the battle scene then steps twice the frames per tick
  (2 to 12 instead of 1 to 10). So Auto attacks the game's own first target, and the game's menu does everything else.
  Here X (which the game's battles ignore; kept from the game there) turns it on or off, with a hint, as does the
  one-screen DS battle UI's AUTO button (`battle_ui.c`: a low bar (its letters and 3 rows) with our letters, left aligned above
  the party's panels as on the official Android version, under the acting member's panel while a list or the targets
  are open; not top right, where the virtual pad's Save, Load and FF are; framed in teal with yellow letters while on;
  BUI_HIT_AUTO, toggled on the press); at VBlank, while
  a member is commanded, the bytes of ov000 both Game Modes keep (Japan: 0x20 on) decide the key: the member being
  commanded 0x0211af6b (0-2, 0xff none), the list open 0x0211af71 (1 techs, 2 items), the command under the member's
  cursor 0x0211af72 + member, the target choice open 0x0211af89 (also Classic's item list). A list, or the targets of
  a tech or item, gets B; the commands get the cursor written to Attack and A; Attack's targets get A. The key is held
  4 game frames in 8. Fast forward (2x) runs while a battle lasts with it on. Found by RAM dumps every 250 ms beside
  screenshots (the Blue Imps, Classic and DS, and the Mega Mutant with three members).
- **Audio:** the ARM7 sound driver (NitroSDK SND) is emulated at a high level in `runtime/snd.c`. It takes the
  ARM9's command lists from PXI and runs sequence players (SSEQ with SBNK instruments and SWAR waves, read from
  main RAM), ex channels (ADSR envelope, LFO, sweep/portamento, priority allocation), raw channel setup for
  streams, alarms, and the shared work block (player/channel status, sequence variables, tick counters). A
  driver frame runs every 2728 × 64 bus cycles (5.2 ms), as on hardware. `runtime/spu.c` mixes the 16
  channels (PCM8/16, IMA-ADPCM, PSG square, noise) at 48 kHz float with linear interpolation and queues the
  output to an SDL3 audio stream (40-150 ms latency). Command lists run as soon as the ARM9 sends them, so the
  shared player/channel status is refreshed before each list's finishCommandTag is advanced: NNS checks a started
  player's status once its tag finishes and releases the handle of a player not yet marked active, after which
  all volume changes for that song are dropped (music cut off instead of fading; Game Over music stayed silent).
- **Video playback:** the Mobiclip `.mods` cutscenes are decoded by the recompiled Mobiclip
  SDK code itself. That code is ordinary ARM9 code. Its ITCM decoder is hand-written: its bit reader returns with
  `mov pc, r6`, a jump within the whole module that leaves its C frame, and its last return skips those frames to its
  caller. So every call into a whole module records an unwind point, also those from analysed code (`rt_call_addr`;
  the in-game movies call the decoder from ov008 0x02122358, which ended in a fatal error without one).
- **Movie mods** (`runtime/movie.c`, FFmpeg): `mods/cutscenes/<name>.mp4` next to the executable replaces the ROM's
  `/movie/<name>.mods` while Mods is on (the build creates the folder and copies `res/mods/cutscenes/readme.txt`,
  the list of names). Every cutscene is played by ov017 0x02198d20 (r0 path, r1 per-frame callback; the in-game
  movies, main 0x02045c3c with the movie table at 0x02064968) or 0x02198da0 (also r1 start / r2 per-frame / r3 end
  callbacks with the scene's data at [sp]: the intro, the Extras theater, the ending variants); both are wrapped
  and return after the replacement without running the game's player. Without a mod file (or with Mods off),
  Override cutscenes (`steammovies`) plays the Steam release's version from the player's copy: `001.dat` ...
  `008.dat` beside its `resources.bin`, 1080p H.264 MP4s (29.97 fps, AAC 48 kHz) with each byte XORed with
  0xFF - offset % 256, read through an `AVIOContext` whose callbacks unmask at the offset (the index is at the end,
  so it seeks; nothing is written anywhere). Matched by picture: op_ds 001, m2_ds ... m7_ds 002 ... 007, enosp1_ds
  008; m1_ds and enosp2_ds have none. `007-en.dat` is 007 with English subtitles under its Japanese text cards
  (same audio): played unless the game's screens are Japanese (`ui_game_language`). The Steam versions run 1-6 s
  longer, which a replacement allows. The emulated machine pauses meanwhile (the
  scheduler and sound driver skip the time, as after a host stall). The 0x02198da0 start callback must still run:
  the intro's sets the scene's result (data + 0x7a0 = 3), which the front end reads next (without it, a black
  screen); the end callback frees what it set up; the per-frame one (bottom-screen animation) is left out.
  The game asks for its music to stop before a movie, but the command stays in the sound library's queue until its
  player starts the movie's sound; a replacement sends the queue itself (SND flush, main 0x020051d0).
  Skipping (START or a touch, as the game's per-frame callbacks do; for the intro, whose callback ov017 0x02199930
  takes any newly pressed button (mask 0xfff, 0x02199894), any button) sets their "skipped" byte at 0x0207b3d0.
  Taps (a click, a finger) during any cutscene, the game's own player too (`movie_running`: both players' wrappers
  mark it; a state load or reboot clears it), skip only twice: the first shows "Tap again to skip" ("Click" on the
  PC) centred at the bottom for 2.5 s (`display_hint`), a second one in that time is a touch at the bottom screen's
  centre (`main.c`). START still skips at once.
  Decoding: the codec's hardware decoder (D3D11VA, VideoToolbox, VAAPI, CUDA, ... in that order) or software on
  every core; frames are copied to YUV420P/NV12 (others, e.g. 10-bit, through swscale) and drawn by `movie_draw`
  over the whole window instead of the screens. Pacing follows the audio played, falling back to the wall clock
  while under 20 ms is queued: SDL's resampler keeps a few samples until flushed, and waiting on them stalled
  playback. Not handled: HDR (PQ/HLG) colors are shown as SDR.
- **Music mods** (`runtime/music.c`, FFmpeg): `mods/music/BGM_xx.<ext>` replaces the sound archive's sequence
  `BGM_xx` (symbols from `/sound/sound_data.sdat`; 97, BGM_00-BGM_60) while Mods is on. The driver (`snd.c`) only
  gets a sequence's data address, so `player_prepare` identifies it by comparing that RAM with each BGM
  sequence's data in the ROM's SDAT (found by its header; INFO for the file and volume, FAT for the data). Many
  effects share the same sequence and the same bank file and differ only in the wave archive their bank plays:
  the loaded bank's first wave archive link (bank + 0x18, an address once loaded) is identified as sample mods
  identify archives, and the sequences whose bank plays it come first. Then the one the game asked for: 121 effects
  are the very same archive entry as another (one file, one bank: SE_010-SE_03F, SE_110-SE_13F and others share a
  placeholder) and the Steam release has different sounds for some of them, so only the number tells them apart.
  The sound library's 16 sequence players (0x44 bytes each at 0x0206b2a4, Japan 0x0206b2c4, set up by main
  0x020127a8) hold the archive number at +0x38, written before the driver prepares the sequence, and the player
  number at +0x3c (checked). An effect is the first found only (the others are other effects).
  `EGG_STEAMMUSIC_CHECK` checks every effect is found as itself from its data, samples and number. A
  replaced player keeps running its sequence with its channels at VOL_MIN (status, variables and tick counts stay
  the game's); the replacement plays while the player is active, started and not paused, at the player's volume
  (player volume + extFader, which NNS fades use) relative to the archive's volume for the sequence, and stops
  with it (so jingles end with the game's). Decoded on the game thread inside `spu_render`, resampled to 48 kHz
  stereo, mixed before the master volume. Loop: LOOPSTART..LOOPEND/LOOPLENGTH tags in samples (else the whole
  file); MSU-1 `.pcm` through FFmpeg's s16le demuxer (8-byte header skipped), looping at its end to the header's
  point. After a state load the active players' replacements restart. Track titles in
  `res/mods/music/readme.txt` come from the Music Box: titles in `/msg/big/bgm.msg` (one byte per character in
  the game's font order; English is every 4th entry from 1, French follows each) and the BGM numbers in the u32
  table at main 0x020558d4 (also in ov009); 28 of the 97 are not in the Music Box.
  Without a mod file (or with Mods off), Override music (`steammusic`) plays the Steam release's version
  (`runtime/steam_music.c`): `Sound/BGM/BGM_xx.sab` in the copy's `resources.bin`, 85 files (01-53, 61, 62; the
  numbers are the DS's, checked by recording; DS BGM_00 and 54-60 have none, Steam's 61 and 62 replace nothing).
  A `.sab` is a SEAD bank: a chunk table at 0x20 (`snd `, `seq `, `trk `, `mtrl`); the first material of `mtrl`
  (codec 7 at +0x05) gives the loop (+0x0c, +0x10, samples, inclusive), the extradata id (+0x1c) and, from +0x30,
  an HCA file (48 kHz stereo, CRI cipher 0) whose bytes after its header are XORed with the SEAD banks' 256-byte
  key from key[id & 255]. FFmpeg's `hca` demuxer and decoder read it from memory through an `AVIOContext`; its
  output counts from before the HCA encoder delay, so the delay is added to the loop points (they then equal the
  HCA `loop` chunk's). 66 tracks loop; the 19 without loop points play once. Unpacking takes up to 52 ms
  (BGM_62, 15 MB), so a worker thread does it: the player's source waits, silent with its sequence muted, until
  the track is ready (`music_mix` asks each mix), and the last 4 tracks stay in memory. A gain of 1.5 (+3.5 dB)
  brings them to the DS's level. `EGG_STEAMMUSIC_CHECK=1` unpacks every track and effect, checks each loop's seek,
  logs them and exits.
  Override sounds (`steamsounds`) does the same for effects: `Sound/SE/SE_xxx.sab`, 417 of the DS's 512 effects
  (plus `SE_1A1_d`/`_e`, Steam-only parts of SE_1A1, unused), one mono 48 kHz material each: 384 HCA as above, 33
  codec 1, 16-bit little-endian PCM (not masked, right after the material's 0x20 bytes and extradata; read through
  FFmpeg's `s16le` demuxer). An effect cannot wait, so the first one asked for has the worker unpack them all
  (about 30 MB), one at a time between music requests, kept for the program's life; until an effect is
  ready the DS's plays. The Steam files' levels differ by effect far more than the DS's (loudest 50 ms: DS effects
  within about 3 dB of each other, Steam's over 15 dB; Lucca's bomb's small explosions and its last one are as loud
  on the DS, 10 dB apart in the files), so the worker levels each effect to the DS's before it is ready: it plays the
  DS's effect through the audio dump's copy of the driver (`sounddump_effect_loudness`, in memory, one effect at a
  time beside a dump), decodes Steam's as `music_mix` would (`music_track_loudness`), measures both by their loudest
  50 ms (`sound_loudness`) and keeps the difference as the effect's gain (within 20 dB). All 417 take about 2.5 s;
  in game the bomb's explosions then come within 0.2 dB of the DS's. Steam's effects are decoded through a 20 Hz
  high-pass (2nd-order Butterworth), for playing and measuring alike: 62 of them drift slowly away from zero under
  their sound (below 1 Hz; Laser Spin's SE_172 by up to a quarter of full scale), which no one hears but which counted
  as loudness turned them down (Laser Spin and the start of Marle's Ice 8 dB under the DS's). The 9 silent on the DS (empty slots) get the
  levelled ones' median, +6.9 dB. Order: the player's `mods/sounds/SE_xxx.*`, then the DS when a wave archive of the effect's
  bank has sample files (Mods on: the player's mods come before Steam's), then Steam's. It plays as an effect mod
  (once to its end past the game's effect, or looping until stopped), mono and centred, at its gain.
- **Graphics dump** (`runtime/gfx_dump.c`, System Settings > Dump graphics): every tile sheet (`.NCGR`,
  `_ncg.bin`), every `.NCER` cell (a sprite frame) and every `_nsc.bin` screen of the ROM in memory, as indexed
  PNGs (`SDL_SavePNG`, palette indexes kept, colour 0 of each 16-colour row transparent) in
  `mods/graphics/dump/{sheets,frames,screens}/<ROM path>.png`, on a thread of its own while the game runs. The
  ROM's files come from its FNT/FAT; most are LZ10-compressed, some twice. The game's background formats have
  8-byte headers: NCG (tile count, 8 bpp flag), NCL (colour count), NSC (byte 6 bit 0 affine: one byte per map
  entry, else BG text entries; width and height in tiles at bytes 8, 9). Palettes: the file of the same name,
  else the only one in the folder, else for `Chara/Chara_xxxx` `Chara/ObjPlt_xxxx` (the game pairs them in code:
  main 0x020483d0 loads the sheet, 0x02048570 the palette, both called from ov000 0x02109420 through a function
  pointer; the same number held for every sprite checked), else a grey ramp (`palettes.txt` lists which; `Map/Bg`
  sheets are paired through the map tables). Progress and the time left are weighted by file size, a sheet's cells counting 32 times theirs.
  The message fonts (`msg/<size>/msgcmn.fnt`, `"\0\0\0\0FONT"`, 2 bits per pixel, a variable-width record per
  glyph; format in `runtime/gfx_rom.c`) go to `fonts/<ROM path>.png`, 16 glyphs to a row in cells as wide as the
  widest glyph's rows (12x10 big, 8x8 small), with `.txt` advance widths and ASCII characters by glyph; their
  palette is the only one in the folder above (`msg/font.NCLR`), its colours reordered as text shows on screen:
  letter (1) in colour 2, white; shadow (3) in colour 1, black (seen in screenshots, not traced in the code).
  The ROM reading, decoding and layouts (sheet, cell in reverse OAM order, screen) are `runtime/gfx_rom.c`,
  shared with the loader.
  With a Steam version connected, its tile sheets too (`steam/<archive path>.png`, `se_sheet`): `cg<set>.bin`
  (a 4-byte header, 4 bits a pixel 128 wide, high nibble first), `cg_bg.bin` and `cgext*.bin` (u32 width and
  height, a byte a pixel), in a grey ramp since the rooms give their palettes.
- **Graphics mods** (`runtime/gfx_mod.c`, Mods on, read once after the game build is prepared, so the build id
  is the ROM's): PNGs in `mods/graphics/{sheets,frames,screens}/<ROM path>.png` (the dump's paths), in path
  order. Each image is mapped back onto its 8x8 tiles through the same layouts as the dump; a pixel belongs to
  the top-most tile covering it. At 1x the tiles are written into the ROM in memory (indexed pixels, or RGBA
  matched to the tile's palette row), the file recompressed (LZ10) and, when it grows, appended after the ROM's
  end with its FAT entry moved. Indexed PNGs whose palette differs write the ROM palette's colours. At 2x to 8x
  each tile's HD block (native pixels upscaled where another tile owns them; blank tiles skipped) goes into a
  hash table keyed on the native tile's bytes and bpp. The renderer (`runtime/video.c`) records each pixel's
  source (`VideoHd`: tile number from that hash, cached per frame by VRAM address, texel, flips, palette row,
  blend weight, added colour and the colour under it for transparent HD texels); affine layers and extended
  palettes have none. `runtime/display.c` then draws each shown screen's HD art at min(HD scale, internal scale)
  from those records on worker threads, over the screen as it is: only the rectangle around the pixels that have
  it (and, cleared, last frame's), transparent elsewhere in a premultiplied texture; indexed art through the
  frame's palette RAM, RGBA as painted, both through the recorded blend and the Color setting. Not with a shader; the one-screen menus (built by
  `runtime/single_screen.c`) keep native tiles, the field, warp, world map and race passing their sources on, and
  so does the zoom out's UI layer (text boxes, battle panels: `hd_ui`, moved with its pixels by `ui_to_edges`).
  `steam/<archive path>.png` (a Steam version connected) changes the pixels the Steam release adds beside
  the rooms: at 1x an indexed image's indexes replace the sheet's (`se_sheet_set`, read by `steam_edges.c` as
  it loads the sheet), larger ones are HD art keyed on the sheet's tiles as the DS keeps tiles (4 bits low nibble
  first, or a byte a pixel), so a room's own tile with the same pixels takes it too. Each pixel of a picture the
  edges compose (layers merged into one 8x8 picture) keeps its source tile, texel, flips and palette row
  (`se_picture_hd`), which the renderer records for the HD pass as for any BG pixel.
  Fonts (`fonts/<ROM path>.png` and `.txt`, first pass) rebuild the font file: glyph pixels at 1x, advance widths,
  new glyphs where none were; each glyph keeps its bytes per row unless its pixels need more (some originals are
  wider than their pixels), so unchanged files rebuild byte for byte. A font .png at 2x to 8x, a `.ttf` / `.otf` in
  a font's folder and the `.txt`'s third column (characters by glyph) go to the font mods.
- **Font mods** (`runtime/gfx_font.c`): text is drawn letter by letter into 4 bpp tile buffers in RAM, copied to
  VRAM later: main 0x0203d518 (JP 0x0203d548; font object, buffer, width in tiles, glyph, then x, y, colour on the
  stack) draws one 2 bpp glyph row by row over the 3 tiles from x / 8, 0 kept, 1 and 2 to 2c + 2 and 2c + 3, 3 ORed
  with 1 (c = 6: 0x000F000F by tile row word); main 0x0203d4fc (JP 0x0203d52c) gives the advance width, the only
  way the game reads it. Both are wrapped (`overrides.txt`) while Mods is on and a font mod loaded; the font is
  told by its file's height and glyph count (big 10 / 366, small 8 / 359). A `.ttf` / `.otf` (stb_truetype) gives
  the glyphs whose character it has: pixels at least half covered (a quarter at 1x), the shadow as the letter moved
  0 to 1 pixel right and down, the advance its own + 1, at the height (ascent to descent) System Settings > Big /
  Small font size gives in half pixels, else its folder's `font.ini` (`size = 9`), else rows 1 to height - 2;
  where the HD glyph has pixels the 1x one lacks, the 1x pixel is shadow, so every
  tile the HD letter covers changes and gets its art. The draw is redone in C from those glyphs, word for word the game's. For HD,
  each buffer tile's pixels before the first draw and the draws since are kept by RAM address (started again when
  the tile no longer holds what the last draw left); after each draw the touched tiles' HD art is composed by the
  same rules from the HD glyphs (TrueType at the main window's HD scale up to 4x, the HD .png, or the ROM's upscaled) into
  a table keyed on the tile's bytes (4096 tiles; those unshown for a second, else the older half, are dropped,
  their pixels kept for the renderer) that `gfxmod_find` looks in after the HD images', tile numbers from
  0x400000. The one-screen menus and shaders show the 1x letters.
- **Translation mods** (`runtime/translation.c`, `runtime/rompatch.c`): every `.ips`, `.bps`, `.xdelta`,
  `.vcdiff`, `.xdelta3` or `.delta` file in `mods/translation/` patches the verified ROM before it is extracted, in
  file-name order (a split translation, or a base patch and a fix). IPS, BPS and xdelta 1 (`%XDZ004%`, usually
  `.delta`; xdelta3 cannot read it) are decoded here, with no process to start (the phone has no Python); BPS checks
  its source, result and own CRC-32, xdelta 1 the source and result MD5s the patch holds, so a patch made for another
  ROM is refused. VCDIFF goes through xdelta3 (Apache 2.0) because modern encoders often LZMA-compress their
  sections: on PCs the program in `kit/xdelta3/` (a kit assembled without it uses one from `PATH`), on Android its
  library, built in with liblzma (xz, 0BSD). When xdelta3 refuses a patch (or is missing), `runtime/vcdiff.c` tries
  it: a VCDIFF decoder (default code table, no secondary compression) that applies it to the dump, then to the dump rebuilt the
  way ndstool 1.x's `-x` then `-c` lays it out, which many patchers do before applying their patch: header's
  0x200 bytes, zeros to 0x4000, ARM9, overlay table (4-aligned), ARM7 and banner (0x200-aligned), a rebuilt FNT
  (names in Windows' upper-cased order, dir IDs depth-first, files then subfolders), FAT, then the files 4-aligned
  and zero-padded in the new ID order, the end 4-aligned. A dump with a decrypted secure area cannot rebuild an
  encrypted one, so a checksum failure in the window(s) starting below 0x8000 is accepted only in that case (those
  bytes are copied as they are). Only release builds apply patches. `rt_rom.data` holds the patched ROM while `rt_rom.path` and
  `save_path` stay on `rom/CT.nds`, so saves keep their place and the dump is never changed. `game/build.id` gains
  the patched SHA-1 as a third line, so changing patches rebuilds; dsd reads `game/translation.nds` for that build
  and it is deleted afterwards. After a native patch, an xdelta or xdelta 1 one writes the current ROM to
  `game/.translation-source.nds` and decodes to `game/.translation-target.nds`.
  A `.nds` next to the patches is the version they were made for (Chrono Trigger (Japan) or (Europe)): they are
  applied to it, and `kit/recomp/retarget.py` carries what they changed over to the USA ROM, by path (a repacked
  ROM numbers its files differently). Code cannot cross versions, so a change to ARM9 code that differs between
  them is refused; a changed overlay or program identical in both (the European overlays are the USA ones and hold
  some text) is carried like a file. ARM7 changes are dropped: the ARM7 is emulated. A changed
  file whose original is the same in both versions is copied. Text (`msg/<font>/*.msg`: languages (u8), entries
  (u16), then a u32 offset per entry and language; characters are glyph numbers of that folder's `msgcmn.fnt`,
  UTF-8-style, and control codes follow the font's last glyph at fixed distances) moves string by string into the
  same entry and slot (Japan's English slot 1 is the USA's English slot 1); characters map by identical glyph
  records, controls by their distance from the glyph count. Glyphs the USA font lacks (Portuguese ã, õ, ...) are
  drawn over glyphs no USA text uses, so the glyph count and the control codes stay put. Changed files go past the
  last file in the ROM, the FAT points at them; the header and code are untouched.
- **Versions of the game**: the ROM's game code (`rt_rom.code`, kept as loaded: a patch may change the header's) picks
  what the game is built from. Europe is the USA game but for its secure area, where the 18 BIOS call stubs sit in
  another order, and a constant in ov013 (no address): `config/regions/YQUP/` holds only its `symbols.txt`. A region's
  config holds the files that differ from `config/arm9/`, each falling back to the USA one (`dsdconfig.py`). Japan is
  the same source shifted around (main by up to +0x40 in rodata, overlay base +0x20, ov007 -0x128 to -0x180, ov012 up
  to +0x60): `config/regions/YQUJ/` is its own `dsd init` output with the same hand fixes as NOTES.md (ov002's two
  Thumb helpers at +0x20, ov008's trampoline). `overrides.txt` carries `jp=` where a hook moved, and the runtime names
  each game address with `GAME_ADDR(usa, japan)` where it is used (`rt.h`); struct offsets matched where checked. They
  were mapped by matching functions in order (USA and Japan have the same list but for dsd's split in ov002 and one in
  ov007), and checked by content: functions byte-identical at the address, vtables by their mapped entries, rodata by
  its bytes, BSS by the code's literals. The game library records the code it was built for and `rt_game_load` refuses
  another's ROM, so a developer build (`-DEGG_EXTRACT`) can't run a mismatched one. System Settings > Language offers each game's two languages
  (`SET_LANGUAGE`, or `SET_LANGUAGE_JP` on the Japanese game, its own ini key), given to the game as firmware language
  (0 Japanese, 1 English, 2 French) at power-on; the menu's own text follows the choice at once (`runtime/ui_text.c`,
  English keys, a column per language: the game's three and the Steam release's de, it, es, ko, zh-Hans, zh-Hant;
  Japanese glyphs from PixelMplus10, Korean and Chinese from Fusion Pixel Font 10px, a table per language as Simplified
  and Traditional Chinese draw some characters apart, only those used, `tools/font/ui_font_ja.py` and
  `ui_font_cjk.py`; 10 rows, a row above the Latin ones, which have the accented letters German, Italian and Spanish
  use). Translations for other versions aren't carried over to it, as its text
  has 2 language slots against 4 and other fonts. Saves share `rom/CT.sav`; save states check the game code.
- **RetroAchievements** (`runtime/cheevos.c`): rcheevos' `rc_client` (v12.5.0, fetched and built by CMake as a
  static library, cartridge hashes only) with libcurl for its server calls, each on a detached thread of its own.
  `rc_client_do_frame` runs on the game thread at VBlank (`sched.c`), so achievements read memory between frames;
  background reads are off. rcheevos' DS addresses map to main RAM (0) and DTCM (0x1000000). The game is
  identified by rcheevos' hash of the ROM file (`rt_rom.path`, unmodified by mods). Softcore only, so save
  states, fast forward and mods need no lockout; a reboot (`rt_boot`) or loaded state calls `rc_client_reset`.
  The login (name and token, never the password) is in `retroachievements.ini`, not `eggoftime.ini`, which
  display.c rewrites whole; a password written there by hand is swapped for the token after logging in.
  Events queue messages for the host thread (`cheevos_poll`), shown one at a time in the message box; unlocks queue
  popups instead (`display_popup`: badge, title, points, top right, sliding in), each shown once its badge is in or
  after 3 s without it. The
  System Settings page types its fields with SDL text input (`display_text_input`, `sysmenu_text_event`); logged in, it
  lists the set's achievements (`cheevos_list`, a copy refreshed twice a second) with their badges, downloaded a few
  at a time when first shown and cached as the server's PNGs in the data folder's `cache/badges`.
- **Egg of Time achievements** (`runtime/local_achievements.c`): 31 achievements of the runtime's own, active only
  while RetroAchievements is logged out (`la_init` takes a callback from `main.c`, so the module knows nothing of
  RetroAchievements). `la_frame` runs on the game thread at VBlank (`sched.c`) and checks each locked entry;
  `la_poll` on the host thread writes `local_achievements.ini` (data folder, one `id = unix time` line each,
  unknown ids dropped) and shows popups through `display_popup`. A mutex guards the unlock times and a small
  popup queue: several unlocks in one frame (a save loaded far along) make one summary popup. Checks read the
  DS copy of the SNES $7F0000 bank, whose address is the u32 at `GAME_ADDR(0x02072088, 0x020720a8)`:
  - story: byte 0 is the storyline counter (0x1B Leene rescued, 0x30 escaped Guardia, 0x3C Robo repaired,
    0x81 Masamune reforged, 0x8A Magus defeated, 0x99 Lavos falls, 0xB7 Mt. Woe falls, 0xCB Ocean Palace,
    0xD2 Blackbird crashes, 0xD5 Crono revived, 0xD6 Black Omen destroyed);
  - side quests: single bits set only by each quest's last scene (Fiona 0x19E/0x02, Rainbow Shell 0x0A7/0x40,
    Sun Stone 0x13A/0x40, Northern Ruins 0x1F4/0x40, Ozzie 0x1F4/0x20, Geno Dome 0x13B/0x10, Lucca's mother
    0x07C/0x80); `docs/save-flags.md` lists the others found in the event scripts;
  - endings: the seen-endings u16 at `GAME_ADDR(0x02074558, 0x02074578)`, bit n-1 for ending n.
  Badges (29 px) are averaged at start from the Extras gallery (`menu/Extra/illust/NNN`) and ending pictures
  (`menu/Extra/ending/NNN_NEW`), read from the ROM before graphics mods load; the list greys locked ones.
- **Save states** (F5 save, F7 load, or the inputs assigned under Controls; one slot: `<rom>.state` next to the ROM; `EGG_LOAD_STATE=<file>` starts
  from a state): `runtime/state.c`. A state holds emulated state only (memory, device state, and per game thread its
  ARM registers and the address it continues at), so it stays loadable after rebuilding, as long as the tagged
  blocks keep their sizes; loading checks every block before changing anything. Every generated function can be
  re-entered (`cpu->resume_pc`, a switch over its labels: call return sites, loop heads, SWI/WFI, MSR). A loaded
  thread starts a fresh coroutine at its address; returns beyond it reach its emulated callers through
  `rt_dispatch`, which re-enters each at the return address. Saving waits for a poll where the running thread is
  outside interrupt handlers (usually within a frame). Known limit: a state saved during a Mobiclip movie loses the
  movie decoder's setjmp unwind points. There the game thread only copies the blocks to a memory buffer kept between
  saves (the snapshot: 0.4 ms on the PC after the first, which takes about 3 ms while the buffer's pages are first
  touched); a writer thread writes `<path>.tmp` and renames it over the file, so play never waits for the disk and a
  process ended mid-write keeps the last whole file. One file is written at a time; a save asked for meanwhile waits
  at the poll, the game playing on. The request is cleared once the writer has the file, so whoever waits on it then
  waits for the writer (`rt_state_wait_written`). The player's own saves and loads end in a message
  (`rt_state_take_result`, shown by `main.c`), a save's once its file is whole; the resume point's say nothing.
- **Resuming** (`runtime/resume.c`, the decision in `resume_files.c`): a second save state, `<rom>.resume`, separate
  from the player's own slot, with `<rom>.resume.sav-id` beside it: the `.sav`'s size and FNV-1a 64 hash as the
  game last read or wrote it at that snapshot (`card_backup_id`), or `none`, written by the writer thread after the
  state (`RT_STATE_SAVE_RESUME`, its own request, so the player's F5 is never redirected). So a `.sav` imported while
  the game runs, or a crash between a `.sav` write and the next resume write, never matches, while a state the
  player loaded with F7 (an older card image, the `.sav` untouched) still does. Written when the game writes its `.sav`, every minute of play on the PC (not while
  System Settings is open), on quit (Esc held, the window closed) and, on Android, when the app goes to the
  background, where the game thread is then held at its next poll (`rt_hold_game`) until the app is back; emulated
  time lost meanwhile is dropped as after any host stall. Nothing is written before play starts (logos, title,
  Game Settings, naming: `ss_play_started`), and a jump in the frame count (a load, a reboot) restarts the minute.
  At start, a resume state whose `.sav` is unchanged asks "Resume where you left off" or "Go to the title screen"
  (which warns, then deletes it); one whose `.sav` changed (a save imported from the PC or a DS: loading the state
  would bring the old card image back over it) or that the load refuses is renamed `*.old` with a note. System
  Settings' last row, Quit to title (A, then A again), deletes it and powers the game on again. Tests:
  `tools/resume_test.c` (the decision) and the scratch-ROM runs in the plan's workspace.
- **Start-up screens:** every choice before the game (the resume question and its warning, Android's storage ask,
  its notes, "No ROM chosen" and the wrong-ROM screen) is `game_build_choose`: the text wrapped above, each choice a
  200 x 24 button stacked at the bottom of the main screen in System Settings' look (`ui_panel.c`, shared with
  system_menu.c; the highlighted one lit, framed teal, its text yellow). A tap (a left click: Android makes taps
  clicks) inside a button picks it at once, mapped from the window with `display_screen_point(..., 0, ...)`; a tap
  elsewhere does nothing. Up/Down and A still work, B picks the cancel choice. A press or finger from before the
  screen opened picks nothing (events stamped earlier are dropped; the test touch needs a new press). The ROM
  screens offer "Choose ROM" and, not on Android (Back or Home does that), "Exit game". Text lines are limited to
  what fits above the buttons. Tests: `EGG_AUTOKEYS` TOUCH entries reach these screens (`game_build_test_touch`),
  each screen logs its buttons' DS and window centres (`choose button N: ds X,Y win X,Y`, again when the window
  changes) and `EGG_SHOTS` saves each screen once (`choose_N.bmp`); phones are tapped with `adb shell input tap`.
- **Anti-piracy (DS Protect):** the game's checks pass because the runtime behaves like a retail DS, not through
  code patches. DS Protect (encrypted at rest, decrypted around each call; dsd decrypts it for analysis, so the
  generated code is correct) has two detectors behind four entry points:
  - `func_0204e694` reads cartridge addresses 0, 0x200, 0x400, 0x8000, 0x8200, 0x8400 with raw B7 commands; a retail
    card redirects reads below 0x8000 to 0x8000-0x81FF (`card.c`), a flashcart does not.
  - `func_0204e334` reads the console MAC address (`OS_GetMacAddress`, 0x027FFCF4) and owner info; an all-zero MAC,
    or the emulator MAC 00:09:BF:00:00:31 with a 1/1 birthday and no nickname, means "emulator". The runtime now
    writes a MAC at boot (`rt_write_console_mac`) and into loaded states that lack one.
  Entry points: `func_0204e7a4` / `func_0204e880` use the cartridge check (main 0x0202ef00, ov000 0x0210c090 /
  0x0210c210, ov004 0x0212769e, ov010 0x021222e0); `func_0204e95c` uses the emulator check (ov000 0x020fe20e, and
  ov004 0x0212fa00, the time-warp script command: on failure it skips `func_ov004_0212bb6c`, which selects the
  normal warp routines 0x0204eb04.., leaving the copies 0x0204f990.. that loop forever); `func_0204ea38` has no
  detectors. The field trap (ov000 0x020fe118) swaps an in-memory object and does not reach the save file.
- **Saves:** cartridge backup (`[SDK+NINTENDO:BACKUP]`) is emulated via the SPI backup protocol
  and stored as a file next to the executable.

### Modern menus

With UI Style at Modern (`uistyle`, the default) the boot logos, the title with its pages, the field menu, the Bestiary,
the save page, the shops, the age selector, the name entry, the page after the credits and System Settings are the runtime's own.

- **The door.** The game goes into every menu through main `0x0202edf8` (Japan `0x0202ee04`), which loads overlays 12
  and 18 and runs the menu scene until it is left. `rt_ct_menu_door` (`modern_menu.c`) wraps it. The byte `0x0207321c`
  says which menu; for the ages (0xd), or with UI Style at DS, the original runs. Else neither
  overlay is loaded and the game thread only waits for VBlank, so the DS menu costs nothing and no DS line is drawn.
- **The front end.** Main `0x0202514c` runs the front end's scenes; `rt_ct_scene_run` wraps it. For overlay 7's logos,
  title and New Game settings, told by the scene's table, the page runs instead: the DS scene is made and destroyed but
  never set up, `0x0207088c` (what the VBlank handler calls) is 0 meanwhile, and the page's answer goes where the scene
  leaves its own: the next state at `+0x19c4`, the entry chosen at `+0x19c5`. The file list is a menu behind the door,
  number 8. From one of these pages to the next the last picture stays up (`holding`) until
  `0x0207088c` has a scene again, so no DS screen shows between.
- **UI Style on New Game's settings**, for those who do not like the one they got: both screens have it and it changes at
  once, by the setting's own list (a third style needs nothing more here). The modern page has it as its first row. On
  the DS's it is drawn in the rows that screen leaves free over its options (`draw_style_row`, bottom rows 2-16, so in
  every layout; one screen shows them in the header's place), a stop of the cursor before the game's rows (`settings_keys`).
  There Left and Right change it (`main.c`), as a touch does and as on the modern page, and it goes around; the game draws
  its own rows unlit and its cursor off the screen (`draw_unlit`, three functions of ov007 wrapped), and the description is
  the style's (`draw_style_page`). The cursor is on it again in the next style's screen. From modern to DS `wait` ends and
  the scene runs as the game's, its last keys forgotten (`KEYS_NEW`: the B below would leave it). From DS to modern, however it was set (System Settings, a state loaded
  there), B leaves the scene and `rt_ct_scene_result` reads 5 as the next state, that same page's, made again as ours
  (`restyling`, `ss_restyled`). Battle Mode and Movies go along (`mm_new_keep`, `mm_new_put`).
- **The title** (`mm_title.c`) is a function of the time since it began, in thirtieths of a second as the classic one was
  drawn, so it moves at the window's rate; one late frame counts 50 ms at most.
  While it forms, that time is the music's: `snd_music_ms()` says how far into it the player hears (the output still
  queued taken off), and the page follows it, so the pendulum passes the middle on each tick (1.231 s apart) and the C
  comes out on the bell of the ninth. With no music within five seconds it goes by its own clock. The swing and the zoom
  (1.94 to 1) are the SNES version's.
  With a Steam copy linked, the logo is its `titlelogo.png` (twice the DS's size), read at run time, scaled once to the
  window's pixels and laid out as in that version; the pendulum stays the DS's. The DS's copyright lines are a picture:
  `copyright_image` puts the port's line under them.
- **Two threads.** The game thread copies what the pages need into an `MmData` (`mm_data.c`), once at the start and after
  each change. The host thread takes the keys and draws from that copy. What a page wants done goes back as one request
  at a time (`mm_request`, `mm_result`), so a press repeated before the first was done counts once. `mm_game.c` does it
  with the game's own routines of the main program; the few that are only in overlay 12 (healing, item effects, the
  save's order) are written again there.
- **Sounds** are the game's effects through its own function: 0 for every move, choice and way back, 1 refused, 4 saved,
  6 and 7 healing. The menu's loop calls main `0x02043770` once a frame, as each of the game's loops does: without it
  nothing asked for is played.
- **States.** A state saved in a menu is one saved as the game goes into it (`poll_pc` is the door, or the scene's run): loading it opens the
  menu again, everything done so far kept.
- **Rules.** `mm_rules.c` has the lists, the sorting and who can wear or use what, read from the game's tables.
- **Shops** (menu 0xc). The shop's number is the byte at `[0x020708dc] + 0x20`; what it sells is overlay 12's table at
  `0x02157664` (28 shops of 20 items), read from the ROM's file. A price is the item's, times the 256ths at
  `[[0x020708d4]] + 0x1cd` (0: as it is); selling gives half of the item's. At most 99 of an item, those worn counted.
  Equip opens the Equipment page, which goes back to the shop.
- **The Arena of the Ages.** Its scenes are functions of their own that load overlay 13: the monster's page (main 0x0202f114)
  and the shop (0x0202f154) are wrapped the same way (`arena_door`); the wireless rooms stay the game's.
- **The bottom screen in play** (`mm_touch.c`), wherever it is shown. On the field and the world map it is an object of overlay 16 (`cFieldMenu`,
  `cWorldMenu`) that goes on as ever; its routine of each frame is wrapped (0x02198698, 0x0219c588) to read what it shows: its state (+0x2e78: 0 all,
  1 the map alone, 2 and 3 its panels coming in and going out over +0x2e7a frames, 4 going out for a question, 5 its answers), what is held
  (+0x3100) and whether Save is greyed. The routine that places its sprites (0x0219ae00) places only the map's three markers. Of that screen
  `video.c` draws the map alone (204 x 140 pixels), and nothing for a question's answers and in Classic battles, where the page has the
  party and the enemies; `display.c` does not upload it. The page is drawn into a texture again only when its numbers or the map's pixels
  change, and sent to a second display only then. A touch is turned into one where the DS has that button (`mm_touch_point`), so
  what it does, and its sound, is the game's; anywhere else is the map, to walk by touch. The DS mode's battle commands
  keep the DS screen. A member touched opens Equipment on them (0x020708dc's +0x15).
- **The name entry** (`mm_name.c`), the door's number 11: Crono's at New Game, the others' and the Epoch's in the story. Who it is, is at
  0x020708dc's +0x13 (7 the Epoch). The letters of each tab and the names the game proposes are read from overlay 12 in the ROM's file. The ground
  is the game's (`menu/bg/bg_name_back_*`), and so is what they do once the name is accepted: animations of `Chara_Trans`, whose cells are
  drawn from `Chara` (the same numbers, but there the tiles are where the cells say). The name is written as the game does: its record,
  Crono's short name, Marle's at the castle, and the bit of those named. An empty name, or another's, is refused.
  The ABC and abc tabs open in QWERTY order; X (or its button) switches to the game's, until the game is closed. With both screens shown
  the character and the name so far are on the main one, centered by its real width.
- **The page after the credits** (`mm_clear.c`). Overlay 6's scene, told by its table (0x0212792c, the same in both games): the DS one is
  made and never set up, as the title's. What it is at stays the game's, in the scene's object at +0x37c0 (the ending, a first
  clear, the state, the answer, whether it was saved), and so do the answers' routine and its way on to the Save menu when there is no file. Saving
  is ours (`save_ending`) and writes what the game does, byte for byte. The party wins with animation 11 of `Chara_Trans`. Once over, the last
  question stays up until the next scene.
- **The whole era map and the pause** (`mm_hint.c`). Both pictures stay the game's; ours are the words on them: Back at the
  bottom right by touch, and "SELECT System Settings" (a button by touch, above the pad's Select and Start). With both screens shown the touch
  screen's page stays, dimmed, while paused, and has the year and Back on the era map (`mm_touch.c`), whose DS touch screen is not drawn.
- **The port's own questions** (`mm_start.c`): the start-up's (`game_build.c` and `android_files.c`: the ROM, file access, the
  first build; `resume.c`) and Quick load's. The start-up's are drawn by `display_frame` in the frame's place, on the main thread, before the
  game's thread exists. Until the ROM is read their letters are the runtime's own, which `letter_pixels` gives for any the game's font
  lacks; the first build and the resume question have the game's (`mm_font_load`; dropped after the build, as mods move the ROM's files).
  With both screens shown the question is on the touch screen, over a dimmed game on the other for Quick load. The DS style keeps the old ones.
- **The Extras** (`mm_extras.c`). Main 0x0204baa8 (JP 0x0204bad8) is the whole of the Extras, loop and all, so its wrapper
  (`rt_ct_extras_door`) stays in its place until the player leaves, and none of overlay 9 runs: its tables are read from the ROM's file, the
  same addresses in both games. What is found is the game's own record (0x2486 of its state; movies, art, music, techs, items, endings, eras). The
  game marks a track or a movie as found when it plays one, so that record is kept and put back around those. Movies are played by the game
  (overlay 17's 0x0219a8d8 takes the Theater's row), music by its sound engine. The pictures are read from `menu/Extra`, two textures for each screen
  (`mmd_picture`). A map's record has its size, how wide its picture's data is (in 16 tiles; it can be wider than the map), its treasures
  and its ways out. With both screens shown the lists are on the touch screen and the pictures on the other; the Atlas has the room
  below, to drag, and its map above.
- **The age selector** (`mm_ages.c`), with the main screen shown alone, over the whole window. The scene runs as ever; `video.c` draws only two
  pictures of it, both of the bottom screen, and nothing of the top one: the bottom screen's swirl without its sprites and 3D layer, with the widescreen margins (`Engine.ages`), its ring (the two sprites
  at x 88). The maps are read from the game's files (`menu/bg/minimap_W-*`; which of its fifteen the story shows: `map_of`), and one turns into the
  next as the needle goes, where the DS darkens its screen between them. The host puts them in textures of their own: the swirl covers the window, the map is at
  the left, the ring at the right, 2.5 times its size and cut by the window's edge (2 on a 4:3 one). The rest is drawn from the scene's numbers: the
  needle from its angle (+0x737c), the chosen age (+0x739e), its name and year from `menu.msg`. As on the DS the name stays while the needle turns,
  then its line goes back while the new one comes out of the ring, and the new name shows when the game shows its own (+0x739c). The title
  is the age the party is in (+0x739f), which the game passes over when the ring turns. By touch (`vpad_touching`: until a key or gamepad is used)
  every age is a button beside the ring, in place of the line and the name; a tap holds Up or Down until the ring is turning to that age
  (`mm_ages_keys`), so the game does the turning. A drag at the ring turns it too; Warp and Back are in the foot. With both
  screens shown it is on the touch screen.
- **The Arena's battles** (`mm_arena_battle.c`), against the game's own monsters. The three scenes (preparing, battle, prize) run as ever; which one
  is on is read from the current scene's table each VBlank, so a style change or a loaded state needs nothing else. `video.c` draws only the top
  screen's lines with the pit (0-127) or the prize's picture (0-141), and nothing while preparing. The routines that draw the bottom screen's names, HP,
  items, description and gauges return at once, and the messages' letters are kept instead of drawn. The host thread draws the pit over the window's
  width (`display_top_part`) and the panels over it. The items are four columns of two, so the directions are swapped (`arena_battle_keys`), and a tap
  on one is a touch of its DS button. Left for the DS style, a battle's panels are drawn again (the byte `SIGN` in the items' object).
  The monster's record is at 0x020fd770: its kind, the element at +2, the state at +4 (0 none, 1 home, 2 away, then what
  came of it), the HP at +0x10, eight values of 8 bytes from +0x18 (now; +2 what it was, once it is back), the item at
  +0x58, three techs at +0x5a, the eras it can go to at +0x5f, an item it brought at +0x60. `0x0204ce5c` makes the first
  monster and ends a training; it reads overlay 13's tables, so that overlay is loaded for this call alone, before the
  menu waits, and a state saved in the menu has the field's overlay. `0x0204c750` starts a training, `0x0204c71c` releases,
  `0x0204debc` forgets what changed as the page is left. The kinds', techs' and messages' tables are read from the ROM's
  file; the monster is the second animation of `Chara_Trans/obj_cmu_mon_NN`. The shop is the shops' page without Equip,
  with the eight training items, and the monster at the right.
- **Drawing.** `mm_draw.c` draws a page as one batch of quads from one texture, filled as things are first shown with the
  ROM's portraits, sprites, icons and letters, and ours of `mm_art.inc` (written by `tools/mm_art.py`). Pages are laid
  out in units, 640 by 360, or 480 by 360 below 3:2. Played by touch (`vpad_touching`) the units are bigger (618 by 288, `mmd.touch`),
  rows higher, and the bars have buttons (Back, Sort list...) in place of the key signs; `mm_ui.h` has both sizes. The colours follow the 8 Window Designs.
  A portrait is cut about its face, at a size by the character (`mmd_body`); the kanji, drawn for a light paper, get lighter
  tones and a black line (`stand_out`), the lightning loses its yellow rim (`no_rim`), the darkness its
  light blue (`no_shine`); a member below an eighth of the HP, where the battles call it weak, kneels.
  The clock at the bottom right follows the one in the title's C (`clock_image`, shapes by formula, made once for the window's
  size): the wheel in its middle drives the two cogs behind the dial, all with teeth of one size. The wheels turn, the hands step a minute a second.
  At the left edge is a planetary gear, half of it in view: a ring, four cogs that roll in it and the
  wheel in the middle, their speeds from their teeth. A quarter of the ring and of the wheel is made and drawn four times.
- **Filters.** The Color setting and Smooth are put in the pictures as they go into the texture (`fill_place`). LCD and the
  shaders draw the page into a target first (`draw_modern` in `display.c`); the others draw straight to the window.
- **Pages.** `mm_gear.c` Equipment and Inventory, `mm_shop.c` the shops, `mm_arena.c` the Arena, `mm_party.c` Techs and Party, `mm_beast.c` the Bestiary, `mm_extras.c` the Extras, `mm_save.c`
  Save and the title's file list, `mm_title.c` the logos, the title and New Game, `mm_name.c` the name entry, `mm_settings.c` (the rows of `system_menu.c`, and the game's own settings), `mm_pages.c` the rest. A page says where
  what it draws can be touched (`ui_touch`); a tap moves its cursor there and presses the key.
- **Text** is the game's, from its files or the player's Steam copy, letters past the font from TrueType. What a Steam
  copy lacks is in `ui_text.c`.
- **The field's text box** (`mm_dialog.c`). The game's own is replaced, not covered: overlay 0's routines that open it (`0x02107b5c`),
  start a text (`0x02107fac`), step it (`0x02107ca0`), set its scan lines up in the VBlank (`0x02108110`) and place the hand at a
  choice (`0x021080a4`) are wrapped. The text goes on as in the game, but each letter is noted (`mm_dialog_letter`, from
  `rt_font_draw_glyph`) instead of drawn into the tile buffer, the buffer is neither emptied nor copied to VRAM, the table of 192 lines is not filled, and the
  registers stay the room's. The display draws a panel over the picture, before LCD and the shaders. UI Style counts when a box opens. Its letters
  are an optional block of the save states, without which an open box is the DS one until it closes. `video_box_top` answers for
  both, for the minimap and the code hint. It stays up until the game closes it, also over frames the game is late for (a graphics mod's pictures being read). A battle's messages (attack names, rewards) go the same way: their text sprite gets no letters, and the panel stands where the bar was. The world map's place names and year stay the game's own. Panel opacity (50 to 100 %, 75 by default, listed with UI Style on Modern) is how solid every panel's fill is; its edge, its text and the questions over a page stay solid.
  Cost, a game frame: the renderer 3.6 ms against 4.0 with the DS box, the game's side 3 us against 9, the panel 15 us a window frame.
- **The battles' windows** (`mm_battle.c`), in Classic mode, where they are an object of overlay 14. With the modern menus on one screen, `hold_mode` (`single_screen.c`) keeps
  Game Mode at Classic outside battles, so no bottom screen is drawn. Played by touch (`ss_battle_touch`) the same memory is drawn as buttons instead (`touch_draw`): the party's cards, the
  commands, a list the finger scrolls, the fighters who can be aimed at (`BATTLE + 0x15bd`, eleven places; the chosen one's place at `+0x1513`), Run (L and R held) and Auto. The host thread queues a tap
  (`mm_battle_finger`); at VBlank the game thread writes the menu's cursor and presses the key, again if nothing came of it, as the game takes none while a monster acts. The key
  comes three frames after the cursor: the game copies the chosen tech or item once a frame, and aims by that copy. A tap on a target aims at it, on the one aimed at confirms. The first key or gamepad button brings the windows back. The windows go at the moment of an escape (`escaped`: all eight enemies' places marked gone). Its update (`0x0219a780`) and its
  show routine (`0x0219ad38`) are not run with modern windows: nothing is drawn into tiles, no sprite is placed. Overlay 3's menu, keys
  and choices go on as they were, and each game frame a copy of what is chosen, by whom and on whom is taken from the battle's memory
  for the display to draw. `0x0214433c`, which marks the usable techs, does all of them and not only the three in view; the
  Japanese lists are built in one column (`0x021621f0`, `0x02144028`, `0x02153eec` are told another language); the battle's own
  flag for Help Messages (`+0x167c`) is held at off, since the lists' descriptions have a box of their own. That box and the
  battle's message share the screen's edge (`mm_battle_edge`): the first to come has it, the other goes beside it, and neither moves
  while it is shown. The object's step says 0x4d4d while the windows are modern, so a change of UI Style in a battle, or a state saved with
  the other style, puts the right ones up. The gauge's type and Help Messages are not listed in the modern Settings.
  The battle's list of items copies the bag's empty places and keeps what is used up as empty rows, and its hand goes 250 rows down:
  after each frame of the menu, but while aiming, those go behind the items and `BATTLE + 0x1952` stops the hand at the last one.
  A battle of the DS mode is the same one: `ov000 0x02109a24` starts a battle's scene and reads Game Mode, so the setting is held at
  Classic from there until overlay 3 is gone, and then put back (kept in save states as `mm_battle_mode`). The DS's own menu
  (overlay 15) is not loaded; its place on the bottom screen has a page of `mm_battle.c` (`MM_TOUCH_BATTLE_MENU`: cards, commands,
  techs by kind, items in two columns, targets), drawn only when something on it changes. Over the main screen are only the messages
  and, with Battle Gauges on, the ones under the fighters. A state saved in such a battle with the DS's menu keeps that menu to its end.
- **Cost** at 2880x1800 and 120 fps, all threads, in shares of a core: 8 to 12 %, where the DS menu takes 86 to 92 %.
- `EGG_MODERN_UI` 0 (DS) or 1 (Modern) overrides UI Style, `EGG_MENU_CHECK=1` checks the copy against the game's own values.
  `tools/mm_addresses.py` compares the USA and Japanese addresses.

## Build
- CMake ≥ 3.25 + Ninja, clang or gcc (llvm-mingw on Windows), SDL3, FFmpeg, libcurl, Python 3 + capstone. SDL3 comes from an
  installed package (Windows SDK zip, Homebrew, distro); if none is found CMake builds SDL 3.4.18 from its pinned
  source release (e.g. Ubuntu 24.04, which has no SDL3 package; that needs the X11/Wayland and ALSA/PulseAudio
  development packages for a window and sound).
- Linux/macOS: `scripts/build.sh [build-dir]` (default `build/`), then run `"./Egg of Time"` from the build directory with
  the ROM in its `rom/` folder.
- The recompiled code is a library of its own: `game/eggoftime_game.dll` (`.so` elsewhere, a CMake `MODULE`) next to the
  executable, which loads it at start (`rt_game_load`, `runtime/rt_dispatch.c`). It imports the runtime
  functions and data marked `RT_API` in `runtime/recomp.h` from the executable (built with `ENABLE_EXPORTS` and,
  on Windows, `--export-all-symbols`, which also writes its import library `libeggoftime.a`), and exports one
  `RtGame` descriptor, `egg_game` (`runtime/dispatch.h`, generated in `gen/dispatch.c`): `RT_API_VERSION`, the
  module and function tables, the ARM9 entry point and the recompiled originals of `wrap` overrides, which the
  runtime reaches through `rt_call_wrapped`. Measured: no CPU cost against the single executable (the game's own
  Mobiclip decoder, 15-20 s runs, within run-to-run noise).
- `-DEGG_RUNTIME_ONLY=ON` builds only the executable, with `-Werror`, without the ROM-derived inputs; CI uses it
  (`.github/workflows/runtime.yml`, Linux and macOS; `release.yml`, Windows), because CI machines must not hold
  ROM-derived data.
- **Release builds** (Windows, Linux): the release holds the executable and `kit/`, and builds the game library on the
  player's machine from their ROM on the first start (`runtime/game_build.c`): it finds `rom/CT.nds` or asks for
  the ROM (a file dialog; copied to `rom/CT.nds`), checks its SHA-1 against the three known dumps, then runs `kit/dsd/dsd.exe rom extract`,
  `kit/python/python.exe kit/recomp/recomp.py kit <gen> --no-comments --extract <dir> --region <code>` (no capstone needed
  without the comments), one `kit/llvm/bin/clang.exe` per core over the generated files (the developer build's
  flags without `-g`) and the link against `kit/lib/libeggoftime.a`, showing progress in the window, the tools'
  output in `game/build.log`. `game/build.id` holds `kit/kit.id` (a hash of the recompiler, config and
  interface headers, written by the package script) and the ROM's SHA-1 (and the patched ROM's, when a
  translation patch applies): a release with other ones builds again, one with the same ones starts at once. The
  temporary `game/build/` (extract, C, objects) is deleted.
  `scripts/package.py` assembles the release: the runtime build, the recompiler and `config/`, dsd, embeddable
  CPython 3.11, xdelta3 (for translation mods), and the part of llvm-mingw the build needs (found by asking clang
  for the headers and lld for the libraries it reads: 50 files), third-party licenses; it refuses generated code,
  extracts, ROMs and saves.
  `.github/workflows/release.yml` builds and publishes it for a `v*` tag. The Linux release (built on Ubuntu 22.04
  for glibc 2.35) bundles dsd and Zig 0.17.1 in the kit and uses the system's `python3` from `PATH` (a screen names
  the package when it is missing). Zig (`kit/zig/zig cc -target x86_64-linux-gnu`) brings its own glibc headers, so
  no system compiler or `/usr/include` is needed: SteamOS has neither, and a Steam Deck's gcc, once installed,
  failed on `setjmp.h`. The kit keeps the executable, `lib/std/std.zig` (by which zig finds its lib folder) and the
  headers a probe compile reads (`zig_subset`), and the packager builds a probe library with that subset alone. The
  glibc headers matter, not musl's: `RtCpu.unwind` holds `jmp_buf`s the runtime and the game library share. The
  link is `-nostdlib` (no glibc stubs to build). `zig cc` makes any `-O` clang's `-O2` and adds debug info, so the
  compile also passes `-Xclang -O1` and `-g0`: 152 s for the game on 8 threads instead of 757 s (gcc: 73 s). The
  subset is 178 MB, 60 MB of the `.tar.gz`, nearly all the zig executable. Zig's caches go in
  `game/build/zig-cache`, as the kit can be read-only. Without `kit/zig` the system's `cc`/`clang`/`gcc` compile.
  The game library is compiled with `-fPIC` and linked without an import library, its runtime symbols resolved
  from the executable (`ENABLE_EXPORTS`, i.e. `-rdynamic`). SDL3 is linked statically and BtbN's FFmpeg shared libraries sit next to the executable (RPATH `$ORIGIN` only); the package is a `.tar.gz`
  so the executable bits survive. The same files also go out as an AppImage (`--appimage`: AppRun, a `.desktop`
  file and `res/icon.png` added, packed by appimagetool 1.9.1 with the static type 2 runtime, so players need no
  FUSE 2). An AppImage is mounted read-only, so when the executable runs under `$APPDIR` the runtime splits its
  folders (`rt_install_dir`/`rt_data_dir`, `runtime/main.c`): `kit/` stays in the mount, while `rom/`, `game/`,
  `eggoftime.ini` and `mods/` go to `SDL_GetPrefPath` (`$XDG_DATA_HOME/EggOfTime/`), whose `mods/` folders and
  readme files are made on the first start. Elsewhere both are the executable's folder. Measured in WSL Ubuntu 24.04: 66 MB download, first start 120 s. Measured: zip 125 MB (FFmpeg 112 MB
  of DLLs, the kit 171 MB unpacked), first start about 3 minutes on this machine, later starts 2 s. Zig as the
  bundled compiler was dropped: `zig cc` compiles at -O2 with debug info for the host CPU, and took 21 minutes
  (0.14.1) / 8 minutes (0.17.0) for the largest file, against 106 s with llvm-mingw's clang 23.
- **Android's FFmpeg** (movies, music and sound mods, the Steam copy's): `android/build_ffmpeg.sh` builds it from the
  pinned source release with the NDK, per ABI, into `build-android-ffmpeg/` (ignored by git), with only the formats and
  codecs the mods' readme files promise; configure the Android build folders with `-DEGG_MEDIA=ON`. Shared libraries
  (LGPL), which `build_apk.py` packs beside libmain.so: about 2.4 MB of the APK per ABI. Video is decoded in software:
  the Steam movies (1080p30) take 0.7 of one S24 Ultra core.
- **Android** builds the game library on the phone too, as the APK must not hold it either. A phone has no Python
  and no dsd, so their two steps are C copies in the runtime: `runtime/rom_extract.c` (dsd's `rom extract`, from the
  ROM in memory, translation patch applied: ARM9, overlays, BLZ and DSProtect decoding) and `recomp_project.c`,
  `recomp_translate.c`, `recomp_gen.c` (recomp.py), byte-identical to them on the three ROMs (`tools/gen_test.c`,
  the `gen_test` target, compares their output to the Python tools'). The compiler is TinyCC (fetched by CMake at a
  pinned commit), built as an executable named `libtcc.so` so the APK installs it in its native library folder, the
  one place an app may run a program from; Android runs it with fork/exec (SDL has no processes there). The kit
  (config, overrides, headers: TinyCC's and `android/tcc_include/`, `libtcc1.a` per ABI) rides in the APK's assets
  and is copied to internal storage when its `kit.id` changes; the build works there (`files/game/`), the log stays
  in the data folder. TinyCC's library is loaded by `runtime/elf_load.c`, not `dlopen`: its 32-bit ARM code keeps
  absolute addresses in literal pools (text relocations, refused from API 23 on), and from Android 10 an app may not
  map a file of its own as code. The loader copies the segments into anonymous memory, applies the four relocation
  kinds TinyCC emits (ARM and AArch64), then sets each page's protection. Measured on the J7: translation 14 s,
  compile and link 4 s, first start 18 s; the game runs at 45-49 fps at the Millennial Fair (55 with clang's `-O2`
  library: TinyCC does not optimise).
- **Android's data folder** (`runtime/android_files.c`, with `EggActivity`'s static methods through JNI): an
  `EggOfTime/` folder at the top of the shared storage, which file managers and a PC over USB reach (Android 11 and
  later hide the app's own `Android/data/org.eggoftime/files`). It needs the storage permissions up to Android 10
  (reading and writing: with writing alone the storage is not mounted for the app) or "All files access" from 11.
  With access, the data folder is `EggOfTime/` from the first moment, and the first time the hidden folder's files
  are copied across, nothing overwritten (files both hold, differing, are named in the log and on a note). A copy
  that fails keeps the game in the hidden folder that run (tried again next start). After access was taken away and
  the game played in the hidden folder (`played.hidden`), its newer files win when access comes back, the shared
  folder's copy kept as `<name>.bak`. Without
  it, a screen before the ROM offers Allow, Not now and Don't ask again (`ask_storage.no`), and the game runs from
  the hidden folder; access given there switches the data folder at once (the log reopened, settings and controls
  read again). Access taken away later falls back to the hidden folder with a note. The mod folders' readme files
  ride in the APK's assets (`modreadme/`). The game library and the build kit stay in internal storage.
- CMake runs `tools/recomp/recomp.py` at configure time (and again when the dsd config or recompiler
  changes). Output goes to `<build>/gen/`, split into ~250-function chunks that compile in parallel.
- Windows (this machine):

```sh
export PATH="$LOCALAPPDATA/Programs/llvm-mingw-20261020-ucrt-x86_64/bin:$APPDATA/Python/Python311/Scripts:$PATH"
cmake -S . -B "$LOCALAPPDATA/EggOfTime-build" -G Ninja -DCMAKE_C_COMPILER=clang \
      "-DCMAKE_PREFIX_PATH=$LOCALAPPDATA/Programs/SDL3-3.4.18/x86_64-w64-mingw32;$LOCALAPPDATA/Programs/ffmpeg-8.1;$LOCALAPPDATA/Programs/curl-8.23.0_8-win64-mingw"
cmake --build "$LOCALAPPDATA/EggOfTime-build"
"$LOCALAPPDATA/EggOfTime-build/Egg of Time.exe" [rom.nds]   # run from the project root
```

  For testing, the same commands with `-B build` put `build/Egg of Time.exe` (and `SDL3.dll`) in the project; it can
  be started by double-click when `build/rom/` holds `CT.nds` (the default ROM is `rom/CT.nds` next to the
  executable, else relative to the working directory). Alongside dsd's `build/delinks`, that adds
  about 60 MB of generated C and a 140 MB executable to the OneDrive folder.
- Controls: arrows = D-pad, X = A, Z = B, S = X, A = Y, Q = L, W = R, Enter = Start, Backspace = Select (defaults; System Settings > Controls remaps them),
  F2 = layout, F3 = swap screens, F4 = filter, F11 = fullscreen, F5 = save state, F7 = load state, hold Left Shift = fast forward, hold Esc 3 s = quit. Gamepads use button positions (east = A, south = B,
  north = X, west = Y), shoulders = L/R, Start/Back, D-pad or left stick. X/Y reach the game through the ARM7's
  `HW_BUTTON_XY_BUF` (0x027FFFA8, X = bit 10, Y = bit 11), which `PAD_Read` ORs into KEYINPUT.
- Play time: the ARM7's VBlank count (0x027FFC3C, `OS_GetVBlankCount`) is kept at each VBlank (`video_line_start`).
  The game's play time goes by it (main 0x0202c95c adds the seconds it advanced, count / 60, since its last call);
  never counted, the TIME stayed 00:00. A save made from another emulator holds it as seconds (u32, 109816 for
  30:30), in its slot and the save's summary.
- Video timing: each scanline steps through start (VBlank/VCount IRQs) -> draw -> HBlank (IRQ, HBlank DMA), with
  VCOUNT reading that line throughout. Lines follow host time, but a step waits while an enabled interrupt is pending
  (IE & IF, also while CPSR/IME mask it) or while the CPU is in an interrupt handler, up to 192 lines behind; further
  behind, one line per call (so code waiting on VCOUNT with interrupts off still sees time pass). The game's text
  boxes are a mid-frame split fed by HBlank DMA tables that the VBlank handler re-arms each frame; without this
  ordering the split jittered by up to ~30 lines (sprites vanished every other frame), then by one line (the box's
  top row flickered). In the field the split is the game's software HDMA (HBlank handler), which reads VCOUNT: with
  the old 64-line limit, a game thread held up by the host (often in fast forward, where a line takes half the host
  time) ran lines past their HBlank handler inside it, the line ending the box was missed, and the rest of the frame
  showed the box's BG0/BG1 and no window (the trees and the time gate gone for a frame; 77 of 2700 frames in fast
  forward beside the gate, none after). Time more than 192 lines ahead of video is dropped (`sched_now`), the game
  held up with it: catching it up stepped past pending interrupts for a whole frame, the HBlank handler at line 262
  that writes line 0's entry was merged, and a frame after a host stall (a screenshot written, in the Blackbird seen
  from above) began with the box's BG0/BG1, the box drawn into the picture with a line above it (1-2 frames in 700,
  none in 2300 after). A frame also starts (line 0) only once the game waits for an interrupt
  (`rt_halt`), up to 128 lines late: in fast forward the game was sometimes still updating at line 0, and the
  frame showed half of it (sprites gone, the gate's OBJ window square). Held lines catch up after, so speed holds.
  In fast forward the game also loses whole frames: it waits for VBlank discarding any already raised
  (`OS_WaitVBlankIntr`), and a frame has half the host time, so heavy ones (map columns streamed in while walking)
  were still busy at line 192 and skipped a VBlank; walking in fast forward went at 1.0-1.7x (prison corridor,
  measured by the camera), slower than it felt at normal speed. Time now holds at the end of line 191 while the game
  is busy (`ff_hold`), up to a normal-speed frame's host time (16.7 ms), and the held time is dropped: fast forward
  runs as fast as the host allows up to 2x, never below 1x (the same walk: 1.9x in every run).
- Audio: `EGG_MUTE=1` skips the audio device; `EGG_WAV=<file>` records the mixed output.
- Debug environment variables: `EGG_LOG_IO=1` logs the first read/write of each I/O register; `EGG_LOG_FPS=1`
  logs window and game frames per second;
  `EGG_LOG_PXI=1` logs ARM9 -> ARM7 messages and sound commands; `EGG_WATCH=1` logs the running game
  thread's return-address stack every 2 s; `EGG_DUMP_RAM=<file>` writes main RAM to a file 3 s after boot.
  `EGG_STEAM_DIR=<folder or resources.bin>` names the Steam copy (when eggoftime.ini names none); `EGG_STEAM_LOG=1` logs each
  room's edges as they are built.
- `python -I tools/recomp/disfunc.py . <module> <addr>...` disassembles the dsd function containing an
  address, with relocation targets (useful together with `EGG_WATCH`).
- The ARM7 BIOS in `rom/` is only needed for byte-exact `dsd rom build`; the runtime emulates the ARM7 at a
  high level and does not execute ARM7 code.

## Phases
1. **Done.** Recompiler covers the full ARM9 instruction set used by the game; generated code compiles.
   8,806 functions, 542,549 instructions. The only unimplemented instructions are 3 user-bank `ldm/stm ^`, in
   `f_itcm_01ff8058` and `f_main_02007924` (OS thread context save/load, to be replaced by coroutines).
   Boot check: crt0 decompresses the ARM9 binary and the result matches dsd's `arm9.bin`. The only differences
   are the cleared compressed-size field and the still-encrypted DS Protect ranges.
   Execution then stops in the NitroSDK PXI handshake, polling `IPCSYNC` (0x04000180) for the ARM7.
2. **Done.** Runtime memory map, boot, card reads, IRQ/timers/DMA, threads, PXI handshake; game reaches its main loop.
   The game boots, loads overlays from the card, formats/loads its 64 KB EEPROM save (`<rom>.sav`) and runs
   its per-frame loop at 60 Hz (touch panel polled, RTC read) without errors for 40+ s. What it implements:
   - `sched.c`: host-clock time base, scanline events (VBlank/HBlank/VCount IRQs), timers with cascade,
     DMA (immediate, VBlank, HBlank, card, GX FIFO), Halt/IntrWait. A ticker thread requests polls every 0.5 ms.
   - `hw.c`: I/O dispatch, divider and square-root units, KEYINPUT, GXSTAT (idle).
   - `pxi.c` (ARM7 HLE): IPCSYNC handshake, FIFO, callback-ready mask; RTC (host clock), touch panel
     (not touched), sound commands acknowledged (no audio), CARD library requests.
   - `card.c`: ROM reads (`B7`), chip ID, card DMA; EEPROM backup (read/write/program/verify).
   - `thread.c`: one minicoro coroutine per NitroSDK thread, replacing `OS_SaveContext`,
     `OS_LoadContext` and the IRQ thread switch (`tools/recomp/overrides.txt`).
   - BIOS HLE matches DS semantics: decompression refuses sources below 0x02000000, which turns the game's
     per-frame `svc #0x123456` (semihosting call) into a no-op, as on hardware; SWI 12h/15h use read callbacks.
   - Recompiler: returns check the expected return address (`RT_RETURN`); MWCC jump tables are bounded by
     the condition codes of `cmp`/`b<cond>`.
3. **Mostly done.** 2D video + input; title screen visible. VRAM banking, both 2D engines per scanline
   (text/affine/extended/bitmap BGs, sprites, windows, blending, master brightness, VRAM display mode),
   keyboard/gamepad/mouse-touch, Classic one-screen default. Intro movie
   (Mobiclip, recompiled from runtime-copied ITCM code via `extra_code.txt`) plays, paced by sound alarms;
   title screen, "New Game" (tap twice: select, then confirm), Game Settings and name entry all work.
   Fix along the way: `rt_poll` re-enters the IRQ handler while interrupts remain pending; the SDK handler
   services one source per entry, and enabled HBlank IRQs otherwise starved the IPC (touch reply) IRQ.
   Debug aids: `EGG_SHOTS=<dir>` (top, bottom and main screen stacked; with `EGG_SHOT_MS=<interval>`, `EGG_SHOT_FROM=<ms>`; `EGG_SHOT_MS=1` = every frame), `EGG_AUTOKEYS`, `EGG_TOUCH_POS="x,y;x,y..."` (one per TOUCH),
   `EGG_DUMP_AT="ms,ms..."`, `EGG_LOAD_STATE=<file>`, autokeys `SAVESTATE`/`LOADSTATE`/`REBOOT`, `EGG_SELFTEST=1`.
   Classic mode: the game's own option "Game Mode: DS / Classic" on the Game Settings screen shown after
   New Game (bottom-screen buttons at about (163,33) DS and (219,33) Classic) now defaults to Classic (see
   Runtime). Verified: the scene opens on Classic with its description, DS can still be picked, "Defaults"
   returns to Classic, and the choice survives Accept. Found with alternating in-scene RAM dumps plus
   `EGG_WATCH_WRITE=<hex addr>`, which logs every CPU store to that word with the return-address stack.
4. **Done (sound).** The SND driver HLE and mixer above. Verified by recording (`EGG_WAV`) and screenshots: the intro
   movie's PCM16 stream, the title music, menu sounds, the opening world-map music and the pendulum ambience in
   Crono's house; the output is tonal at musical pitches and never clips. Not implemented (logged once if used):
   raw PSG/noise channel setup, sound capture (used for reverb), driver info reads.
   Recompiler fix found on the way: Thumb `bl` into the middle of its own function is a long branch (beyond the
   ±2 KB of `b`, e.g. to a shared epilogue), now translated as `lr = ret; goto`; this crashed new games when
   the opening scene started.
5. **Done.** Enhanced 2D presentation (Pixel / Sharp / Smooth / LCD filters) and screen layouts (top only, stacked,
   side by side, swap), persisted in `eggoftime.ini`; checked with window captures (`EGG_SHOTS` now also saves
   `window_NNNN.bmp`). 3D rendering was dropped from this phase after measuring that the game draws no 3D.
6. **Done (Linux verified; macOS: runtime compiles in CI, full build untested).** Portable CMake (SDL3 package or pinned source build, libm on Unix),
   `scripts/build.sh`, and a runtime-only CI workflow for Linux and macOS (`EGG_RUNTIME_ONLY`; dormant until the
   project is pushed to GitHub). Verified on Ubuntu 24.04 (WSL, gcc 13, SDL built from source with
   `-DSDL_UNIX_CONSOLE_BUILD=ON` because the X11/Wayland headers were not installable there): boots at 60 fps, plays
   the intro movie, and loads a save state made on Windows (states are portable). gcc warnings in the runtime: none.
   Fix found on the way: calls in hand-written code kept a `setjmp` (and `jmp_buf`) in the huge any-entry
   function; gcc does not compact the frames of functions that call `setjmp` (9 KB per Mobiclip decoder frame vs
   712 bytes with clang), and the decoder's nested returns overflowed the 8 MB coroutine stack. The `setjmp` now
   lives in `rt_call_unwindable` (frame: 24 bytes with gcc).
