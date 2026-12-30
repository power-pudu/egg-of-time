/* The age selector (the Epoch's time travel) in the modern style, over the whole window, where the main screen is shown
 * alone (mm_ages.c). */
#pragma once

#include <stdint.h>

#include <SDL3/SDL.h>

enum { MM_AGES_RING_X = 88, MM_AGES_RING_Y = 40, MM_AGES_RING_W = 64, MM_AGES_RING_H = 96, /* on the DS's bottom screen */
       MM_AGES_MAP_X = 26, MM_AGES_MAP_Y = 26, MM_AGES_MAP_W = 204, MM_AGES_MAP_H = 140 }; /* in the maps' files */

/* Game thread. */
int mm_ages_on(void); /* the frame about to be drawn is this page's: only its two pictures are needed */
/* They are drawn: the bottom screen's swirl alone, w x 192; its ring, 0 where there is none of it; and how
 * far the bottom screen has faded in, 0 to 16. */
void mm_ages_frame(const uint32_t *swirl, int w, const uint32_t *ring, int lit);
void mm_ages_off(void); /* another scene's frame is drawn */
/* Host thread. */
int mm_ages_shown(void);
void mm_ages_draw(SDL_Renderer *ren, const SDL_Rect *area);
int mm_ages_touch(float x, float y, int down, int *key, int *row); /* the finger, in units; each frame: a SsTapKind, its key, or the ring's DS row */
uint32_t mm_ages_keys(void); /* each frame: the key held for the age tapped */
