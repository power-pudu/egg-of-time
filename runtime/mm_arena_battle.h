/* The Arena of the Ages' battles in the modern style (UI Style: Modern): the scene before one, the battle and its prize, over
 * the whole window (mm_arena_battle.c). */
#pragma once

#include <SDL3/SDL.h>

#include "rt.h"

/* Game thread. */
int mm_arena_battle_rows(int *rows); /* 1: one of these scenes is on; of the DS screens only the top one's first *rows are to be drawn */
int mm_arena_battle_letter(uint32_t glyph, int x, int y); /* 1: a letter of the battle's messages, kept here and not to be drawn */
void mm_arena_battle_vblank(void);
void mm_arena_battle_state(RtStateIO *s);
/* Any thread. */
int mm_arena_battle_choosing(void); /* the items are up: their columns go across */
/* Host thread. */
int mm_arena_battle_shown(void);
void mm_arena_battle_draw(SDL_Renderer *ren, const SDL_Rect *area);
int mm_arena_battle_touch(float x, float y, int *tx, int *ty); /* a point of the window, in units: where it touches the bottom screen, or 0 */
