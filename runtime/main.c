/* Host entry point: SDL3 window, input and presentation; the game runs on its own thread. */
#ifndef _WIN32
#define _GNU_SOURCE   /* fileno */
#endif
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#define fileno _fileno
#endif

#include "attract.h"
#include "auto_battle.h"
#include "battle_list.h"
#include "game_list.h"
#include "battle_ui.h"
#include "cheevos.h"
#include "controls.h"
#include "crash.h"
#include "android_files.h"
#include "display.h"
#include "game_build.h"
#include "mm_ages.h"
#include "mm_arena_battle.h"
#include "mm_battle.h"
#include "mm_dialog.h"
#include "mm_touch.h"
#include "mm_draw.h"
#include "mm_hint.h"
#include "modern_menu.h"
#include "movie.h"
#include "local_achievements.h"
#include "button_art.h"
#include "gfx_mod.h"
#include "resume.h"
#include "rt.h"
#include "strips.h"
#include "single_screen.h"
#include "sound.h"
#include "steam_music.h"
#include "steam_presence.h"
#include "steam_text.h"
#include "system_menu.h"
#include "touch_menu.h"
#include "ui_text.h"
#include "video.h"
#include "vpad.h"
#include "second_display.h"

static SDL_AtomicInt game_finished;

void rt_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    SDL_LogMessageV(SDL_LOG_CATEGORY_APPLICATION, SDL_LOG_PRIORITY_INFO, fmt, ap);
    va_end(ap);
}

static char install_dir[1024], data_dir[1024];

/* The AppImage's (or macOS app's, or Android's) data folder starts with the mod folders and their readme files, so
 * the player finds where mods go. Android's come from the APK's assets (modreadme/, a relative path: SDL reads
 * assets). */
static void make_mod_folders(void) {
    static const char *const mods[] = {"cutscenes", "music", "translation", "shaders", "graphics", "sounds"};
    for (size_t i = 0; i < SDL_arraysize(mods); i++) {
        char from[1024], to[1024];
        snprintf(to, sizeof to, "%smods/%s", data_dir, mods[i]);
        SDL_CreateDirectory(to);
        snprintf(to, sizeof to, "%smods/%s/readme.txt", data_dir, mods[i]);
#ifdef __ANDROID__
        snprintf(from, sizeof from, "modreadme/%s/readme.txt", mods[i]);
#else
        snprintf(from, sizeof from, "%smods/%s/readme.txt", install_dir, mods[i]);
#endif
        SDL_PathInfo info;
        size_t size = 0;
        void *text = SDL_GetPathInfo(to, &info) ? NULL : SDL_LoadFile(from, &size);
        if (text) SDL_SaveFile(to, text, size);
        SDL_free(text);
    }
#ifdef __ANDROID__
    char steam[1024];
    snprintf(steam, sizeof steam, "%ssteam", data_dir); /* where the Steam copy's files may go (steam_edges.c) */
    SDL_CreateDirectory(steam);
#endif
}

#ifdef __ANDROID__
/* Android: the data folder is the shared EggOfTime folder when the app may use it, else the app's external files
 * folder (Android/data/<package>/files) (android_files.c). Its egg_env.txt, if any, sets environment variables
 * (NAME=value lines): the EGG_* test switches, which an app has no other way to receive. */
static void find_dirs(void) {
    android_files_find(data_dir, sizeof data_dir);
    snprintf(install_dir, sizeof install_dir, "%s", data_dir);
    make_mod_folders();
    char path[1100];
    snprintf(path, sizeof path, "%segg_env.txt", data_dir);
    char *text = SDL_LoadFile(path, NULL);
    for (char *line = text, *next; line && *line; line = next) {
        next = line + strcspn(line, "\r\n");
        if (*next) *next++ = 0;
        while (*next == '\r' || *next == '\n') next++;
        char *eq = strchr(line, '=');
        if (eq && line[0] != '#') { /* getenv and SDL_getenv both see it */
            *eq = 0;
            SDL_setenv_unsafe(line, eq + 1, 1);
            SDL_SetEnvironmentVariable(SDL_GetEnvironment(), line, eq + 1, true);
        }
    }
    SDL_free(text);
}
#else
static void find_dirs(void) {
    const char *base = SDL_GetBasePath();
    snprintf(install_dir, sizeof install_dir, "%s", base ? base : "");
    snprintf(data_dir, sizeof data_dir, "%s", install_dir);
#ifdef __APPLE__
    /* A macOS app bundle (its Resources folder is the install folder) must stay unchanged: its signature covers it. */
    if (!strstr(install_dir, ".app/Contents/")) return;
#else
    /* An AppImage runs mounted at $APPDIR (read-only); APPDIR alone could be inherited from another AppImage. */
    const char *appdir = getenv("APPDIR");
    size_t n = appdir ? strlen(appdir) : 0;
    if (!n || strncmp(install_dir, appdir, n) != 0 || (install_dir[n] != '/' && install_dir[n] != 0)) return;
#endif
    char *pref = SDL_GetPrefPath("", "EggOfTime");
    if (!pref) {
        rt_log("no data folder: %s", SDL_GetError());
        return;
    }
    snprintf(data_dir, sizeof data_dir, "%s", pref);
    SDL_free(pref);
    make_mod_folders();
}
#endif

const char *rt_install_dir(void) {
    if (!install_dir[0]) find_dirs();
    return install_dir;
}

const char *rt_data_dir(void) {
    if (!install_dir[0]) find_dirs();
    return data_dir;
}

/* The log also goes to eggoftime.log in the data folder, new each start: a program started from a desktop or
 * file manager has no terminal to show stderr. */
static FILE *log_file;
static SDL_LogOutputFunction default_log_output;
static void *default_log_userdata;

static void SDLCALL log_output(void *userdata, int category, SDL_LogPriority priority, const char *message) {
    (void)userdata;
    default_log_output(default_log_userdata, category, priority, message);
    static const char *const prefix[SDL_LOG_PRIORITY_COUNT] = {
        [SDL_LOG_PRIORITY_TRACE] = "TRACE: ", [SDL_LOG_PRIORITY_VERBOSE] = "VERBOSE: ", [SDL_LOG_PRIORITY_DEBUG] = "DEBUG: ",
        [SDL_LOG_PRIORITY_WARN] = "WARN: ", [SDL_LOG_PRIORITY_ERROR] = "ERROR: ", [SDL_LOG_PRIORITY_CRITICAL] = "CRITICAL: ",
    };
    char line[4096];
    snprintf(line, sizeof line, "%s%s\n", priority > 0 && priority < SDL_LOG_PRIORITY_COUNT && prefix[priority] ? prefix[priority] : "", message);
    fputs(line, log_file); /* one call per line: stdio locks the stream, so threads' lines do not interleave */
    fflush(log_file);
}

static void open_log(void) {
    char path[1100];
    snprintf(path, sizeof path, "%seggoftime.log", rt_data_dir());
    log_file = fopen(path, "w");
    if (log_file) {
        if (!default_log_output) SDL_GetLogOutputFunction(&default_log_output, &default_log_userdata);
        SDL_SetLogOutputFunction(log_output, NULL);
        crash_log_to(fileno(log_file));
    } else {
        rt_log("cannot write %s", path);
    }
#ifdef __ANDROID__
    rt_log("data folder: %s", rt_data_dir());
    android_files_log();
#else
    if (strcmp(rt_data_dir(), rt_install_dir()) != 0) rt_log("data folder: %s", rt_data_dir());
#endif
}

#ifdef __ANDROID__
void rt_set_data_dir(const char *dir) {
    snprintf(data_dir, sizeof data_dir, "%s", dir);
    snprintf(install_dir, sizeof install_dir, "%s", data_dir);
    make_mod_folders();
    if (default_log_output) SDL_SetLogOutputFunction(default_log_output, default_log_userdata);
    crash_log_to(-1);
    if (log_file) fclose(log_file), log_file = NULL;
    open_log();
}
#endif

_Noreturn void rt_fatal(CPU *cpu, const char *fmt, ...) {
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "fatal: %s", msg);
    if (cpu) {
        for (int i = 0; i < 16; i += 4) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "  r%-2d=%08x r%-2d=%08x r%-2d=%08x r%-2d=%08x", i, cpu->r[i],
                         i + 1, cpu->r[i + 1], i + 2, cpu->r[i + 2], i + 3, cpu->r[i + 3]);
        }
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "  call depth %u, innermost return 0x%08x", cpu->ret_depth,
                     cpu->ret_depth ? cpu->ret_stack[cpu->ret_depth - 1] : 0);
        for (uint32_t i = 0; i < cpu->ret_depth; i++) { /* the outermost and innermost returns */
            if (i == 12 && cpu->ret_depth > 24) i = cpu->ret_depth - 12;
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "  return %4u: 0x%08x", i, cpu->ret_stack[i]);
        }
    }
    /* EGG_DUMP_RAM=<file>: also dump main RAM (<file>) and ITCM (<file>.itcm) at a fatal error. */
    const char *dump = getenv("EGG_DUMP_RAM");
    if (dump) {
        char path[1024];
        FILE *f = fopen(dump, "wb");
        if (f) { fwrite(rt_main_ram, 1, RT_MAIN_RAM_SIZE, f); fclose(f); }
        snprintf(path, sizeof path, "%s.itcm", dump);
        f = fopen(path, "wb");
        if (f) { fwrite(rt_itcm, 1, RT_ITCM_SIZE, f); fclose(f); }
    }
    fflush(stderr);
    exit(1);
}

