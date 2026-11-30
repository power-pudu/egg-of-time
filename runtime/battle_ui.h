/* The one-screen DS-mode battle UI (battle_ui.c): in a DS-mode battle shown on one screen, the game's battle menu is
 * on the hidden bottom screen. These read that screen's steel buttons and lay them out in the corners of the
 * picture (a layer of their own), each piece a tap that touches the button it came from. Pure functions of the
 * bottom screen's pixels (256 x 192, ABGR8888): the game's menu decides everything. */
#ifndef EGG_BATTLE_UI_H
#define EGG_BATTLE_UI_H

#include <stdint.h>

/* The battle menu's states, told by the buttons the bottom screen shows. */
typedef enum { BUI_NONE, BUI_IDLE, BUI_COMMANDS, BUI_TECHS, BUI_ITEMS, BUI_TARGETS } BuiState;

/* A steel button of the bottom screen (its outer rectangle), the teal-framed one lit; empty: a dark, unusable slot;
 * arrow: a list's scroll arrow. */
typedef struct BuiButton { short x, y, w, h; char lit, empty, arrow; } BuiButton;

/* The bottom screen's buttons, from the top down (at most max); their count. */
int battle_ui_buttons(const uint32_t *bottom, BuiButton *out, int max);
BuiState battle_ui_state(const uint32_t *bottom);
/* The lit command / row / target among the state's choices (from the top, then left to right); -1 if none. */
int battle_ui_lit(const uint32_t *bottom, BuiState s);

/* A place of the layer that answers a tap: a DS touch at (bx, by) of the bottom screen, or Run (L+R held) / Back (B). */
enum { BUI_HIT_NONE, BUI_HIT_TOUCH, BUI_HIT_RUN, BUI_HIT_BACK };
typedef struct BuiHit { short x0, y0, x1, y1; short action; short bx, by; char lit; } BuiHit; /* lit: the chosen one */

/* Lays the bottom screen's menu out in the corners of a w x h layer (ABGR, 0 = transparent; w >= 256, h >= 192):
 * Run top left, the help text in a bar beside it, the party bottom left, the commands bottom right, lists and
 * targets as a grid along the bottom with Back. Returns the hits (at most max_hits); 0 and a clear layer outside a
 * battle menu (BUI_NONE). *state (when not NULL): the menu's state. */
int battle_ui_compose(uint32_t *layer, int w, int h, const uint32_t *bottom, BuiHit *hits, int max_hits, BuiState *state);
/* The layer's size over a picture showing cw x ch pixels: those, or with zoom_ui (Zoomed out text at Original size)
 * 192 rows and the picture's ratio; never under the DS screen's 256 x 192. */
void battle_ui_size(int cw, int ch, int zoom_ui, int *w, int *h);

#endif
