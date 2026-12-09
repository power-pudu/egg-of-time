/* The renderer's strip pools: a line's column work split into chunks, which the threads take in turn as each is
 * free (a slow core takes fewer), all done before strips_run returns. There are two pools, one by screen engine:
 * pool 0's caller is the game thread, pool 1's the side thread (strips_side), which draws the bottom screen's line
 * while the game thread draws the top one's. The helpers, and each caller while it waits, take either pool's chunks.
 * EGG_RENDER_THREADS sets the threads in all (1: the game thread alone; 2: and the side thread; more: and helpers);
 * by default 2 on a PC and the logical cores less one on Android (at most 4), at most STRIPS_THREADS_MAX. Helpers
 * spin while lines come and sleep once idle. Unless EGG_RENDER_THREADS is set, only as many draw as the game thread
 * needs (strips_frame); the others sleep. */
#ifndef EGG_STRIPS_H
#define EGG_STRIPS_H

#include <SDL3/SDL_stdinc.h>

#define STRIPS_THREADS_MAX 12 /* the game thread, the side thread and helpers */
#define STRIPS_CHUNKS_MAX 16  /* chunks a run is split into at most */

/* Runs over [x0, x1). worker (0..STRIPS_THREADS_MAX-1) is the thread (0 the game's, 1 the side one, 2.. helpers),
 * for what each keeps of its own; chunk (0..STRIPS_CHUNKS_MAX-1) the chunk's place from the left, for what is added
 * up in column order. */
typedef void (*StripFn)(void *ctx, int worker, int chunk, int x0, int x1);

void strips_init(void); /* starts the threads (once; again after strips_shutdown) */
/* Splits [x0, x1) into chunks of 16 columns or more whose edges are x0 + 8k, runs them, returns once all are
 * done. A range under 64 columns runs as chunk 0 on the caller. Pool 0 is called from the game thread, pool 1 from
 * the side thread (in a strips_side job) or, with no side job running, from the game thread. */
void strips_run(int pool, StripFn fn, void *ctx, int x0, int x1);
/* Runs fn(ctx) on the side thread, returning at once (0: no side thread awake, nothing run); strips_side_wait
 * returns once it is done. One at a time, from the game thread. */
int strips_side(void (*fn)(void *ctx), void *ctx);
void strips_side_wait(void);
int strips_sleeping(void);   /* helpers and side thread asleep now (test) */
int strips_threads(void);    /* all of them, the game thread's included */
int strips_worker(void);     /* the calling thread's worker number (StripFn) */
int strips_level(void);      /* threads drawing now, the game thread's not counted */
/* Once a frame, from the game thread: the time it slept waiting for an interrupt since the last call, and whether
 * the frame begins behind the host clock. Sets how many threads draw. */
void strips_frame(Uint64 idle_ns, int behind);
/* The host's time (SDL_GetTicksNS), for the scheduler: as the side thread last read it while it waits for a job, else
 * read now. Never earlier than a time it gave before. From the game thread. */
Uint64 strips_ticks_ns(void);
void strips_shutdown(void);  /* stops the threads (test) */

#endif
