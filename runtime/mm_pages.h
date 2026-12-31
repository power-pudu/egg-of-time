/* The modern menus' pages (mm_pages.c). Host thread. */
#pragma once

#include <stdint.h>

#include "mm_data.h"

void mm_pages_open(void);              /* the menu was opened: its first page */
void mm_pages_finger(int down, float x, float y, int fresh); /* the menu's pixels; fresh: it has just opened */
void mm_pages_new(void); /* the game goes into its menu: nothing to come back to */
void mm_pages_back(void); /* as B */
void mm_pages_frame(uint32_t pressed, uint32_t held); /* each frame: the keys pressed in it, and those down (rt.h's KEY_*) */
void mm_pages_draw(const MmData *d);
const uint32_t *mm_pages_name(void); /* the menu's; NULL: the logos */
int mm_pages_snes_has(int number); /* any thread: the SNES style has the page */
int mm_pages_snes(void); /* the page open is the SNES style's */
void mm_pages_snes_name(const uint32_t *t); /* its name alone, on the other screen */
int mm_pages_above(uint32_t *key);     /* the page has something for the other screen (Page.above) */
void mm_pages_above_draw(const MmData *d);
int mm_new_picked(void); /* New Game's choices: bit 0 Wait, bit 1 movies off */
int mm_pages_black(void);              /* the page is over black, not the menus' backdrop */
void mm_pages_above_finger(int down, int fresh);  /* a finger there: a tap goes on where one anywhere does */
/* System Settings' Toggle on the other screen, small: it is brought back from there by touch too. */
void mm_pages_toggle(void);
void mm_pages_toggle_finger(int down, float x, float y); /* 0 to 1, across and down that screen */
void mm_pages_settings(void);          /* System Settings was opened without the menu: its page alone */
