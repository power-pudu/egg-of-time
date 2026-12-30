/* The battles' windows in the modern style (UI Style: Modern), in place of the Classic ones of the DS game: the party's
 * state, the commands, the lists of techs and items, and what these do (mm_battle.c). */
#pragma once

#include <SDL3/SDL.h>

#include "rt.h"

/* Game thread. */
int mm_battle_modern(void); /* the game is in a battle whose windows are drawn here */
int mm_battle_page(int who[3][5], int foe[3]); /* for the bottom screen: who is in each place (-1 nobody), HP, most HP, MP, most MP; the enemies' names, -1 none. 0: not known yet. NULL: this battle is over */
void mm_battle_reset(void); /* a state was loaded */
void mm_battle_vblank(void); /* takes a tap further (mm_battle_finger) */
uint32_t mm_battle_keys(uint32_t keys); /* with those the taps press */
/* Host thread. */
int mm_battle_shown(void);
uint32_t mm_battle_finger(int down, float x, float y, uint64_t ms); /* by touch, each frame; of the picture, 0 to 1; returns keys to hold */
void mm_battle_draw(SDL_Renderer *ren, const SDL_Rect *area); /* over the field's picture, which is at `area` */
/* Where a box goes at the edge the windows are not at: how far from it. The first of the two to come has the edge, the
 * other goes beside it, and neither moves while it is up. Each frame, for both. */
enum { MM_EDGE_MESSAGE, MM_EDGE_LINE, MM_EDGE_BOXES };
enum { MM_EDGE_H = 22 }; /* how high each is */
float mm_battle_edge(int box, int up);
