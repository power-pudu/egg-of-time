# Android: building the game library on the phone

## Why

The Android version must be "just an APK": the player installs it, picks their ROM, and plays. The game's
translated code can never ship in the APK (runtime/game_build.c explains why), so the phone builds it from the
player's ROM on the first start, as the PC releases do. The PC kit's tools cannot run there: dsd is a Rust
program, recomp.py needs Python, and clang needs gigabytes. The user chose option A: do every step in C inside
the app, with TCC as the compiler.

## Goals

- First start on Android: ROM in, game library out, with the progress screen the PC build already shows. No
  network, no PC, nothing but the APK.
- The C files the phone writes are byte-identical to what `recomp.py --no-comments` writes from dsd's extraction,
  for the USA, European and Japanese ROMs.
- Both APK ABIs: armeabi-v7a (the J7) and arm64-v8a (the S24).
- The J7 holds the 40 fps floor with the TCC-built game (measured: 55.5-56 fps against 56-58 with clang, phone
  cool; about 3% slower).

## Non-goals

- The PC releases keep dsd and recomp.py (the user picked A, not "A and switch the PC").
- Translation patches (xdelta, vcdiff.py, retarget.py) on Android: a later phase.
- Disassembly comments (capstone): the player build never writes them.

## Anti-goals

- Translated game code in the APK, or any download of it.
- A second translator that drifts: the byte-identical check runs on every change to either one.

## Measured on the J7 so far

- TCC compiles the 51 game files in 3.4 s (8 at once) and links in 0.77 s.
- Android 8.1's linker refuses TCC's 32-bit ARM library: TCC keeps absolute addresses in the code's literal
  pools (6,109 text relocations: runtime variables, function tables), and bionic forbids text relocations from API
  23 on. Loading worked only in a throwaway APK targeting API 22.
- TCC has no `__builtin_clz` on ARM: `rt_clz` in runtime/recomp.h needs a fallback under `__TINYC__` (written,
  not committed).
- Android 10+ also forbids mapping files from the app's data folder as code (W^X), so even a clean `.so` written
  there could not be `dlopen`ed on newer phones.

## Approaches

- **A1: the app's own loader (chosen).** The runtime reads the TCC-built `.so` into anonymous memory, applies
  its relocations itself (text ones included), resolves the runtime's symbols from libmain.so, then makes the
  code executable. Small (the library's relocation kinds are few and known), works on every Android version, and
  loading takes milliseconds.
- A2: make TCC's ARM backend emit position-independent code. Fixes only the text relocations; Android 10+'s
  W^X rule would still block `dlopen` from app storage. Also a fork of TCC to keep.
- A3: link in memory at every start (libtcc `tcc_relocate`). No file to load, but the link (0.77 s on the J7,
  more memory) runs on every start, and libtcc serialises compiles across threads.

## Design

The steps of game_build.c's build thread, on Android:

1. **ROM reader** (`runtime/rom_extract.c`): from the ROM bytes, the modules recomp.py loads from dsd's files:
   - ARM9: header fields 0x20-0x2C; module parameters at the build_info offset; BLZ decompression up to
     `compressed_static_end`; that field cleared, as dsd does.
   - ITCM and DTCM from the autoload list, the overlays from the overlay table (BLZ when flagged).
   - DSProtect 1.05: the ranges found by their 7-word signature, decrypted with its RC4 variant (from ds-rom, MIT
     license, credited in a comment).
   - Checked against dsd's extraction for all three ROMs: every module byte-identical.
2. **Translator** (`runtime/recomp_gen.c` and a few siblings): a C copy of recomp.py, dsdconfig.py,
   extracode.py and translate.py, no-comments mode only. It reads config/ (symbols.txt, relocs.txt, region
   overrides), overrides.txt and extra_code.txt from the APK's assets and writes the same gen/*.c and dispatch.c.
3. **Compiler:** the TCC executable, built for each ABI and packed in the APK's native library folder as
   `libtcc.so`. That folder is the one place Android lets an app run a program from. The build runs one TCC per
   core, as the PC runs clang; headers (TCC's own, recomp.h and what it includes) and libtcc1.a come from assets.
   TCC is LGPL: it stays a separate program, with its license and source location in the APK's notices.
4. **Link:** `tcc -shared` writes the library to app-internal storage; game/build.id records the ROM's SHA-1
   and the APK's version, as on PC.
5. **Loader** (`runtime/elf_load.c`): reads the library into memory, maps its segments, applies its relocations
   (ARM: ABS32, RELATIVE, GLOB_DAT, JUMP_SLOT; AArch64: ABS64, RELATIVE, GLOB_DAT, JUMP_SLOT; anything else
   refuses the library), resolves undefined symbols from libmain.so, then makes the text executable.
   `rt_game_load` takes `egg_game` from it instead of `dlsym`.

The progress screen and its steps ("Reading the game from the ROM", "Translating...", "Compiling...",
"Linking...") stay as they are.

## Testing

- **Translator:** a host test program (CMake target, like strips_test) runs the C ROM reader and translator on
  each of the three ROMs and compares every file with recomp.py's output: zero differing files.
- **ROM reader:** the same program compares the modules with dsd's extraction.
- **Loader:** the J7 (API 27, 32-bit) and the S24 (arm64, Android 14+) start the game from a phone-built library;
  fair scene fps on the J7 at or above 40, and the S24's recorded.
- **Build time:** first start, ROM to title screen, timed on both phones.

## Left to the builder

- File split of the translator, and data structures (hash maps for functions and relocs).
- How assets reach TCC (copied to app storage once per APK version is the simple way).
- The exact LGPL notice text.
