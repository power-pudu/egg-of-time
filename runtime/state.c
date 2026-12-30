/* Save states.
 *
 * A state holds emulated state only: memory, device registers and internal device state, and for each game
 * thread its ARM registers and the address it continues at. Recompiled code keeps nothing else that matters
 * (it pushes return addresses to the emulated stack like the original), so a loaded thread re-enters the
 * generated code at that address and returns up through its emulated callers (rt_dispatch). States therefore
 * survive rebuilding the runtime or regenerating the code, as long as the tagged blocks keep their sizes.
 *
 * File: header, then blocks of {tag[32], u32 size, data}. Loading checks every block before applying any.
 * Optional blocks come last: a state saved before they existed ends before them and loads without them.
 * Saving waits for a poll where every thread can be described this way (normally within a frame). There the game
 * thread only copies the blocks to memory (the snapshot); the writer thread writes them to <path>.tmp and renames it
 * over the file, so play does not wait for the disk, and a process ended while writing leaves the last whole file.
 * One file is written at a time: a save asked for meanwhile waits for it, the game playing on. */
#include <stdio.h>

#include <SDL3/SDL.h>

#include "attract.h"
#include "cheevos.h"
#include <stdlib.h>
#include <string.h>

#include "mm_dialog.h"
#include "modern_menu.h"
#include "movie.h"
#include "local_achievements.h"
#include "rt.h"
#include "single_screen.h"
#include "widescreen.h"

#define STATE_MAGIC "EGGSTATE"
#define STATE_VERSION 1u
#define TAG_LEN 32

enum { MODE_SAVE, MODE_VERIFY, MODE_APPLY };

struct RtStateIO {
    int mode;
    FILE *f;       /* checking and applying: the file */
    int ok;
    uint8_t *buf;  /* saving: the snapshot */
    size_t len, cap;
};

volatile int rt_state_request;
char rt_state_load_path[1024];
char rt_state_save_path[1024];
char rt_state_resume_path[1024];
char rt_state_refused[1024];
static SDL_AtomicInt result; /* rt_state_take_result */

int rt_state_take_result(void) { return SDL_SetAtomicInt(&result, 0); }

static void load_result(int r) {
    if (strcmp(rt_state_load_path, rt_state_resume_path)) SDL_SetAtomicInt(&result, r);
}

/* The writer thread's one file: the snapshot and where it goes (set: pending or being written). */
static SDL_Mutex *write_lock;
static SDL_Condition *write_cond;
static uint8_t *write_buf;
static size_t write_len;
static char write_path[1024];
static char write_side_path[1100], write_side[96]; /* and a small file written after it (or none): the .sav-id */
static int writing;

static int write_file(const char *path, const uint8_t *buf, size_t len) {
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    int ok = f && fwrite(buf, 1, len, f) == len;
    if (f && fclose(f) != 0) ok = 0;
    if (ok) ok = SDL_RenamePath(tmp, path);
    if (!ok) SDL_RemovePath(tmp);
    return ok;
}

static int writer_main(void *arg) {
    (void)arg;
    SDL_LockMutex(write_lock);
    for (;;) {
        while (!writing) SDL_WaitCondition(write_cond, write_lock);
        char path[1024];
        snprintf(path, sizeof path, "%s", write_path);
        uint8_t *buf = write_buf;
        size_t len = write_len;
        char side_path[1100], side[96];
        snprintf(side_path, sizeof side_path, "%s", write_side_path);
        snprintf(side, sizeof side, "%s", write_side);
        SDL_UnlockMutex(write_lock);
        int ok = write_file(path, buf, len);
        if (ok && side_path[0] && !write_file(side_path, (const uint8_t *)side, strlen(side))) ok = 0;
        if (ok) rt_log("state: saved %s", path);
        else rt_log("state: saving %s failed", path);
        if (!side_path[0]) SDL_SetAtomicInt(&result, ok ? RT_STATE_SAVED : RT_STATE_SAVE_FAILED);
        SDL_LockMutex(write_lock);
        writing = 0; /* its buffer is the next snapshot's (save) */
        SDL_BroadcastCondition(write_cond);
    }
    return 0;
}

