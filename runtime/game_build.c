/* The game library and the ROM, ready before the game starts.
 *
 * The recompiled game code is a library of its own (game/eggoftime_game.dll in the data folder), because it is a
 * translation of the game's code and must not be distributed: a release holds the runtime and the tools to make it
 * (kit/), and builds it on the player's machine from their ROM on the first start:
 *   1. ROM: rom/CT.nds in the data folder, or one the player picks (copied there, so saves stay beside it);
 *      its SHA-1 must be one the recompiler has a config for (USA, Europe, Japan).
 *   2. kit/dsd/dsd.exe rom extract                -> game/build/extract (ARM9 binaries, overlays)
 *   3. kit/python/python.exe kit/recomp/recomp.py  -> game/build/gen (C sources, for the ROM's version)
 *   4. kit/llvm/bin/clang.exe, one process per core -> game/build/obj, then linked against kit/lib/libeggoftime.a
 *      (the executable's import library) into game/eggoftime_game.dll.
 *   5. game/build.id records what it was built from (kit/kit.id and the ROM's SHA-1); game/build/ is deleted.
 * The Linux release bundles dsd (kit/dsd/dsd) and Zig (kit/zig/zig, run as "zig cc"), a compiler with its own
 * libc headers: SteamOS has no compiler and no /usr/include. Python is the system's (python3, found in PATH); without
 * kit/zig (an older kit, or one trimmed by hand) so is the C compiler (cc, clang or gcc). The macOS release bundles
 * dsd, Zig and Python (kit/python/bin/python3), and links with -undefined dynamic_lookup. The library links against
 * nothing, its runtime symbols resolved from the executable (-rdynamic) when it is loaded.
 * A later start loads the library when game/build.id still matches, else builds it again (a new release whose
 * recompiler or runtime interface changed). The tools' output goes to game/build.log.
 * Android does the same with no tools of its own: steps 2 and 3 run in this process (rom_extract.c and
 * recomp_gen.c, C copies of dsd and recomp.py), step 4 runs TinyCC (libtcc.so in the APK's native library folder)
 * over the kit copied from the APK's assets (android_kit), and the library, in internal storage, is loaded by
 * elf_load.c (Android's loader refuses it).
 * Developer builds have no kit/: CMake builds the library, and this only loads it. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>
#ifndef _WIN32
#include <unistd.h>
#endif
#ifdef __ANDROID__
#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#endif

#include "android_files.h"
#include "controls.h"
#include "dispatch.h"
#include "display.h"
#include "game_build.h"
#include "mm_data.h"
#include "mm_draw.h"
#include "mm_start.h"
#include "modern_menu.h"
#include "recomp_gen.h"
#include "rom_extract.h"
#include "rt.h"
#include "translation.h"
#include "ui_font.h"
#include "ui_panel.h"
#include "ui_text.h"
#include "video.h"

#define DEFAULT_ROM "rom/CT.nds"
/* The versions of the game the recompiler has a config for (config/, config/regions): their unmodified dumps. */
static const char *const ROM_SHA1[] = {
    "11f9e8204e484eab42181b210c9f214584be75bf", /* USA, YQUE */
    "a6c69d789a6f2e31b27fba950423bea3c2f30a37", /* Europe, YQUP */
    "afc91a3f1f6c1bd02845b76416239e4dabfae19f", /* Japan, YQUJ */
};
#ifdef _WIN32
#define GAME_LIBRARY "game/eggoftime_game.dll"
#define EXE ".exe"
#else
#define GAME_LIBRARY "game/eggoftime_game.so"
#define EXE ""
#endif

#if defined(__APPLE__) && defined(__aarch64__)
#define ZIG_TARGET "aarch64-macos"
#elif defined(__APPLE__)
#define ZIG_TARGET "x86_64-macos"
#else
#define ZIG_TARGET "x86_64-linux-gnu"
#endif

static char rom_sha[41];   /* the loaded ROM's SHA-1 (releases) */

static void join(char *out, size_t n, const char *dir, const char *rel) {
    if ((size_t)snprintf(out, n, "%s%s", dir, rel) >= n) out[0] = 0; /* too long: no such file */
}

/* kit/ is part of the install; rom/ and game/ are written, so they are in the data folder (rt.h). */
static void data_path(char *out, size_t n, const char *rel) { join(out, n, rt_data_dir(), rel); }
#ifdef __ANDROID__
/* Android: the kit (copied from the APK's assets, android_kit) and the game library live in the app's internal
 * storage, where TCC and the loader can use them; the log stays in the data folder, where the player sees it. */
static void kit_path(char *out, size_t n, const char *rel) {
    snprintf(out, n, "%s/%s", SDL_GetAndroidInternalStoragePath(), rel);
}
static void game_path(char *out, size_t n, const char *rel) { kit_path(out, n, rel); }
#else
static void kit_path(char *out, size_t n, const char *rel) { join(out, n, rt_install_dir(), rel); }
static void game_path(char *out, size_t n, const char *rel) { data_path(out, n, rel); }
#endif

/* ---- SHA-1 ---- */

static uint32_t rol(uint32_t v, int s) { return v << s | v >> (32 - s); }

static void sha1_block(uint32_t h[5], const uint8_t *p) {
    uint32_t w[80];
    for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[4 * i] << 24 | p[4 * i + 1] << 16 | p[4 * i + 2] << 8 | p[4 * i + 3];
    for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; i++) {
        uint32_t f, k;
        if (i < 20) f = (b & c) | (~b & d), k = 0x5A827999u;
        else if (i < 40) f = b ^ c ^ d, k = 0x6ED9EBA1u;
        else if (i < 60) f = (b & c) | (b & d) | (c & d), k = 0x8F1BBCDCu;
        else f = b ^ c ^ d, k = 0xCA62C1D6u;
        uint32_t t = rol(a, 5) + f + e + k + w[i];
        e = d, d = c, c = rol(b, 30), b = a, a = t;
    }
    h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e;
}

