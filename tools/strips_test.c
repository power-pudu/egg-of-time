/* Test of the renderer's strip pool (runtime/strips.c): every column of a range run once, strip edges on 8s from the
 * range's start, narrow ranges on the caller alone, and helpers asleep once idle.
 *
 *   cmake --build build --target strips_test && build/strips_test.exe */
#include <SDL3/SDL.h>
#include <stdio.h>

#include "../runtime/strips.h"

#define COLS 1024
#define BASE 128 /* column x is counts[x + BASE] */

static int counts[COLS];
static struct { int strip, x0, x1; } seen[STRIPS_MAX * 2];
static SDL_AtomicInt n_seen;

static void count_strip(void *ctx, int strip, int x0, int x1) {
    (void)ctx;
    for (int x = x0; x < x1; x++) counts[x + BASE]++;
    int k = SDL_AddAtomicInt(&n_seen, 1);
    if (k < (int)SDL_arraysize(seen)) seen[k].strip = strip, seen[k].x0 = x0, seen[k].x1 = x1;
}

static int fail(const char *what, int threads, int x0, int x1) {
    printf("strips test FAIL: %s (threads %d, range %d..%d)\n", what, threads, x0, x1);
    return 1;
}

static int check_range(int threads, int x0, int x1, int reps) {
    SDL_memset(counts, 0, sizeof counts);
    for (int r = 0; r < reps; r++) {
        SDL_SetAtomicInt(&n_seen, 0);
        strips_run(count_strip, NULL, x0, x1);
    }
    for (int x = -BASE; x < COLS - BASE; x++) {
        int want = x >= x0 && x < x1 ? reps : 0;
        if (counts[x + BASE] != want) return fail("a column not run exactly once per run", threads, x0, x1);
    }
    int n = SDL_GetAtomicInt(&n_seen);
    if (n > strips_count()) return fail("more strips than strips_count", threads, x0, x1);
    for (int k = 0; k < n; k++) {
        if (seen[k].strip < 0 || seen[k].strip >= strips_count()) return fail("strip index out of range", threads, x0, x1);
        if ((seen[k].x0 - x0) % 8) return fail("strip start not on 8 columns", threads, x0, x1);
        if (seen[k].x1 != x1 && (seen[k].x1 - x0) % 8) return fail("strip end not on 8 columns", threads, x0, x1);
    }
    if (x1 - x0 < 64 && (n != 1 || seen[0].strip != 0)) return fail("narrow range not one strip", threads, x0, x1);
    return 0;
}

int main(int argc, char **argv) {
    (void)argc, (void)argv;
    static const int thread_counts[] = {1, 2, 3, 6};
    static const int ranges[][2] = {{0, 256}, {0, 342}, {-43, 299}, {0, 40}, {5, 13}};
    for (size_t t = 0; t < SDL_arraysize(thread_counts); t++) {
        char v[8];
        SDL_snprintf(v, sizeof v, "%d", thread_counts[t]);
        SDL_setenv_unsafe("EGG_RENDER_THREADS", v, 1);
        strips_init();
        if (strips_count() != thread_counts[t]) return fail("strips_count not EGG_RENDER_THREADS", thread_counts[t], 0, 0);
        for (size_t r = 0; r < SDL_arraysize(ranges); r++)
            if (check_range(thread_counts[t], ranges[r][0], ranges[r][1], 1)) return 1;
        if (check_range(thread_counts[t], 0, 342, 10000)) return 1;
        SDL_Delay(5);
        if (strips_sleeping() != thread_counts[t] - 1) return fail("helpers not asleep when idle", thread_counts[t], 0, 0);
        strips_shutdown();
    }
    printf("strips test PASS\n");
    return 0;
}
