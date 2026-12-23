/* The crash report: what faulted and where, at the end of eggoftime.log. Each line of the stack is a module and an
 * offset in it; for the executable or the game library, `llvm-symbolizer --relative-address --obj=<file> <offset>` with
 * the release's own file names the function (and, on Windows, the line).
 *
 * The program is broken when this runs (a lock may be held, the heap damaged): it writes to the log's descriptor
 * directly, allocates nothing, and then lets the system end the program as it would have, with the same exit code. */
#ifndef _WIN32
#define _GNU_SOURCE   /* dladdr, sigaltstack */
#define _DARWIN_C_SOURCE
#endif
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#define write _write
#else
#include <dlfcn.h>
#include <signal.h>
#include <unistd.h>
#include <unwind.h>
#endif

#include <SDL3/SDL.h>

#include "crash.h"
#include "rt.h"

enum { MAX_FRAMES = 48 };
static int log_fd = -1;
static SDL_AtomicInt reported;

void crash_log_to(int fd) { log_fd = fd; }

static void out(const char *fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof line - 1, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    n = SDL_min(n, (int)sizeof line - 2);
    line[n++] = '\n';
    if (log_fd >= 0 && write(log_fd, line, (unsigned)n) < 0) log_fd = -1;
    if (write(2, line, (unsigned)n) < 0) return; /* no terminal */
}

static const char *base_name(const char *path) {
    const char *s = path;
    for (const char *p = path; *p; p++)
        if (*p == '/' || *p == '\\') s = p + 1;
    return s;
}

/* Where the recompiled game was: the DS addresses its calls return to, innermost first. */
static void out_game(void) {
    Uint64 ms = SDL_GetTicks();
    out("  Egg of Time %s, %llu.%03llu s after start, game frame %llu", EGG_VERSION, (unsigned long long)(ms / 1000),
        (unsigned long long)(ms % 1000), (unsigned long long)rt_frame_count);
    const CPU *c = rt_cur_cpu;
    if (!c) return;
    char buf[200] = "";
    int n = 0;
    uint32_t depth = SDL_min(c->ret_depth, (uint32_t)RT_RET_STACK);
    for (uint32_t k = depth; k > 0 && depth - k < 16; k--) n += snprintf(buf + n, sizeof buf - (size_t)n, " %08x", c->ret_stack[k - 1]);
    out("  game calls (DS addresses):%s", n ? buf : " none");
}

#ifdef _WIN32
static void out_frame(int i, DWORD64 pc) {
    HMODULE mod = NULL;
    char name[MAX_PATH] = "";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)(uintptr_t)pc, &mod) && GetModuleFileNameA(mod, name, sizeof name))
        out("  #%-2d %s+0x%llx", i, base_name(name), (unsigned long long)(pc - (DWORD64)(uintptr_t)mod));
    else
        out("  #%-2d 0x%llx (no module)", i, (unsigned long long)pc);
}

static void out_stack(const CONTEXT *at) {
#ifdef __x86_64__
    CONTEXT c = *at;
    /* The bounds of the stack the thread runs on: minicoro keeps them right for a game thread's coroutine. */
    const NT_TIB *tib = (const NT_TIB *)NtCurrentTeb();
    const DWORD64 lo = (DWORD64)(uintptr_t)tib->StackLimit, hi = (DWORD64)(uintptr_t)tib->StackBase;
    for (int i = 0; i < MAX_FRAMES; i++) {
        /* A caller's address is the instruction after its call, which may be the next line's: one back is the call's. */
        out_frame(i, i && c.Rip ? c.Rip - 1 : c.Rip);
        if (c.Rsp < lo || c.Rsp + 8 > hi) return;
        DWORD64 base;
        PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &base, NULL);
        if (f) {
            void *data;
            DWORD64 frame;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &data, &frame, NULL);
        } else { /* a function that keeps nothing on the stack, or a call to a bad address */
            c.Rip = *(const DWORD64 *)(uintptr_t)c.Rsp;
            c.Rsp += 8;
        }
        if (!c.Rip) return;
    }
#else
    (void)at;
#endif
}

static LONG WINAPI on_crash(EXCEPTION_POINTERS *e) {
    if (SDL_SetAtomicInt(&reported, 1)) return EXCEPTION_CONTINUE_SEARCH;
    const EXCEPTION_RECORD *r = e->ExceptionRecord;
    DWORD code = r->ExceptionCode;
    const char *what = code == EXCEPTION_ACCESS_VIOLATION      ? "access violation"
                       : code == EXCEPTION_STACK_OVERFLOW      ? "stack overflow"
                       : code == EXCEPTION_ILLEGAL_INSTRUCTION ? "illegal instruction"
                       : code == EXCEPTION_INT_DIVIDE_BY_ZERO  ? "division by zero"
                       : code == EXCEPTION_IN_PAGE_ERROR       ? "a file's page could not be read"
                                                               : "exception";
    out("CRASH: %s (0x%08lx), thread %lu", what, code, GetCurrentThreadId());
    if ((code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_IN_PAGE_ERROR) && r->NumberParameters >= 2)
        out("  %s address 0x%llx", r->ExceptionInformation[0] == 0 ? "reading" : r->ExceptionInformation[0] == 1 ? "writing" : "running",
            (unsigned long long)r->ExceptionInformation[1]);
    out_game();
    out_stack(e->ContextRecord);
    return EXCEPTION_CONTINUE_SEARCH;
}

