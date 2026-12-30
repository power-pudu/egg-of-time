/* The modern menus' pages (mm_pages.c). Host thread. */
#pragma once

#include <stdint.h>

#include "mm_data.h"

void mm_pages_open(void);              /* the menu was opened: its first page */
void mm_pages_finger(int down, float x, float y, int fresh); /* the menu's pixels; fresh: it has just opened */
void mm_pages_new(void); /* the game goes into its menu: nothing to come back to */
void mm_pages_back(void); /* as B */
void mm_pages_frame(uint32_t pressed); /* each frame: the keys pressed in it (rt.h's KEY_*) */
void mm_pages_draw(const MmData *d);
const uint32_t *mm_pages_name(void); /* the menu's; NULL: the logos */
int mm_pages_above(uint32_t *key);     /* the page has something for the other screen (Page.above) */
void mm_pages_above_draw(const MmData *d);
void mm_pages_settings(void);          /* System Settings was opened without the menu: its page alone */
