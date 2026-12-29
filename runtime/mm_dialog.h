/* The field's text box in the modern style (UI Style: Modern), in place of the DS one: the game goes through its text
 * and keeps its box's state as ever, but draws nothing of it (mm_dialog.c). */
#pragma once

#include <SDL3/SDL.h>

#include "rt.h"

/* Game thread. */
int mm_dialog_letter(uint32_t glyph, int x, int y, int color); /* 1: a letter of the box, kept here and not to be drawn */
int mm_dialog_top(void); /* the box's first line on the DS screen; SCREEN_H: there is none, or it is the DS one */
void mm_dialog_state(RtStateIO *s);
/* Host thread. */
int mm_dialog_shown(void);
void mm_dialog_draw(SDL_Renderer *ren, const SDL_Rect *area); /* over the field's picture, which is at `area` */