static void sha1_hex(const uint8_t *data, size_t n, char out[41]) {
    uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    size_t full = n & ~(size_t)63;
    for (size_t i = 0; i < full; i += 64) sha1_block(h, data + i);
    uint8_t tail[128] = {0};
    size_t rest = n - full, len = rest < 56 ? 64 : 128;
    memcpy(tail, data + full, rest);
    tail[rest] = 0x80;
    for (int i = 0; i < 8; i++) tail[len - 1 - i] = (uint8_t)((uint64_t)n * 8 >> (8 * i));
    for (size_t i = 0; i < len; i += 64) sha1_block(h, tail + i);
    for (int i = 0; i < 5; i++) snprintf(out + 8 * i, 9, "%08x", h[i]);
}

/* ---- screens ---- */

static uint32_t screen[SCREEN_W * SCREEN_H], blank[SCREEN_W * SCREEN_H];

/* UI Style Modern: the screen is drawn by mm_start.c, in the frame's place. */
static void show_modern(const char *const *lines, int count, const char *const *choices, int n, int at, float progress) {
    static const uint32_t *const screens[3] = {blank, blank, blank};
    mm_start_set(lines, count, choices, n, at, progress);
    display_frame(screens, NULL, NULL, NULL, SCREEN_W, SCREEN_H, 1, 0, 0, NULL, NULL);
    mm_start_set(NULL, 0, NULL, 0, 0, -1);
}

/* Shows lines of text centred on the screen, and a progress bar when progress >= 0 (0..1). */
static void show(const char *const *lines, int count, float progress) {
    if (mm_modern()) {
        show_modern(lines, count, NULL, 0, -1, progress);
        return;
    }
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) screen[i] = blank[i] = 0xFF000000u;
    int y = (SCREEN_H - count * (UI_FONT_H + 6)) / 2 - (progress >= 0 ? 8 : 0);
    for (int i = 0; i < count; i++, y += UI_FONT_H + 6) {
        uint32_t color = i == 0 ? 0xFF40D0FFu : 0xFFFFFFFFu; /* ABGR: the first line amber */
        ui_draw_text(screen, lines[i], (SCREEN_W - ui_text_width(lines[i])) / 2, y, color);
    }
    if (progress >= 0) {
        int x0 = 32, w = SCREEN_W - 64, fill = (int)(w * SDL_clamp(progress, 0.0f, 1.0f));
        for (int yy = y + 8; yy < y + 14; yy++) {
            for (int x = 0; x < w; x++) screen[yy * SCREEN_W + x0 + x] = x < fill ? 0xFF40D0FFu : 0xFF404040u;
        }
    }
    const uint32_t *const screens[3] = {screen, blank, screen};
    display_frame(screens, NULL, NULL, NULL, SCREEN_W, SCREEN_H, 1, 0, 0, NULL, NULL);
}

/* A tap (left click; Android makes taps clicks) pump saw on the screen the start-up screens are drawn on, pressed
 * at or after tap_since (ns): its DS pixels. */
static int tapped, tap_x, tap_y;
static float touch_x, touch_y; /* the same in a modern screen's own pixels */
static Uint64 tap_since = ~(Uint64)0;

/* Handles window events; 0 when the player closes the window. *key is set on a key press or click. */
static int pump(int *key) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        display_event(&e);
        if (e.type == SDL_EVENT_QUIT) return 0;
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT && e.button.timestamp >= tap_since &&
            (mm_modern() ? display_modern_finger(e.button.x, e.button.y, 1, &touch_x, &touch_y) : display_screen_point(e.button.x, e.button.y, 0, &tap_x, &tap_y)))
            tapped = 1;
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
            if (display_key(e.key.scancode)) continue;
            if (e.key.scancode == SDL_SCANCODE_ESCAPE) return 0;
            if (key) *key = 1;
        }
        if ((e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) && key) *key = 1;
    }
    return 1;
}

#if !defined(__ANDROID__) && !defined(_WIN32) /* the Linux and macOS "tools missing" screen */
/* Shows the lines until a key press (1) or the window closes (0). */
static int wait_key(const char *const *lines, int count) {
    for (;;) {
        int key = 0;
        if (!pump(&key)) return 0;
        if (key) return 1;
        show(lines, count, -1);
        SDL_Delay(16);
    }
}
#endif

/* Text wrapped to the screen's width at its spaces (Japanese marks its breaks so), into lines[] (up to max), each
 * at most n bytes; returns how many. */
static int wrap(const char *text, char lines[][160], int max, int width) {
    int count = 0;
    while (*text && count < max) {
        char *line = lines[count++];
        line[0] = 0;
        for (;;) {
            const char *space = strchr(text, ' ');
            size_t word = space ? (size_t)(space - text) : strlen(text), have = strlen(line);
            char trial[320];
            snprintf(trial, sizeof trial, "%s%s%.*s", line, have ? " " : "", (int)word, text);
            if (have && (ui_text_width(trial) > width || strlen(trial) >= 160)) break;
            snprintf(line, 160, "%s", trial);
            text += word;
            if (*text == ' ') text++;
            if (!*text) break;
        }
    }
    return count;
}

static int (*test_touch)(Uint64 now, int *x, int *y);
static int shots_taken;

void game_build_test_touch(int (*fn)(Uint64 now, int *x, int *y)) { test_touch = fn; }

/* The choice screens' buttons: stacked at the bottom of the screen, the text above them. */
enum { TAP_DELAY_MS = 300, BUTTON_W = 200, BUTTON_H = 24, BUTTON_GAP = 4, BUTTON_MARGIN = 8, TEXT_PITCH = UI_FONT_H + 4 };

static UiRect button_rect(int i, int n) {
    int y0 = SCREEN_H - BUTTON_MARGIN - n * BUTTON_H - (n - 1) * BUTTON_GAP;
    return (UiRect){(SCREEN_W - BUTTON_W) / 2, y0 + i * (BUTTON_H + BUTTON_GAP), BUTTON_W, BUTTON_H};
}

