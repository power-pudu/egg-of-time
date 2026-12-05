/* The game's own button icons (menu/obj/icon.NCGR: A, B, X, Y, L and R, each plain and lit, then START and SELECT)
 * drawn as the gamepad's (button_art.c): HD art for their tiles, found by the tiles' bytes wherever the game shows
 * them (gfxmod_find), so every screen that copies them (the Control Scheme, the field and battle hints) changes. */
#pragma once

#include <stdint.h>

#include "gfx_mod.h"

#define BUTTON_ART_TILES 0x300000u /* its HD tiles' numbers, below gfx_font.h's GFXFONT_TILES */

/* Reads the icons' tiles from the ROM in memory and draws every family's art. Host thread, at start, after the
 * game is built (gfx_rom.h: one thread at a time). */
void button_art_load(void);
/* The icons differ from the DS's now (another family, or a button mapped elsewhere). Any thread. */
int button_art_on(void);
uint32_t button_art_find(const uint8_t *tile); /* 0: not an icon's, or drawn as the game's */
const GfxHdTile *button_art_tile(uint32_t n);