/* RetroAchievements logged in or logging in: Egg of Time's own achievements wait meanwhile. */
static int ra_active(void) { return cheevos_state() != CHEEVOS_LOGGED_OUT; }

/* On a CPU of several core types, keeps the calling thread on the fastest (Windows). Windows ran the game thread on
 * the efficiency cores for minutes at a time, at random and until Egg of Time quit (a state load kept it there): it
 * sleeps between its lines and frames and passes for light work. On a Core Ultra 7 258V on battery, drawing the
 * lines left the game too little time on its low-power cores, the game at 40-50 frames a second, 60 on the
 * performance cores. Opting out of power throttling and preferring those cores (CPU sets) left it there all the
 * same: only an affinity does. */
static void keep_on_fast_cores(void) {
#ifdef _WIN32
    typedef BOOL(WINAPI * GetSets)(PSYSTEM_CPU_SET_INFORMATION, ULONG, PULONG, HANDLE, ULONG);
    HMODULE k = GetModuleHandleW(L"kernel32.dll");
    GetSets get_sets = k ? (GetSets)(void (*)(void))GetProcAddress(k, "GetSystemCpuSetInformation") : NULL; /* Windows 10 */
    ULONG len = 0;
    if (!get_sets) return;
    get_sets(NULL, 0, &len, GetCurrentProcess(), 0);
    uint8_t *buf = len ? malloc(len) : NULL;
    if (!buf || !get_sets((PSYSTEM_CPU_SET_INFORMATION)buf, len, &len, GetCurrentProcess(), 0)) {
        free(buf);
        return;
    }
    int lo = 255, hi = 0;
    DWORD_PTR mask = 0;
    for (int pass = 0; pass < 2; pass++) {
        for (ULONG at = 0; at < len;) {
            const SYSTEM_CPU_SET_INFORMATION *c = (const SYSTEM_CPU_SET_INFORMATION *)(buf + at);
            at += c->Size;
            if (c->Type != CpuSetInformation) continue;
            int cls = c->CpuSet.EfficiencyClass;
            if (!pass) lo = SDL_min(lo, cls), hi = SDL_max(hi, cls);
            else if (cls == hi && c->CpuSet.Group == 0 && c->CpuSet.LogicalProcessorIndex < sizeof mask * 8)
                mask |= (DWORD_PTR)1 << c->CpuSet.LogicalProcessorIndex;
        }
    }
    free(buf);
    if (lo < hi && mask && SetThreadAffinityMask(GetCurrentThread(), mask))
        rt_log("cores: the game thread on the fastest ones (%llx)", (unsigned long long)mask);
#endif
}

/* The game thread ahead of the other programs' (Windows), and the process never slowed to save power. Put aside for a
 * few ms, it finished a frame late and now and then missed the game's VBlank, a step of the walk lost: a stutter on
 * the world map, on battery (11 steps in 180 there; 1 with both, and up to 11 still with the priority alone). */
static void keep_ahead(void) {
#ifdef _WIN32
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH);
    typedef BOOL(WINAPI * SetInfo)(HANDLE, int, void *, DWORD);
    HMODULE k = GetModuleHandleW(L"kernel32.dll");
    SetInfo set = k ? (SetInfo)(void (*)(void))GetProcAddress(k, "SetProcessInformation") : NULL; /* Windows 8 */
    struct { ULONG version, control, state; } never = {1, 1 | 4, 0}; /* execution speed, ignored timer resolution: off */
    if (set) set(GetCurrentProcess(), 4 /* ProcessPowerThrottling, Windows 10 */, &never, sizeof never);
#endif
}

static int SDLCALL game_thread(void *arg) {
    crash_game_thread();
    (void)arg;
    keep_on_fast_cores();
    keep_ahead();
    rt_threads_run(rt_boot);
    SDL_SetAtomicInt(&game_finished, 1);
    return 0;
}

/* ---- input ---- */

/* System Settings, anywhere; in the attract mode, once it is over and the title is back. */
static int settings_after;
static void settings_key(void) {
    if (attract_running()) attract_leave(), settings_after = 1;
    else sysmenu_f1();
}

/* EGG_AUTOKEYS="<ms>:<KEY>:<ms>,...": press keys at fixed times after start (automated tests).
 * KEY TOUCH taps the bottom screen at EGG_TOUCH_POS="x,y" (default: the centre), or with the main screen shown
 * alone in single screen mode that point of the main screen (as a finger would); SAVESTATE / LOADSTATE
 * act like F5 / F7, REBOOT like confirming a restart (System Settings, Language), LAYOUT / SWAP / FILTER like
 * F2 / F3 / F4, MENU like F1, ESC like holding Exit game, FF like holding Left Shift (fast forward). */
#define AUTO_TOUCH (1u << 31)
#define AUTO_SAVE (1u << 30)
#define AUTO_LOAD (1u << 29)
#define AUTO_LAYOUT (1u << 28)
#define AUTO_SWAP (1u << 27)
#define AUTO_FILTER (1u << 26)
#define AUTO_ESC (1u << 25)
#define AUTO_REBOOT (1u << 24)
#define AUTO_FF (1u << 23)
#define AUTO_MENU (1u << 22)
#define AUTO_HOST (AUTO_TOUCH | AUTO_SAVE | AUTO_LOAD | AUTO_LAYOUT | AUTO_SWAP | AUTO_FILTER | AUTO_ESC | AUTO_REBOOT | AUTO_FF | AUTO_MENU)
typedef struct AutoKey { Uint64 at, until; uint32_t key; } AutoKey;
static AutoKey autokeys[1024];
static int autokey_count;

static void parse_autokeys(const char *spec) {
    static const struct { const char *name; uint32_t key; } names[] = {
        {"A", KEY_A}, {"B", KEY_B}, {"X", KEY_X}, {"Y", KEY_Y}, {"L", KEY_L}, {"R", KEY_R}, {"START", KEY_START},
        {"SELECT", KEY_SELECT}, {"UP", KEY_UP}, {"DOWN", KEY_DOWN}, {"LEFT", KEY_LEFT}, {"RIGHT", KEY_RIGHT},
        {"TOUCH", AUTO_TOUCH}, {"SAVESTATE", AUTO_SAVE}, {"LOADSTATE", AUTO_LOAD}, {"REBOOT", AUTO_REBOOT},
        {"LAYOUT", AUTO_LAYOUT}, {"SWAP", AUTO_SWAP}, {"FILTER", AUTO_FILTER}, {"ESC", AUTO_ESC}, {"FF", AUTO_FF}, {"MENU", AUTO_MENU},
    };
    while (spec && *spec && autokey_count < (int)SDL_arraysize(autokeys)) {
        char name[16];
        unsigned long at, dur;
        int used = 0;
        if (sscanf(spec, "%lu:%15[A-Z]:%lu%n", &at, name, &dur, &used) != 3) break;
        for (size_t i = 0; i < SDL_arraysize(names); i++) {
            if (!strcmp(names[i].name, name)) autokeys[autokey_count++] = (AutoKey){at, at + dur, names[i].key};
        }
        spec += used;
        if (*spec == ',') spec++;
    }
}

static uint32_t auto_keys(Uint64 now) {
    uint32_t keys = 0;
    for (int i = 0; i < autokey_count; i++) {
        if (now >= autokeys[i].at && now < autokeys[i].until) keys |= autokeys[i].key;
    }
    return keys;
}

/* A TOUCH entry of EGG_AUTOKEYS under way: 1, and where (EGG_TOUCH_POS="x,y[;x,y...]": the n-th TOUCH entry uses
 * the n-th position; default the screen's centre; "x,y>x2,y2": a drag from one to the other over the entry's time). */
static int auto_touch_at(Uint64 now, int *x, int *y, int *layer) {
    if (!(auto_keys(now) & AUTO_TOUCH)) return 0;
    *x = SCREEN_W / 2;
    *y = SCREEN_H / 2;
    *layer = 0;
    const char *pos = getenv("EGG_TOUCH_POS");
    int idx = 0;
    float f = 0;
    for (int i = 0; i < autokey_count; i++) {
        if (autokeys[i].key != AUTO_TOUCH) continue;
        if (now >= autokeys[i].at && now < autokeys[i].until) {
            f = (float)(now - autokeys[i].at) / (float)(autokeys[i].until - autokeys[i].at);
            break;
        }
        idx++;
    }
    for (int i = 0; pos && *pos; i++) {
        int px, py, qx, qy, b = *pos == 'b'; /* "b<x>,<y>": a point of the battle UI's layer */
        int got = sscanf(pos + b, "%d,%d>%d,%d", &px, &py, &qx, &qy);
        if (got == 4) px += (int)SDL_lroundf((float)(qx - px) * f), py += (int)SDL_lroundf((float)(qy - py) * f);
        if (got >= 2) *x = px, *y = py, *layer = b;
        if (i == idx) break;
        pos = strchr(pos, ';');
        if (pos) pos++;
    }
    return 1;
}

static int auto_touch(Uint64 now, int *x, int *y) {
    int layer;
    return auto_touch_at(now, x, y, &layer) && !layer;
}

