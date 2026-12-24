/* A shop's item list as a phone list (shop_list.c): shown on one screen, it scrolls whole under the finger, drawn
 * from the shop's own items, with no arrows. */
#ifndef EGG_SHOP_LIST_H
#define EGG_SHOP_LIST_H

#include <stdint.h>

/* The list's geometry on the main screen (the bottom screen moved up SHOP_LIST_SHIFT rows): items x 136-247, 24 rows
 * tall, one every 28 rows, the first at row 26; the list's rows 24-133. */
enum { SHOP_LIST_SHIFT = 14, SHOP_LIST_X = 136, SHOP_LIST_W = 112, SHOP_LIST_TOP = 24, SHOP_LIST_BOTTOM = 134,
       SHOP_LIST_PITCH = 28, SHOP_LIST_SHOWN = 4 };

/* The game thread (ss_compose), each frame of a shop: obj the shop's scene, bottom its bottom screen. */
void shop_list_frame(uint32_t obj, const uint32_t *bottom);
/* Then, over the composed main screen: the list at its scroll. */
void shop_list_draw(uint32_t *main);
/* Whether the game shows its list, at rest (the chosen frame on the chosen row). */
int shop_list_shown(void);
/* Whether the game slides its rows a step (no chosen frame shown). */
int shop_list_sliding(void);
/* The chosen item's id (in its purchase box too), -1 if none. */
int shop_list_chosen(uint32_t obj);
/* Whether the shop shows a list (else Buy / Sell or the purchase box). */
int shop_list_open(uint32_t obj);
/* Whether the game's list shows its arrow above (y0 26) or under it (y0 150) on the bottom screen. */
int shop_list_arrow(const uint32_t *bottom, int y0);
/* Each frame that shows no shop. */
void shop_list_leave(void);

#endif
