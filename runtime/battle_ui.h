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

/* A place of the layer that answers a tap: a DS touch at (bx, by) of the bottom screen, or Run (L+R held) / Back (B);
 * AUTO: the Auto Battle button (auto_battle.c), turning it on or off. */
enum { BUI_HIT_NONE, BUI_HIT_TOUCH, BUI_HIT_RUN, BUI_HIT_BACK, BUI_HIT_ENTRY, BUI_HIT_SWITCH, BUI_HIT_COMMAND, BUI_HIT_AUTO };
/* COMMAND: a command of the member being commanded, bx its place in the column (0 Attack, 1 Combo or Tech, 2 Item):
 * chosen with the game's cursor and A, without touches (battle_list_command). SWITCH: a ready member's card: one touch at (bx, by), that member's top command (as on the DS, it makes the member
 * the one commanded; a second touch would pick the command). ENTRY: an entry of a scrolling list (BuiList), bx its number. lit: the chosen one; arrow: a list's scroll arrow
 * (no BuiList), +1 down (its next rows), -1 up, else 0. */
typedef struct BuiHit { short x0, y0, x1, y1; short action; short bx, by; char lit, arrow; } BuiHit;
struct BuiList;

/* Lays the bottom screen's menu out in the corners of a w x h layer (ABGR, 0 = transparent; w >= 256, h >= 192):
 * Run top left, the help text in a bar beside it, the party bottom left with AUTO (Auto Battle) above it, the commands bottom right, lists and
 * targets as a grid along the bottom with Back; with list (not NULL), that list scrolling there instead of the
 * game's rows and arrows. Returns the hits (at most max_hits); 0 and a clear layer outside a battle menu (BUI_NONE).
 * *state (when not NULL): the menu's state. */
int battle_ui_compose(uint32_t *layer, int w, int h, const uint32_t *bottom, const struct BuiList *list, BuiHit *hits,
                      int max_hits, BuiState *state);
/* The layer's size over a picture showing cw x ch pixels: those, or with zoom_ui (Zoomed out text at Original size)
 * 192 rows and the picture's ratio; never under the DS screen's 256 x 192. */
/* The member being commanded (0-2; -1: not known), for the panel shown while a list or the targets are open. */
void battle_ui_set_acting(int slot);
/* Auto Battle on (1) or off: the AUTO button (above the party's panels) is framed in teal while it is on. */
void battle_ui_set_auto(int on);
void battle_ui_size(int cw, int ch, int zoom_ui, int *w, int *h);

/* The list the bottom screen shows (techs: its rows; items: its cells, empty ones too, left to right then down), in
 * the game's order; *down / *up: its arrows show more entries that way; *s: the menu's state. Their count (0 outside
 * a list). */
int battle_ui_entries(const uint32_t *bottom, BuiState *s, BuiButton *out, int max, int *down, int *up);

/* A scrolling list (battle_list.c keeps it): count entries shown, the i-th entry map[i] of the game's list (map
 * NULL: the i-th), as the game drew it, ew x eh pixels each (the bottom screen's, ABGR) at px + e * ew * eh, have[e]
 * once drawn. The layer shows BUI_LIST_ROWS rows of it (room left free if it has fewer), offset layer rows past its
 * first; no arrows. lit: the shown entry chosen (-1 none). busy: the entries are being gathered (the help bar, which
 * follows the game's chosen entry meanwhile, is not shown). slot: the acting member's panel (0-2; -1: the last
 * commands'). */
enum { BUI_LIST_ROWS = 4 };
typedef struct BuiList {
    const uint32_t *px;
    const unsigned char *have;
    int count, cols, ew, eh, lit, slot;
    float offset;
    char busy;
    const int *map;
} BuiList;
/* How far the list scrolls: its rows past the shown ones, in layer rows. */
float battle_ui_list_max(const BuiList *l);
/* The offset that shows entry i whole, nearest to offset. */
float battle_ui_list_reveal(const BuiList *l, int i, float offset);

/* A finger scrolling a list: offset follows it (up: the later entries), let go moving, it flings on and slows down.
 * A press that moved under BUI_DRAG_START layer rows is a tap. Zeroed before the first use; one update per frame
 * (down: the finger at layer row ly; ms: now). Returns 1 while the finger drags. */
enum { BUI_DRAG_START = 6 };
typedef struct BuiScroll {
    char down, dragging;
    float y, vel; /* the finger's last row; the list's speed (layer rows per ms, + later entries) */
    uint64_t t;
} BuiScroll;
int battle_ui_scroll(BuiScroll *s, float *offset, float max, int down, float ly, uint64_t ms);

#endif
