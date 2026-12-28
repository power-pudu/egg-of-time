/* Threads and cores on Android.
 *
 * The system places a thread by how much of the time it runs. The game thread sleeps between batches of lines, so it
 * passes for light work and is put on a slow core at a low clock, while the threads that wait for it spinning
 * (strips.c) pass for heavy work and are given the fast ones: on a chip with two fast cores (Helio G85: 2 Cortex-A75 and
 * 6 A55) the game then has none left. So the game thread and the side thread are kept on the fast cores, the
 * helpers off them, as keep_on_fast_cores (main.c) does on Windows, and the game goes before other work there.
 *
 * The fast cores are those above the slowest kind, by the kernel's cpu_capacity, else by their highest clock. With one
 * kind only, nothing is changed but the priorities. EGG_CORES=0 leaves all of it to the system. */
#if defined(__ANDROID__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE /* sched_setaffinity */
#endif
#include "cores.h"

#ifdef __ANDROID__
#include <sched.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <unistd.h>

#include <SDL3/SDL.h>

#include "rt.h"

#define THREADS_MAX 16
#define CPUS_MAX 32

typedef struct Placed { atomic_int tid; int part; } Placed;
static Placed placed[THREADS_MAX];
static atomic_int n_placed;
static cpu_set_t fast, slow, all;
static int n_fast, off;
static SDL_InitState looked;

static long read_number(int cpu, const char *what) {
    char path[96], text[32];
    snprintf(path, sizeof path, "/sys/devices/system/cpu/cpu%d/%s", cpu, what);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    long v = fgets(text, sizeof text, f) ? strtol(text, NULL, 10) : 0;
    fclose(f);
    return v;
}

/* The kinds of core, once. */
static void look(void) {
    if (!SDL_ShouldInit(&looked)) return;
    const char *v = SDL_getenv("EGG_CORES");
    off = v && *v == '0';
    int cpus = SDL_min((int)sysconf(_SC_NPROCESSORS_CONF), CPUS_MAX);
    static const char *const what[] = {"cpu_capacity", "cpufreq/cpuinfo_max_freq"};
    CPU_ZERO(&fast);
    CPU_ZERO(&slow);
    CPU_ZERO(&all);
    for (int i = 0; i < cpus; i++) CPU_SET(i, &all);
    for (int k = 0; k < 2 && !n_fast && !off; k++) {
        long rate[CPUS_MAX], lowest = 0;
        int known = 1;
        for (int i = 0; i < cpus; i++) {
            rate[i] = read_number(i, what[k]);
            known &= rate[i] > 0;
            if (!i || rate[i] < lowest) lowest = rate[i];
        }
        for (int i = 0; known && i < cpus; i++) n_fast += rate[i] > lowest;
        for (int i = 0; n_fast && i < cpus; i++) CPU_SET(i, rate[i] > lowest ? &fast : &slow);
        if (n_fast) rt_log("cores: %d of %d are fast (by %s)", n_fast, cpus, what[k]);
    }
    if (!n_fast) rt_log("cores: %d, %s", cpus, off ? "left to the system" : "of one kind");
    SDL_SetInitialized(&looked, true);
}

int cores_fast(void) {
    look();
    return n_fast;
}

/* tid's cores for its part. The side thread shares the fast cores where there are two or more. */
static int place(int tid, int part) {
    const cpu_set_t *on = part == CORES_GAME || (part == CORES_SIDE && n_fast > 1) ? &fast
                          : part == CORES_HELPER && n_fast < 3                         ? &slow
                                                                                       : &all;
    return sched_setaffinity(tid, sizeof *on, on);
}

static const int nice_of[] = {[CORES_GAME] = -10, [CORES_SIDE] = -10, [CORES_HELPER] = -4, [CORES_DISPLAY] = -8, [CORES_OTHER] = 0};

void cores_take(int part) {
    look();
    if (off) return;
    int tid = gettid();
    if (setpriority(PRIO_PROCESS, (id_t)tid, nice_of[part]) != 0) rt_log("cores: priority of part %d not set", part);
    if (part == CORES_GAME) prctl(PR_SET_TIMERSLACK, 5000ul, 0ul, 0ul, 0ul); /* ns: its sleeps end on time (50 us late by default) */
    if (!n_fast) return;
    if (place(tid, part) != 0) rt_log("cores: part %d stays where the system puts it", part);
    if (part == CORES_DISPLAY || part == CORES_OTHER) return; /* anywhere: nothing to put back */
    int i = atomic_fetch_add(&n_placed, 1);
    if (i < THREADS_MAX) placed[i].part = part, atomic_store(&placed[i].tid, tid);
}

void cores_making_threads(int on) {
    int tid = gettid(), part = on ? CORES_OTHER : CORES_GAME;
    look();
    if (off) return;
    setpriority(PRIO_PROCESS, (id_t)tid, nice_of[part]);
    if (n_fast) place(tid, part);
}

void cores_refresh(void) {
    int n = SDL_min(atomic_load(&n_placed), THREADS_MAX);
    for (int i = 0; i < n; i++) {
        int tid = atomic_load(&placed[i].tid);
        if (tid) place(tid, placed[i].part);
    }
}

#else

void cores_take(int part) { (void)part; }
void cores_making_threads(int on) { (void)on; }
void cores_refresh(void) {}
int cores_fast(void) { return 0; }

#endif
