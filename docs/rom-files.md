# What is inside the ROM

A directory of the DS ROM's files: what each one is, where it came from, and what has been found in it. Look here first
when searching for something from the original game.

- **ROM:** USA (`build/rom/CT.nds`). Other regions were not compared file by file.
- **Paths** are inside the ROM; the build extracts them to `extract/files`. Many files are LZ-compressed (first byte `0x10`).
- **SNES addresses** are HiROM: `$C2:8000` is offset `0x028000` of the SNES ROM (offset = address - `$C0:0000`).
- **PS1** is the PlayStation version (Final Fantasy Chronicles, USA Rev 1). Its disc carries the whole SNES ROM as `/ROM.BIN`.
- **`arm9` addresses** are RAM addresses (USA); file offset in `arm9.bin` = address - `0x02000000`.
- **How sure:** origins with addresses were matched byte by byte. A purpose marked (name) comes only from the file's
  name or from the program that names it.

## Findings

Things that are hidden, left over, or easy to look for in the wrong place.

| What | Where | Notes |
|---|---|---|
| SNES attract mode | `PS_BIN/SpecialEvent.bin` | First 64 KB of the PS1's `BIN/SUGIDAT.BIN`: 91% the same bytes, differing only at `0x3C0E`-`0x3C10` and `0x7BE1`-`0x941F`. SNES code; its address is file offset + `0x2A00`. Holds the staff credit cards that the DS program no longer shows. See `runtime/attract.c`. |
| Bike race and Black Omen scenes of the attract mode | DS program, special events `0x60` and `0x63` | Still in the DS program. Only the credit cards (`0x61`) and the rooms' ragged black wipe are gone. |
| E3 demo ending screens | `menu/bg/e3_up_*`, `menu/bg/e3_down_*` | "Thank you for playing!" with the party, and "Coming this winter". The program does not name the two screen maps. |
| SNES program code | `PS_BIN/bankc0.bin`, `bankc2_half.bin`, `YANBIN6.BIN` | See [PS_BIN](#ps_bin). |
| Original staff credits (text) | `arm9_overlays/ov000.bin`, `PS_BIN/YANBIN6.BIN` | "STAFF//PRODUCER//KAZUHIKO AOKI..." |
| Debug names of 1000 story events | `msg/big/debug_evt.msg` | "Truce", "Leene Square", "Marle's Entrance"... Not named by the program. |
| Debug names of 495 rooms | `msg/big/debug_map.msg` | "Crono's House 1F"... Not named by the program. |
| Saved test events | `eve_save/Evt0000.bin`-`Evt0999.bin` | 710 files of 2524 bytes, not named by the program. Numbered like the events of `debug_evt.msg`, so probably the developers' event snapshots; format unknown. |
| Debug font, buttons, color bars | `debug/` | Not named by the program. |
| Build date | `debug/linkdate.txt` | 2008/09/03 23:59, revision r7289. |
| PS1 file names with no file | `arm9.bin`, from offset `0x5EEDC` | `OMAKE.BIN`, `MOVIE.BIN`, `STAFF.BIN`, `VRAMBIN.BIN`, `INIT01.BIN`, `MC_WRITE.BIN`, `MC_READ.BIN`, `LX01.BIN`, `JWKBIN.BIN`, `sysdemo.bin`. |

### Not in the ROM

Already searched for; no need to repeat it.

| What | Result |
|---|---|
| SNES menu program | It is `$C2:8000`-`$C2:FFFF` of the SNES ROM, the half of the bank that `bankc2_half.bin` leaves out; `bankc0.bin` still calls `$C2:8000`, `$C2:8002` and `$C2:8004`. Read and described in [snes-menu.md](snes-menu.md). The PS1 disc's `/ROM.BIN` has that half too, from `0x28000`, not byte for byte the same. |
| SNES menu and Config icons | Not found by pixel pattern in any file, overlay, `arm9.bin` or SNES bank. The movies and the sound archive were not searched. The DS's own icons are `menu/obj/micon`. |
| SNES music, driver and samples | Bank `$C7` is absent; the SNES code only calls it. |
| Last 46 seconds of the SNES attract mode's music | In no DS sequence. `movie/op_ds.mods` follows the track, with sound effects mixed in. |

## Program

| File | What it holds |
|---|---|
| `arm9.bin` | Main program and most game tables (below). |
| `ov000.bin` | Field scene, pause, text box, field windows; staff credit text. |
| `ov001.bin` | Tiny (3 KB); purpose unknown. |
| `ov002.bin` | World map. |
| `ov003.bin` | Battle: monster actions, effects, windows. |
| `ov004.bin` | Field: scrolling, objects, event script commands. |
| `ov005.bin` | Sprites in the SNES manner, used by the world map. |
| `ov006.bin` | Ending: Game Clear page. |
| `ov007.bin` | Logos, title, Game Settings. |
| `ov008.bin` | Mobiclip video decoder. |
| `ov009.bin` | Extras (its classes are called `Omake`), with the Treasure Atlas tables. |
| `ov010.bin` | Time gate warp. |
| `ov011.bin` | Special scenes: bike race, Epoch cockpit, Black Omen, "The End". |
| `ov012.bin` | Menus: main menu, shops, name entry, age selector. |
| `ov013.bin` | Arena of the Ages. |
| `ov014.bin`, `ov015.bin` | Battle windows (name). |
| `ov016.bin` | Touch screen in play: maps, icons (`cFieldMenu`, `cWorldMenu`). |
| `ov017.bin` | Movie player. |
| `ov018.bin` | Bestiary. |

### Tables

| Table | Address | Layout |
|---|---|---|
| Rooms | `arm9.bin` offset `0x59E10` | 20 bytes per location id; first u16 = event script number (`Atel`). |
| Era and area of a room | `ov012.bin` offset `0x374B8` | `u8 era` (`menu.msg`), `u8 area` (`map.msg`), 669 rooms. See [location-names.md](location-names.md). |
| Weapons | `0x0206087C` | 5 bytes each, attack first. |
| Armor, helms | `0x0205FD74`, `0x0205FCFC` | 3 bytes each, defense first. |
| Who can equip | `0x02060AA8` weapons, `0x020606EC` armor, `0x02060450` helms (8 bytes each); `0x02060588` accessories (6 bytes each) | Byte +4: bit `0x80` Crono to `0x02` Magus. |
| Techs | `0x02061420` | 15 bytes per tech id: +0 group, +3 kind and element. |
| Tech performers, MP, power | `0x02060F3C` (3 per group), `0x02060EF4` (1 per id), `0x020610C0` (12 per id) | |
| Enemy stats | `0x02062868` | 24 bytes per enemy: +0 HP (u16), +13 magic defense, +15 defense, +16 to +19 light, shadow, water, fire. |
| Enemy rewards | `0x02061B64` | 10 bytes per enemy: EXP, G, treasure, charm, TP (u16 each). |
| Music Box tracks | `0x020558D4` (also in `ov009.bin`) | u32 BGM number per title of `bgm.msg`. |

## PS_BIN

Data carried over from the SNES and PS1 versions. Ranges are file offsets, inclusive.

| File | Size | SNES origin | PS1 origin | What it holds |
|---|---|---|---|---|
| `bankc0.bin` | 65536 | `$C0:0000`, identical | `/ROM.BIN` + `0x0` | Field engine code. |
| `bankc2_half.bin` | 32768 | `$C2:0000`-`$C2:7FFF`; differs at `31AE`-`31B1` and `4AA9`-`4CC5` | `/ROM.BIN` + `0x20000` | World map code (from its data and callers). |
| `bankc6.bin` | 65536 | `$C6:0000`, identical | `/ROM.BIN` + `0x60000` | World map data tables. |
| `bankf6.bin` | 65536 | `$F6:0000`; differs at `AD12`-`C713` | `/GAME1/KAZ_ROM.BIN` + `0x80000`, identical | Location table. The same bytes are in `K_NEW3.BIN` at `0x1D000`. |
| `YANBIN6.BIN` | 196608 | `00000`-`1FFFF` = `$CD:0000`-`$CE:FFFF`; `20000`-`2FFFF` = `$D1:0000` | `/GAME1/YANBIN6.BIN` + `0x2B014`; differs at `1EF13`-`1EFA0` | Battle code and data, staff credits. |
| `K_NEW3.BIN` | 184320 | Pieces, [listed below](#k_new3bin) | `/GAME1/K_NEW3.BIN`; differs at `12409`-`13F33` and `27C12`-`27C34` | Palettes, graphics, tables. |
| `SpecialEvent.bin` | 65536 | `000`-`0FF` = `$C0:FE00`, `100`-`5FF` = `$C0:F900`, `8C22`-`989F` = `$F6:7382`; the rest not found uncompressed | `/BIN/SUGIDAT.BIN` + `0x0`, 91% | Attract mode and special scenes. |
| `SlotAddress.bin` | 34480 | `$E4:3000`, first 30720 bytes; the rest is pieces of `$E4:3168`-`$E4:3AB7` | `/GAME1/K_NEW3.BIN` + `0x205D` | Sprite assembly slots (name). |
| `IntervalAddress.bin` | 10524 | `23EB`-`2462` = `$E4:A584`, `2483`-`2562` = `$E4:F010` | | Animation intervals (name). |
| `shapeSeqTbl.bin` | 8192 | Near `$C3:DFFC`-`$C3:FFFB`, 89% | | Shape sequences (name). |
| `Event_0008.bin` | 571 | `F3`-`141` = `$C2:4B7D`, `1F7`-`23A` = `$C2:4C81` | | World map event; same place where `bankc2_half.bin` differs. |
| `PlayerCharaData.bin` | 560 | `$CC:0000`, identical | `/ROM.BIN` + `0xC0000` | Starting data of the characters (name). |
| `ChangeColor.bin` | 768 | `$D1:4D90`, identical | `/ROM.BIN` + `0x114D90` | Palettes. |
| `PaletteAnimeColor.bin` | 2048 | Pieces of `$F6:772A`-`$F6:7B7F` | | Animated palettes. |
| `BgEffectColor.bin` | 592 | `1E4`-`244` = `$D1:61E4` | | Battle effect palettes. |
| `Color4.bin`, `Color8.bin`, `WeaponColor.bin`, `AtelBgPalette.bin`, `AtelObjPalette.bin` | 256-1792 | Not found | Not found | Palettes. |
| `Atel/Atel_NNNN.dat` | 648 files | Not found in 8 sampled | Not found in 8 sampled | Event scripts of the rooms. See [save-flags.md](save-flags.md) and [save-points.md](save-points.md). |
| `MapTable/MapTable_NNNN.dat` | 342 files | Not found in 8 sampled | Not found in 8 sampled | Room layouts. |
| `ChipTable/ChipTable_NNNN.dat`, `ChipTableBg3_NNNN.dat` | 223 + 386 files | Not found in 8 sampled | Not found in 8 sampled | Metatiles of the rooms, 3 bytes per corner. |
| `MonActTable/MonAct_NNN.bin` | 333 files | Not found in 8 sampled | Not found in 8 sampled | Monster actions; also `basaku.bin`, `konran.bin` (confusion) and `tech.bin`. |
| `BattleAnimeDate/MonSeqDat.bin` | 35938 | `$CD:6E0C`, 80% | | Monster animation sequences. |
| `LassScreen/LassScreenColor.bin`, `LassScreenColor2.bin` | 480, 384 | `$D0:FA00`, `$D0:FBE0`, identical | `/VRAMBIN.BIN` + `0x1FA00`, `0x1FBE0` | Palettes of the last battle's background (name). |
| `LassScreen/LassScreenVec_000N.dat` | 6 files | Not found | Not found | Its movement vectors (name). |

"Not found" means not stored uncompressed: the SNES and PS1 keep most room data packed.

### K_NEW3.BIN

| File range | SNES address | File range | SNES address |
|---|---|---|---|
| `00000`-`017B7` | `$E4:0000` | `0F386`-`10F87` | `$E5:0000` |
| `017B8`-`01A9F` | `$E4:2000` | `10F88`-`11CF6` | `$FD:F292` |
| `01AA0`-`01D55` | `$E4:2300` | `11CF7`-`1232F` | `$FD:F9C8` |
| `01D56`-`01ED9` | `$E4:2601` | `12410`-`13029` | `$CC:0B6E` |
| `01EDA`-`0205C` | `$E4:2801` | `1302A`-`13829` | `$CC:6700` |
| `0205D`-`0BCBF` | `$E4:3000` | `1382A`-`13BF0` | `$C2:5CD8` |
| `0BCE0`-`0C1F2` | `$E4:F010` | `14611`-`1ADFF` | `$FF:2671` |
| `0C1F3`-`0CBD3` | `$E4:F600` | `1B1C0`-`1B7E5` | `$F5:F1C0` |
| `0D014`-`0DCFF` | `$C0:F314` | `1D006`-`27D11` | `$F6:0006` |
| `0DD8A`-`0DE85` | `$FF:9CF4` | `29732`-`2CFFF` | `$F6:C732` |
| `0DE86`-`0F385` | `$FF:9E10` | | |

## Text

`msg/big` uses the DS font, `msg/small` the SNES-style one. Every `.msg` has 4 language slots (0 Japanese, 1 English,
3 French). Format: `DESIGN.md`.

| File | What it holds |
|---|---|
| `msg/big/menu.msg` | Menu words, settings, era names. |
| `msg/big/map.msg`, `w_map.msg` | Area names; world map place names. |
| `msg/big/item.msg`, `item_mes.msg`, `item_mes2.msg`, `item_sub.msg` | Item names (0 weapons, 111 armor, 161 helms, 200 accessories, 259 consumables, 302 key items), descriptions, key item descriptions, effects. |
| `msg/big/tech.msg`, `tec_mes.msg` | Tech names and descriptions by tech id. |
| `msg/big/monster.msg`, `mon_tec.msg` | Enemy names; battle messages of enemies. |
| `msg/big/battle.msg`, `tutorial.msg`, `system.msg` | Battle words; menu tutorial; system messages and character sets. |
| `msg/big/player.msg` | Character names. |
| `msg/big/start.msg`, `ev_title.msg` | Title menu and save questions; chapter names. |
| `msg/big/zukan.msg`, `ex_mon.msg`, `ex_monspot.msg`, `ex_montec.msg` | Bestiary: words, names, places, techs. |
| `msg/big/extra.msg`, `ex_ending.msg`, `ex_illust.msg`, `ex_item.msg`, `ex_itemget.msg`, `bgm.msg` | Extras: words, endings, art, items, where items are found, Music Box titles. |
| `msg/big/cmesN`, `exmsN`, `kmesN`, `mesiN`, `meskN`, `messN`, `mestN`, `msg0N`, `quesN` | Dialogue, up to 256 lines a file. |
| `msg/big/comu0.msg`, `wireless*.msg` | Arena of the Ages. |
| `msg/big/endroll1.msg`, `endroll2.msg`, `staf.msg` | Staff roll. |
| `msg/big/debug_evt.msg`, `debug_map.msg` | Debug names (see [Findings](#findings)). |
| `msg/small/sfc_item`, `sfc_mon`, `sfc_tec`, `sfc_btl`, `small`, `system` | Item, enemy, tech and battle words in the small font. |
| `msg/big/msgcmn.fnt`, `msg/small/msgcmn.fnt` | The two fonts. |
| `msg/Msg_*`, `msg/font.NCLR` | Text sprites and palette. |

## Pictures, movies, sound

`_ncg` / `.NCGR` are tiles, `_ncl` / `.NCLR` palettes, `_nsc` screen maps, `.NCER` cells, `.NANR` animations. A number
from 1 to 8 at the end of a window's name is the Window Design.

| Path | Files | What it holds |
|---|---|---|
| `Chara/Chara_NNNN`, `ObjPlt_NNNN` | 2146 | Character, enemy and object sprites, and their palettes. |
| `Chara_Trans/Chara_NNNN` | 36 | Party sprites for menus. |
| `Chara_Trans/obj_cmu_mon_NN` | 66 | Arena monsters. |
| `Common/Common` | 4 | Shared sprites; cell 3 is the hand cursor. |
| `Map/Bg` | 350 | Room tiles and palettes. |
| `Map/obj` | 8 | Room objects; `MtGriefMask` is Death Peak's mask (name). |
| `WorldMap` | 239 | World maps: `Map_*`, `Chip_*`, `Scr3_*`, `Event_*`, tiles, sprites (`WorldObj_*`). |
| `effect/bg`, `effect/obj` | 735 | Battle effects. |
| `minimap/bg`, `minimap/obj` | 70 | World map's minimaps. |
| `menu/bg/minimap_NNN` | 1044 | Room maps (field minimap and Treasure Atlas); `minimap_W-*` are the eras. |
| `menu/bg` (rest) | 233 | Window and menu backgrounds, `monBG` (Bestiary), `bg_name_back` (name entry). |
| `menu/obj/micon` | 5 | 22x22 menu icons: 0 menu, 1 equipment, 2 items, 3 techs, 4 bestiary, 5 settings, 6 party, 7 save; 8-15 the same, dark. |
| `menu/obj/icon`, `atricon`, `chricon`, `face`, `face_NN`, `mon_N`, `ex_boss`, `minimap_mark`, `obj_icon_tres` | | Buttons and item icons, elements, characters, portraits, Bestiary pictures, boss mark, map marks, treasure icons. |
| `menu/plt/win_N` | 16 | Palettes of the 8 Window Designs. |
| `menu/Extra/illust` | 63 | Art gallery; `000`-`006` are full bodies of Crono, Marle, Lucca, Robo, Frog, Ayla, Magus. |
| `menu/Extra/skill`, `ending`, `music`, `rogo`, `treasure` | 1303 | Tech pictures, endings, Music Box, logo, Treasure Atlas pictures. |
| `title/bg`, `title/obj` | 66 | Company logos, title clock and logo, New Game pictures. |
| `Ending/bg`, `Ending/obj` | 100 | Ending pictures, Game Clear windows. |
| `special/screen`, `special/cell` | 96 | Bike race (`05_race*`), cockpit, moon, planet, "The End". |
| `warp/bg`, `warp/obj` | 7 | Time gate. |
| `staffroll/StaffrollFont_ncg.bin` | 1 | Staff roll font. |
| `wireless/bg`, `wireless/obj`, `wireless/MonsDat` | 275 | Arena windows, effects, and data of its 64 monsters. |
| `movie/*.mods` | 10 | Mobiclip movies: `op` (opening), `m1`-`m7`, `enosp1`, `enosp2`. The PS1 disc uses the same names. |
| `movie_sub` | 11 | Bottom screen during movies. |
| `sound/sound_data.sdat` | 1 | All music and sounds: 97 sequences, `BGM_00`-`BGM_60` (hex numbers). |

Japanese era words in file names: `genshi` / `gensi` prehistory, `kodai` antiquity, `tyusei` / `cyuusei` Middle Ages,
`gendai` present, `mirai` future, `hate` End of Time.
