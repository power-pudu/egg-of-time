/* The battles' windows in the modern style (UI Style: Modern), in place of the DS game's: the party's
 * state, the commands, the lists of techs and items, and what these do (mm_battle.c). */
#pragma once

#include <SDL3/SDL.h>

#include "mm_dialog.h"
#include "rt.h"

/* Game thread. */
int mm_battle_modern(void); /* the game is in a battle whose windows are drawn here */
int mm_battle_page(int who[3][5], int foe[3]); /* for the bottom screen: who is in each place (-1 nobody), HP, most HP, MP, most MP; the enemies' names, -1 none. 0: not known yet. NULL: this battle is over */
int mm_battle_paged(void);   /* this battle is one of the DS mode's: its menu goes on the bottom screen's page */
int *mm_battle_mode_held(void); /* that, as a state keeps it */
void mm_battle_mode_back(void); /* each frame outside a battle: Game Mode as the player has it */
void mm_battle_reset(void); /* a state was loaded */
void mm_battle_vblank(void); /* takes a tap further (mm_battle_finger) */
uint32_t mm_battle_keys(uint32_t keys); /* with those the taps press */
/* Host thread. */
int mm_battle_shown(void);
int mm_battle_names(const MmLetter *l, int n); /* a message is but the name of an enemy, lit on the page already */
int mm_battle_page_changed(void); /* the page is to be drawn again */
void mm_battle_page_draw(void);   /* the bottom screen's, 480 x 360 (mm_touch.c) */
uint32_t mm_battle_finger(int down, float x, float y, uint64_t ms); /* by touch, each frame; of the picture, 0 to 1; returns keys to hold */
void mm_battle_draw(SDL_Renderer *ren, const SDL_Rect *area); /* over the field's picture, which is at `area` */
/* Where a box goes at the edge the windows are not at: how far from it. The first of the two to come has the edge, the
 * other goes beside it, and neither moves while it is up. Each frame, for both. */
enum { MM_EDGE_MESSAGE, MM_EDGE_LINE, MM_EDGE_BOXES };
enum { MM_EDGE_H = 22 }; /* how high each is */
float mm_battle_edge(int box, int up);