/* The game's threads run on coroutine stacks, which Windows cannot follow down to the thread's start: a fault there ends
 * the program without on_crash. This handler, called first for every fault, reports the game thread's; the other
 * threads' may be ones a driver raises and handles itself. */
static volatile DWORD game_thread_id;

static LONG CALLBACK on_fault(EXCEPTION_POINTERS *e) {
    DWORD code = e->ExceptionRecord->ExceptionCode;
    if (GetCurrentThreadId() == game_thread_id &&
        (code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_STACK_OVERFLOW || code == EXCEPTION_ILLEGAL_INSTRUCTION ||
         code == EXCEPTION_INT_DIVIDE_BY_ZERO || code == EXCEPTION_IN_PAGE_ERROR))
        on_crash(e);
    return EXCEPTION_CONTINUE_SEARCH;
}

void crash_game_thread(void) {
    game_thread_id = GetCurrentThreadId();
    AddVectoredExceptionHandler(1, on_fault);
}

void crash_init(void) {
    ULONG room = 64 << 10; /* the report's own stack, after a stack overflow of the main thread */
    SetThreadStackGuarantee(&room);
    SetUnhandledExceptionFilter(on_crash);
}
#else
void crash_game_thread(void) {}

static const int signals[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT};
static struct sigaction before[SDL_arraysize(signals)];

static _Unwind_Reason_Code on_frame(struct _Unwind_Context *u, void *arg) {
    int *i = arg, exact = 0;
    uintptr_t pc = (uintptr_t)_Unwind_GetIPInfo(u, &exact);
    if (!pc || *i >= MAX_FRAMES) return _URC_END_OF_STACK;
    if (!exact) pc--; /* a caller's: the call, not the instruction after it */
    Dl_info d;
    if (dladdr((void *)pc, &d) && d.dli_fname)
        out("  #%-2d %s+0x%llx %s", *i, base_name(d.dli_fname), (unsigned long long)(pc - (uintptr_t)d.dli_fbase), d.dli_sname ? d.dli_sname : "");
    else
        out("  #%-2d 0x%llx (no module)", *i, (unsigned long long)pc);
    ++*i;
    return _URC_NO_REASON;
}

static void on_crash(int sig, siginfo_t *info, void *context) {
    (void)context;
    if (!SDL_SetAtomicInt(&reported, 1)) {
        out("CRASH: signal %d (%s), code %d, address %p", sig,
            sig == SIGSEGV ? "SIGSEGV" : sig == SIGBUS ? "SIGBUS" : sig == SIGILL ? "SIGILL" : sig == SIGFPE ? "SIGFPE" : "SIGABRT",
            info->si_code, info->si_addr);
        out_game();
        int i = 0;
        _Unwind_Backtrace(on_frame, &i); /* the first frames are this report's own */
    }
    /* Back to what handled it before (Android's crash dump, else the system ending the program): the fault happens
     * again on return, and a signal another program or raise() sent is sent again. */
    for (size_t i = 0; i < SDL_arraysize(signals); i++)
        if (signals[i] == sig) sigaction(sig, &before[i], NULL);
    if (info->si_code <= 0) raise(sig);
}

void crash_init(void) {
#ifndef __ANDROID__ /* Android gives every thread one */
    static char room[64 << 10]; /* the report's own stack, after a stack overflow of the main thread */
    stack_t st = {.ss_sp = room, .ss_size = sizeof room};
    sigaltstack(&st, NULL);
#endif
    struct sigaction a;
    memset(&a, 0, sizeof a);
    a.sa_sigaction = on_crash;
    a.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&a.sa_mask);
    for (size_t i = 0; i < SDL_arraysize(signals); i++) sigaction(signals[i], &a, &before[i]);
}
#endif

void crash_test(const char *thread) {
    static const char *which;
    static SDL_AtomicInt read;
    if (!SDL_GetAtomicInt(&read)) which = SDL_getenv("EGG_CRASH"), SDL_SetAtomicInt(&read, 1);
    int *volatile nowhere = (int *)16;
    if (which && !strcmp(which, thread) && SDL_GetTicks() > 3000) *nowhere = 1;
}
