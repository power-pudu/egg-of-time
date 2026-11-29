/* Test of the renderer's strip pools (runtime/strips.c): every column of a range run once, chunk edges on 8s from the
 * range's start and in chunk order, narrow ranges on the caller alone, both pools at once (pool 1 from the side
 * thread), and every thread asleep once idle.
 *
 *   cmake --build build --target strips_test && build/strips_test.exe */
#include <SDL3/SDL.h>
#include <stdio.h>

#include "../runtime/strips.h"

#define COLS 1024
#define BASE 128 /* column x is counts[x + BASE] */

typedef struct Run {
    int pool;
    int counts[COLS];
    struct { int worker, x0, x1; } seen[STRIPS_CHUNKS_MAX]; /* by chunk */
    SDL_AtomicInt n_seen;
    int x0, x1, reps, failed;
    const char *why;
} Run;

static void count_strip(void *ctx, int worker, int chunk, int x0, int x1) {
    Run *r = ctx;
    for (int x = x0; x < x1; x++) r->counts[x + BASE]++;
    SDL_AddAtomicInt(&r->n_seen, 1);
    if (chunk >= 0 && chunk < STRIPS_CHUNKS_MAX) r->seen[chunk].worker = worker, r->seen[chunk].x0 = x0, r->seen[chunk].x1 = x1;
    else r->seen[0].worker = -1; /* out of range: fails below */
}

static int bad(Run *r, const char *why) {
    r->failed = 1, r->why = why;
    return 1;
}

static int check(Run *r) {
    int x0 = r->x0, x1 = r->x1;
    SDL_memset(r->counts, 0, sizeof r->counts);
    for (int k = 0; k < r->reps; k++) {
        SDL_SetAtomicInt(&r->n_seen, 0);
        strips_run(r->pool, count_strip, r, x0, x1);
    }
    for (int x = -BASE; x < COLS - BASE; x++)
        if (r->counts[x + BASE] != (x >= x0 && x < x1 ? r->reps : 0)) return bad(r, "a column not run exactly once per run");
    int n = SDL_GetAtomicInt(&r->n_seen);
    if (n > STRIPS_CHUNKS_MAX) return bad(r, "more chunks than STRIPS_CHUNKS_MAX");
    for (int k = 0; k < n; k++) {
        if (r->seen[k].worker < 0 || r->seen[k].worker >= STRIPS_THREADS_MAX) return bad(r, "worker out of range");
        if (r->seen[k].x0 != (k ? r->seen[k - 1].x1 : x0)) return bad(r, "chunks not in column order");
        if ((r->seen[k].x0 - x0) % 8) return bad(r, "chunk start not on 8 columns");
        if (r->seen[k].x1 != x1 && (r->seen[k].x1 - x0) % 8) return bad(r, "chunk end not on 8 columns");
    }
    if (n && r->seen[n - 1].x1 != x1) return bad(r, "last chunk not at the range's end");
    if (x1 - x0 < 64 && (n != 1 || r->seen[0].worker != 0)) return bad(r, "narrow range not one chunk on the caller");
    return 0;
}

static void side_job(void *ctx) { check(ctx); }

static int fail(const Run *r, int threads) {
    printf("strips test FAIL: %s (threads %d, pool %d, range %d..%d)\n", r->why, threads, r->pool, r->x0, r->x1);
    return 1;
}

int main(int argc, char **argv) {
    (void)argc, (void)argv;
    static const int thread_counts[] = {1, 2, 3, 6, 12};
    static const int ranges[][2] = {{0, 256}, {0, 342}, {-43, 299}, {0, 40}, {5, 13}};
    static Run a, b;
    for (size_t t = 0; t < SDL_arraysize(thread_counts); t++) {
        int threads = thread_counts[t];
        char v[8];
        SDL_snprintf(v, sizeof v, "%d", threads);
        SDL_setenv_unsafe("EGG_RENDER_THREADS", v, 1);
        strips_init();
        if (strips_threads() != threads) {
            printf("strips test FAIL: %d threads, not %d\n", strips_threads(), threads);
            return 1;
        }
        for (int pool = 0; pool < 2; pool++) /* each pool from the game thread */
            for (size_t k = 0; k < SDL_arraysize(ranges); k++) {
                a = (Run){.pool = pool, .x0 = ranges[k][0], .x1 = ranges[k][1], .reps = 1};
                if (check(&a)) return fail(&a, threads);
            }
        /* both at once: pool 1 on the side thread */
        a = (Run){.pool = 0, .x0 = 0, .x1 = 342, .reps = 5000};
        b = (Run){.pool = 1, .x0 = -43, .x1 = 299, .reps = 5000};
        int on_side = 0; /* asleep, the side thread is woken and not used: the next call finds it awake */
        for (Uint64 end = SDL_GetTicks() + 2000; threads >= 2 && !(on_side = strips_side(side_job, &b)) && SDL_GetTicks() < end;) {}
        if (on_side != (threads >= 2)) {
            printf("strips test FAIL: side thread %s (threads %d)\n", on_side ? "ran" : "did not run", threads);
            return 1;
        }
        if (!on_side) check(&b);
        check(&a);
        strips_side_wait();
        if (a.failed) return fail(&a, threads);
        if (b.failed) return fail(&b, threads);
        for (int ms = 0; ms < 2000 && strips_sleeping() != threads - 1; ms++) SDL_Delay(1); /* more threads than cores: a while */
        if (strips_sleeping() != threads - 1) {
            printf("strips test FAIL: %d of %d threads asleep when idle\n", strips_sleeping(), threads - 1);
            return 1;
        }
        strips_shutdown();
    }
    printf("strips test PASS\n");
    return 0;
}
