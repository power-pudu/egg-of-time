/* Movie mods: MP4 replacements for the game's cutscenes (movie.c). */
#pragma once

#include <SDL3/SDL.h>

/* Host thread: while a replacement plays, draws its latest frame in `area` (letterboxed, black around it before) and
 * returns 1, 2 if it is a new one; returns 0 when none is playing. */
int movie_draw(SDL_Renderer *ren, const SDL_Rect *area);
/* Any thread: 1 while a cutscene plays, a replacement or the game's own player. */
int movie_running(void);
/* A state load or reboot drops the game's threads, a cutscene's call among them: none plays now. */
void movie_reset(void);
/* Game thread, as the game's player starts a scene (rt_movie_play_scene): the keys held now are no skip
 * (movie_theater.c). */
void movie_theater_start(void);