/* ---- presentation ---- */

static uint32_t top_px[SCREEN_W * SCREEN_H], bottom_px[SCREEN_W * SCREEN_H], main_px[VIDEO_LINE_MAX * VIDEO_ROWS_MAX];
static const uint32_t *const screens[3] = {top_px, bottom_px, main_px};
static int main_w = SCREEN_W, main_h = SCREEN_H; /* main_px: rows of this width (widescreen), this many (zoom out) */
static uint32_t party_px[VIDEO_LINE_MAX * VIDEO_ROWS_MAX]; /* main screen's party layer (camera smoothing) */
static uint32_t still_px[VIDEO_LINE_MAX * VIDEO_ROWS_MAX]; /* main screen's still layer (camera smoothing) */
static uint32_t ui_px[VIDEO_LINE_MAX * VIDEO_ROWS_MAX];     /* main screen's UI layer (zoom out) */
/* The screens' sources for HD graphics mods (gfx_mod.c). */
static VideoHd hd_top[SCREEN_W * SCREEN_H], hd_bottom[SCREEN_W * SCREEN_H], hd_main[VIDEO_LINE_MAX * VIDEO_ROWS_MAX],
    hd_party[VIDEO_LINE_MAX * VIDEO_ROWS_MAX], hd_still[VIDEO_LINE_MAX * VIDEO_ROWS_MAX], hd_ui[VIDEO_LINE_MAX * VIDEO_ROWS_MAX];
static uint16_t hd_palette[VIDEO_HD_PALETTE];
static VideoHdFrame hd = {hd_top, hd_bottom, hd_main, hd_party, hd_still, hd_ui, hd_palette, 0};
static int party_on, still_on, ui_on;
static VideoStill still_at;


/* EGG_SHOTS=<dir>: save the screens (top, bottom, and the main screen of single screen mode, which may be
 * wider, stacked, native, black beside narrower ones) and the presented window as BMP files, every
 * EGG_SHOT_MS ms (default 3000) starting EGG_SHOT_FROM ms after start (bring-up aid; EGG_SHOT_MS=1 captures
 * every presented frame). */
/* Camera smoothing, one axis: the view is shown `lag` pixels from the camera of the frame on screen. A camera step
 * leaves the view where it was (the lag grows by the step), then the lag goes to 0 at the camera's average speed:
 * its steps over the last VIDEO_GLIDE_FRAMES frames (fewer since it set off from rest). Walking (2 px a frame) it
 * goes at 2 px a frame; a slow pan of 1 px every fourth frame advances a quarter pixel a frame instead of a pixel
 * then three stops. Spread over the gap before each step alone, a pan of uneven steps kept them: Zeal's palace
 * (location 0x165) pans down by 2, 0, 1, 1 px a frame, which showed as a jump, a stop and two steps where it goes
 * 1 px a frame on average. A step after a rest longer than VIDEO_GLIDE_FRAMES goes at its own size a frame. */
enum { GLIDE_STEPS = VIDEO_GLIDE_FRAMES };
typedef struct Glide {
    float from, rate;                     /* the lag at t0, and how fast it goes to 0 (pixels a ns) */
    uint64_t t0, last_step, began;        /* the last step; the step the camera set off with from rest */
    uint64_t at[GLIDE_STEPS];             /* the recent steps' times, and their sizes */
    int size[GLIDE_STEPS], n;
} Glide;

static float glide_lag(const Glide *g, uint64_t t) {
    if (t <= g->t0) return g->from;
    float left = SDL_fabsf(g->from) - g->rate * (float)(t - g->t0);
    return left <= 0 ? 0 : g->from < 0 ? -left : left;
}

static void glide_step(Glide *g, int step, uint64_t t, uint64_t period) {
    if (!step) return;
    if (!g->last_step || t <= g->last_step || t - g->last_step > VIDEO_GLIDE_FRAMES * period + period / 2) g->began = t, g->n = 0;
    /* A step back against the last one (a shake) is shown as it is, as the DS screen shows it: averaged, the steps
     * cancelled out, and the Ocean Palace's shake (location 0x182, a pixel either way) barely moved the view. */
    if (g->n && (step > 0) != (g->size[0] > 0)) {
        *g = (Glide){.t0 = t, .last_step = t, .began = t, .n = 1};
        g->at[0] = t, g->size[0] = step; /* the next step back is the shake's too */
        return;
    }
    float lag = SDL_clamp(glide_lag(g, t) - (float)step, (float)-VIDEO_SLIDE_MAX, (float)VIDEO_SLIDE_MAX);
    memmove(g->at + 1, g->at, sizeof g->at - sizeof *g->at), memmove(g->size + 1, g->size, sizeof g->size - sizeof *g->size);
    g->at[0] = t, g->size[0] = step, g->n = SDL_min(g->n + 1, GLIDE_STEPS);
    /* The span the speed is taken over: the frames since setting off, the step's own frame with them. */
    uint64_t span = SDL_clamp(t - g->began + period, period, (uint64_t)VIDEO_GLIDE_FRAMES * period);
    int sum = 0;
    for (int i = 0; i < g->n && t - g->at[i] < span; i++) sum += g->size[i];
    g->from = lag, g->t0 = g->last_step = t;
    g->rate = (float)SDL_abs(sum) / (float)span;
    /* Steps that cancel out (a shake) leave no speed: the lag still goes within VIDEO_GLIDE_FRAMES frames. */
    g->rate = SDL_max(g->rate, SDL_fabsf(lag) / (float)(VIDEO_GLIDE_FRAMES * period));
}

/* An even beat from ticks that come about every `period` but each a little early or late (the threads' wakeups: game
 * frames 15.7-17.5 ms apart, presents 7-9.5 ms apart against a screen refreshing every 8.3 ms). The glide is timed
 * from the beats: timed from the ticks, the view landed up to a sixth of a step off its even spacing, which a camera
 * walking at 144 fps showed as a judder. A tick far from the beat (a pause, a skipped frame) starts it over. */
typedef struct Beat { uint64_t t; } Beat;

static uint64_t beat(Beat *b, uint64_t t, uint64_t period) {
    int64_t off = (int64_t)(t - (b->t + period));
    b->t = b->t && off > -(int64_t)period / 4 && off < (int64_t)period / 4 ? b->t + period + off / 8 : t;
    return b->t;
}

static void save_shot(const char *dir, int n) {
    SDL_Surface *s = SDL_CreateSurface(main_w, SCREEN_H * 2 + main_h, SDL_PIXELFORMAT_ABGR8888);
    if (!s) return;
    SDL_ClearSurface(s, 0, 0, 0, 1);
    for (int i = 0; i < 3; i++) {
        int w = i == 2 ? main_w : SCREEN_W;
        for (int y = 0; y < (i == 2 ? main_h : SCREEN_H); y++) {
            memcpy((uint8_t *)s->pixels + (size_t)(y + i * SCREEN_H) * s->pitch, &screens[i][y * w], (size_t)w * 4);
        }
    }
    char path[1024];
    snprintf(path, sizeof path, "%s/shot_%04d.bmp", dir, n);
    if (SDL_SaveBMP(s, path)) rt_log("screenshot %s", path);
    SDL_DestroySurface(s);
    snprintf(path, sizeof path, "%s/window_%04d.bmp", dir, n);
    display_capture(path);
}

/* The app going to the background (phones; SDL calls this as the event is sent): the resume state written, as the
 * system may end the process there without warning, and the game held until the app is back. */
static bool SDLCALL app_events(void *data, SDL_Event *e) {
    (void)data;
    if (e->type == SDL_EVENT_WILL_ENTER_BACKGROUND && !SDL_GetAtomicInt(&game_finished)) {
        resume_on_leave();
        rt_hold_game(1);
        rt_log("background: game held");
    } else if (e->type == SDL_EVENT_DID_ENTER_FOREGROUND) {
        rt_hold_game(0);
        rt_log("foreground: game goes on");
    }
    return true;
}

/* The first gamepad connected, opened; NULL if none. The game's loop opens one when it starts: SDL announces the
 * gamepads connected at launch once, as events the start-up screens' loop (game_build.c) has already taken, so
 * waiting for SDL_EVENT_GAMEPAD_ADDED left them unread until turned off and on again. */
static SDL_Gamepad *first_gamepad(void) {
    int count = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);
    SDL_Gamepad *pad = ids && count > 0 ? SDL_OpenGamepad(ids[0]) : NULL;
    SDL_free(ids);
    int joys = 0;
    SDL_free(SDL_GetJoysticks(&joys));
    rt_log("gamepad: %s (%d gamepads, %d joysticks)", !pad ? "none" : SDL_GetGamepadName(pad) ? SDL_GetGamepadName(pad) : "unnamed", count, joys);
    return pad;
}

