# Android Game Build Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** On Android, the app turns the player's ROM into the game library on first start, with a C ROM reader, a C copy of the recompiler, TCC run as a program, and its own ELF loader.

**Architecture:** `runtime/rom_extract.c` gives the modules dsd's extraction holds, from the ROM in memory. `runtime/recomp_*.c` writes the same C files `recomp.py --no-comments` writes. game_build.c's Android path runs both on its build thread, then one TCC process per core (`libtcc.so` in the APK's native library folder), then `tcc -shared`. `runtime/elf_load.c` loads the result into anonymous memory, applying text relocations that Android's linker refuses. A host program, `gen_test`, checks the reader against dsd and the generator against recomp.py, byte for byte, for all three ROMs.

**Tech Stack:** C11, SDL3, TinyCC (mob, pinned), CMake (NDK 27.1, API 26), Python only on the PC side (reference output, APK packing).

**Spec:** `docs/superpowers/specs/2026-11-29-android-game-build-design.md`

## Global Constraints

- The APK never holds translated game code, nor downloads it. The phone builds it from the player's ROM.
- Generated C is byte-identical to `python -I tools/recomp/recomp.py <root> <out> --no-comments --extract <dsd extraction> --region <code>`, for YQUE, YQUP and YQUJ: every file, `sources.cmake` included.
- ABIs: armeabi-v7a (J7, Android 8.1, API 27) and arm64-v8a (S24). minSdk 26, targetSdk 35: no lowering it.
- The J7 holds at least 40 fps in the fair scene (`CT_gato_millenial_fare.state`, `EGG_LOG_FPS=1`) with the phone-built library. Record the S24 too.
- The PC build and releases keep dsd, recomp.py and clang unchanged; PC stays at 60 fps.
- TinyCC is LGPL: it stays a separate program (`libtcc.so` executable), with its license file in the APK. The DSProtect algorithm comes from ds-rom (MIT, by AetiasHax; credits taxicat1): credited in a comment.
- Code comments in the project's style: full sentences, no mention of inspiring projects beyond the required credits.
- Measure on the J7 with `MSYS_NO_PATHCONV=1`, serial 52003f2dfe1d15d7. The S24 is on wireless adb.

## Review Focus

- A ROM with a translation patch applied: the reader works from `rt_rom.data` (the patched bytes), and the region comes from `rt_rom.code`, not the header, as recomp.py's `--region` does.
- A ROM whose DSProtect is another version than 1.05, or with no DSProtect: no crash. Unknown versions are refused with a message; a ROM with none just has no ranges. Tested by `gen_test` on all three ROMs.
- A first start killed mid-build (the app swiped away): the next start rebuilds, because build.id is written last. The partial `game/build/` is removed first.
- Phones with fewer cores, or low memory: TCC processes number `SDL_GetNumLogicalCPUCores()`, capped as on PC (`MAX_JOBS`).
- A loader given a library with a relocation kind it doesn't know: it refuses with the kind's number, and never runs half-relocated code.

---

### Task 1: Commit the Android base

The Android build work from 2026-11-28/29 is uncommitted: CMakeLists.txt's Android hunks, runtime/main.c (data folder, egg_env.txt), runtime/game_build.c (packed library), runtime/cheevos_stubs.c, runtime/media_stubs.c, android/. Also the `rt_clz` fallback in runtime/recomp.h.

**Files:**
- Commit: `CMakeLists.txt`, `runtime/main.c`, `runtime/game_build.c`, `runtime/cheevos_stubs.c`, `runtime/media_stubs.c`, `runtime/recomp.h`, `android/AndroidManifest.xml`, `android/build_apk.py`, `android/java/org/eggoftime/EggActivity.java`
- Modify: `.gitignore` (add `/build-android-*/`)

- [ ] **Step 1: Check the PC build still builds and runs**

Run: `cmake --build build` (PATH as in the ledger), then the fair save state with `EGG_LOG_FPS=1` for 20 s.
Expected: no errors; game fps 60.

- [ ] **Step 2: Commit** with message "Android: the runtime as an APK (armeabi-v7a, arm64-v8a)", listing in the body what is not done yet: the game library is packed from the PC build, for measuring only.

### Task 2: ROM reader

**Files:**
- Create: `runtime/rom_extract.h`, `runtime/rom_extract.c`
- Create: `tools/gen_test.c` (host test program), CMake target `gen_test` (host builds only, like `strips_test`)

**Interfaces:**
- Produces:
```c
typedef struct RomModule {
    char name[8];       /* "main", "itcm", "dtcm", "ov000"... */
    uint32_t base;
    uint8_t *data;
    uint32_t size;
    int overlay_id;     /* -1: not an overlay */
} RomModule;
typedef struct RomImage {
    uint32_t entry;     /* ARM9 entry address (header 0x24) */
    RomModule *modules; /* main, itcm, dtcm, then the overlays in the overlay table's order */
    int count;
} RomImage;
/* 1 on success; else 0 and why in err. */
int rom_extract(const uint8_t *rom, size_t size, RomImage *out, char *err, size_t err_size);
void rom_image_free(RomImage *img);
```

- [ ] **Step 1: Write gen_test's `extract` mode**

`gen_test extract <rom.nds> <dsd extraction dir>`: runs `rom_extract`, then for every module compares its bytes with the dsd file (`arm9/arm9.bin`, `arm9/itcm.bin`, `arm9/dtcm.bin`, `arm9_overlays/<file_name>`), its base with the yaml's `base_address`, and the entry with `arm9.yaml`'s `entry_function`. It prints `extract PASS (<n> modules)` or the first differing module, offset and both bytes, and exits 1.

- [ ] **Step 2: Make the dsd extractions of the European and Japanese ROMs**

Run: `tools/dsd/dsd.exe rom extract --rom "build/other roms/Europea/Chrono_Trigger_EU.nds" --output-path <scratch>/extract_eu`, and the same for `Japonesa/2949 - Chrono Trigger (Japan) (En,Ja).nds`. The USA one is `extract/`.
Expected: three extraction folders.

- [ ] **Step 3: Run gen_test with an empty `rom_extract` (returns 0)**

Expected: FAIL on all three.

- [ ] **Step 4: Implement `rom_extract`**

- ARM9: header 0x20 (ROM offset), 0x24 (entry), 0x28 (RAM address), 0x2C (size). The module parameters sit at dsd's `build_info` offset (0xB68 in the USA ROM: the words there are autoload list start 0x02065900, end 0x02065918, autoload ROM start 0x02065220, `compressed_static_end` 0x02065220). Locate them the way ds-rom does (read its arm9 build-info lookup first) rather than by a fixed offset, so the other ROMs work too.
- BLZ: decompress the first `compressed_static_end - ram` bytes when nonzero (the scratchpad script `blz.py` from 2026-11-29 does it right). Clear `compressed_static_end` in the output, as dsd does.
- `main` is the bytes up to the autoload ROM start. ITCM and DTCM are the autoload list entries (address, size, bss size), whose bytes follow in order from the autoload ROM start.
- DSProtect: find the version by the 6-word signature (1.05: `bafe0f18 e59caf7a e2861884 e1c5da54 ea018a6b eb0070c2`) in main and in each overlay. Find ranges by the 7-word window whose words 0, 1, 2, 4 and 5 are `e92d0001 e3a0000c e080000f e8bd0001 ea000000`. Word 6 is the seed key, and the range starts at the next word and runs until a word equal to the seed key.
  - The key is expanded to 16 bytes: b0^0xff, b1, b2, b3, then b0..b3 three times, with the last byte b3^0xff. The seed's top byte must be 0xEB, else the ROM is refused.
  - The cipher is RC4 whose key schedule indexes S backwards: `j = (j + S[255-i] + key[i % 16]) & 0xff; swap(S[j], S[255-i])`. The keystream itself is standard.
  - Each word: bytes 0 and 1 are XORed with the next keystream byte, byte 2 with 0x01, and byte 3 stays as it is.
  - A signature-matched but unknown version is refused with a message.
- Overlays: the ARM9 overlay table (header 0x50 offset, 0x54 size, 32 bytes each) with the FAT (header 0x48) for each file's bytes. Decompress with BLZ when flag bit 0 of the 0x1F byte is set (dsd's `compressed`); `size` is the decompressed size.

