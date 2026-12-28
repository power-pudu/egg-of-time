/* The renderer's strip pools (strips.h). A run publishes its job in its pool and bumps gen; every thread (the
 * helpers, the run's caller and, while it waits, the other pool's caller) takes chunks from either pool while one
 * has any, counting each done in its pool's done; the caller spins until all of its own are. It never waits for a
 * thread as such: one still waking (from sleep, or a core the system gave to another thread) finds the chunks
 * taken, and the side thread its job (take_side). Taken as each thread is free, a slow core (Intel's low-power ones, a
 * phone's little cores) holds up a line by a chunk at most, and neither screen's line waits while the other's has work left.
 *
 * A pool's next holds its run's number with the next chunk's (next_of), taken by compare-and-swap: a run first
 * closes it (its number, no chunk left), then writes the job's fields, then opens it. A thread that read next before
 * the close fails its swap, so it never takes a chunk while the fields change; one that took a chunk reads fields
 * that stay put until done counts it. The side thread waits the same way on its own counter for a strips_side job,
 * and is used only when awake. The atomics are C11's, inlined (SDL's are calls into its library, which a run makes
 * dozens of), and sequentially consistent. A thread that has seen no new job for SPIN_NS sleeps on its semaphore,
 * which the next job posts.
 *
 * Spinning while lines come keeps a core busy for each thread through the frame's drawing (on the S24 Ultra, 7
 * threads: 4.1 cores at the fair against 1 core drawing alone, both at 60 fps; the battery drained and weaker phones
 * stuttered, the spinning threads taking cores from the game thread). So only as many draw as the game thread needs
 * (strips_frame): level 0 the game thread alone, 1 and the side thread, 2.. and that many helpers less one. The
 * threads above the level sleep and are not woken. */
#include <SDL3/SDL.h>
#include <stdatomic.h>
#ifndef _WIN32
#include <sched.h>
#endif

#include "cores.h"
#include "strips.h"

#ifdef __ANDROID__
#define SPIN_NS 80000   /* lines come in batches there (sched.c HALT_LINES), one right after the other: asleep between them */
#else
#define SPIN_NS 200000  /* lines come every ~60 us while a frame draws; idle longer than this, sleep */
#endif
#define SPIN_CHECK 1024 /* spins between looks at the clock (a syscall on some 32-bit ARM kernels) */
#define WAIT_SPINS 2000 /* looks at another thread's work before giving up the core to it (some 20 us) */
#define MIN_COLS 64     /* a range narrower than this runs on the caller alone */
#define CHUNK_COLS 16   /* columns a chunk has at least */
#define CHUNK_BITS 5    /* next's chunk number: up to 30 (STRIPS_CHUNKS_MAX 16); CLOSED: none to take */
#define CLOSED ((1 << CHUNK_BITS) - 1)

/* Each counter on its own cache line: a thread taking a chunk does not take the line the others read the job from. */
typedef struct Padded { atomic_int v; char pad[60]; } Padded;

typedef struct Waiter { /* a thread that spins, then sleeps, until a counter moves */
    SDL_Thread *thread;
    SDL_Semaphore *wake;
    atomic_int sleeping;
    int worker; /* its worker number (strips.h) */
} Waiter;

typedef struct Pool {
    Padded next, done; /* next: next_of(run, the next chunk to take); done: chunks done this run */
    StripFn fn;
    void *ctx;
    int x0, x1, cols, n; /* chunk k: x0 + k * cols on, n chunks this run */
    int run;             /* the caller's: its last run's number */
} Pool;

static Pool pools[2];
static Padded gen; /* bumped by every run of either pool: the helpers wake for it */
static Waiter helpers[STRIPS_THREADS_MAX - 2];
static int n_helpers;
static Waiter side;
static Padded side_gen, side_done, side_taken; /* side_taken: the last job taken, by either thread (take_side) */
static void (*side_fn)(void *ctx);
static void *side_ctx;
static int side_on, started;
static atomic_int quit;
static atomic_int helpers_on; /* helpers below this draw (the level less 1); the others sleep (park) */
static atomic_int level;            /* set by the game thread (strips_frame), logged by the display's */
static int level_max, level_fixed;
static _Thread_local int my_worker; /* the calling thread's worker number: 0 but on the side thread */
/* The host clock as the side thread last read it, spinning between jobs (clock_live): reading the clock is a system
 * call on some 32-bit ARM kernels (1.3 us on the J7), and the scheduler reads it a thousand times a frame. */
