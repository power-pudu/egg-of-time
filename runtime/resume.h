/* The resume state: where the player was, written by the runtime (Android: on leaving the app; the PC: each minute of
 * play and on quit), offered at the next start. Its own files beside the ROM (<rom>.resume, <rom>.resume.sav-id),
 * never the player's save state (<rom>.state) or its slots. */
#ifndef EGG_RESUME_H
#define EGG_RESUME_H

#include <stddef.h>

#include <SDL3/SDL.h>

#include "resume_files.h"

void resume_paths(char *resume, char *sav_id, size_t n); /* from rt_rom.path */
ResumeStart resume_start(void);  /* the start-up decision for this ROM (resume_decide) */
void resume_write(void);         /* asks the game thread for the resume state, the .sav-id written now */
void resume_discard(void);       /* deletes both files */
void resume_set_aside(void);     /* renames both to *.old (one kept, not loaded again) */
void resume_init(void);          /* before the game thread starts: the resume state's path (rt_state_resume_path) */
void resume_load(void);          /* asks the game thread to load it (RT_STATE_LOAD checks it first) */

/* Before the game thread starts: with a resume state for this .sav, asks the player (resume, or the title screen after
 * a warning, which deletes it) and asks for its load; with one for another .sav, sets it aside. extra_keys: as
 * game_build_choose's. 0 if the player closed the window. */
int resume_offer(uint32_t (*extra_keys)(Uint64 now));
void resume_tick(void);          /* main loop: a refused load set aside; the PC's minute; after a .sav write */
void resume_on_leave(void);      /* the game is closing or going to the background: write the resume state and wait
                                 * for the file (bounded) */
void resume_sav_written(void);
void resume_quit_to_title(void); /* System Settings' Quit to title: the resume state deleted, the game powered on again */   /* any thread: the game wrote its .sav (card.c) */

#endif
