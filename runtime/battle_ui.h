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
/* lit: the chosen one; arrow: a list's scroll arrow, +1 down (its next rows), -1 up, else 0. */
typedef struct BuiHit { short x0, y0, x1, y1; short action; short bx, by; char lit, arrow; } BuiHit;

/* Lays the bottom screen's menu out in the corners of a w x h layer (ABGR, 0 = transparent; w >= 256, h >= 192):
 * Run top left, the help text in a bar beside it, the party bottom left, the commands bottom right, lists and
 * targets as a grid along the bottom with Back. Returns the hits (at most max_hits); 0 and a clear layer outside a
 * battle menu (BUI_NONE). *state (when not NULL): the menu's state. */
int battle_ui_compose(uint32_t *layer, int w, int h, const uint32_t *bottom, BuiHit *hits, int max_hits, BuiState *state);
/* The layer's size over a picture showing cw x ch pixels: those, or with zoom_ui (Zoomed out text at Original size)
 * 192 rows and the picture's ratio; never under the DS screen's 256 x 192. */
void battle_ui_size(int cw, int ch, int zoom_ui, int *w, int *h);

/* Scrolling a list by dragging it: a finger moving up a row's height (of the layer) is one row on (main.c: Down; the
 * game moves the chosen row, the list follows), down one row back; let go while moving fast, it flings on, slowing
 * down. A touch that moved past a few rows of the layer is a drag: it picks nothing. Zeroed before the first use. */
typedef struct BuiDrag {
    char down, dragging;
    float y0, y, vel;     /* where the press began and the finger last was (layer rows); its speed (rows per ms, up +) */
    uint64_t t, next;     /* the last update; the next arrow touch's earliest time (ms) */
    int done, pending, flung; /* rows touched for this drag; arrow touches owed (+ down); those made by the fling */
} BuiDrag;
/* One update per frame: the finger (down, at layer row ly) at ms. */
void battle_ui_drag(BuiDrag *d, int down, float ly, uint64_t ms);
/* The row to move now (+1 on, -1 back, 0 none), at most one per DRAG_STEP_MS, slower along a fling; the caller asks
 * only when the game can take one. */
int battle_ui_drag_next(BuiDrag *d, uint64_t ms);
/* Up (dir -1) or Down (+1) moves the chosen row of the list in the hits: a row that way in its column, or an arrow. */
int battle_ui_can_move(const BuiHit *hits, int n, int dir);
/* The chosen row's place and the list's letters (white: the chosen frame's glow brightens the steel, not them),
 * summed: changes when Up or Down was taken (another row chosen, or the list scrolled under it). 0: none chosen. */
uint32_t battle_ui_lit_sum(const uint32_t *bottom, const BuiHit *hits, int n);
/* No more rows: the list's end (no arrow that way) or another menu. */
void battle_ui_drag_stop(BuiDrag *d);

#endif