static _Atomic uint64_t clock_ns;
static atomic_int clock_live;
static int clock_slow; /* reading the clock is slow here (measured at strips_init): the side thread publishes it */
#define CLOCK_SLOW_NS 250
#define CLOCK_SAME_MAX 64 /* reads of one published time before the clock is read itself (the side thread held up) */

/* One look more at work another thread is doing: spins, then lets the system run that thread here. Without that, the
 * waiting thread kept the core the other one was waiting for until its time slice ended, milliseconds for a line. */
static void wait_look(int *looks) {
    if (++*looks < WAIT_SPINS) {
        SDL_CPUPauseInstruction();
        return;
    }
#ifdef _WIN32
    SDL_Delay(0);
#else
    sched_yield();
#endif
}

/* The side job g is the calling thread's to run: whoever comes first. The game thread, done with its own line, does not
 * wait for a side thread that has not begun (its core taken by another program): it draws that line too. */
static int take_side(int g) {
    int before = (int)((unsigned)g - 1);
    return atomic_compare_exchange_strong(&side_taken.v, &before, g);
}

static int next_of(int run, int chunk) { return (int)((unsigned)run << CHUNK_BITS) | chunk; }

/* Takes one chunk of the pool's open run, if it has one left, and runs it; 0: none. */
static int take(Pool *p, int worker) {
    int v = atomic_load(&p->next.v);
    for (;;) {
        int k = v & CLOSED;
        if (k == CLOSED || k >= p->n) return 0;
        if (atomic_compare_exchange_weak(&p->next.v, &v, v + 1)) break; /* else v reloaded */
    }
    int k = v & CLOSED, x0 = p->x0 + k * p->cols;
    p->fn(p->ctx, worker, k, x0, SDL_min(x0 + p->cols, p->x1));
    atomic_fetch_add(&p->done.v, 1);
    return 1;
}

static int take_any(int worker) { return take(&pools[0], worker) | take(&pools[1], worker); }

/* Spins, then sleeps, until counter is no longer seen; returns its new value, or -1 to quit. With publish (the side
 * thread), it reads the clock as it spins, for strips_ticks_ns. */
static int await(Waiter *w, atomic_int *counter, int seen, int publish) {
    Uint64 since = SDL_GetTicksNS();
    int g, spins = 0;
    publish &= clock_slow;
    if (publish) atomic_store(&clock_ns, since), atomic_store(&clock_live, 1);
    while ((g = atomic_load(counter)) == seen) {
        if (publish) {
            Uint64 t = SDL_GetTicksNS();
            atomic_store(&clock_ns, t);
            if (t - since < SPIN_NS) continue;
            spins = SPIN_CHECK;
        } else {
            SDL_CPUPauseInstruction();
        }
        if (++spins < SPIN_CHECK) continue;
        spins = 0;
        if (atomic_load(&quit)) return -1;
        if (SDL_GetTicksNS() - since < SPIN_NS) continue;
        /* Whoever turns sleeping back to 0 posts the semaphore once (wake): the thread itself, if the counter moved
         * as it lay down, else it waits for that post (one, never a pile of them waking it later). */
        if (publish) atomic_store(&clock_live, 0);
        atomic_store(&w->sleeping, 1);
        int one = 1;
        if ((atomic_load(counter) == seen && !atomic_load(&quit)) || !atomic_compare_exchange_strong(&w->sleeping, &one, 0))
            SDL_WaitSemaphore(w->wake);
        since = SDL_GetTicksNS();
        if (publish) atomic_store(&clock_ns, since), atomic_store(&clock_live, 1);
    }
    if (publish) atomic_store(&clock_live, 0); /* a job: it reads no clock while it draws */
    return atomic_load(&quit) ? -1 : g;
}

static void wake(Waiter *w) {
    int one = 1;
    if (atomic_compare_exchange_strong(&w->sleeping, &one, 0)) SDL_SignalSemaphore(w->wake);
}

/* Sleeps while the helper is above the level: until strips_run wakes it, the level raised (or to quit). */
static void park(Waiter *w) {
    atomic_store(&w->sleeping, 1);
    int one = 1;
    if ((w->worker - 2 >= atomic_load(&helpers_on) && !atomic_load(&quit)) || !atomic_compare_exchange_strong(&w->sleeping, &one, 0))
        SDL_WaitSemaphore(w->wake);
}

static int helper_main(void *arg) {
    Waiter *w = arg;
    my_worker = w->worker;
    cores_take(CORES_HELPER);
    for (int seen = atomic_load(&gen.v);;) {
        while (w->worker - 2 >= atomic_load(&helpers_on) && !atomic_load(&quit)) park(w), seen = atomic_load(&gen.v);
        if ((seen = await(w, &gen.v, seen, 0)) < 0) return 0;
        while (take_any(w->worker)) {}
    }
}