int rt_state_writing(void) {
    if (!write_lock) return 0;
    SDL_LockMutex(write_lock);
    int w = writing;
    SDL_UnlockMutex(write_lock);
    return w;
}

int rt_state_wait_written(uint32_t timeout_ms) {
    if (!write_lock) return 1;
    Uint64 end = SDL_GetTicks() + timeout_ms;
    SDL_LockMutex(write_lock);
    while (writing && SDL_GetTicks() < end) SDL_WaitConditionTimeout(write_cond, write_lock, 10);
    int done = !writing;
    SDL_UnlockMutex(write_lock);
    return done;
}

/* Hands a snapshot to the writer thread (started the first time), with the side file to write once it is written
 * (side_path NULL: none); 0 if it cannot start (tried again next time). */
static int write_async(const char *path, uint8_t *buf, size_t len, const char *side_path, const char *side) {
    if (!write_lock) {
        write_lock = SDL_CreateMutex(), write_cond = SDL_CreateCondition();
        SDL_Thread *t = write_lock && write_cond ? SDL_CreateThread(writer_main, "state writer", NULL) : NULL;
        if (!t) {
            rt_log("state: no writer thread: %s", SDL_GetError());
            if (write_lock) SDL_DestroyMutex(write_lock);
            if (write_cond) SDL_DestroyCondition(write_cond);
            write_lock = NULL, write_cond = NULL;
            return 0;
        }
        SDL_DetachThread(t);
    }
    SDL_LockMutex(write_lock);
    snprintf(write_side_path, sizeof write_side_path, "%s", side_path ? side_path : "");
    snprintf(write_side, sizeof write_side, "%s", side ? side : "");
    snprintf(write_path, sizeof write_path, "%s", path);
    write_buf = buf, write_len = len, writing = 1;
    SDL_BroadcastCondition(write_cond);
    SDL_UnlockMutex(write_lock);
    return 1;
}

static void put(RtStateIO *s, const void *p, size_t n) {
    if (s->len + n > s->cap) {
        size_t cap = s->cap ? s->cap : 8u << 20;
        while (cap < s->len + n) cap *= 2;
        uint8_t *b = SDL_realloc(s->buf, cap);
        if (!b) {
            s->ok = 0;
            return;
        }
        s->buf = b, s->cap = cap;
    }
    memcpy(s->buf + s->len, p, n);
    s->len += n;
}

int rt_state_loading(const RtStateIO *s) { return s->mode == MODE_APPLY && s->ok; }
int rt_state_saving(const RtStateIO *s) { return s->mode == MODE_SAVE; }

void rt_state_bytes(RtStateIO *s, const char *tag, void *p, size_t n) {
    if (!s->ok) return;
    char t[TAG_LEN] = {0};
    strncpy(t, tag, TAG_LEN - 1);
    uint32_t n32 = (uint32_t)n;
    if (s->mode == MODE_SAVE) {
        put(s, t, TAG_LEN), put(s, &n32, 4), put(s, p, n);
        return;
    }
    char ft[TAG_LEN];
    uint32_t fn;
    if (fread(ft, 1, TAG_LEN, s->f) != TAG_LEN || fread(&fn, 4, 1, s->f) != 1) {
        rt_log("state: file ends before block '%s'", tag);
        s->ok = 0;
        return;
    }
    if (memcmp(ft, t, TAG_LEN) != 0 || fn != n32) {
        rt_log("state: expected block '%s' (%u bytes), found '%.31s' (%u bytes): saved by an incompatible build", tag,
               n32, ft, fn);
        s->ok = 0;
        return;
    }
    if (s->mode == MODE_APPLY) {
        if (fread(p, 1, n, s->f) != n) s->ok = 0;
    } else if (fseek(s->f, (long)n, SEEK_CUR) != 0) {
        s->ok = 0;
    }
}

int rt_state_optional(RtStateIO *s, const char *tag, void *p, size_t n) {
    if (s->ok && s->mode != MODE_SAVE) {
        long at = ftell(s->f);
        if (fgetc(s->f) == EOF) { /* the file ends here: not in this state */
            clearerr(s->f);
            return 0;
        }
        fseek(s->f, at, SEEK_SET);
    }
    rt_state_bytes(s, tag, p, n);
    return s->ok;
}

