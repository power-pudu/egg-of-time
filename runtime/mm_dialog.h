/* The field's text box and the battles' messages in the modern style (UI Style: Modern), in place of the DS ones: the game goes through its text and keeps their state as ever, but draws nothing of
 * them (mm_dialog.c). */
#pragma once

#include <SDL3/SDL.h>

#include "rt.h"

typedef struct MmLetter { uint16_t glyph; int16_t x, y, color; } MmLetter; /* a letter the game writes; x, y: in the DS box's pixels */
uint32_t mm_letter_code(const MmLetter *l); /* as mm_data.h has them */

/* Game thread. */
int mm_dialog_letter(uint32_t glyph, int x, int y, int color); /* 1: a letter of the box, kept here and not to be drawn */
void mm_dialog_line(int line, uint32_t *out, int cap); /* the letters of one of the box's lines */
int mm_dialog_top(void); /* the box's first line on the DS screen; SCREEN_H: there is none, or it is the DS one */
void mm_message_unseen(CPU *cpu, const char *module, uint32_t addr); /* a wrapped function's call, told that no battle message is up if it is modern */
void mm_dialog_state(RtStateIO *s);
/* Host thread. */
int mm_dialog_shown(void);
void mm_dialog_draw(SDL_Renderer *ren, const SDL_Rect *area); /* over the field's picture, which is at `area` */