/* The text centred above the buttons (first line amber), each choice a button, the highlighted one lit and framed. */
static void show_choices(const char *const *lines, int count, const char *const *choices, int n, int at) {
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) screen[i] = blank[i] = 0xFF000000u;
    int top = button_rect(0, n).y;
    int y = (top - count * TEXT_PITCH) / 2;
    for (int i = 0; i < count; i++, y += TEXT_PITCH) {
        uint32_t color = i == 0 ? 0xFF40D0FFu : 0xFFFFFFFFu; /* ABGR: the first line amber */
        ui_draw_text(screen, lines[i], (SCREEN_W - ui_text_width(lines[i])) / 2, y, color);
    }
    for (int i = 0; i < n; i++) {
        UiRect b = button_rect(i, n);
        ui_panel(screen, b, i == at ? &UI_BUTTON_LIT : &UI_BUTTON);
        if (i == at) ui_frame(screen, b, UI_TEAL);
        ui_draw_text(screen, choices[i], b.x + (b.w - ui_text_width(choices[i])) / 2, b.y + (b.h - UI_FONT_H) / 2,
                     i == at ? UI_YELLOW : UI_WHITE);
    }
    const uint32_t *const screens[3] = {screen, blank, screen};
    display_frame(screens, NULL, NULL, NULL, SCREEN_W, SCREEN_H, 1, 0, 0, NULL, NULL);
}

/* The button under a DS pixel, or -1. */
static int button_at(int x, int y, int n) {
    for (int i = 0; i < n; i++) {
        UiRect b = button_rect(i, n);
        if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h) return i;
    }
    return -1;
}

int game_build_choose(const char *const *text, int count, const char *const *choices, int n, int cancel,
                      uint32_t (*extra_keys)(Uint64 now)) {
    int modern = mm_modern();
    if (n > 4) n = 4;
    char lines[16][160];
    const char *shown[16];
    int k = 0, max = SDL_min(16, (button_rect(0, n).y - 4) / TEXT_PITCH); /* lines that fit above the buttons */
    for (int i = 0; i < count && k < max; i++) {
        int got = wrap(text[i], &lines[k], max - k, SCREEN_W - 24);
        for (int j = 0; j < got; j++) shown[k + j] = lines[k + j];
        k += got;
    }
    /* Kept open from one screen to the next: a gamepad opened again reads every button up on its first frame, so the
     * button that answered a screen, still held, answered the next one too (the warning's B: "Go to the title
     * screen" resumed the game, #60). */
    static SDL_Gamepad *pad;
    uint32_t held = ~0u; /* keys held when the screen opens act only once released */
    int at = 0, chosen = -2, touch_held = 1; /* likewise a finger: a pick needs a new press */
    rt_log("choose: %s (at %llu ms)", count > 1 ? text[1] : text[0], (unsigned long long)SDL_GetTicks());
    float logged_x = -1, logged_y = -1;
    int shot_at = shots_taken;
    tapped = 0;
    /* A press before the screen opened is not a tap on it, nor one just after: a double tap (or a bouncing touch)
     * on one screen must not pick the button in the same place on the next. */
    tap_since = SDL_GetTicksNS() + TAP_DELAY_MS * SDL_NS_PER_MS;
    while (chosen == -2) {
        if (!pump(NULL)) break;
        /* The gamepad sought on every frame until one is open: one connected after the screen opened, or one Windows
         * reports a moment after the start (#60), was never read. */
        if (pad && !SDL_GamepadConnected(pad)) SDL_CloseGamepad(pad), pad = NULL;
        if (!pad) {
            int pads = 0;
            SDL_JoystickID *ids = SDL_GetGamepads(&pads);
            if (ids && pads > 0) pad = SDL_OpenGamepad(ids[0]);
            SDL_free(ids);
        }
        uint32_t keys = controls_read(pad) | (extra_keys ? extra_keys(SDL_GetTicks()) : 0), pressed = keys & ~held;
        held = keys;
        int tx = 0, ty = 0, touching = test_touch && test_touch(SDL_GetTicks(), &tx, &ty);
        if (modern && touching) touch_x = (float)tx / SCREEN_W * mmd.w * mmd.scale, touch_y = (float)ty / SCREEN_H * mmd.h * mmd.scale;
        else if (modern) { /* a second display's, which gives no events */
            float x, y;
            if ((touching = display_modern_finger(0, 0, 0, &x, &y)) != 0) touch_x = x, touch_y = y;
        }
        if (touching && !touch_held && SDL_GetTicksNS() >= tap_since) tapped = 1, tap_x = tx, tap_y = ty;
        touch_held = touching;
        if (tapped) {
            tapped = 0;
            int hit = modern ? mm_start_choice(touch_x, touch_y) : button_at(tap_x, tap_y, n);
            if (hit >= 0) at = chosen = hit;
        }
        if (chosen != -2) break;
        /* Held at the ends, not wrapped: with two choices a second DOWN (or a stick bouncing past its threshold) went
         * back to the first, and "Go to the title screen" resumed the game (#60). */
        if (modern) pressed |= (pressed & KEY_LEFT ? KEY_UP : 0) | (pressed & KEY_RIGHT ? KEY_DOWN : 0); /* side by side there */
        if ((pressed & KEY_UP) && at > 0) at--;
        if ((pressed & KEY_DOWN) && at < n - 1) at++;
        if (pressed & KEY_A) chosen = at;
        else if ((pressed & KEY_B) && cancel >= 0) chosen = cancel;
        if (modern) show_modern(text, count, choices, n, at, -1);
        else show_choices(shown, k, choices, n, at);
        float wx = 0, wy = 0; /* tests tap the buttons' window centres: logged again when the window changes */
        UiRect b0 = button_rect(0, n);
        display_window_point(0, b0.x + b0.w / 2, b0.y + b0.h / 2, &wx, &wy);
        if (!modern && (wx != logged_x || wy != logged_y)) {
            logged_x = wx, logged_y = wy;
            for (int i = 0; i < n; i++) {
                UiRect b = button_rect(i, n);
                int x = b.x + b.w / 2, y = b.y + b.h / 2;
                display_window_point(0, x, y, &wx, &wy);
                rt_log("choose button %d: ds %d,%d win %.0f,%.0f", i, x, y, wx, wy);
            }
        }
        const char *shots = SDL_getenv("EGG_SHOTS"); /* tests: each screen once, as drawn (main.c) */
        if (shots && shots_taken == shot_at) {
            char path[512];
            SDL_snprintf(path, sizeof path, "%s/choose_%d.bmp", shots, shots_taken++);
            SDL_Surface *sf = modern ? NULL : SDL_CreateSurfaceFrom(SCREEN_W, SCREEN_H, SDL_PIXELFORMAT_ABGR8888, screen, SCREEN_W * 4);
            if (modern) display_capture(path);
            if (sf) SDL_SaveBMP(sf, path), SDL_DestroySurface(sf);
        }
        SDL_Delay(16);
    }
    tap_since = ~(Uint64)0; /* taps count only while a choice screen is open */
    return chosen;
}