static void all_state(RtStateIO *s) {
    struct { char magic[8]; uint32_t version; char game[4]; } hdr, want;
    memcpy(want.magic, STATE_MAGIC, 8);
    want.version = STATE_VERSION;
    memcpy(want.game, rt_rom.data + 0x0C, 4);
    hdr = want;
    if (s->mode == MODE_SAVE) {
        RT_STATE(s, hdr);
    } else {
        int mode = s->mode;
        s->mode = MODE_APPLY; /* the header is read in both passes */
        RT_STATE(s, hdr);
        s->mode = mode;
        if (s->ok && memcmp(&hdr, &want, sizeof hdr) != 0) {
            rt_log("state: not a save state of this game / format version");
            s->ok = 0;
        }
    }
    memory_state(s);
    cpu_state(s);
    sched_state(s);
    video_state(s);
    pxi_state(s);
    card_state(s);
    snd_state(s);
    spu_state(s);
    threads_state(s);
    ws_state(s); /* optional */
    ss_state(s); /* optional */
    mm_dialog_state(s); /* optional */
}

/* Saving: the snapshot, handed to the writer thread. Its buffer is kept for the next one (one is written at a time),
 * so a snapshot copies into memory already in use instead of new pages. */
static int save(const char *path, const char *side_path, const char *side) {
    static uint8_t *kept;
    static size_t kept_cap;
    RtStateIO s = {MODE_SAVE, NULL, 1, kept, 0, kept_cap};
    Uint64 t0 = SDL_GetPerformanceCounter();
    all_state(&s);
    kept = s.buf, kept_cap = s.cap;
    rt_log("state: snapshot %u us", (unsigned)((SDL_GetPerformanceCounter() - t0) * 1000000 / SDL_GetPerformanceFrequency()));
    return s.ok && write_async(path, s.buf, s.len, side_path, side);
}

static int run(const char *path, int mode) {
    RtStateIO s = {mode, fopen(path, "rb"), 1, NULL, 0, 0};
    if (!s.f) {
        rt_log("state: cannot open %s", path);
        return 0;
    }
    all_state(&s);
    if (fclose(s.f) != 0) s.ok = 0;
    return s.ok;
}

/* Game thread, from rt_poll. */
void rt_state_poll(CPU *cpu) {
    int req = rt_state_request;
    if (req != RT_STATE_REBOOT && attract_running()) { /* its game is not the player's: nothing to save or load into;
                                                          * over, the request took the place of its reboot */
        SDL_CompareAndSwapAtomicInt((SDL_AtomicInt *)(void *)&rt_state_request, req, attract_over() ? RT_STATE_REBOOT : 0);
        return;
    }
    if (req == RT_STATE_SAVE || req == RT_STATE_SAVE_RESUME) {
        /* The running thread must be at a poll with a known address, outside interrupt handlers. */
        if (mm_is_open() && cpu->poll_pc != rt_menu_door()) return; /* a modern menu saves between its waits */
        if (cpu != rt_cur_cpu || !cpu->poll_pc || cpu->irq_depth || !rt_threads_can_save()) return;
        if (rt_state_writing()) return; /* the last one is still being written: this one waits, play does not */
        char path[1024], side_path[1100], side[96];
        int ok;
        if (req == RT_STATE_SAVE_RESUME) { /* with its .sav-id (card_backup_id), written after it */
            snprintf(path, sizeof path, "%s", rt_state_resume_path);
            snprintf(side_path, sizeof side_path, "%s.sav-id", path);
            card_backup_id(side, sizeof side);
            ok = save(path, side_path, side);
        } else { /* rt_state_save_path is for this save alone */
            snprintf(path, sizeof path, "%s", rt_state_save_path[0] ? rt_state_save_path : rt_rom.state_path);
            rt_state_save_path[0] = 0;
            ok = save(path, NULL, NULL);
            if (!ok) SDL_SetAtomicInt(&result, RT_STATE_SAVE_FAILED); /* else the writer says how it went */
        }
        /* Cleared once the writer has the file (whoever waits on the request then waits for the writer), unless
         * another was asked for meanwhile (the player's save, a load, a reboot). */
        SDL_CompareAndSwapAtomicInt((SDL_AtomicInt *)(void *)&rt_state_request, req, 0);
        if (ok) rt_log("state: saving %s (frame %llu)", path, (unsigned long long)rt_frame_count);
        else rt_log("state: saving %s failed", path);
    } else if (rt_state_request == RT_STATE_LOAD) {
        rt_state_request = 0;
        if (!rt_state_load_path[0]) snprintf(rt_state_load_path, sizeof rt_state_load_path, "%s", rt_rom.state_path);
        if (!run(rt_state_load_path, MODE_VERIFY)) {
            rt_log("state: not loading %s", rt_state_load_path);
            snprintf(rt_state_refused, sizeof rt_state_refused, "%s", rt_state_load_path);
            load_result(RT_STATE_LOAD_FAILED);
            return;
        }
        movie_reset(), mm_reset(), attract_drop();
        rt_threads_restart(0); /* continues in rt_state_apply_requested, on the scheduler */
    } else if (rt_state_request == RT_STATE_REBOOT) {
        rt_state_request = 0;
        rt_log("reboot");
        movie_reset(), mm_reset(), attract_drop();
        rt_threads_restart(1); /* continues in rt_boot, on a new boot thread */
    }
}

