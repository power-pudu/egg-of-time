/* The virtual gamepad (vpad.c): touch controls drawn over the picture on phones, in play on one screen (the field, the
 * world map, Classic-mode battles: ss_pad_wanted). Main thread only. */
#pragma once

#include <stdint.h>

#include <SDL3/SDL.h>

/* The extra buttons, each shown when its setting is on (System Settings): host actions, not DS keys. */
enum { VPAD_SAVE = 1, VPAD_LOAD = 2, VPAD_MENU = 4, VPAD_FF = 8 };

/* On this platform (Android; EGG_VPAD=1 elsewhere, for tests: the mouse then touches). */
int vpad_enabled(void);
/* A window event: fingers move the pad; a key or gamepad press hides it until the screen is touched again. */
void vpad_event(const SDL_Event *e);
/* The DS keys held on the pad (0 while it is not shown), and its extra buttons held (VPAD_*). */
uint32_t vpad_keys(void);
uint32_t vpad_actions(void);
/* Draws the pad over the window's picture (output pixels; scale: the display's content scale), when shown. */
void vpad_draw(SDL_Renderer *ren, float scale);
