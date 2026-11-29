/* The resume state (resume.h). Writing: the .sav-id first, for the .sav as it is now, then a save state request to
 * <rom>.resume (state.c: snapshot at the game's next poll, written by the writer thread to a temporary file and
 * renamed). A process ended in between keeps the last resume state; its .sav-id then names the .sav as it is now,
 * which is the one that state was written with unless the game saved meanwhile. */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

#include "resume.h"
#include "rt.h"

void resume_paths(char *resume, char *sav_id, size_t n) {
    const char *dot = strrchr(rt_rom.path, '.');
    int stem = dot ? (int)(dot - rt_rom.path) : (int)strlen(rt_rom.path);
    snprintf(resume, n, "%.*s.resume", stem, rt_rom.path);
    snprintf(sav_id, n, "%s.sav-id", resume);
}

ResumeStart resume_start(void) {
    char resume[1100], id[1100];
    resume_paths(resume, id, sizeof resume);
    return resume_decide(resume, id, rt_rom.save_path);
}

void resume_write(void) {
    char resume[1100], id[1100];
    resume_paths(resume, id, sizeof resume);
    if (!resume_write_sav_id(id, rt_rom.save_path)) {
        rt_log("resume: cannot write %s", id);
        return;
    }
    snprintf(rt_state_save_path, sizeof rt_state_save_path, "%s", resume);
    rt_state_request = RT_STATE_SAVE;
}

void resume_discard(void) {
    char resume[1100], id[1100];
    resume_paths(resume, id, sizeof resume);
    SDL_RemovePath(resume), SDL_RemovePath(id);
    rt_log("resume: deleted %s", resume);
}

void resume_set_aside(void) {
    char resume[1100], id[1100], old[1200];
    resume_paths(resume, id, sizeof resume);
    snprintf(old, sizeof old, "%s.old", resume);
    SDL_RemovePath(old), SDL_RenamePath(resume, old);
    snprintf(old, sizeof old, "%s.old", id);
    SDL_RemovePath(old), SDL_RenamePath(id, old);
    rt_log("resume: set aside %s (its .sav changed, or it could not be loaded)", resume);
}

void resume_load(void) {
    char resume[1100], id[1100];
    resume_paths(resume, id, sizeof resume);
    snprintf(rt_state_load_path, sizeof rt_state_load_path, "%s", resume);
    rt_state_request = RT_STATE_LOAD;
}
