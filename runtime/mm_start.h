/* The port's own questions in the modern style: the screens before the game starts (game_build.c: the ROM, building the
 * game, the resume point; android_files.c) and Quick load's (system_menu.c). */
#pragma once
#include <SDL3/SDL.h>

/* A screen from here on, until count is 0: text (its title, then lines, wrapped here), n choices with `at` chosen, a
 * bar at progress (0 to 1; below 0: none). The strings are the caller's. Main thread, which draws it too. */
void mm_start_set(const char *const *text, int count, const char *const *choices, int n, int at, float progress);
int mm_start_shown(void);
void mm_start_draw(SDL_Renderer *ren, const SDL_Rect *area);
int mm_start_choice(float x, float y); /* the one there, in the menu's pixels (display_modern_finger), or -1 */

void mm_start_ask(void); /* draws Quick load's question: over the game, or whole on a touch screen of its own */
