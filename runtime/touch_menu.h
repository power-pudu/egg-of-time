/* System Settings as a touch screen (touch_menu.c): on Android, the menu of system_menu.c drawn for fingers in the
 * game's steel look, the sections on the left and the chosen one's rows on the right, on the battle UI's layer. Every
 * change goes through system_menu.c's rows (its sysmenu_row, sysmenu_press...), as the keys' do. Display thread. */
#ifndef EGG_TOUCH_MENU_H
#define EGG_TOUCH_MENU_H

#include <stdint.h>

#include "system_menu.h"
#include "ui_panel.h"

/* Where things go on a w x h layer: Back in the header's left end, the sections under it, the rows right of them
 * (rows_shown whole ones) above the footer. */
typedef struct TmLayout {
    int w, h;
    UiRect back, sections[SM_SEC_COUNT], list, footer;
    int rows_shown;
} TmLayout;
void tmenu_layout(int w, int h, TmLayout *l);

/* What a point of the layer touches, as the last tmenu_compose drew it. index: the section, the row (a binding's
 * gamepad cell: | 0x100), or the choice. */
enum { TM_HIT_NONE, TM_HIT_BACK, TM_HIT_SECTION, TM_HIT_ROW, TM_HIT_LEFT, TM_HIT_RIGHT, TM_HIT_CHOICE, TM_HIT_YES, TM_HIT_NO, TM_HIT_SLIDER };
typedef struct TmHit {
    int what, index;
} TmHit;
TmHit tmenu_hit(int x, int y);

/* Draws the open menu on a w x h layer (ABGR); 0 when the menu is closed (its scroll and choice list forgotten). */
int tmenu_compose(uint32_t *layer, int w, int h);
/* The finger, each frame: down at layer point (x, y); ms: now. A press that moved under BUI_DRAG_START rows is a tap,
 * acted on when let go; more drags the rows (or the choice list). One begun on a slider sets it, following the finger. A press begun before the menu opened is ignored. */
void tmenu_finger(int down, int x, float y, uint64_t ms);
/* The phone's Back (as Back tapped); L or R: the previous or next section (dir -1, +1). */
void tmenu_back(void);
/* Keys and gamepad buttons held, before the menu's (sysmenu_input): on the sections Up/Down choose one and A or
 * Right enter its rows; there B goes back to the sections. Returns the keys left for the menu. */
uint32_t tmenu_keys(uint32_t keys);
void tmenu_section_step(int dir);

/* Tests: the rows' scroll (layer rows), and the row whose choice list is open (-1: none). */
float tmenu_offset(void);
int tmenu_choice_row(void);

#endif