/* The ROM archive keeps the ROM's file tables in main RAM (FS_LoadTable): a state holds the tables of the ROM it was
 * saved with. Mods change the ROM as it is built (gfx_mod.c moves a grown file after the ROM's end, translation.c
 * patches it), so a state saved with other mods would read moved files where they no longer are: with the font mods
 * removed, the game Clear screen read its messages (msg/big/start.msg...) from the empty space past the files, all
 * 0xFF, and showed rows of one letter. Copied again from this ROM, the tables match the files it holds.
 * The archive (NitroSDK FSArchive) is found by its name "rom" and the ROM offsets of its tables. */
static void refresh_rom_tables(void) {
    uint32_t fat_off = (uint32_t)rt_rom.data[0x48] | (uint32_t)rt_rom.data[0x49] << 8 | (uint32_t)rt_rom.data[0x4A] << 16 |
                       (uint32_t)rt_rom.data[0x4B] << 24;
    uint32_t fnt_off = (uint32_t)rt_rom.data[0x40] | (uint32_t)rt_rom.data[0x41] << 8 | (uint32_t)rt_rom.data[0x42] << 16 |
                       (uint32_t)rt_rom.data[0x43] << 24;
    enum { NAME = 0, FAT = 0x2c, FAT_SIZE = 0x30, FNT = 0x34, FNT_SIZE = 0x38, FAT_ROM = 0x3c, FNT_ROM = 0x40 };
    for (uint32_t o = 0; o + FNT_ROM + 4 <= RT_MAIN_RAM_SIZE; o += 4) {
        uint32_t a = 0x02000000u + o;
        if (rt_r32(a + NAME) != 0x006d6f72u || rt_r32(a + FAT_ROM) != fat_off || rt_r32(a + FNT_ROM) != fnt_off) continue;
        const uint32_t tables[2][3] = {{FAT, FAT_SIZE, fat_off}, {FNT, FNT_SIZE, fnt_off}};
        for (int t = 0; t < 2; t++) {
            uint32_t at = rt_r32(a + tables[t][0]), size = rt_r32(a + tables[t][1]), from = tables[t][2];
            if (!RT_IS_MAIN(at) || (at & (RT_MAIN_RAM_SIZE - 1)) + (uint64_t)size > RT_MAIN_RAM_SIZE ||
                (uint64_t)from + size > rt_rom.size)
                continue; /* not loaded into RAM: read from the card, as it is now */
            memcpy(&rt_main_ram[at & (RT_MAIN_RAM_SIZE - 1)], rt_rom.data + from, size);
        }
        return;
    }
}

/* Scheduler, with every game thread stopped: apply the state checked by rt_state_poll. */
void rt_state_apply_requested(void) {
    if (!run(rt_state_load_path, MODE_APPLY)) rt_fatal(NULL, "state: loading %s failed after checking it", rt_state_load_path);
    refresh_rom_tables();
    rt_log("state: loaded %s (frame %llu)", rt_state_load_path, (unsigned long long)rt_frame_count);
    load_result(RT_STATE_LOADED);
    cheevos_reset();
    la_state_loaded();
}
