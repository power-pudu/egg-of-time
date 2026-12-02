/* The Equipment page's item list as a phone list (equip_list.c): shown on one screen, it scrolls whole under the
 * finger, drawn from the page's own items (game_list.c). */
#ifndef EGG_EQUIP_LIST_H
#define EGG_EQUIP_LIST_H

#include <stdint.h>

/* The list's place on the main screen: items x 128-247, rows 110-165 (two shown at a time). */
enum { EQUIP_LIST_X = 128, EQUIP_LIST_W = 120, EQUIP_LIST_TOP = 110, EQUIP_LIST_BOTTOM = 166 };

/* The game thread (ss_compose), each frame the page chooses an item: page the Equipment page, bottom its bottom
 * screen; 1 if the list is drawn here (it scrolls), 0 if the game's own rows are to be shown. */
int equip_list_frame(uint32_t page, const uint32_t *bottom);
/* Then, over the composed main screen: the list at its scroll. */
void equip_list_draw(uint32_t *main);
/* Each frame the page chooses no item. */
void equip_list_leave(void);

#endif
