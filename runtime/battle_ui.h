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

#endif
