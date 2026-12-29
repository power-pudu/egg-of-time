/* The battles' windows in the modern style (UI Style: Modern), in place of the Classic ones of the DS game: the party's
 * state, the commands, the lists of techs and items, and what these do (mm_battle.c). */
#pragma once

#include <SDL3/SDL.h>

#include "rt.h"

/* Game thread. */
int mm_battle_modern(void); /* the game is in a battle whose windows are drawn here */
void mm_battle_reset(void); /* a state was loaded */
/* Host thread. */
int mm_battle_shown(void);
void mm_battle_draw(SDL_Renderer *ren, const SDL_Rect *area); /* over the field's picture, which is at `area` */
/* Where a box goes at the edge the windows are not at: how far from it. The first of the two to come has the edge, the
 * other goes beside it, and neither moves while it is up. Each frame, for both. */
enum { MM_EDGE_MESSAGE, MM_EDGE_LINE, MM_EDGE_BOXES };
enum { MM_EDGE_H = 22 }; /* how high each is */
float mm_battle_edge(int box, int up);
