/* The resume state's start-up decision (runtime/resume_files.c) on temporary files: no resume state, a resume
 * state whose save is unchanged, and the ways the save can have changed since (an imported .sav). Built on request:
 *   cmake --build build --target resume_test && build/resume_test.exe */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

#include "../runtime/resume_files.h"

static int failed;

static void put(const char *path, const char *text) {
    if (!SDL_SaveFile(path, text, strlen(text))) printf("cannot write %s\n", path), failed = 1;
}

static void expect(const char *what, ResumeStart got, ResumeStart want) {
    if (got != want) printf("resume FAIL: %s: got %d, want %d\n", what, (int)got, (int)want), failed = 1;
}

int main(void) {
    char dir[512], resume[600], id[600], sav[600];
    snprintf(dir, sizeof dir, "%sresume_test", SDL_GetPrefPath("EggOfTime", "test"));
    SDL_CreateDirectory(dir);
    snprintf(resume, sizeof resume, "%s/CT.resume", dir);
    snprintf(id, sizeof id, "%s/CT.resume.sav-id", dir);
    snprintf(sav, sizeof sav, "%s/CT.sav", dir);
    SDL_RemovePath(resume), SDL_RemovePath(id), SDL_RemovePath(sav);

    expect("no resume state", resume_decide(resume, id, sav), RESUME_NONE);

    put(sav, "the save as it was");
    put(resume, "state");
    if (!resume_write_sav_id(id, sav)) printf("resume FAIL: cannot write the sav-id\n"), failed = 1;
    expect("save unchanged", resume_decide(resume, id, sav), RESUME_ASK);

    put(sav, "the save as it waS"); /* one byte */
    expect("save changed", resume_decide(resume, id, sav), RESUME_SET_ASIDE);

    SDL_RemovePath(sav);
    resume_write_sav_id(id, sav); /* no save when the state was written */
    expect("no save, still none", resume_decide(resume, id, sav), RESUME_ASK);
    put(sav, "imported");
    expect("save appeared", resume_decide(resume, id, sav), RESUME_SET_ASIDE);

    SDL_RemovePath(id);
    expect("sav-id missing", resume_decide(resume, id, sav), RESUME_SET_ASIDE);

    SDL_RemovePath(resume), SDL_RemovePath(id), SDL_RemovePath(sav), SDL_RemovePath(dir);
    if (!failed) printf("resume PASS\n");
    return failed;
}
