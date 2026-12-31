/* The SNES style's menu pages (mm_snes.c), and what those in the other files (Save, Bestiary, Settings) draw with. Host
 * thread. A page is 256 x 224; its windows are from 16 on, over stone. */
#pragma once

#include "mm_ui.h"

extern const Page snes_main_page, snes_status_page, snes_items_page, snes_techs_page, snes_config_page, snes_party_page, /* mm_snes.c */
                  snes_save_page, snes_bestiary_page, snes_settings_page;

#define SNES_YELLOW 0xf7f700
#define SNES_DIM 0x7c8488
#define SNES_ROW (mmd.touch ? 20 : 12) /* a list's */

extern int snes_behind; /* the page is drawn behind the icons, or on the other screen: without its hand and its words typed */
const uint32_t *snes_word(const char *en, int s); /* the SNES's own word, or in other languages menu.msg's s */
void snes_put(const char *s, float x, float y, uint32_t color);
void snes_number(int v, float x, float y, uint32_t color); /* ending at x */
void snes_middle(const uint32_t *t, float cx, float y, float max_w, uint32_t color);
float snes_typed(const uint32_t *t, float x, float y, float w, int centred); /* letter by letter; its width once all of it is there, else 0 */
void snes_hand(float x, float y);
void snes_hand_left(float x, float y); /* pointing there */
void snes_up_down(float x, float y, int up, int down); /* there is more above, below */
void snes_back(void); /* by touch: Back */
/* A list's rows in a window w x h at (x, y): the first and the last to draw, the first's place in *top; then the end. */
int snes_list(UiList *l, float x, float y, float w, float h, int *last, float *top);
void snes_list_end(UiList *l, float x, float y, float w, float h);
void snes_more(const UiList *l, float x, float y, float h); /* arrows, where there is more of it above, below; by touch its bar tells */
int snes_fit(float h); /* rows in a window that tall */
