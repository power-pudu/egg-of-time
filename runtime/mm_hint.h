/* What the modern style puts over the game's own picture outside its menus (mm_hint.c): the paused field's line about
 * System Settings, and by touch the way back from the era's map. */
#pragma once

#include <stdint.h>

#include <SDL3/SDL.h>

enum { MM_HINT_NONE, MM_HINT_PAUSE, MM_HINT_BACK };
void mm_hint_set(int kind); /* game thread, each frame */
/* Host thread. */
int mm_hint_shown(int kind);
void mm_hint_draw(SDL_Renderer *ren, const SDL_Rect *area); /* the pause's: over the main screen's picture; the way back: over the window */
uint32_t mm_hint_finger(int down, float x, float y); /* 0 to 1, across and down that; the key its button is */