- [ ] **Step 5: Run gen_test extract on the three ROMs**

Expected: `extract PASS` three times.

- [ ] **Step 6: Commit** "Android: read the game's modules from the ROM in C (rom_extract)".

### Task 3: The recompiler's project model

A C copy of dsdconfig.py, extracode.py and recomp.py's `load_overrides`: modules, functions (with unknown sizes extended to the next function), labels, relocs, the extra modules, and overrides.

**Files:**
- Create: `runtime/recomp_project.h`, `runtime/recomp_project.c`
- Create: `tools/recomp/dump_project.py` (reference dump, test only)
- Modify: `tools/gen_test.c` (`project` mode)

**Interfaces:**
- Consumes: `RomImage` (Task 2).
- Produces (names the translator uses):
```c
typedef struct RcFunction { struct RcModule *module; uint32_t addr, size; uint8_t thumb, unknown; char cname[32]; } RcFunction;
typedef struct RcReloc { uint32_t from, to; char kind[16]; int module_count; char modules[8][8]; } RcReloc;
typedef struct RcModule {
    char name[16]; uint32_t base; const uint8_t *data; uint32_t size; int overlay_id; /* -1 */ int whole;
    RcFunction *functions; int function_count; /* in symbols.txt order (Python dict order) */
    /* plus: functions sorted by address; labels (addr -> thumb); relocs by from address */
} RcModule;
typedef struct RcProject { char region[5]; uint32_t entry; RcModule *modules; int count; /* dict order */ } RcProject;
int rc_project_load(RcProject *p, const RomImage *img, const char *root, const char *region, char *err, size_t n);
const RcModule *rc_module(const RcProject *p, const char *name);
const RcFunction *rc_function_at(const RcModule *m, uint32_t addr);         /* m.functions.get(addr) */
const RcFunction *rc_function_containing(const RcProject *p, const char *module, uint32_t addr);
const RcReloc *rc_reloc_at(const RcModule *m, uint32_t from);
int rc_label_thumb(const RcModule *m, uint32_t addr);                       /* -1: no label */
/* overrides.txt: (module, addr) -> name, wrap flag; YQUJ takes jp= addresses */
int rc_overrides_load(RcOverrides *o, const char *path, const char *region, char *err, size_t n);
```