static int side_main(void *arg) {
    Waiter *w = arg;
    my_worker = w->worker;
    cores_take(CORES_SIDE);
    for (int seen = 0;;) {
        if ((seen = await(w, &side_gen.v, seen, 1)) < 0) return 0;
        if (!take_side(seen)) continue;
        side_fn(side_ctx);
        atomic_store(&side_done.v, seen);
    }
}

static int start(Waiter *w, SDL_ThreadFunction fn, const char *name, int worker) {
    w->worker = worker;
    w->wake = SDL_CreateSemaphore(0);
    atomic_store(&w->sleeping, 0);
    w->thread = w->wake ? SDL_CreateThread(fn, name, w) : NULL;
    if (w->thread) return 1;
    if (w->wake) SDL_DestroySemaphore(w->wake);
    return 0;
}

static void stop(Waiter *w) { /* quit is set */
    wake(w);
    SDL_WaitThread(w->thread, NULL);
    SDL_DestroySemaphore(w->wake);
}

static void set_level(int l) {
    level = l;
    atomic_store(&helpers_on, SDL_max(l - 1, 0)); /* the parked ones stay asleep, the others are woken by the runs */
}

void strips_init(void) {
    if (started) return;
    started = 1;
    int threads;
    const char *v = SDL_getenv("EGG_RENDER_THREADS");
    if (v && *v) threads = SDL_atoi(v);
#ifdef __ANDROID__
    /* At most 4 (a mid-range phone's 2 fast cores and some of its slow ones, the rest left to the display, sound
     * and the system), and only as many as the level asks for. */
    else threads = SDL_min(SDL_GetNumLogicalCPUCores() - 1, 4);
#else
    /* A PC: the game thread and the side thread. More were no faster on a Core Ultra 7 258V (4 + 4 low-power
     * cores), and now and then Windows put the game thread on a low-power core, at a third of its speed. */
    else threads = 2;
#endif
    threads = SDL_clamp(threads, 1, STRIPS_THREADS_MAX);
    Uint64 t0 = SDL_GetTicksNS(), t1 = t0;
    for (int i = 0; i < 1000; i++) t1 = SDL_GetTicksNS();
    clock_slow = t1 - t0 > 1000 * CLOCK_SLOW_NS;
    atomic_store(&quit, 0);
    atomic_store(&side_gen.v, 0), atomic_store(&side_done.v, 0), atomic_store(&side_taken.v, 0);
    for (int p = 0; p < 2; p++) atomic_store(&pools[p].next.v, next_of(pools[p].run, CLOSED));
    side_on = threads >= 2 && start(&side, side_main, "video side", 1);
    n_helpers = 0;
    for (int i = 0; i < threads - 2 && side_on; i++) {
        if (!start(&helpers[i], helper_main, "strip", 2 + i)) break;
        n_helpers++;
    }
    level_max = side_on + n_helpers;
    level_fixed = v && *v; /* a test: all of them, always */
    set_level(level_fixed ? level_max : SDL_min(1, level_max));
}

void strips_run(int pool, StripFn fn, void *ctx, int x0, int x1) {
    Pool *p = &pools[pool];
    int on = atomic_load(&helpers_on), threads = 1 + (level >= 1) + on, worker = my_worker;
    if (x1 - x0 < MIN_COLS || threads == 1) {
        if (x1 > x0) fn(ctx, worker, 0, x0, x1);
        return;
    }
    int want = SDL_min(2 * threads, STRIPS_CHUNKS_MAX); /* two a thread: a slow one holds up half its share */
    int cols = SDL_max(CHUNK_COLS, (x1 - x0 + want - 1) / want);
    int run = ++p->run;
    /* Closed by an exchange: a read-modify-write, so the field writes below cannot be seen before it (after a plain
     * store they could on ARM: a thread then saw the last run still open with this run's n, took a chunk past its
     * end and ran this run's fn with the last run's ctx; the S24 crashed in bg_batch_strip). */
    atomic_exchange(&p->next.v, next_of(run, CLOSED));
    p->fn = fn, p->ctx = ctx, p->x0 = x0, p->x1 = x1, p->cols = (cols + 7) & ~7;
    p->n = (x1 - x0 + p->cols - 1) / p->cols;
    atomic_store(&p->done.v, 0);
    atomic_store(&p->next.v, next_of(run, 0));
    atomic_fetch_add(&gen.v, 1);
    for (int i = 0; i < on; i++) wake(&helpers[i]);
    while (take(p, worker)) {}
    for (int looks = 0; atomic_load(&p->done.v) < p->n;)
        if (!take(&pools[!pool], worker)) wait_look(&looks); /* the other screen's, while ours finish */
}

