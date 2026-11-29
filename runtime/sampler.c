#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>
#ifdef _WIN32
/* EGG_SAMPLE=<file>: samples the game thread's instruction pointer about every millisecond and writes the addresses
 * (as the executable's preferred virtual addresses, for llvm-symbolizer) to the file at exit. Renderer speed-up
 * work only (removed with the reference check). */
#include <windows.h>
static HANDLE sample_thread_handle;
static uint64_t *samples;
static volatile LONG sample_count, sample_stop;
#define SAMPLE_MAX (1 << 22)
static DWORD WINAPI sampler_main(LPVOID arg) {
    (void)arg;
    while (!sample_stop && sample_count < SAMPLE_MAX) {
        Sleep(1);
        if (SuspendThread(sample_thread_handle) == (DWORD)-1) break;
        CONTEXT c;
        c.ContextFlags = CONTEXT_CONTROL;
        if (GetThreadContext(sample_thread_handle, &c)) samples[sample_count++] = c.Rip;
        ResumeThread(sample_thread_handle);
    }
    return 0;
}
static void sampler_write(void) {
    const char *path = SDL_getenv("EGG_SAMPLE");
    sample_stop = 1;
    Sleep(20);
    FILE *f = fopen(path, "w");
    if (!f) return;
    uint64_t base = (uint64_t)(uintptr_t)GetModuleHandleW(NULL);
    for (LONG i = 0; i < sample_count; i++) {
        HMODULE mod = NULL;
        char name[MAX_PATH] = "?";
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               (LPCSTR)(uintptr_t)samples[i], &mod)) {
            GetModuleFileNameA(mod, name, sizeof name);
            char *slash = strrchr(name, '\\');
            if (slash) memmove(name, slash + 1, strlen(slash));
        }
        if (mod == (HMODULE)(uintptr_t)base) fprintf(f, "0x%llx exe\n", (unsigned long long)(samples[i] - base + 0x140000000ull));
        else fprintf(f, "0x%llx %s\n", (unsigned long long)(samples[i] - (uint64_t)(uintptr_t)mod), name);
    }
    fclose(f);
}
void sampler_start(void) {
    static int started;
    if (started || !SDL_getenv("EGG_SAMPLE")) return;
    started = 1;
    samples = SDL_malloc(SAMPLE_MAX * sizeof *samples);
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &sample_thread_handle,
                    THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, 0);
    atexit(sampler_write);
    CreateThread(NULL, 0, sampler_main, NULL, 0, NULL);
}
#else
void sampler_start(void) {}
#endif