- [ ] **Step 1: Write `tools/recomp/dump_project.py`**

It loads `Project(root, extract, region)` and the overrides, then prints:
- Per module, in dict order: `module <name> <base hex> <size> <overlay_id or -> <whole>`.
- Its functions in dict order: `  f <addr> <size> <thumb> <unknown> <cname>`.
- Its labels sorted: `  l <addr> <thumb>`.
- Its relocs sorted by from: `  r <from> <kind> <to> <modules,comma>`.
- Then each override sorted: `o <module> <addr> <name> <wrap>`.

All numbers are hex `%08x` except sizes and ids, which are decimal.

- [ ] **Step 2: Write gen_test's `project` mode** printing the same format from `rc_project_load`, and the comparison (`gen_test project <rom> <root> <region>` vs the Python dump file).

- [ ] **Step 3: Run it with a stub `rc_project_load`.** Expected: FAIL.

- [ ] **Step 4: Implement**
  - Parsing: symbols.txt and relocs.txt with the same regexes' meaning (`_SYM_RE`, `_REL_RE`).
  - The region's own config file is used when it exists (`config/regions/<region>/arm9/<rel>`), else `config/arm9/<rel>`.
  - Modules are taken from the `RomImage`: names, bases and overlay ids.
  - Extra modules come from extra_code.txt, with the recursive walk, `push {..., lr}` starts and tables, appended after the others.
  - Unknown sizes are extended to the next function in address order.
  - Reloc module lists: `overlay`/`overlays` with ids give `ovNNN` names, `none` gives none, anything else names itself.
  - Hash or sorted arrays for lookups: the PC must not wait seconds on this, and the J7 even less.

- [ ] **Step 5: Run on the three ROMs.** Expected: `project PASS` three times.

- [ ] **Step 6: Commit** "Android: the recompiler's project model in C".

### Task 4: The translator and the generated files

A C copy of translate.py (no comments) and recomp.py's main: units, entry copies, files in chunks of 250, funcs.h, dispatch.c, sources.cmake.

**Files:**
- Create: `runtime/recomp_translate.c` (FunctionTranslator), `runtime/recomp_gen.c` (Recompiler and file writing), `runtime/recomp_gen.h`
- Modify: `tools/gen_test.c` (`gen` mode)

**Interfaces:**
- Consumes: Task 3's project model.
- Produces:
```c
/* Writes funcs.h, <module>_<NN>.c, dispatch.c and sources.cmake to out_dir, as recomp.py --no-comments does.
 * root holds config/; recomp_dir holds overrides.txt and extra_code.txt. 1 on success. */
int recomp_generate(const RomImage *img, const char *root, const char *recomp_dir, const char *region,
                    const char *out_dir, char *err, size_t err_size);
```

