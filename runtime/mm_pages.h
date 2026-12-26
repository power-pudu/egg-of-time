/* The modern menus' pages (mm_pages.c). Host thread. */
#pragma once

#include <stdint.h>

#include "mm_data.h"

void mm_pages_open(void);              /* the menu was opened: its first page */
void mm_pages_frame(uint32_t pressed); /* each frame: the keys pressed in it (rt.h's KEY_*) */
void mm_pages_draw(const MmData *d);
void mm_pages_settings(void);          /* System Settings was opened without the menu: its page alone */
