/* The renderer's strip pool: a line's column work split into strips, the first run by the caller, the others by
 * helper threads, all done before strips_run returns. EGG_RENDER_THREADS sets the strips (1: the caller alone);
 * by default the logical cores less two, at most STRIPS_MAX. Helpers spin while lines come and sleep once idle. */
#ifndef EGG_STRIPS_H
#define EGG_STRIPS_H

#define STRIPS_MAX 6

/* Runs over [x0, x1); strip is 0..strips_count()-1. */
typedef void (*StripFn)(void *ctx, int strip, int x0, int x1);

void strips_init(void); /* starts the helpers (once; again after strips_shutdown) */
int strips_count(void); /* the strips a run is split into at most */
/* Splits [x0, x1) into strips whose edges are x0 + 8k, runs them, returns once all are done. A range under 64
 * columns runs as strip 0 on the caller. Called from one thread (the game's). */
void strips_run(StripFn fn, void *ctx, int x0, int x1);
int strips_sleeping(void);   /* helpers asleep now (test) */
void strips_shutdown(void);  /* stops the helpers (test) */

#endif