- [ ] **Step 1: Write gen_test's `gen` mode**

`gen_test gen <rom> <root> <region> <out_dir> <reference_dir>` runs `recomp_generate` and compares every file in both folders: same file names, same bytes. It prints the first differing file, line number and both lines, or `gen PASS (<n> files)`.

- [ ] **Step 2: Make the reference outputs**

Run: `python -I tools/recomp/recomp.py . <scratch>/ref_<region> --no-comments --extract <extraction> --region <region>` for each of the three.
Expected: the stats line and the files.

- [ ] **Step 3: Run gen_test gen with a stub.** Expected: FAIL.

- [ ] **Step 4: Implement, keeping Python's semantics exactly:**
  - Numbers: Python ints don't overflow. Compute in `int64_t` where translate.py can go past 32 bits or below 0, and format exactly as the f-strings do: `h()` masks to 32 bits, while plain `{n}` prints a signed decimal.
  - Order:
    - Units follow module dict order, then functions sorted by address, then the pending entry copies popped LIFO (Python's `list.pop()`).
    - `rc.entries` keeps insertion order.
    - dispatch.c rows are sorted by address, with entries after functions before sorting. Python's tuple sort compares the name too when addresses tie: the same.
  - Text: `"\n".join(lines)`, then a blank line per unit; files written with `\n` line ends.
  - fnv1a over up to 64 code bytes, as `SIG_BYTES`.

- [ ] **Step 5: Run gen_test gen on the three ROMs.**
Expected: `gen PASS` three times. Also time it on the PC (`gen_test` prints ms). It must be under a few seconds, since the J7 is roughly 8-10x slower.

- [ ] **Step 6: Commit** "Android: the recompiler's translator in C, byte-identical to recomp.py". Ledger the PC timing.

### Task 5: TCC and the build kit in the APK

**Files:**
- Modify: `CMakeLists.txt` (Android only: FetchContent `tinycc` from `https://repo.or.cz/tinycc.git` at `79ba990875c3c316f8cd06672896063e38f40887`; executable target `egg_tcc` with output `libtcc.so`, built from `tcc.c` with `ONE_SOURCE=1` and the target defines: ARM `TCC_TARGET_ARM TCC_ARM_EABI TCC_ARM_VFP`, AArch64 `TCC_TARGET_ARM64`, and a generated config.h with `TARGETOS_ANDROID 1`, `CONFIG_TCC_PIE 1`; static library `tcc1` from `lib/libtcc1.c` plus `lib/armeabi.c` (ARM) or `lib/lib-arm64.c` (AArch64))
- Create: `android/tcc_include/stdint.h`, `string.h`, `setjmp.h`. These are the minimal headers from the 2026-11-29 test: the generated code needs only these three, plus TCC's own include/. setjmp.h's `jmp_buf` must match bionic's size for the ABI, since the runtime's setjmp fills it.
- Modify: `android/build_apk.py`:
  - Pack `lib/<abi>/libtcc.so`.
  - Put the kit under `assets/kit/`: `config/` (arm9 and regions), `recomp/overrides.txt`, `recomp/extra_code.txt`, `include/` (TCC's include/, android/tcc_include/, runtime/recomp.h, runtime/dispatch.h), `lib/<abi>/libtcc1.a`, and `licenses/tinycc.txt` (TinyCC's COPYING).
  - Write a `kit.id`: a hash of everything in the kit, the way the PC kit.id works.
  - Take SDL's Java sources from the build's `_deps/sdl3-src`, not a `--sdl` path.
  - Stop packing `game/eggoftime_game.so`.

- [ ] **Step 1: Write the check:** a small Python check (in the step's command) that opens the APK and asserts the entries above exist for both ABIs and that no `libeggoftime_game.so` is present.
- [ ] **Step 2: Run it on the current APK.** Expected: FAIL (no libtcc.so, game library present).
- [ ] **Step 3: Implement**, then build both ABIs (`cmake --build build-android-v7a`, `cmake --build build-android-arm64`) and the APK with both builds.
- [ ] **Step 4: Run the check.** Expected: PASS. Also `adb shell` on the J7: run `libtcc.so -v` from the installed app's native library folder (`run-as org.eggoftime`). Expected: TCC's version line.
- [ ] **Step 5: Commit** "Android: TCC and the build kit in the APK".

### Task 6: Build and load the game on the phone

**Files:**
- Create: `runtime/elf_load.h`, `runtime/elf_load.c`
- Modify: `runtime/rt_dispatch.c` (`rt_game_load`: `elf_load` on Android, SDL_LoadObject elsewhere)
- Modify: `runtime/game_build.c` (the Android build path)
- Modify: `CMakeLists.txt` (Android: rom_extract.c, recomp_*.c, elf_load.c in RUNTIME_SOURCES; no game library target)

**Interfaces:**
- Consumes: `rom_extract` (Task 2), `recomp_generate` (Task 4), the kit and `libtcc.so` (Task 5).
- Produces:
```c
typedef struct ElfLib ElfLib;
/* Loads an ARM or AArch64 shared library into anonymous memory, resolving its undefined symbols with resolve
 * (NULL result: refused). NULL and why in err on failure. */
ElfLib *elf_load(const char *path, void *(*resolve)(const char *name), char *err, size_t err_size);
void *elf_symbol(const ElfLib *lib, const char *name);
```

- [ ] **Step 1: Make the failing check.** Build the APK and install it on the J7, with the old game library removed from the data folder. Start the app.
Expected: the game cannot start, because there is no library and no build path yet.

- [ ] **Step 2: Implement `elf_load`**
  - Read the file and map one anonymous RW region spanning the PT_LOAD segments, then copy them in.
  - Apply the dynamic relocations:
    - ARM: R_ARM_ABS32, R_ARM_RELATIVE, R_ARM_GLOB_DAT, R_ARM_JUMP_SLOT.
    - AArch64: R_AARCH64_ABS64, R_AARCH64_RELATIVE, R_AARCH64_GLOB_DAT, R_AARCH64_JUMP_SLOT.
    - Any other kind refuses the library and names the kind.
  - Undefined symbols come from `resolve`: `dlsym` on `dlopen("libmain.so", RTLD_NOLOAD)`, then on libc for `memcpy` and the like.
  - Then `mprotect` the executable segments R+X and the rest by their flags, and flush the instruction cache (`__builtin___clear_cache`).
  - `elf_symbol` looks the name up in .dynsym (DT_HASH or DT_GNU_HASH, or a linear scan, since it runs once).

- [ ] **Step 3: Implement the Android build in game_build.c**
  - The kit: copy `assets/kit/` (SDL_IOFromFile reads APK assets) to `<internal storage>/kit/` when its kit.id differs.
  - The steps, in the build thread:
    1. "Reading the game from the ROM": `rom_extract(rt_rom.data, rt_rom.size)`.
    2. "Translating the game's code to C": `recomp_generate(..., region = rt_rom.code, out = game/build/gen)`.
    3. "Compiling the game": one `libtcc.so` process per core, with `-nostdinc -I<kit>/include -c -w -fPIC -DEGG_SINGLE_SCREEN=1 -DRT_GAME_LIB`.
    4. "Linking the game": `-shared -nostdlib <objs> <kit>/lib/<abi>/libtcc1.a`.
  - The library goes to internal storage (`SDL_GetAndroidInternalStoragePath()/game/eggoftime_game.so`), with build.id (kit.id + ROM SHA-1) written last.
  - `libtcc.so`'s folder comes from `dladdr` on a libmain.so function.
  - The progress screen and log work as on PC.

- [ ] **Step 4: Run on the J7**
  - Clear the app's game folder, start the app with the fair save state's env, wait for the build, and play.
  - Expected: the build finishes, the game runs, and the fair scene holds 40 fps or more (cool phone: about 55).
  - Ledger the build time from ROM to the first frame.

- [ ] **Step 5: Run on the S24** (arm64). Expected: the build finishes and the game runs. Ledger fps and build time.

- [ ] **Step 6: Commit** "Android: build the game library on the phone and load it (elf_load)".

### Task 7: Docs and wrap-up

**Files:**
- Modify: `DESIGN.md` (a bullet: the Android game build, the loader, why: text relocations and W^X), the comment at the top of `runtime/game_build.c` (the Android steps)
- Memory: android-port.md (phase 2 done, build times)

- [ ] **Step 1: Run the whole check once more:** `gen_test` on the three ROMs, and the PC build at 60 fps.
- [ ] **Step 2: Commit** "Docs: the Android game build".