int main(int argc, char **argv) {
    open_log();
    crash_init();
    rt_log("Egg of Time %s, %s, SDL %d.%d.%d, %d cores, %d MB", EGG_VERSION, SDL_GetPlatform(), SDL_VERSIONNUM_MAJOR(SDL_GetVersion()),
           SDL_VERSIONNUM_MINOR(SDL_GetVersion()), SDL_VERSIONNUM_MICRO(SDL_GetVersion()), SDL_GetNumLogicalCPUCores(), SDL_GetSystemRAM());
#ifdef __ANDROID__
    /* Landscape, either way up (the manifest's sensorLandscape): SDL otherwise lets a resizable window turn to
     * portrait. Portrait comes as a layout of its own (later). */
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
#endif
    /* Wayland and X11 match the window to eggoftime.desktop by this name, for its icon in the taskbar. */
    SDL_SetHint(SDL_HINT_APP_ID, "eggoftime");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_GAMEPAD)) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_Init: %s", SDL_GetError());
        return 1;
    }
    if (!display_init()) return 1;
    parse_autokeys(getenv("EGG_AUTOKEYS"));
    game_build_test_touch(auto_touch);
    sp_start(); /* Steam shows the game played, with a Steam copy connected */
    controls_init();
#ifdef __ANDROID__
    if (!android_storage_screen(auto_keys)) return 1; /* the shared EggOfTime folder: asks for access (keys bound) */
