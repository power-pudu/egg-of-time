/* The resume state: where the player was, written by the runtime (Android: on leaving the app; the PC: each minute of
 * play and on quit), offered at the next start. Its own files beside the ROM (<rom>.resume, <rom>.resume.sav-id),
 * never the player's save state (<rom>.state) or its slots. */
#ifndef EGG_RESUME_H
#define EGG_RESUME_H

#include <stddef.h>

#include "resume_files.h"

void resume_paths(char *resume, char *sav_id, size_t n); /* from rt_rom.path */
ResumeStart resume_start(void);  /* the start-up decision for this ROM (resume_decide) */
void resume_write(void);         /* asks the game thread for the resume state, the .sav-id written now */
void resume_discard(void);       /* deletes both files */
void resume_set_aside(void);     /* renames both to *.old (one kept, not loaded again) */
void resume_load(void);          /* asks the game thread to load it (RT_STATE_LOAD checks it first) */

#endif
