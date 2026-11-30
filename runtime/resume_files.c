/* The resume state's start-up decision (resume_files.h). A .sav-id is one line: "<size> <FNV-1a 64 hex>" of the .sav,
 * or "none" when there was no .sav. */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

#include "resume_files.h"

void resume_id_of(const unsigned char *data, size_t size, char *out, size_t n) {
    Uint64 h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < size; i++) h = (h ^ data[i]) * 0x100000001b3ull;
    snprintf(out, n, "%zu %016llx", size, (unsigned long long)h);
}

/* The .sav's id as written in a .sav-id file. */
static void sav_id(const char *sav_path, char *out, size_t n) {
    size_t size = 0;
    unsigned char *data = SDL_LoadFile(sav_path, &size);
    if (!data) {
        snprintf(out, n, "none");
        return;
    }
    resume_id_of(data, size, out, n);
    SDL_free(data);
}

int resume_write_sav_id(const char *sav_id_path, const char *sav_path) {
    char id[64], tmp[1100];
    sav_id(sav_path, id, sizeof id);
    snprintf(tmp, sizeof tmp, "%s.tmp", sav_id_path);
    if (!SDL_SaveFile(tmp, id, strlen(id))) return 0;
    if (SDL_RenamePath(tmp, sav_id_path)) return 1;
    SDL_RemovePath(tmp);
    return 0;
}

ResumeStart resume_decide(const char *resume_path, const char *sav_id_path, const char *sav_path) {
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(resume_path, &info) || info.type != SDL_PATHTYPE_FILE) return RESUME_NONE;
    char *kept = SDL_LoadFile(sav_id_path, NULL), now[64];
    if (!kept) return RESUME_SET_ASIDE;
    sav_id(sav_path, now, sizeof now);
    ResumeStart r = strcmp(kept, now) ? RESUME_SET_ASIDE : RESUME_ASK;
    SDL_free(kept);
    return r;
}