/* ---- the ROM ---- */

static SDL_AtomicInt picked; /* 1: a file was chosen (picked_path), -1: cancelled */
static char picked_path[1024];

static void SDLCALL on_pick(void *user, const char *const *files, int filter) {
    (void)user, (void)filter;
    if (!files) rt_log("rom: the file dialog failed: %s", SDL_GetError());
    if (files && files[0]) snprintf(picked_path, sizeof picked_path, "%s", files[0]);
    SDL_SetAtomicInt(&picked, files && files[0] ? 1 : -1);
}

/* A ROM screen: its text over "Choose ROM" and (not on Android: Back or Home does that) "Exit game"; 1 to choose. */
static int ask_rom(const char *const *text, int count) {
    const char *const choices[] = {ui_text("Choose ROM"), ui_text("Exit game")};
#ifdef __ANDROID__
    return game_build_choose(text, count, choices, 1, -1, NULL) == 0;
#else
    return game_build_choose(text, count, choices, 2, 1, NULL) == 0;
#endif
}

/* Asks for the ROM file and loads it; 0 if the window was closed. */
static int pick_rom(void) {
#ifdef __ANDROID__
    /* Every file: the picker filters by the MIME type Android gives "nds", which some firmware sets while the place
     * the ROM is in reports another (the ROM then shown but greyed out). The SHA-1 check turns away a wrong file. */
    static const SDL_DialogFileFilter filter = {"All files", "*"};
#else
    static const SDL_DialogFileFilter filter = {"Nintendo DS ROM (*.nds)", "nds"};
#endif
    const char *const ask[] = {"Egg of Time", ui_text("Choose your Chrono Trigger ROM"), ui_text("(a .nds file)")};
    const char *const none[] = {ui_text("No ROM chosen"), ui_text("The game needs your own Chrono Trigger ROM.")};
    for (;;) {
        SDL_SetAtomicInt(&picked, 0);
        rt_log("rom: asking for the ROM file");
        SDL_ShowOpenFileDialog(on_pick, NULL, NULL, &filter, 1, NULL, false);
        while (!SDL_GetAtomicInt(&picked)) {
            if (!pump(NULL)) return 0;
            show(ask, 3, -1);
            SDL_Delay(16);
        }
        if (SDL_GetAtomicInt(&picked) > 0 && rt_load_rom(picked_path)) return 1;
        if (!ask_rom(none, 2)) return 0;
    }
}

/* Loads the ROM (and in a release makes sure it is the right one, kept as rom/CT.nds); 0 if the player quit. */
static int load_rom(const char *rom_arg, int release) {
    char rom[1024];
    data_path(rom, sizeof rom, DEFAULT_ROM);
    if (rom_arg) snprintf(rom, sizeof rom, "%s", rom_arg);
    int ok = rt_load_rom(rom) || (!rom_arg && rt_load_rom(DEFAULT_ROM));
    if (!release) {
        if (!ok) {
            char msg[1200];
            snprintf(msg, sizeof msg, "Cannot load the ROM '%s'.\nUsage: \"Egg of Time\" [path/to/rom.nds]", rom);
            fprintf(stderr, "%s\n", msg);
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Egg of Time", msg, NULL);
        }
        return ok;
    }
#ifdef __ANDROID__
    /* Opened with a ROM (a frontend's launch): it, when none is kept yet, instead of the picker. The read access
     * the URI gives lasts as long as the activity: the ROM is copied to rom/ below. */
    char view[1024];
    if (!ok && android_view_rom(view, sizeof view)) {
        rt_log("rom: opened with %s", view);
        ok = rt_load_rom(view);
    }
#endif
    for (;;) {
        if (!ok && !pick_rom()) return 0;
        sha1_hex(rt_rom.data, rt_rom.size, rom_sha);
        int known = 0;
        for (size_t i = 0; i < SDL_arraysize(ROM_SHA1); i++) known |= !strcmp(rom_sha, ROM_SHA1[i]);
        if (known) break;
        rt_log("rom: SHA-1 %s is not a known dump (game code %s)", rom_sha, rt_rom.code);
        const char *const wrong[] = {ui_text("This is not the right ROM"),
                                     ui_text("Egg of Time needs Chrono Trigger for the DS"),
                                     ui_text("(USA, Europe or Japan), an unmodified dump.")};
        if (!ask_rom(wrong, 3)) return 0;
        ok = 0;
    }
    /* Keep a copy in rom/ in the data folder, so it is found next time and the saves stay beside it. */
    char kept[1024], dir[1024];
    data_path(kept, sizeof kept, DEFAULT_ROM);
    if (strcmp(rt_rom.path, kept) != 0) {
        data_path(dir, sizeof dir, "rom");
        SDL_CreateDirectory(dir);
        if (SDL_SaveFile(kept, rt_rom.data, rt_rom.size)) {
            free(rt_rom.data);
            if (!rt_load_rom(kept)) return 0;
        } else {
            rt_log("rom: cannot copy to %s: %s", kept, SDL_GetError());
        }
    }
    return 1;
}

/* ---- building ---- */

enum { MAX_JOBS = 64 };

