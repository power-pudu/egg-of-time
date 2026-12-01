/* A shop's item list as a phone list (shop_list.c): shown on one screen, it scrolls whole under the finger, from
 * copies of every item as the game drew it, with no arrows. */
#ifndef EGG_SHOP_LIST_H
#define EGG_SHOP_LIST_H

#include <stdint.h>

/* The list's geometry on the main screen (the bottom screen moved up SHOP_LIST_SHIFT rows): items x 136-247, 24 rows
 * tall, one every 28 rows, the first at row 26; the list's rows 24-133. */
enum { SHOP_LIST_SHIFT = 14, SHOP_LIST_X = 136, SHOP_LIST_W = 112, SHOP_LIST_TOP = 24, SHOP_LIST_BOTTOM = 134,
       SHOP_LIST_PITCH = 28, SHOP_LIST_SHOWN = 4 };

/* The game thread (ss_compose), each frame of a shop: obj the shop's scene. *top and *bottom become the screens to
 * compose with (a still of them while the items are being gathered: the gathering moves the game's cursor). */
void shop_list_frame(uint32_t obj, const uint32_t **top, const uint32_t **bottom);
/* Then, over the composed main screen: the list at its scroll (bottom: this frame's own, not the still). */
void shop_list_draw(uint32_t *main, const uint32_t *bottom);
/* Whether the game's list shows its arrow above (y0 26) or under it (y0 150) on the bottom screen. */
int shop_list_arrow(const uint32_t *bottom, int y0);
/* Each frame that shows no shop. */
void shop_list_leave(void);

/* The main thread (main.c). 1 while the list scrolls (all its items copied): its items, the first the game shows and
 * the chosen one. */
int shop_list_place(int *count, int *top, int *cur);
/* The list's scroll, in rows past its first item's place. */
void shop_list_set_offset(float offset);
/* Each frame: a key to press once (the gathering and a pick step the game's cursor), else 0. */
uint32_t shop_list_press(void);
/* An item tapped (not the chosen one): the game is made to choose it, shown. */
void shop_list_pick(int entry);

#endif
