/* The renderer's strip pool (strips.h). A run publishes its job and bumps gen; each helper runs its strip and
 * decrements left; the caller runs strip 0 and spins until left is 0. SDL's atomics are sequentially consistent:
 * the job written before gen is seen by the helpers, and their writes before left by the caller. A helper that has
 * seen no new gen for SPIN_NS sleeps on its semaphore, which the next run posts. */
#include <SDL3/SDL.h>

#include "strips.h"

#define SPIN_NS 200000 /* lines come every ~60 us while a frame draws; idle longer than this, sleep */
#define MIN_COLS 64    /* a range narrower than this runs on the caller alone */

typedef struct Helper {
    SDL_Thread *thread;
    SDL_Semaphore *wake;
    SDL_AtomicInt sleeping;
    int index; /* its strip */
    int seen;  /* the last run it has done: gen as it was started */
} Helper;

static Helper helpers[STRIPS_MAX - 1];
static int n_helpers, started;
static SDL_AtomicInt gen, left, quit;
static StripFn job_fn;
static void *job_ctx;
static int job_x[STRIPS_MAX + 1], job_n; /* strip k: job_x[k]..job_x[k+1]; job_n strips this run */

static void run_strip(int k) {
    if (k < job_n) job_fn(job_ctx, k, job_x[k], job_x[k + 1]);
}

static int helper_main(void *arg) {
    Helper *h = arg;
    int seen = h->seen;
    for (;;) {
        Uint64 since = SDL_GetTicksNS();
        int g;
        while ((g = SDL_GetAtomicInt(&gen)) == seen) {
            if (SDL_GetAtomicInt(&quit)) return 0;
            SDL_CPUPauseInstruction();
            if (SDL_GetTicksNS() - since < SPIN_NS) continue;
            SDL_SetAtomicInt(&h->sleeping, 1);
            if (SDL_GetAtomicInt(&gen) == seen && !SDL_GetAtomicInt(&quit)) SDL_WaitSemaphore(h->wake);
            SDL_SetAtomicInt(&h->sleeping, 0);
            since = SDL_GetTicksNS();
        }
        seen = g;
        run_strip(h->index);
        SDL_AddAtomicInt(&left, -1);
    }
}

void strips_init(void) {
    if (started) return;
    started = 1;
    int want;
    const char *v = SDL_getenv("EGG_RENDER_THREADS");
    if (v && *v) want = SDL_atoi(v) - 1;
    else want = SDL_GetNumLogicalCPUCores() - 2;
    n_helpers = SDL_clamp(want, 0, STRIPS_MAX - 1);
    SDL_SetAtomicInt(&quit, 0);
    for (int i = 0; i < n_helpers; i++) {
        Helper *h = &helpers[i];
        h->index = i + 1, h->seen = SDL_GetAtomicInt(&gen);
        h->wake = SDL_CreateSemaphore(0);
        SDL_SetAtomicInt(&h->sleeping, 0);
        h->thread = h->wake ? SDL_CreateThread(helper_main, "strip", h) : NULL;
        if (!h->thread) { /* no thread: the strips there are fewer */
            if (h->wake) SDL_DestroySemaphore(h->wake);
            n_helpers = i;
            break;
        }
    }
}

int strips_count(void) { return n_helpers + 1; }

void strips_run(StripFn fn, void *ctx, int x0, int x1) {
    int n = n_helpers + 1, tiles = (x1 - x0 + 7) / 8;
    if (x1 - x0 < MIN_COLS || n == 1) {
        if (x1 > x0) fn(ctx, 0, x0, x1);
        return;
    }
    if (n > tiles) n = tiles;
    job_fn = fn, job_ctx = ctx, job_n = n;
    for (int k = 0; k <= n; k++) job_x[k] = k == n ? x1 : x0 + tiles * k / n * 8;
    SDL_SetAtomicInt(&left, n_helpers);
    SDL_AddAtomicInt(&gen, 1);
    for (int i = 0; i < n_helpers; i++)
        if (SDL_GetAtomicInt(&helpers[i].sleeping)) SDL_SignalSemaphore(helpers[i].wake);
    run_strip(0);
    while (SDL_GetAtomicInt(&left)) SDL_CPUPauseInstruction();
}

int strips_sleeping(void) {
    int n = 0;
    for (int i = 0; i < n_helpers; i++) n += SDL_GetAtomicInt(&helpers[i].sleeping);
    return n;
}

void strips_shutdown(void) {
    if (!started) return;
    SDL_SetAtomicInt(&quit, 1);
    for (int i = 0; i < n_helpers; i++) SDL_SignalSemaphore(helpers[i].wake);
    for (int i = 0; i < n_helpers; i++) SDL_WaitThread(helpers[i].thread, NULL), SDL_DestroySemaphore(helpers[i].wake);
    n_helpers = 0, started = 0;
}
