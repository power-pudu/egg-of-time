/* Movie mods: MP4 replacements for the game's cutscenes (movie.c). */
#pragma once

#include <SDL3/SDL.h>

/* Host thread: while a replacement plays, draws its latest frame over the whole window (letterboxed) and returns
 * 1; returns 0 when none is playing. */
int movie_draw(SDL_Renderer *ren);
/* Any thread: 1 while a cutscene plays, a replacement or the game's own player. */
int movie_running(void);
/* A state load or reboot drops the game's threads, a cutscene's call among them: none plays now. */
void movie_reset(void);
