/* The Extras pages' lists on one screen (extras_list.c): drawn from the game's own data, scrolled whole under the
 * finger (single_screen.c composes the pages; main.c's SS_TAP_LIST moves them). */
#ifndef EGG_EXTRAS_LIST_H
#define EGG_EXTRAS_LIST_H

#include <stdint.h>

/* The game's list on the bottom screen: 28-row bands (five from row 14; the Dojo's four from row 38), columns XL_X..
 * (XL_W wide); the most columns
 * left out of a narrowed list's buttons. */
enum { XL_X = 16, XL_W = 192, XL_MAX_CUT = 120 };
/* The pages. */
enum { XL_THEATER = 1, XL_GALLERY, XL_MUSIC, XL_DOJO, XL_ITEMS, XL_ENDINGS, XL_ATLAS, XL_BESTIARY };

/* Game thread, each frame of a page (obj: its scene), the list put at column x0, rows y0 to y1 - 1 of the main
 * screen; 0 while the list is not the one shown (the game's own picture then). */
int xl_frame(int kind, uint32_t obj, const uint32_t *bottom, int x0, int y0, int y1);
/* The list's width as drawn (on pages with a picture beside it: the titles' buttons alone, narrowed), after xl_frame
 * said 1. */
int xl_width(void);
/* The list drawn (and touched) from main column x0. */
void xl_place(int x0);
/* The list over the main screen (after xl_frame said 1). */
void xl_draw(uint32_t *main);
/* Another scene: the list is no more. */
void xl_leave(void);

#endif