static struct {
    SDL_Mutex *lock;
    SDL_IOStream *log;
    SDL_Process *running[MAX_JOBS]; /* to stop them when the player quits */
#ifdef __ANDROID__
    pid_t pids[MAX_JOBS];           /* Android's: SDL has no processes there (run) */
#endif
    const char *step;               /* shown on screen (under lock) */
    char **sources;                 /* game/build/gen/<name>.c */
    int source_count;
    SDL_AtomicInt next, compiled, failed, cancel, done;
    char rom[1024];
    char python[1024], cc[1024]; /* the tools that translate and compile the game's code */
    int zig;                      /* cc is the kit's Zig: "zig cc", for glibc on x86-64 (or macOS) */
} b;

/* The compiler's command line up to its own arguments, in args; returns how many. */
static int cc_command(const char **args) {
    int k = 0;
    args[k++] = b.cc;
    if (b.zig) { /* -g0: zig adds debug info otherwise */
        args[k++] = "cc", args[k++] = "-target", args[k++] = ZIG_TARGET, args[k++] = "-g0";
    }
    return k;
}

/* Finds the tools: the kit's on Windows, the system's on Linux; 0 (and tells the player) if one is missing. */
static int find_tools(void) {
#ifdef __ANDROID__
    /* libtcc.so, beside libmain.so (this library) in the APK's native library folder: the one place Android lets an
     * app run a program from. */
    Dl_info info;
    if (!dladdr((void *)find_tools, &info) || !info.dli_fname) return 0;
    snprintf(b.cc, sizeof b.cc, "%s", info.dli_fname);
    char *slash = strrchr(b.cc, '/');
    snprintf(slash ? slash + 1 : b.cc, sizeof b.cc - (size_t)(slash ? slash + 1 - b.cc : 0), "libtcc.so");
    return 1;
#elif defined(_WIN32)
    kit_path(b.python, sizeof b.python, "kit/python/python.exe");
    kit_path(b.cc, sizeof b.cc, "kit/llvm/bin/clang.exe");
    return 1;
#else
    kit_path(b.cc, sizeof b.cc, "kit/zig/zig");
    b.zig = access(b.cc, X_OK) == 0;
    if (b.zig) {
        /* Its caches in the build folder, deleted with it (the kit can be read-only: the AppImage). */
        char cache[1024];
        data_path(cache, sizeof cache, "game/build/zig-cache");
        SDL_Environment *env = SDL_GetEnvironment();
        SDL_SetEnvironmentVariable(env, "ZIG_GLOBAL_CACHE_DIR", cache, true);
        SDL_SetEnvironmentVariable(env, "ZIG_LOCAL_CACHE_DIR", cache, true);
    }
    /* The macOS release bundles Python too (macOS has none of its own). */
    kit_path(b.python, sizeof b.python, "kit/python/bin/python3");
    int kit_python = access(b.python, X_OK) == 0;
    static const char *const pythons[] = {"python3", NULL}, *const compilers[] = {"cc", "clang", "gcc", NULL};
    const char *const *want[2] = {pythons, compilers};
    char *found[2] = {b.python, b.cc};
    const char *dirs = getenv("PATH");
    for (int t = kit_python; t < 2 - b.zig; t++) {
        found[t][0] = 0;
        for (int i = 0; want[t][i] && !found[t][0]; i++) {
            for (const char *d = dirs ? dirs : "/usr/bin"; *d && !found[t][0]; d += strcspn(d, ":"), d += *d == ':') {
                int n = (int)strcspn(d, ":");
                snprintf(found[t], 1024, "%.*s/%s", n, d, want[t][i]);
                if (!n || access(found[t], X_OK)) found[t][0] = 0;
            }
        }
    }
    if (b.python[0] && b.cc[0]) return 1;
    static const char *const missing[] = {"Python 3 and a C compiler are needed",
                                          "The first start builds the game with them.",
                                          "Debian/Ubuntu: sudo apt install python3 build-essential",
                                          "Fedora: sudo dnf install python3 gcc", "Arch: sudo pacman -S python gcc",
                                          "Press a key to quit."};
    static const char *const no_python[] = {"Python 3 is needed", "The first start builds the game with it.",
                                            "Debian/Ubuntu: sudo apt install python3", "Fedora: sudo dnf install python3",
                                            "Arch: sudo pacman -S python", "Press a key to quit."};
    rt_log("build: %s not found in PATH", b.python[0] ? "cc, clang or gcc" : "python3");
    wait_key(b.zig ? no_python : missing, 6);
    return 0;
#endif
}

static void log_text(const char *s, size_t n) {
    SDL_LockMutex(b.lock);
    if (b.log) SDL_WriteIO(b.log, s, n);
    SDL_UnlockMutex(b.lock);
}

/* Runs a tool to its end, its output going to the log; its exit code (-1 if it could not start). */
static int run(const char *const *args, int slot) {
    char line[2048];
    int n = snprintf(line, sizeof line, ">");
    for (int i = 0; args[i] && n < (int)sizeof line - 1; i++) n += snprintf(line + n, sizeof line - n, " %s", args[i]);
    snprintf(line + SDL_min(n, (int)sizeof line - 2), 2, "\n");
    log_text(line, strlen(line));
    if (SDL_GetAtomicInt(&b.cancel)) return -1;
#ifdef __ANDROID__
    /* SDL's processes are not supported on Android: fork and exec, the output read through a pipe. Between the fork
     * and the exec the child calls only what is safe in a copy of a threaded process. */
    int fd[2];
    if (pipe(fd)) return -1;
    int null_fd = open("/dev/null", O_RDONLY);
    pid_t pid = fork();
    if (pid == 0) {
        if (null_fd >= 0) dup2(null_fd, 0);
        dup2(fd[1], 1), dup2(fd[1], 2);
        close(fd[0]), close(fd[1]);
        execv(args[0], (char *const *)args);
        _exit(127);
    }
    close(fd[1]);
    if (null_fd >= 0) close(null_fd);
    if (pid < 0) {
        close(fd[0]);
        n = snprintf(line, sizeof line, "cannot start %s\n", args[0]);
        log_text(line, (size_t)n);
        return -1;
    }
    SDL_LockMutex(b.lock);
    b.pids[slot] = pid;
    SDL_UnlockMutex(b.lock);
    char buf[4096];
    for (ssize_t got; (got = read(fd[0], buf, sizeof buf)) != 0;)
        if (got > 0) log_text(buf, (size_t)got);
        else if (errno != EINTR) break;
    close(fd[0]);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    SDL_LockMutex(b.lock);
    b.pids[slot] = 0;
    SDL_UnlockMutex(b.lock);
    int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#else
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)args);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
    SDL_Process *p = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if (!p) {
        n = snprintf(line, sizeof line, "cannot start %s: %s\n", args[0], SDL_GetError());
        log_text(line, (size_t)n);
        return -1;
    }
    SDL_LockMutex(b.lock);
    b.running[slot] = p;
    SDL_UnlockMutex(b.lock);
    size_t size = 0;
    int code = -1;
    void *out = SDL_ReadProcess(p, &size, &code);
    if (out) log_text(out, size), SDL_free(out);
    SDL_LockMutex(b.lock);
    b.running[slot] = NULL;
    SDL_UnlockMutex(b.lock);
    SDL_DestroyProcess(p);
