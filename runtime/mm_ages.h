/* The age selector's buttons in the modern style (UI Style: Modern), over the main screen shown alone, in place of the DS ones; the
 * rest of the page is the game's own picture (single_screen.c compose_ages_modern). */
#pragma once

#include <SDL3/SDL.h>

enum { MM_AGES_WARP, MM_AGES_BACK, MM_AGES_UP, MM_AGES_DOWN, MM_AGES_BOXES, MM_AGES_W = 52, MM_AGES_H = 14 };
typedef struct MmAges {
    int w, arrows, lit, design; /* the main screen's columns; Up and Down are there; 0 to 16: how far the page has faded in */
    SDL_Rect box[MM_AGES_BOXES]; /* in the main screen's pixels */
} MmAges;

void mm_ages_set(const MmAges *a); /* game thread, each frame composed; NULL: the page is not on */
/* Host thread. */
int mm_ages_shown(void);
void mm_ages_draw(SDL_Renderer *ren, const SDL_Rect *area); /* over the main screen's picture, which is at `area` */
