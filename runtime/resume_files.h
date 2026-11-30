/* The resume state's files and the start-up decision (resume.c): beside the ROM, <rom>.resume (a save state) and
 * <rom>.resume.sav-id (which .sav it goes with). Only files: the host test builds it alone (tools/resume_test.c). */
#ifndef EGG_RESUME_FILES_H
#define EGG_RESUME_FILES_H

#include <stddef.h>

typedef enum {
    RESUME_NONE,      /* no resume state */
    RESUME_ASK,       /* one, and the .sav is the one it was written with: ask the player */
    RESUME_SET_ASIDE, /* one, but the .sav changed since (imported) or which one is unknown: start normally */
} ResumeStart;

ResumeStart resume_decide(const char *resume_path, const char *sav_id_path, const char *sav_path);
/* Writes sav_id_path for the .sav as it is now (temporary file, renamed); 0 on failure. */
int resume_write_sav_id(const char *sav_id_path, const char *sav_path);
/* The id a .sav-id holds for these bytes (as the .sav file holding them would have). */
void resume_id_of(const unsigned char *data, size_t size, char *out, size_t n);

#endif