#endif
    if (code) {
        n = snprintf(line, sizeof line, "exit code %d\n", code);
        log_text(line, (size_t)n);
    }
    return code;
}

static void set_step(const char *s) {
    SDL_LockMutex(b.lock);
    b.step = s;
    SDL_UnlockMutex(b.lock);
}

/* One compiler process at a time per worker, until the sources run out. */
static int SDLCALL compile_worker(void *slot_ptr) {
    int slot = (int)(intptr_t)slot_ptr;
    char inc[1024], gen[1024], src[1024], obj[1024];
    kit_path(inc, sizeof inc, "kit/include");
    game_path(gen, sizeof gen, "game/build/gen");
    for (int i; !SDL_GetAtomicInt(&b.failed) && (i = SDL_AddAtomicInt(&b.next, 1)) < b.source_count;) {
        snprintf(src, sizeof src, "%s/%s", gen, b.sources[i]);
        game_path(obj, sizeof obj, "game/build/obj/");
        snprintf(obj + strlen(obj), sizeof obj - strlen(obj), "%.*s.o", (int)strlen(b.sources[i]) - 2, b.sources[i]);
        /* The flags of the developer build's game library (CMakeLists.txt), without debug info. */
        const char *args[32];
        int k = cc_command(args);
#ifdef __ANDROID__ /* TinyCC: no optimiser, wraps signed overflow anyway; only the kit's headers */
        static const char *const flags[] = {"-nostdinc", "-w", "-fPIC", "-DNDEBUG", "-DEGG_SINGLE_SCREEN=1", "-DRT_GAME_LIB",
                                            NULL};
#else
        static const char *const flags[] = {"-std=c11", "-O1", "-w", "-fwrapv", "-DNDEBUG", "-DEGG_SINGLE_SCREEN=1",
                                            "-DRT_GAME_LIB",
#ifndef _WIN32
                                            "-fPIC",
#endif
                                            NULL};
#endif
        for (int f = 0; flags[f]; f++) args[k++] = flags[f];
        /* zig cc makes any -O clang's -O2, which took 757 s here against 152 s for -O1 (8 threads) */
        if (b.zig) args[k++] = "-Xclang", args[k++] = "-O1";
        args[k++] = "-I", args[k++] = inc, args[k++] = "-I", args[k++] = gen;
        args[k++] = "-c", args[k++] = src, args[k++] = "-o", args[k++] = obj, args[k] = NULL;
        if (run(args, slot)) SDL_SetAtomicInt(&b.failed, 1);
        else SDL_AddAtomicInt(&b.compiled, 1);
    }
    return 0;
}

static void remove_tree(const char *dir);

static SDL_EnumerationResult SDLCALL remove_entry(void *user, const char *dir, const char *name) {
    (void)user;
    char p[1024];
    SDL_PathInfo info;
    snprintf(p, sizeof p, "%s%s", dir, name);
    if (SDL_GetPathInfo(p, &info) && info.type == SDL_PATHTYPE_DIRECTORY) remove_tree(p);
    else SDL_RemovePath(p);
    return SDL_ENUM_CONTINUE;
}

static void remove_tree(const char *dir) {
    SDL_EnumerateDirectory(dir, remove_entry, NULL);
    SDL_RemovePath(dir);
}