#endif
    if (!game_build_prepare(argc > 1 ? argv[1] : NULL)) return 1; /* the ROM and the game code */
    st_check(); /* EGG_STEAMTEXT_CHECK=1: the Steam text codec against the ROM, then exits */
    steam_music_check(); /* EGG_STEAMMUSIC_CHECK=1: the Steam music tracks, then exits */
    cheevos_init(); /* RetroAchievements: logs in with the saved login */
    la_init(ra_active); /* Egg of Time's own achievements, while RetroAchievements is logged out */
    if (display_setting_get(SET_MODS)) gfxmod_load(); /* graphics mods: into the ROM in memory, and HD art */
    button_art_load(); /* the game's button icons as the gamepad's (after the mods: their tiles as they left them) */
    st_init(); /* the Steam translation, when chosen: the game's text files rebuilt in the ROM in memory */
    spu_open_output();
    /* A resume state: ask the player first (not when a test loads its own state) */
    resume_init();
    if (!getenv("EGG_LOAD_STATE") && !resume_offer(auto_keys)) return 1;

    /* Deep C call chains (recompiled calls + tail calls) need a large host stack. */
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, (void *)game_thread);
    SDL_SetStringProperty(props, SDL_PROP_THREAD_CREATE_NAME_STRING, "arm9");
    SDL_SetNumberProperty(props, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, 64 << 20);
    SDL_Thread *t = SDL_CreateThreadWithProperties(props);
    SDL_DestroyProperties(props);
    if (!t) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_CreateThread: %s", SDL_GetError());
        return 1;
    }
    SDL_DetachThread(t);
    SDL_AddEventWatch(app_events, NULL);

    /* EGG_DUMP_RAM=<file>: write main RAM to <file>.<n> at the times (ms) listed in EGG_DUMP_AT
     * (default 3000) (bring-up aid). */
    const char *dump_path = getenv("EGG_DUMP_RAM");
    const char *dump_times = getenv("EGG_DUMP_AT") ? getenv("EGG_DUMP_AT") : "3000";
    Uint64 start_ticks = SDL_GetTicks();
    int dump_n = 0;
    /* EGG_WATCH=1: every 2 s, log the running game thread's call stack (racy snapshot; bring-up aid). */
    int watch = getenv("EGG_WATCH") != NULL;
    Uint64 watch_at = SDL_GetTicks() + 2000;
    const char *shots = getenv("EGG_SHOTS");
    Uint64 shot_every = getenv("EGG_SHOT_MS") ? (Uint64)atoi(getenv("EGG_SHOT_MS")) : 3000;
    Uint64 shot_at = SDL_GetTicks() + (getenv("EGG_SHOT_FROM") ? (Uint64)atoi(getenv("EGG_SHOT_FROM")) : shot_every);
    int shot_n = 0;

    /* EGG_STATE_SAVE_TO=<file>: save states go there instead of beside the ROM (tests). */
    if (getenv("EGG_STATE_SAVE_TO")) snprintf(rt_state_save_path, sizeof rt_state_save_path, "%s", getenv("EGG_STATE_SAVE_TO"));
    /* EGG_LOAD_STATE=<file>: start from a save state. */
    if (getenv("EGG_LOAD_STATE")) {
        snprintf(rt_state_load_path, sizeof rt_state_load_path, "%s", getenv("EGG_LOAD_STATE"));
        rt_state_request = RT_STATE_LOAD;
    }
    uint32_t auto_prev = 0;
    SDL_Gamepad *pad = first_gamepad();
    uint64_t shown_serial = 0, shown_t = 0, game_period = SDL_NS_PER_SECOND / 60;
    Glide glide_x = {0}, glide_y = {0};
    int running = 1;
    uint64_t next_present = SDL_GetTicksNS();
    Beat frame_beat = {0}, present_beat = {0};
    uint64_t present_period = SDL_NS_PER_SECOND / 60, presented_t = 0;
    /* EGG_LOG_FPS=1: log window frames and game frames (VBlanks) per second. */
    int log_fps = getenv("EGG_LOG_FPS") != NULL, presented = 0;
    Uint64 fps_at = SDL_GetTicks() + 1000, game_frames = rt_frame_count, drawn_from = 0; /* drawn: frames not skipped */
    /* Holding Exit game's key or button for EXIT_HOLD_MS quits. The message waits, as that button can also be pressed
     * (the gamepad's SELECT). */
    enum { EXIT_HOLD_MS = 3000, EXIT_MESSAGE_MS = 500 };
    Uint64 exit_since = 0;
    /* The mouse cursor hides after CURSOR_HIDE_MS without mouse use, and shows again when the mouse moves. */
    enum { CURSOR_HIDE_MS = 2000 };
    Uint64 mouse_used = SDL_GetTicks();
    int save_held = 0, load_held = 0, settings_held = 0; /* those actions' inputs (System Settings > Controls) */
    /* A press of the left button (a tap: Android makes taps clicks) holds the touch at least TAP_MS, where it was
     * pressed: a tap shorter than a game frame still reaches the game. */
    enum { TAP_MS = 60 };
    Uint64 tap_until = 0;
    /* While a cutscene plays, a tap only shows "Tap again to skip" for SKIP_HINT_MS; a second one in that time is a
     * touch (the skip, for the game's player and the replacements alike), held SKIP_TOUCH_MS at the bottom screen's
     * centre. START still skips at once. */
    enum { SKIP_HINT_MS = 2500, SKIP_TOUCH_MS = 100 };
    Uint64 skip_hint_until = 0, skip_touch_until = 0;
    /* The battle UI: the game's battle menu often takes a first touch as choosing a button (framing it teal) and a
     * second as picking it (a button not chosen yet, and after Back even the chosen one). A tap is both: once released,
     * if the button it touched is there and chosen, a second touch where the first was (again while it stays so, up to
     * SECOND_TRIES: the game drops touches while a monster acts). A touch that
     * picked changed the screen (the menu's state, not only the button: a list's first cell sits where the next
     * screen's chosen one does): no second one. Looked at SECOND_FRAMES game frames after the touch, when the battle
     * UI shows the game's answer (the game takes several frames to open the next menu, and the bottom screen is
     * drawn every other frame there: video.c bottom_rows).
     * A button's touch waits for the release. A list (battle_list.c) scrolls under a finger pressed on it: a press
     * that moves is a drag and picks nothing; a tap on an entry has the game choose it, then touches it there. Run
     * and Back act while held. */
    /* Held TAP_MS and HOLD_FRAMES game frames: the game takes a menu's touch after 8 of its frames (the J7: 6 do
     * nothing). */
    enum { SECOND_FRAMES = 20, SECOND_TRIES = 6, HOLD_FRAMES = 10 };
    int bui_pressed = 0, bui_tap = 0, bui_tapped = 0, bui_wait = 0, bui_tries = 0, bui_bx = 0, bui_by = 0, bui_state = 0, bui_once = 0, bui_cmd = -1, bui_cmd_wait = 0, bui_a_tries = 0;
    Uint64 bui_a_from = 0, bui_a_until = 0, bui_a_ms = 0; /* a command picked with A: held from that frame, till then */ /* the state pressed in */
    int bui_entry = -1, bui_on_list = 0; /* the list's entry pressed (-1: a button); the press began on the list */
    int bui_tx = 0, bui_ty = 0; /* the touch the runtime holds until bui_touch_until: the tap or its second */
    uint64_t bui_release = 0, bui_touch_from = 0; /* shown_serial when the tap's touch ended; began */
    Uint64 bui_touch_until = 0;
    uint32_t pad_prev = 0;
    float tap_wx = 0, tap_wy = 0;
    /* The Second display setting to the activity, which may move SDL's surface onto a TV: only now that this thread
     * reads events (SDL gives the old surface up when its thread pauses, waiting half a second; at start-up, still
     * building the game, it did not, and the TV stayed black). */
    android_set_second_mode(display_setting_get(SET_SECOND));
    while (running && !SDL_GetAtomicInt(&game_finished)) {
        crash_test("main");
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            display_event(&e);
            vpad_event(&e);
            if ((e.type == SDL_EVENT_FINGER_DOWN || e.type == SDL_EVENT_FINGER_MOTION || e.type == SDL_EVENT_FINGER_UP ||
                 e.type == SDL_EVENT_FINGER_CANCELED) && e.tfinger.touchID == SD_PHONE_TOUCH) {
                second_display_finger(&e, vpad_owns(e.tfinger.fingerID)); /* TV mode: the phone's, the pad's first */
                continue;
            }
            if (e.type == SDL_EVENT_QUIT) running = 0;
            else if (controls_capture(&e)) { /* System Settings > Controls: rebinding */
                settings_held = 1; /* the press that maps it does not close the menu */
                continue;
            }
            else if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_AC_BACK && vpad_editing()) {
                vpad_edit_end();
                save_held = load_held = settings_held = 1;
                continue;
            }
            else if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_AC_BACK) {
                /* Android's Back: B in the menus, unless mapped to a DS button (then that one); else its action's. */
                int action = controls_back_action(), ds = action >= 0 && action <= CTL_RIGHT && !sysmenu_typing();
                if (e.key.repeat) continue;
                if ((sysmenu_is_open() || mm_is_open()) && !ds) {
                    if (!mm_back()) tmenu_back();
                    save_held = load_held = settings_held = 1; /* this press is used */
                } else controls_back_pressed();
                continue;
            }
            else if (sysmenu_text_event(&e)) continue; /* System Settings > RetroAchievements: typing */
            else if (e.type == SDL_EVENT_MOUSE_MOTION || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
                     e.type == SDL_EVENT_MOUSE_WHEEL) {
                if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT) {
                    Uint64 now = SDL_GetTicks();
                    if (!movie_running() || sysmenu_is_open()) {
                        tap_until = now + TAP_MS, tap_wx = e.button.x, tap_wy = e.button.y;
                    } else if (now < skip_hint_until) {
                        skip_touch_until = now + SKIP_TOUCH_MS, skip_hint_until = 0;
                        display_hint("", 0);
                    } else {
                        skip_hint_until = now + SKIP_HINT_MS;
#ifdef __ANDROID__
                        display_hint(ui_text("Tap again to skip"), SKIP_HINT_MS);
#else
                        display_hint(ui_text("Click again to skip"), SKIP_HINT_MS);
#endif
                    }
                }
                mouse_used = SDL_GetTicks();
                if (!SDL_CursorVisible()) SDL_ShowCursor();
            } else if (e.type == SDL_EVENT_WINDOW_MOUSE_ENTER || e.type == SDL_EVENT_WINDOW_FOCUS_GAINED) {
                /* A hide done while the window lacked the pointer may not have reached it (Wayland, gamescope):
                 * SDL_SetCursor(NULL) applies the hidden cursor again. */
                if (!SDL_CursorVisible()) SDL_SetCursor(NULL);
            } else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && display_key(e.key.scancode)) {
                continue;
            } else if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_F1 && !e.key.repeat) {
                settings_key(); /* System Settings, anywhere */
            } else if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_F5 && !e.key.repeat) {
                rt_state_request = RT_STATE_SAVE;
            } else if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_F7 && !e.key.repeat) {
                rt_state_load_path[0] = 0;
                rt_state_request = RT_STATE_LOAD;
            } else if (e.type == SDL_EVENT_GAMEPAD_ADDED && !pad) {
                pad = SDL_OpenGamepad(e.gdevice.which);
            } else if (e.type == SDL_EVENT_GAMEPAD_REMOVED && pad && e.gdevice.which == SDL_GetGamepadID(pad)) {
                SDL_CloseGamepad(pad);
                pad = first_gamepad(); /* another one still connected, if any */
            }
        }
        uint32_t autok = auto_keys(SDL_GetTicks());
        uint32_t pad_act = vpad_actions(); /* the virtual pad's extra buttons: as F5, F7, F1, fast forward */
        if (pad_act & ~pad_prev & VPAD_SAVE) rt_state_request = RT_STATE_SAVE;
        if (pad_act & ~pad_prev & VPAD_LOAD) sysmenu_ask_load(); /* asked first, Yes or No (a thumb may land on it) */
        if (pad_act & ~pad_prev & VPAD_MENU) settings_key();
        pad_prev = pad_act;
        if (autok & ~auto_prev & AUTO_SAVE) rt_state_request = RT_STATE_SAVE;
        if (autok & ~auto_prev & AUTO_LOAD) {
            rt_state_load_path[0] = 0;
            rt_state_request = RT_STATE_LOAD;
        }
        if (autok & ~auto_prev & AUTO_REBOOT) rt_state_request = RT_STATE_REBOOT;
        if (autok & ~auto_prev & AUTO_MENU) settings_key();
        if (autok & ~auto_prev & AUTO_LAYOUT) display_key(SDL_SCANCODE_F2);
        if (autok & ~auto_prev & AUTO_SWAP) display_key(SDL_SCANCODE_F3);
        if (autok & ~auto_prev & AUTO_FILTER) display_key(SDL_SCANCODE_F4);
        auto_prev = autok;
        if (controls_held(pad, CTL_EXIT_GAME) || (autok & AUTO_ESC)) {
            if (!exit_since) exit_since = SDL_GetTicks();
            Uint64 held = SDL_GetTicks() - exit_since;
            if (held >= EXIT_MESSAGE_MS) display_message(ui_text("Exiting..."), 100);
            if (held >= EXIT_HOLD_MS) running = 0;
        } else {
            exit_since = 0;
        }
        cheevos_poll();
        la_poll();
        resume_tick();
        static const char *const state_texts[] = {[RT_STATE_SAVED] = "State saved", [RT_STATE_SAVE_FAILED] = "The state could not be saved.",
                                                  [RT_STATE_LOADED] = "State loaded", [RT_STATE_LOAD_FAILED] = "The state could not be loaded."};
        int state_result = rt_state_take_result();
        if (state_result) display_message(ui_text(state_texts[state_result]), 2000);
        /* Pressed, not held, and not in the menu, where a key can be typed or being assigned. F5 and F7 stay above. */
        int save_now = controls_held(pad, CTL_SAVE_STATE), load_now = controls_held(pad, CTL_LOAD_STATE);
        if (!sysmenu_is_open()) {
            if (save_now && !save_held) rt_state_request = RT_STATE_SAVE;
            if (load_now && !load_held) {
                rt_state_load_path[0] = 0;
                rt_state_request = RT_STATE_LOAD;
            }
        }
        save_held = save_now;
        load_held = load_now;
        int settings_now = controls_held(pad, CTL_SETTINGS);
        if (settings_now && !settings_held && !sysmenu_typing() && !vpad_editing()) settings_key();
        settings_held = settings_now;
        /* Touch: left mouse button (or a tap) on the bottom screen, when it is shown; on the main screen shown alone
         * in single screen mode, traced back to the bottom screen where the main screen took it from (video.c), or a
         * button of the runtime's own (System Settings: SELECT for the menu). Test taps (EGG_AUTOKEYS TOUCH, at
         * EGG_TOUCH_POS) land there too: on the bottom screen when shown, else on the main screen. */
        float mx, my;
        SDL_MouseButtonFlags mb = SDL_GetMouseState(&mx, &my);
        int in_movie = movie_running(); /* taps count only twice (skip_hint_until) */
        if (!in_movie && skip_hint_until) {
            if (SDL_GetTicks() < skip_hint_until) display_hint("", 0); /* the cutscene ended: the hint goes too */
            skip_hint_until = 0;
        }
        int down = !in_movie && ((mb & SDL_BUTTON_LMASK) || SDL_GetTicks() < tap_until);
        if (!(mb & SDL_BUTTON_LMASK) && down) mx = tap_wx, my = tap_wy;
        int tx_, ty_, touching = 0, tap_select = 0, tap_got = SS_TAP_NONE;
        int auto_finger = 0; /* a test's touch (EGG_AUTOKEYS) on the main screen shown alone */
        static int finger_main_y; /* the finger's row of the main screen shown alone (kept while it is off it) */
        /* The one-screen DS battle UI (battle_ui.c): its buttons touch the hidden bottom screen's; Run holds L+R,
         * Back presses B; elsewhere a tap does nothing. Test taps: EGG_TOUCH_POS "b<x>,<y>", a point of its layer. */
        int battle_ui = display_battle_ui_shown() && !sysmenu_is_open(), bui_action = BUI_HIT_NONE, ax, ay, alayer;
        int auto_on = auto_touch_at(SDL_GetTicks(), &ax, &ay, &alayer);
        static int edit_touch, edit_keys; /* the pad's Customize: its touches and keys not the menu's under it, up to their release */
        if (vpad_editing()) edit_touch = edit_keys = 1;
        else if (!down && !auto_on) edit_touch = 0;
        if (edit_touch) down = auto_on = 0;
        float bwx = mx, bwy = my;
        if (battle_ui && auto_on && alayer && display_battle_layer_point(ax, ay, &bwx, &bwy)) down = 1;
        Uint64 now_ms = SDL_GetTicks();
        /* System Settings by touch (touch_menu.c): every touch is the menu's while it is open, none the game's; told
         * also while it is closed, so the press that opens it is not taken as a tap. */
        int menu_touch = sysmenu_is_open(), mlx = 0;
        float mly = 0;
        int modern_touch = mm_is_open() || mm_covers();
        if (modern_touch) {
            float px = 0, py = 0;
            int on = display_modern_finger(mx, my, down, &px, &py);
            if (auto_on) px = (float)ax * mmd.scale, py = (float)ay * mmd.scale; /* a test's: in the menu's units */
            mm_finger((on && !edit_touch) || auto_on, px, py);
            on = display_cover_finger(mx, my, down, &px, &py);
            mm_cover_finger(on && !edit_touch, px, py);
        } else mm_finger(down, 0, 0);
        if (menu_touch && auto_on && alayer) tmenu_finger(1, ax, (float)ay, now_ms);
        else tmenu_finger(down && (!menu_touch || display_menu_point(mx, my, &mlx, &mly)), mlx, mly, now_ms);