int strips_side(void (*fn)(void *ctx), void *ctx) {
    if (!side_on || level < 1) return 0;
    if (atomic_load(&side.sleeping)) { /* waking takes long: not this time, but awake for the next */
        wake(&side);
        return 0;
    }
    side_fn = fn, side_ctx = ctx;
    atomic_fetch_add(&side_gen.v, 1);
    wake(&side); /* it may have lain down since: posted then (after the counter moved, so never lost) */
    return 1;
}

void strips_side_wait(void) {
    if (!side_on) return;
    int g = atomic_load(&side_gen.v);
    if (atomic_load(&side_done.v) != g && take_side(g)) {
        side_fn(side_ctx);
        atomic_store(&side_done.v, g);
        return;
    }
    for (int looks = 0; atomic_load(&side_done.v) != g;)
        if (!take(&pools[1], my_worker)) wait_look(&looks); /* the bottom screen's chunks, while it draws */
}

int strips_sleeping(void) {
    int n = side_on ? atomic_load(&side.sleeping) : 0;
    for (int i = 0; i < n_helpers; i++) n += atomic_load(&helpers[i].sleeping);
    return n;
}

int strips_threads(void) { return 1 + side_on + n_helpers; }
int strips_level(void) { return level; }

/* The level follows the game thread's spare time, its sleep waiting for an interrupt (rt_halt), over windows of
 * ADAPT_FRAMES frames: busier than BUSY_HIGH, or host time dropped (the game slowed down), takes one thread more
 * at once; idler than BUSY_LOW for calm_need windows in a row, one less. A level that was too few soon after being
 * taken waits twice as long before it is taken again (up to CALM_MAX windows), so a scene at a level's edge does
 * not swing between the two; once a level taken holds for DROP_RECENT windows, the wait is back to CALM_MIN. A window much longer than its frames (the game held, the app in the background, a load)
 * says nothing and is dropped. */
enum { ADAPT_FRAMES = 30, BUSY_HIGH = 80, BUSY_LOW = 55, CALM_MIN = 6, CALM_MAX = 96, DROP_RECENT = 10 };

void strips_frame(Uint64 idle_ns, int behind) {
    static Uint64 since, idle;
    static int frames, late, calm, calm_need = CALM_MIN, windows_since_drop = DROP_RECENT + 1;
    if (level_fixed || !level_max) return;
    Uint64 t = strips_ticks_ns();
    idle += idle_ns, late |= behind;
    if (!since || ++frames < ADAPT_FRAMES) {
        if (!since) since = t, idle = 0, late = 0;
        return;
    }
    Uint64 span = t - since;
    int busy = span && idle < span ? (int)(100 - idle * 100 / span) : 0;
    int was_late = late;
    since = t, idle = 0, frames = 0, late = 0;
    if (span >= (Uint64)ADAPT_FRAMES * 2 * SDL_NS_PER_SECOND / 60) return;
    if (++windows_since_drop == DROP_RECENT) calm_need = CALM_MIN; /* the level taken held */
    if (was_late || busy > BUSY_HIGH) {
        calm = 0;
        if (level >= level_max) return;
        if (windows_since_drop < DROP_RECENT) calm_need = SDL_min(calm_need * 2, CALM_MAX);
        windows_since_drop = DROP_RECENT + 1;
        set_level(level + 1);
    } else if (busy >= BUSY_LOW || !level) {
        calm = 0;
    } else if (++calm >= calm_need) {
        calm = 0, windows_since_drop = 0;
        set_level(level - 1);
    }
}

int strips_worker(void) { return my_worker; }

Uint64 strips_ticks_ns(void) {
    static Uint64 last;      /* never earlier than a time already given (the side thread's read lags one behind) */
    static Uint64 published; /* the last published time read, and how many reads in a row found it */
    static int same;
    Uint64 t = 0;
    if (atomic_load(&clock_live)) {
        t = atomic_load(&clock_ns);
        if (t != published) published = t, same = 0;
        else if (++same >= CLOCK_SAME_MAX) t = 0, same = 0; /* not moving: the side thread is held up, time is not */
    }
    if (!t) t = SDL_GetTicksNS();
    return last = SDL_max(t, last);
}

void strips_shutdown(void) {
    if (!started) return;
    atomic_store(&quit, 1);
    atomic_store(&clock_live, 0);
    if (side_on) stop(&side);
    for (int i = 0; i < n_helpers; i++) stop(&helpers[i]);
    n_helpers = 0, side_on = 0, started = 0;
}