/* The whole build (its own thread); sets b.failed or writes the library. */
static int SDLCALL build_thread(void *unused) {
    (void)unused;
    char dsd[1024], recomp[1024], kit[1024], work[1024], extract[1024], gen[1024], obj[1024];
    kit_path(dsd, sizeof dsd, "kit/dsd/dsd" EXE);
    kit_path(recomp, sizeof recomp, "kit/recomp/recomp.py");
    kit_path(kit, sizeof kit, "kit");
    game_path(work, sizeof work, "game/build");
    game_path(extract, sizeof extract, "game/build/extract");
    game_path(gen, sizeof gen, "game/build/gen");
    game_path(obj, sizeof obj, "game/build/obj");
    remove_tree(work);
    SDL_CreateDirectory(obj);

#ifdef __ANDROID__ /* dsd and recomp.py's C copies, in this process, from the ROM in memory (translations applied) */
    (void)dsd, (void)recomp, (void)extract;
    set_step("Reading the game from the ROM");
    RomImage img;
    char why[600], line[700];
    int n;
    if (!rom_extract(rt_rom.data, rt_rom.size, &img, why, sizeof why)) {
        n = snprintf(line, sizeof line, "reading the ROM: %s\n", why);
        log_text(line, (size_t)n);
        goto fail;
    }
    set_step("Translating the game's code to C");
    char recomp_dir[1024];
    kit_path(recomp_dir, sizeof recomp_dir, "kit/recomp");
    Uint64 t0 = SDL_GetTicks();
    int translated = recomp_generate(&img, kit, recomp_dir, rt_rom.code, gen, why, sizeof why);
    rom_image_free(&img);
    n = translated ? snprintf(line, sizeof line, "translated in %u ms\n", (unsigned)(SDL_GetTicks() - t0))
                   : snprintf(line, sizeof line, "translating: %s\n", why);
    log_text(line, (size_t)n);
    if (!translated) goto fail;
#else
    set_step("Reading the game from the ROM");
    const char *ex[] = {dsd, "rom", "extract", "--rom", b.rom, "--output-path", extract, NULL};
    if (run(ex, 0)) goto fail;
    set_step("Translating the game's code to C");
    const char *rc[] = {b.python, "-I", recomp, kit, gen, "--no-comments", "--extract", extract,
                        "--region", rt_rom.code, NULL};
    if (run(rc, 0)) goto fail;
#endif

    set_step("Compiling the game");
    b.sources = SDL_GlobDirectory(gen, "*.c", 0, &b.source_count);
    if (!b.sources || !b.source_count) goto fail;
    int jobs = SDL_clamp(SDL_GetNumLogicalCPUCores(), 1, MAX_JOBS);
    SDL_Thread *workers[MAX_JOBS];
    for (int i = 0; i < jobs; i++) workers[i] = SDL_CreateThread(compile_worker, "compile", (void *)(intptr_t)i);
    for (int i = 0; i < jobs; i++) SDL_WaitThread(workers[i], NULL);
    if (SDL_GetAtomicInt(&b.failed)) goto fail;

    set_step("Linking the game");
    char lib[1024];
    game_path(lib, sizeof lib, GAME_LIBRARY);
    const char **link = SDL_calloc((size_t)b.source_count + 16, sizeof *link);
    char (*objs)[1024] = SDL_calloc((size_t)b.source_count, sizeof *objs);
    int k = cc_command(link);
    link[k++] = "-shared", link[k++] = "-o", link[k++] = lib;
    if (b.zig) link[k++] = "-nostdlib"; /* no glibc stubs to build: the executable has it all */
#ifdef __APPLE__
    link[k++] = "-Wl,-undefined,dynamic_lookup"; /* the runtime's symbols, from the executable once loaded */
#endif
    for (int i = 0; i < b.source_count; i++) {
        snprintf(objs[i], sizeof objs[i], "%s/%.*s.o", obj, (int)strlen(b.sources[i]) - 2, b.sources[i]);
        link[k++] = objs[i];
    }
#ifdef _WIN32
    char implib[1024];
    kit_path(implib, sizeof implib, "kit/lib/libeggoftime.a");
    link[k++] = implib;
#endif
#ifdef __ANDROID__ /* TinyCC's runtime library for this ABI; the runtime's symbols come at load time (elf_load) */
    char tcc1[1024];
#ifdef __aarch64__
    kit_path(tcc1, sizeof tcc1, "kit/lib/arm64-v8a/libtcc1.a");
#else
    kit_path(tcc1, sizeof tcc1, "kit/lib/armeabi-v7a/libtcc1.a");
#endif
    link[k++] = "-nostdlib", link[k++] = tcc1;
#endif
    int linked = run(link, 0) == 0;
    SDL_free(link), SDL_free(objs);
    if (!linked) goto fail;
    remove_tree(work);
    SDL_SetAtomicInt(&b.done, 1);
    return 0;
fail:
    SDL_SetAtomicInt(&b.failed, 1);
    SDL_SetAtomicInt(&b.done, 1);
    return 0;
}

/* Builds the game library with a progress screen; 1 when built, 0 if it failed (told) or the player quit. */
static int build(const char *log_path, const char *rom_path) {
    memset(&b, 0, sizeof b);
    if (!find_tools()) return 0;
    b.lock = SDL_CreateMutex();
    char game_dir[1024];
    data_path(game_dir, sizeof game_dir, "game");
    SDL_CreateDirectory(game_dir);
    game_path(game_dir, sizeof game_dir, "game");
    SDL_CreateDirectory(game_dir);
    b.log = SDL_IOFromFile(log_path, "w");
    Uint64 start = SDL_GetTicks();
    snprintf(b.rom, sizeof b.rom, "%s", rom_path);
    SDL_Thread *t = SDL_CreateThread(build_thread, "build", NULL);
    int quit = 0;
    mm_font_load(); /* the ROM is read by now */
    while (!SDL_GetAtomicInt(&b.done)) {
        if (!quit && !pump(NULL)) { /* stop the tools, then leave */
            quit = 1;
            SDL_SetAtomicInt(&b.cancel, 1), SDL_SetAtomicInt(&b.failed, 1);
            SDL_LockMutex(b.lock);
            for (int i = 0; i < MAX_JOBS; i++) if (b.running[i]) SDL_KillProcess(b.running[i], true);
#ifdef __ANDROID__
            for (int i = 0; i < MAX_JOBS; i++) if (b.pids[i] > 0) kill(b.pids[i], SIGKILL);
#endif
            SDL_UnlockMutex(b.lock);
        }
        SDL_LockMutex(b.lock);
        const char *step = b.step ? b.step : "";
        SDL_UnlockMutex(b.lock);
        char count[64] = "";
        float progress = 0.05f;
        if (b.source_count) {
            snprintf(count, sizeof count, "%d / %d", SDL_GetAtomicInt(&b.compiled), b.source_count);
            progress = 0.15f + 0.8f * (float)SDL_GetAtomicInt(&b.compiled) / (float)b.source_count;
        }
        const char *lines[] = {"Building Egg of Time from your ROM", "(first start only; this takes a few minutes)", "",
                               step, count};
        show(lines, 5, progress);
        SDL_Delay(33);
    }
    SDL_WaitThread(t, NULL);
    mm_font_drop();
    char line[128];
    int n = snprintf(line, sizeof line, "build %s after %u s\n", SDL_GetAtomicInt(&b.failed) ? "failed" : "done",
                     (unsigned)((SDL_GetTicks() - start) / 1000));
    log_text(line, (size_t)n);
    rt_log("%.*s", n - 1, line);
    SDL_CloseIO(b.log);
    if (b.sources) SDL_free(b.sources);
    SDL_DestroyMutex(b.lock);
    if (quit) return 0;
    if (SDL_GetAtomicInt(&b.failed)) {
        char msg[1400];
        snprintf(msg, sizeof msg, "Building the game failed.\nThe details are in %s", log_path);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Egg of Time", msg, NULL);
        return 0;
    }
    return 1;
}