#ifdef __ANDROID__
        static int back_trapped = -1; /* the phone's Back reaches the menus while open, and its action (Controls) */
        int trap = menu_touch || modern_touch || controls_back_action() >= 0;
        if (back_trapped != trap) SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, trap ? "1" : "0"), back_trapped = trap;
        static int keyboard_was; /* the phone's Back hides the keyboard itself, unseen here: the typing ends with it */
        int keyboard = display_screen_keyboard_shown();
        if (keyboard_was && !keyboard && sysmenu_typing()) sysmenu_stop_typing();
        keyboard_was = keyboard;
#endif
        if (battle_ui && down) {
            int lit, bx, by;
            float row;
            int act = display_battle_tap(bwx, bwy, &bx, &by, &lit, &row);
            if (!bui_pressed) { /* a press: a tap, unless it moves; it ends a fling and a second touch to come */
                bui_tap = act == BUI_HIT_TOUCH || act == BUI_HIT_ENTRY || act == BUI_HIT_SWITCH, bui_tapped = bui_wait = bui_tries = 0, bui_touch_until = 0;
                bui_once = act == BUI_HIT_SWITCH; /* a card: one touch, no second (it would pick the command) */
                bui_cmd = act == BUI_HIT_COMMAND ? bx : -1;
                if (act == BUI_HIT_AUTO) auto_battle_toggle(); /* on the press, as X */
                if (act == BUI_HIT_COMMAND) bui_tap = 1, bui_state = display_battle_state();
                bui_on_list = act == BUI_HIT_ENTRY, bui_entry = bui_on_list ? bx : -1;
                if (act == BUI_HIT_TOUCH || act == BUI_HIT_SWITCH) bui_bx = bx, bui_by = by, bui_state = display_battle_state();
                /* A target other than the lit one: the tap only shows it (the game's hand on it, its name above), one
                 * touch; a tap on the lit one chooses it. */
                if (act == BUI_HIT_TOUCH && bui_state == BUI_TARGETS && !lit) bui_once = 1;
            }
            if (battle_list_finger(1, bui_on_list, row, now_ms)) bui_tap = 0;
            else if (act == BUI_HIT_RUN || act == BUI_HIT_BACK) bui_action = act;
        } else if (battle_ui) {
            battle_list_finger(0, 0, 0, now_ms);
            if (bui_pressed && bui_tap && bui_entry >= 0) { /* an entry: chosen first (battle_list_touch) */
                battle_list_pick(bui_entry);
                bui_tap = 0;
            } else if (bui_pressed && bui_tap && bui_cmd >= 0) { /* a command: the game's cursor on it, then A */
                battle_list_command(bui_cmd);
                bui_cmd_wait = 1, bui_a_tries = 0, bui_tap = 0;
            } else if (bui_pressed && bui_tap) { /* released without moving: the tap's touch */
                bui_tx = bui_bx, bui_ty = bui_by, bui_touch_until = now_ms + TAP_MS, bui_touch_from = shown_serial;
                bui_tap = 0, bui_tapped = 1;
            } else if (bui_tapped && now_ms >= bui_touch_until && shown_serial >= bui_touch_from + HOLD_FRAMES) {
                bui_wait = !bui_once, bui_release = shown_serial, bui_tapped = 0; /* the second touch soon */
            } else if (bui_wait && shown_serial >= bui_release + SECOND_FRAMES) {
                if (display_battle_state() == bui_state && display_battle_lit_at(bui_bx, bui_by) && bui_tries++ < SECOND_TRIES)
                    bui_tx = bui_bx, bui_ty = bui_by, bui_touch_until = now_ms + TAP_MS, bui_touch_from = shown_serial,
                    bui_tapped = 1; /* looked at again after it: the game drops touches while a monster acts */
                bui_wait = 0;
            }
        }
        if (battle_ui && bui_cmd_wait && battle_list_command_written()) /* written: A, held as a touch would be */
            bui_cmd_wait = 0, bui_a_from = shown_serial, bui_a_until = now_ms + TAP_MS, bui_a_ms = 1;
        else if (battle_ui && bui_a_ms && now_ms >= bui_a_until && shown_serial >= bui_a_from + HOLD_FRAMES + SECOND_FRAMES) {
            /* not taken (the game drops input while a monster acts): A again, while the commands stay */
            if (display_battle_state() == bui_state && bui_a_tries++ < SECOND_TRIES)
                bui_a_from = shown_serial, bui_a_until = now_ms + TAP_MS;
            else bui_a_ms = 0;
        }
        if (!battle_ui) bui_cmd_wait = 0, bui_a_ms = 0;
        int lbx, lby;
        if (battle_ui && battle_list_touch(&lbx, &lby)) { /* the entry tapped is chosen: its touch */
            bui_bx = bui_tx = lbx, bui_by = bui_ty = lby, bui_state = display_battle_state(), bui_tries = bui_wait = 0;
            bui_touch_until = now_ms + TAP_MS, bui_touch_from = shown_serial, bui_tapped = 1;
        }
        if (battle_ui && bui_touch_until && (now_ms < bui_touch_until || shown_serial < bui_touch_from + HOLD_FRAMES))
            touching = 1, tx_ = bui_tx, ty_ = bui_ty;
        bui_pressed = battle_ui && down;
        if (!battle_ui) bui_tap = bui_tapped = bui_wait = 0, bui_touch_until = 0;
        if (menu_touch) {
            /* the menu's: not the game's */
        } else if (!battle_ui && down && display_touch(mx, my, &tx_, &ty_)) {
            touching = 1;
        } else if (!battle_ui && down && ss_main_alone() && !sysmenu_is_open() && display_screen_point(mx, my, 0, &tx_, &ty_)) {
            finger_main_y = ty_;
            tap_got = video_main_tap(tx_, ty_, &tx_, &ty_);
            touching = tap_got == SS_TAP_TOUCH, tap_select = tap_got == SS_TAP_MENU;
        } else if (!battle_ui && second_display_touch(&tx_, &ty_)) { /* the bottom screen on a second display (Android) */
            touching = 1;
        }
        int tx, ty;
        if (!battle_ui && !menu_touch && auto_touch(SDL_GetTicks(), &tx, &ty)) {
            touching = 1, tx_ = tx, ty_ = ty;
            if (ss_main_alone() && !sysmenu_is_open()) {
                finger_main_y = ty, auto_finger = 1;
                tap_got = video_main_tap(tx, ty, &tx_, &ty_);
                touching = tap_got == SS_TAP_TOUCH, tap_select = tap_got == SS_TAP_MENU;
            }
        }
        int page_down = touching, page_x = tx_, page_y = ty_; /* a DS mode battle's page has the finger itself */
        if (touching && display_touch_page()) touching = mm_touch_point(tx_, ty_, &tx_, &ty_);
        if (mm_ages_shown() && !mm_is_open() && !mm_covers()) {
            float px = 0, py = 0;
            int on = display_modern_finger(mx, my, down, &px, &py);
            px /= mmd.scale, py /= mmd.scale;
            if (auto_on) px = (float)ax, py = (float)ay; /* a test's: in the menu's units */
            tap_got = mm_ages_touch(px, py, on || auto_on, &tx_, &ty_);
            touching = 0, tap_select = 0;
        }
        /* The runtime's key buttons, held while touched; a drag (the age selector's ring): one Up or Down pulse per
         * DRAG_STEP rows moved, pulses apart so the game sees each press. */
        enum { DRAG_STEP = 14, PULSE_MS = 70, PULSE_GAP_MS = 650 }; /* the game takes no press while it loads the age (~0.5 s) */
        static int drag_on, drag_y, drag_pending;
        static Uint64 pulse_until, pulse_next;
        static uint32_t pulse_key;
        uint32_t tap_keys = tap_got == SS_TAP_KEYS ? (uint32_t)(uint16_t)tx_ : 0;
        uint32_t style_key = touching ? ss_style_touch(tx_, ty_) : 0;
        if (style_key) touching = 0, tap_keys |= style_key;
        if (tap_got != SS_TAP_DRAG) {
            drag_on = 0;
        } else if (!drag_on) {
            drag_on = 1, drag_y = ty_;
        } else {
            for (; ty_ - drag_y >= DRAG_STEP; drag_y += DRAG_STEP) drag_pending++;
            for (; drag_y - ty_ >= DRAG_STEP; drag_y -= DRAG_STEP) drag_pending--;
        }
        if (drag_pending && now_ms >= pulse_next) {
            pulse_key = drag_pending > 0 ? KEY_DOWN : KEY_UP;
            drag_pending += drag_pending > 0 ? -1 : 1;
            pulse_until = now_ms + PULSE_MS, pulse_next = now_ms + PULSE_GAP_MS;
        }
        if (now_ms < pulse_until) tap_keys |= pulse_key;
        tap_keys |= mm_ages_keys();
        /* A list of the game's items (SS_TAP_LIST, game_list.c: a shop's, the equipment's): a press on it scrolls it under the finger (anywhere, until it is
         * lifted), or is a tap (lifted having moved under BUI_DRAG_START rows): the chosen item touched (as the game
         * takes a finger on it), another made the chosen one. While the list does not scroll (four items at most, or
         * the game shows its purchase box) a tap touches where it began. */
        enum { LIST_PULSE_MS = 170 }; /* a touch held ~10 game frames: the game takes one after 8 */
        enum { LIST_PICK_MS = 1000 }; /* a tapped item is the chosen one by then */
        static int list_on, list_moved, list_bx, list_by, list_my, list_tx, list_ty, list_cur_seen = -1, list_picked;
        static float list_off;
        static BuiScroll list_scroll;
        static Uint64 list_until, list_pick_until;
        GlPlace lp = {0};
        int l_ready = gl_place(&lp), l_count = lp.count, l_top = lp.top, l_cur = lp.cur;
        float l_max = (float)SDL_max(l_count * GL_PITCH - lp.view, 0);
        if (!l_ready) {
            list_scroll = (BuiScroll){0}, list_cur_seen = -1, list_pick_until = 0;
        } else if (l_cur != list_cur_seen) { /* the game's own view at first and on a jump (the Dojo's tabs); the
                                              * chosen item kept in view (the view may show fewer rows than the game's).
                                              * An item tapped stays under the finger, whatever the game chooses on
                                              * its way to it */
            float a = (float)(l_cur * GL_PITCH), b = a + GL_PITCH;
            int tapped = now_ms < list_pick_until;
            if (!tapped && (list_cur_seen < 0 || SDL_abs(l_cur - list_cur_seen) > 1)) list_off = (float)(l_top * GL_PITCH);
            if (!tapped || l_cur == list_picked) list_off = SDL_clamp(list_off, b - lp.view, a);
            list_cur_seen = l_cur;
        }
        /* only a press that begins on it: one that closed the box over it (its B button) goes on over the list */
        static int finger_was;
        int finger = down || auto_finger, pressed = finger && !finger_was;
        finger_was = finger;
        if (tap_got == SS_TAP_LIST && !pressed && !list_on) tap_got = SS_TAP_NONE;
        if (tap_got == SS_TAP_LIST && !list_on) list_on = 1, list_moved = 0, list_bx = tx_, list_by = ty_, list_my = finger_main_y;
        if (list_on) {
            tap_got = SS_TAP_NONE, touching = 0, tap_select = 0;
            list_moved |= SDL_abs(finger_main_y - list_my) >= BUI_DRAG_START;
            if (l_ready) battle_ui_scroll(&list_scroll, &list_off, l_max, finger, (float)finger_main_y, now_ms);
            if (!finger) {
                int i = (list_my - lp.my0 + (int)list_off) / GL_PITCH;
                if (list_moved) {
                    /* a drag: nothing touched */
                } else if (!l_ready) {
                    list_tx = list_bx, list_ty = list_by, list_until = now_ms + LIST_PULSE_MS;
                } else if (i == l_cur) {
                    list_tx = lp.touch_x, list_until = now_ms + LIST_PULSE_MS;
                    list_ty = lp.first_y + (l_cur - l_top) * GL_PITCH + GL_PITCH / 2;
                } else if (i >= 0 && i < l_count) {
                    gl_pick(i), list_picked = i, list_pick_until = now_ms + LIST_PICK_MS;
                }
                list_on = 0;
            }
        } else if (l_ready) {
            battle_ui_scroll(&list_scroll, &list_off, l_max, 0, 0, now_ms); /* a fling goes on */
        }
        if (l_ready) list_off = SDL_clamp(list_off, 0.0f, l_max), gl_set_offset(list_off);
        if (gl_touch(&list_tx, &list_ty)) list_until = now_ms + LIST_PULSE_MS; /* an item picked: its touch */
        if (now_ms < list_until) touching = 1, tx_ = list_tx, ty_ = list_ty;
        if (in_movie && SDL_GetTicks() < skip_touch_until) touching = 1, tx_ = SCREEN_W / 2, ty_ = SCREEN_H / 2;
        if (mm_arena_battle_shown() && !mm_is_open() && !mm_covers()) {
            float px = 0, py = 0;
            int on = display_modern_finger(mx, my, down, &px, &py);
            px /= mmd.scale, py /= mmd.scale;
            if (auto_on) px = (float)ax, py = (float)ay; /* a test's: in the menu's units */
            touching = (on || auto_on) && mm_arena_battle_touch(px, py, &tx_, &ty_);
            tap_select = 0, tap_keys = 0;
        }
        float hx, hy;
        display_hint_point(mx, my, mm_hint_shown(MM_HINT_BACK), &hx, &hy);
        if (auto_on) hx = ((float)ax + 0.5f) / SCREEN_W, hy = ((float)ay + 0.5f) / SCREEN_H; /* a test's */
        uint32_t hint_key = mm_hint_finger((down || auto_on) && !menu_touch && !modern_touch, hx, hy);
        if (hint_key) touching = 0, tap_select = 0, tap_keys = hint_key;
        uint32_t battle_keys = 0;
        if (ss_battle_touch() && mm_battle_shown() && !menu_touch && !modern_touch) {
            float px, py;
            display_picture_point(mx, my, &px, &py);
            if (auto_on) px = -(float)ax, py = -(float)ay; /* a test's: in the buttons' units */
            battle_keys = mm_battle_finger(down || auto_on, px, py, now_ms);
            touching = 0, tap_select = 0, tap_keys = 0;
        } else if (mm_battle_paged() && display_touch_page() && !menu_touch && !mm_is_open()) {
            battle_keys = mm_battle_finger(page_down, ((float)page_x + 0.5f) / SCREEN_W, ((float)page_y + 0.5f) / SCREEN_H, now_ms);
            if (page_down && (ss_battle_results() || mm_dialog_top() < SCREEN_H)) battle_keys |= KEY_A; /* on with the text */
            touching = 0;
        } else mm_battle_finger(0, 0, 0, now_ms);
        if (touching) {
            rt_touch_x = tx_;
            rt_touch_y = ty_;
        }
        rt_touch_down = touching && !mm_is_open();
        if (mb) mouse_used = SDL_GetTicks(); /* not while a button is held (touching the bottom screen) */
        if (SDL_CursorVisible() && SDL_GetTicks() - mouse_used >= CURSOR_HIDE_MS) SDL_HideCursor();

        uint32_t bui_keys = bui_action == BUI_HIT_RUN ? KEY_L | KEY_R : bui_action == BUI_HIT_BACK ? KEY_B : 0;
        if (bui_a_ms && (now_ms < bui_a_until || shown_serial < bui_a_from + HOLD_FRAMES)) bui_keys |= KEY_A;
        if ((down || auto_on) && ss_battle_results() && !sysmenu_is_open()) bui_keys |= KEY_A; /* a won battle's results:
                                                                                                 * a tap hurries them */
        uint32_t in_keys = controls_read(pad) | (autok & ~AUTO_HOST) | (tap_select ? KEY_SELECT : 0) | tap_keys | vpad_keys() | bui_keys | battle_keys;
        in_keys = ss_title_a(in_keys, sysmenu_is_open());
        /* EGG_RECORD=<file>: log the keys by game frame (each change); EGG_REPLAY=<file>: play such a log back, by frame,
         * in place of the keys, and with EGG_SHOTS save the screens at each press of A (a place to compare). */
        {
            static FILE *rec, *rep;
            static int opened;
            static uint64_t rep_frame;
            static uint32_t rec_prev = ~0u, rep_keys, rep_next, rep_prev;
            static int rep_more, a_n;
            if (!opened) {
                opened = 1;
                if (getenv("EGG_RECORD")) rec = fopen(getenv("EGG_RECORD"), "w");
                if (getenv("EGG_REPLAY")) rep = fopen(getenv("EGG_REPLAY"), "r");
                unsigned long long f;
                unsigned k;
                if (rep && fscanf(rep, "%llu %x", &f, &k) == 2) rep_frame = f, rep_next = k, rep_more = 1;
            }
            if (rec && in_keys != rec_prev) fprintf(rec, "%llu %x\n", (unsigned long long)rt_frame_count, in_keys), fflush(rec), rec_prev = in_keys;
            if (rep) {
                while (rep_more && rt_frame_count >= rep_frame) {
                    rep_keys = rep_next;
                    unsigned long long f;
                    unsigned k;
                    rep_more = fscanf(rep, "%llu %x", &f, &k) == 2;
                    if (rep_more) rep_frame = f, rep_next = k;
                }
                in_keys = rep_keys;
                if (shots && (in_keys & ~rep_prev & KEY_A)) save_shot(shots, 9000 + a_n++), rt_log("replay: A at frame %llu", (unsigned long long)rt_frame_count);
                rep_prev = in_keys;
            }
        }
        /* The attract mode: any button or touch, new since it began, ends it and does nothing else. */
        {
            static uint32_t kept;
            static int demo, finger;
            int press = down || auto_on || touching, runs = attract_running();
            if (runs && demo && ((in_keys & ~kept) || (press && !finger))) attract_leave();
            if (!runs && settings_after && (mm_is_open() || !mm_ours())) settings_after = 0, sysmenu_f1();
            demo = runs, finger = press;
            if (runs) kept = in_keys, rt_touch_down = 0;
            else kept &= in_keys;
            in_keys &= ~kept;
        }
        if (edit_keys) {
            if (vpad_editing()) vpad_edit_keys(in_keys);
            else if (!in_keys) edit_keys = 0;
            in_keys = 0;
        }
        static uint32_t style_prev; /* the DS's Game Settings: UI Style */
        uint32_t style_keys = (tap_keys & (KEY_L | KEY_R)) | (in_keys & (KEY_LEFT | KEY_RIGHT)), style_new = style_keys & ~style_prev;
        if (ss_style_row() && !menu_touch && !modern_touch) {
            int n = display_setting_count(SET_UI_STYLE), v = display_setting_get(SET_UI_STYLE);
            if (!ss_style_cursor()) style_new &= KEY_L | KEY_R; /* the game's rows have the arrows */
            if (style_new) {
                ss_style_enter();
                display_setting_set(SET_UI_STYLE, (v + (style_new & (KEY_L | KEY_LEFT) ? n - 1 : 1)) % n), rt_menu_cursor_sound();
            }
        }
        style_prev = style_keys;
        static uint32_t menu_keys_prev;
        static int was_capturing; /* a key bound in Controls (this frame's or the last's) is not a section step */
        int capturing = controls_capturing();
        if (menu_touch && !capturing && !was_capturing && (in_keys & ~menu_keys_prev & (KEY_L | KEY_R)))
            tmenu_section_step(in_keys & KEY_L ? -1 : 1);
        menu_keys_prev = in_keys, was_capturing = capturing;
        /* L+R+START+SELECT restarts the game: its own (pxi.c), which our menus keep the keys from. */
        const uint32_t restart = KEY_L | KEY_R | KEY_START | KEY_SELECT;
        static int restarted; /* once a press */
        if ((in_keys & restart) != restart) restarted = 0;
        else if (!restarted && !mm_busy()) {
            restarted = 1;
            if (mm_is_open() || sysmenu_is_open()) {
                if (sysmenu_is_open()) sysmenu_f1();
                rt_state_request = RT_STATE_REBOOT;
            }
        }
        rt_keys = sysmenu_input(mm_input(tmenu_keys(in_keys)));
        /* Fast forward (2x) while its key or button is held (default: Left Shift, the right trigger), and through a
         * battle with Auto Battle on (auto_battle.c). */
        int ff = !attract_running() && (controls_held(pad, CTL_FAST_FORWARD) || (autok & AUTO_FF) || (pad_act & VPAD_FF) || auto_battle_frame());
        rt_set_speed(ff ? 2 : 1);

        int cam_dx, cam_dy, cam_cut;
        uint64_t frame_t, serial = video_frame_serial(&cam_dx, &cam_dy, &cam_cut, &frame_t);
        int new_frame = serial != shown_serial;
        if (mm_shown()) shown_serial = serial, new_frame = 0; /* the DS screens are not shown */
        if (new_frame) {
            if (shown_serial && frame_t > shown_t) { /* measured game frame period */
                game_period = (game_period * 7 + SDL_clamp(frame_t - shown_t, 8000000u, 34000000u)) / 8;
            }
            shown_serial = serial;
            shown_t = frame_t;
            frame_t = beat(&frame_beat, frame_t, game_period);
            main_w = video_copy_frame(top_px, bottom_px, main_px, &main_h, party_px, &party_on, still_px, &still_on, &still_at, ui_px, &ui_on,
                                      gfxmod_hd_scale() ? &hd : NULL);
            if (cam_cut || !display_camera_smoothing()) {
                glide_x = glide_y = (Glide){0};
            } else {
                glide_step(&glide_x, cam_dx, frame_t, game_period);
                glide_step(&glide_y, cam_dy, frame_t, game_period);
            }
        }
        /* Camera smoothing: the view glides between the camera's steps, timed from the beats of the frames' arrival and of
         * the presents (so every window frame lands at its own position, whatever the refresh rate). */
        uint64_t now_ns = SDL_GetTicksNS();
        if (presented_t && now_ns > presented_t) { /* measured present period */
            present_period = (present_period * 15 + SDL_clamp(now_ns - presented_t, 2000000u, 34000000u)) / 16;
        }
        presented_t = now_ns;
        now_ns = beat(&present_beat, now_ns, present_period);
        float lag_x = display_camera_smoothing() ? glide_lag(&glide_x, now_ns) : 0;
        float lag_y = display_camera_smoothing() ? glide_lag(&glide_y, now_ns) : 0;
        VideoStill still_now = still_at;
        if (still_on && still_at.pan && display_camera_smoothing()) { /* both at their own even speeds, a frame behind */
            float left = 1 - SDL_clamp((float)((double)now_ns - (double)frame_t) / (float)game_period, 0.0f, 1.0f);
            lag_x = still_at.pan_at - still_at.pan_speed * left;
            still_now.x += still_at.sea_speed * left;
        }
        if (sysmenu_is_open()) new_frame = 1; /* the layer over the game redrawn (display.c) */
        display_frame(screens, party_on ? party_px : NULL, still_on ? still_px : NULL, ui_on ? ui_px : NULL, main_w, main_h, new_frame, lag_x, lag_y,
                      &still_now, hd.on && !sysmenu_is_open() ? &hd : NULL);
        presented++;
        if (log_fps && SDL_GetTicks() >= fps_at) {
            rt_log("fps: window %d, drawn %llu, game %llu, draw threads %d", presented, (unsigned long long)(shown_serial - drawn_from),
                   (unsigned long long)(rt_frame_count - game_frames), 1 + strips_level());
            drawn_from = shown_serial;
            presented = 0;
            game_frames = rt_frame_count;
            fps_at += 1000;
        }
        /* Framerate: pace the window's frames (the game runs on its own clock). */
        uint64_t frame_ns = display_frame_ns();
        if (frame_ns) {
            uint64_t t = SDL_GetTicksNS();
            next_present = next_present + frame_ns > t ? next_present + frame_ns : t; /* never catch up a backlog */
            if (display_follows_game() && !ff && !sysmenu_is_open() && !mm_is_open()) {
                /* The game's 59.83 frames a second against 60 presents drift through each other every 5.8 s: for a
                 * moment a frame lands right on a present, and frames repeat and skip, which a moving camera shows
                 * as a stutter (a state load moves that moment, to just after it). So a frame is presented as it
                 * arrives; the time limit is for when none comes (loading). */
                video_wait_frame(shown_serial, next_present + frame_ns / 4); /* woken as it is published */
                next_present = SDL_GetTicksNS();
            } else if (next_present > t) {
                SDL_DelayPrecise(next_present - t);
            }
        }

        Uint64 now = SDL_GetTicks();
        if (shots && now >= shot_at) {
            shot_at = SDL_max(shot_at + shot_every, now);
            save_shot(shots, ++shot_n);
        }
        if (dump_path && *dump_times && now >= start_ticks + (Uint64)atoi(dump_times)) {
            char path[1024];
            snprintf(path, sizeof path, "%s.%d", dump_path, ++dump_n);
            FILE *f = fopen(path, "wb");
            if (f) {
                fwrite(rt_main_ram, 1, RT_MAIN_RAM_SIZE, f);
                fclose(f);
                rt_log("main RAM dumped to %s", path);
            }            const char *comma = strchr(dump_times, ',');
            dump_times = comma ? comma + 1 : "";
        }
        if (watch && now >= watch_at) {
            watch_at += 2000;
            CPU *c = rt_cur_cpu;
            if (c) {
                char buf[256];
                int n = 0;
                for (uint32_t i = c->ret_depth; i > 0 && c->ret_depth - i < 12 && n < (int)sizeof buf - 12; i--) {
                    n += snprintf(buf + n, sizeof buf - (size_t)n, " %08x", c->ret_stack[i - 1]);
                }
                rt_log("watch: frame %llu, depth %u, returns:%s", (unsigned long long)rt_frame_count, c->ret_depth, buf);
                rt_threads_log();
                rt_log("watch: IME=%x IE=%08x IF=%08x DISPSTAT=%04x irqcheck=%08x irqqueue=%08x", io_get32(0x208),
                       io_get32(0x210), irq_if(), io_get16(0x004), rt_r32(rt_dtcm_base + 0x3FF8u), rt_r32(0x027e0060u));
                rt_log("watch: DISPCNT A=%08x B=%08x POWCNT1=%04x VRAMCNT=%08x %08x %04x MASTER_BRIGHT A=%04x B=%04x",
                       io_get32(0x000), io_get32(0x1000), io_get16(0x304), io_get32(0x240), io_get32(0x244),
                       io_get16(0x248), io_get16(0x06C), io_get16(0x106C));
            }
        }
    }
    /* SDL_Quit frees what the game thread uses (the audio stream, ...): stop it first. If it does not stop
     * (code that never polls), the end of the process cleans up instead. */
    if (!SDL_GetAtomicInt(&game_finished)) resume_on_leave(); /* where the player was, for the next start */
    rt_state_wait_written(3000); /* a save state being written is finished first */
    if (SDL_GetAtomicInt(&game_finished) || rt_stop_game(1000)) SDL_Quit();
    rt_log("closed normally"); /* a log without it, and without a crash report: ended from outside */
    return 0;
}
