/* The resume state (resume.h): where the player was, for the next start, apart from their own save state.
 *
 * Writing: the .sav-id first, for the .sav as it is now, then a save state request to <rom>.resume (state.c:
 * snapshot at the game's next poll, written by the writer thread to a temporary file and renamed). A process ended
 * in between keeps the last resume state; its .sav-id then names the .sav as it is now, which is the one that state
 * was written with unless the game saved meanwhile. Written when the game writes its .sav, every minute of play on
 * the PC (not in System Settings), on quit, and on Android when the app goes to the background (main.c); never
 * before play has started (the logos and title: ss_play_started).
 *
 * Starting: one whose .sav is unchanged asks the player (resume, or the title screen after a warning, which deletes
 * it); one for another .sav (imported) or that the load refuses is set aside as *.old with a note. System Settings'
 * Quit to title deletes it and powers the game on again. With System Settings' Resume point off (SET_RESUME) none is
 * written and none is offered: the game starts at its title screen, and a resume state written before stays as it is. */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

#include "display.h"
#include "game_build.h"
#include "mm_data.h"
#include "resume.h"
#include "rt.h"
#include "single_screen.h"
#include "system_menu.h"
#include "ui_text.h"

#define RESUME_EVERY_FRAMES 3600u /* the PC: a minute of play (60 frames a second) */

static SDL_AtomicInt sav_written; /* the game wrote its .sav since the last resume write */
static uint64_t written_at_frame; /* rt_frame_count at the last resume write */
static int offered;               /* this run started with a resume state that may still be refused */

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

void resume_init(void) {
    char resume[1100], id[1100];
    resume_paths(resume, id, sizeof resume);
    snprintf(rt_state_resume_path, sizeof rt_state_resume_path, "%s", resume);
}

/* The game thread writes the state and then its .sav-id: the .sav as the game last read or wrote it, at that
 * snapshot (card.c), so a .sav imported meanwhile, or one the game wrote after it, never matches. */
void resume_write(void) {
    if (!rt_state_request) rt_state_request = RT_STATE_SAVE_RESUME;
}

void resume_discard(void) {
    char resume[1100], id[1100];
    resume_paths(resume, id, sizeof resume);
    SDL_RemovePath(resume), SDL_RemovePath(id);
    rt_log("resume: deleted %s", resume);
}

void resume_quit_to_title(void) {
    rt_state_request = RT_STATE_REBOOT; /* a resume write asked for and not taken is dropped */
    /* A snapshot under way hands its file to the writer before the game thread takes the reboot; then the writer is
     * waited for, so neither file comes back after they are deleted. */
    Uint64 end = SDL_GetTicks() + 1000;
    while (rt_state_request == RT_STATE_REBOOT && SDL_GetTicks() < end) SDL_Delay(2);
    rt_state_wait_written(1000);
    resume_discard();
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

int resume_offer(uint32_t (*extra_keys)(Uint64 now)) {
    if (!display_setting_get(SET_RESUME)) return 1;
    ResumeStart start = resume_start();
    if (start == RESUME_SET_ASIDE) {
        resume_set_aside();
        display_message(ui_text("Your save changed: the resume point was not used."), 5000);
        return 1;
    }
    if (start != RESUME_ASK) return 1;
    mm_font_load();
    const char *const question[] = {"Egg of Time"};
    const char *const choices[] = {ui_text("Resume where you left off"), ui_text("Go to the title screen")};
    const char *const warning[] = {ui_text("Warning!"), ui_text("Going to the title screen deletes your resume point."),
                                   ui_text("Your saved games are not affected.")};
    const char *const confirm[] = {ui_text("Cancel"), ui_text("Delete and continue")};
    for (;;) {
        int c = game_build_choose(question, 1, choices, 2, -1, extra_keys);
        if (c < 0) return 0;
        if (c == 0) {
            resume_load();
            offered = 1;
            rt_log("resume: resuming");
            return 1;
        }
        c = game_build_choose(warning, 3, confirm, 2, 0, extra_keys);
        if (c < 0) return 0;
        if (c == 1) {
            resume_discard();
            return 1;
        }
    }
}

void resume_sav_written(void) { SDL_SetAtomicInt(&sav_written, 1); }

void resume_tick(void) {
    if (offered && rt_state_refused[0]) {
        char resume[1100], id[1100];
        resume_paths(resume, id, sizeof resume);
        if (!strcmp(rt_state_refused, resume)) {
            offered = 0;
            rt_state_refused[0] = 0;
            resume_set_aside();
            display_message(ui_text("The resume point could not be loaded."), 5000);
        }
    }
    static uint64_t seen; /* rt_frame_count at the last tick: a jump (a state loaded, powered on again) restarts the minute */
    if (rt_frame_count < seen || rt_frame_count > seen + 600) written_at_frame = rt_frame_count;
    seen = rt_frame_count;
    if (rt_state_request) return; /* a save or load already asked for */
    if (!ss_play_started() || !display_setting_get(SET_RESUME)) { /* the logos and title (nothing to come back to), or Resume point off */
        SDL_SetAtomicInt(&sav_written, 0);
        written_at_frame = rt_frame_count;
        return;
    }
    if (SDL_GetAtomicInt(&sav_written)) {
        SDL_SetAtomicInt(&sav_written, 0);
        resume_write();
        written_at_frame = rt_frame_count;
        return;
    }
#ifndef __ANDROID__ /* the PC: a minute of play, outside System Settings (Android: on leaving the app) */
    if (rt_frame_count - written_at_frame >= RESUME_EVERY_FRAMES && !sysmenu_is_open()) {
        resume_write();
        written_at_frame = rt_frame_count;
    }
#endif
}

void resume_on_leave(void) {
    if (!ss_play_started() || !display_setting_get(SET_RESUME)) return; /* leaving from the title: the resume state, if any, stays as it is */
    Uint64 end = SDL_GetTicks() + 3000;
    while (rt_state_request && SDL_GetTicks() < end) SDL_Delay(5); /* one asked for already */
    resume_write();
    while (rt_state_request && SDL_GetTicks() < end) SDL_Delay(5); /* taken at the game's next poll */
    if (!rt_state_wait_written((uint32_t)SDL_max((Sint64)(end - SDL_GetTicks()), 0)) || rt_state_request)
        rt_log("resume: not written before quitting");
}