/* ---- entry ---- */

#ifdef __ANDROID__
/* The kit comes in the APK's assets, buildkit/ (android/build_apk.py: buildkit/files.txt lists them). TinyCC reads
 * files, so it is copied to internal storage, kit/, again whenever the APK's kit.id differs from the copy's (kit.id
 * written last). The names differ because SDL opens a relative path in internal storage first, the assets after.
 * Returns the kit's id, or NULL (told) if it cannot. */
static char *android_kit(void) {
    char *id = SDL_LoadFile("buildkit/kit.id", NULL), path[1024];
    if (!id) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Egg of Time", "This APK has no build kit.", NULL);
        return NULL;
    }
    kit_path(path, sizeof path, "kit/kit.id");
    char *have = SDL_LoadFile(path, NULL);
    int same = have && !strcmp(have, id);
    SDL_free(have);
    if (same) return id;
    char dir[1024];
    kit_path(dir, sizeof dir, "kit");
    remove_tree(dir);
    char *list = SDL_LoadFile("buildkit/files.txt", NULL);
    int ok = list != NULL;
    for (char *rel = list, *next; ok && rel && *rel; rel = next) {
        next = rel + strcspn(rel, "\n");
        if (*next) *next++ = 0;
        if (!*rel) continue;
        char asset[1024], out[1024];
        snprintf(asset, sizeof asset, "buildkit/%s", rel);
        kit_path(out, sizeof out, asset + 5); /* kit/<rel> */
        char *slash = strrchr(out, '/');
        if (slash) {
            *slash = 0;
            SDL_CreateDirectory(out);
            *slash = '/';
        }
        size_t size = 0;
        void *data = SDL_LoadFile(asset, &size);
        ok = data && SDL_SaveFile(out, data, size);
        SDL_free(data);
        if (!ok) rt_log("kit: cannot copy %s: %s", asset, SDL_GetError());
    }
    SDL_free(list);
    if (ok) ok = SDL_SaveFile(path, id, strlen(id));
    if (!ok) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Egg of Time", "Cannot unpack the build kit.", NULL);
        SDL_free(id);
        return NULL;
    }
    return id;
}
#endif

int game_build_prepare(const char *rom_arg) {
    char kit_id_path[1024], lib[1024], id_path[1024], log_path[1024];
    kit_path(kit_id_path, sizeof kit_id_path, "kit/kit.id");
    game_path(lib, sizeof lib, GAME_LIBRARY);
    game_path(id_path, sizeof id_path, "game/build.id");
    data_path(log_path, sizeof log_path, "game/build.log");
#ifdef __ANDROID__
    (void)kit_id_path;
    char *kit_id = android_kit(); /* the phone always builds the game: a release */
    if (!kit_id) return 0;
#else
    size_t kit_len = 0;
    char *kit_id = SDL_LoadFile(kit_id_path, &kit_len); /* a release: the kit's id */
#endif
    if (!load_rom(rom_arg, kit_id != NULL)) {
        SDL_free(kit_id);
        return 0;
    }
    if (kit_id) {
        /* Translation mods patch the verified ROM in memory; rom/CT.nds stays the unmodified dump. */
        char err[700];
        int translated = translation_apply(err, sizeof err);
        if (translated < 0) {
            SDL_free(kit_id);
            char msg[1600];
            snprintf(msg, sizeof msg, "A translation patch in mods/translation could not be applied.\n\n%s", err);
            fprintf(stderr, "%s\n", msg);
            rt_log("translation: %s", err);
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Egg of Time", msg, NULL);
            return 0;
        }
        char patched_sha[41];
        if (translated) sha1_hex(rt_rom.data, rt_rom.size, patched_sha);
        char want[256];
        if (translated && strcmp(patched_sha, rom_sha) != 0)
            snprintf(want, sizeof want, "%.*s\n%s\n%s\n", (int)strcspn(kit_id, "\r\n"), kit_id, rom_sha, patched_sha);
        else
            snprintf(want, sizeof want, "%.*s\n%s\n", (int)strcspn(kit_id, "\r\n"), kit_id, rom_sha);
        SDL_free(kit_id);
        char *have = SDL_LoadFile(id_path, NULL);
        SDL_PathInfo info;
        int current = have && !strcmp(have, want) && SDL_GetPathInfo(lib, &info);
        SDL_free(have);
        if (!current) {
            SDL_RemovePath(id_path);
            /* dsd reads the ROM from a file: write the patched copy next to the build and delete it afterwards. */
            char patched_file[1024] = "";
            const char *rom_file = rt_rom.path;
#ifndef __ANDROID__ /* the phone reads the patched ROM in memory */
            if (translated) {
                char game_dir[1024];
                data_path(game_dir, sizeof game_dir, "game");
                SDL_CreateDirectory(game_dir);
                data_path(patched_file, sizeof patched_file, "game/translation.nds");
                if (!SDL_SaveFile(patched_file, rt_rom.data, rt_rom.size)) {
                    char msg[1400];
                    snprintf(msg, sizeof msg, "Cannot write %s: %s", patched_file, SDL_GetError());
                    fprintf(stderr, "%s\n", msg);
                    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Egg of Time", msg, NULL);
                    return 0;
                }
                rom_file = patched_file;
            }
#endif
            int built = build(log_path, rom_file);
            if (patched_file[0]) SDL_RemovePath(patched_file);
            if (!built) return 0;
            SDL_SaveFile(id_path, want, strlen(want));
        }
    }
    const char *error = NULL;
    if (!rt_game_load(lib, &error)) {
        char msg[1400];
        snprintf(msg, sizeof msg, "Cannot load the game code (%s):\n%s", lib, error);
        fprintf(stderr, "%s\n", msg);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Egg of Time", msg, NULL);
        return 0;
    }
    return 1;
}
