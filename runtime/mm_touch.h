/* The bottom screen in play in the modern style (UI Style: Modern), wherever it is shown: the party, the menu's buttons and
 * the map, on the field and the world map; the party and the enemies' names in a Classic battle (mm_touch.c). */
#pragma once

#include <stdint.h>

#include <SDL3/SDL.h>

enum { MM_TOUCH_NONE, MM_TOUCH_MAP, MM_TOUCH_CHOICE /* a question's answers */, MM_TOUCH_BATTLE, MM_TOUCH_BATTLE_MENU /* the DS mode's (mm_battle.c) */, MM_TOUCH_ERA /* the era's map is on the main screen */ };

/* Game thread. */
int mm_touch_page(void);          /* which of them the frame about to be drawn has: of the DS's only the map is needed */
void mm_touch_frame(int page, int lit); /* that frame is drawn; lit: how far the bottom screen has faded in, 0 to 16 */
/* Host thread. */
/* Each frame: 1 when the page is to be drawn again. map: the bottom screen's pixels, SCREEN_W a row. */
int mm_touch_changed(const uint32_t *map);
void mm_touch_draw(SDL_Renderer *ren, const SDL_Rect *area);
int mm_touch_point(int x, int y, int *tx, int *ty); /* a finger there (in the screen's DS pixels): where the game is to have it; 0 nowhere */
