/* The virtual gamepad (vpad.c): touch controls drawn over the picture on phones, in play on one screen (the field, the
 * world map, Classic-mode battles: ss_pad_wanted). Main thread only. */
#pragma once

#include <stdint.h>

#include <SDL3/SDL.h>

/* The extra buttons, each shown when its setting is on (System Settings): host actions, not DS keys. */
enum { VPAD_SAVE = 1, VPAD_LOAD = 2, VPAD_MENU = 4, VPAD_FF = 8 };

/* On this platform (Android; EGG_VPAD=1 elsewhere, for tests: the mouse then touches). */
int vpad_enabled(void);
int vpad_touching(void); /* any thread: played by touch, no key or gamepad pressed since */
void vpad_touched_away(void); /* a menu on a second display is touched */
/* A window event: fingers move the pad; a key or gamepad press hides it until the screen is touched again. */
void vpad_event(const SDL_Event *e);
/* The DS keys held on the pad (0 while it is not shown), and its extra buttons held (VPAD_*). */
uint32_t vpad_keys(void);
uint32_t vpad_actions(void);
/* Draws the pad over the window's picture (output pixels; scale: the display's content scale), when shown. */
void vpad_draw(SDL_Renderer *ren, float scale);
/* Where the buttons go in a w x h window (output pixels), a button u wide: over the picture (strip_y < 0), else in
 * Portrait's strip from strip_y down (a strip too short for the pad: the pad moved up over the picture). */
void vpad_lay_out(float w, float h, float u, float strip_y);
/* In a DS-mode battle on one screen (the battle UI's): only the extra buttons Quick save, Quick load and Fast forward, each
 * when its setting is on, in a column in the top-right corner. */
void vpad_lay_out_battle(float w, float h, float u);
/* A finger is the pad's (on a button or steering): not a touch of the screen under it. */
int vpad_owns(SDL_FingerID id);
/* TV mode (second_display_tv), display thread, each frame: the pad drawn over the phone's picture. */
void vpad_phone_frame(void);
/* Customize (System Settings, Touch pad): the pad alone on the screen, a finger moving each button or, by the dot at
 * its corner, resizing it; Reset puts the places back, Done (Back, B, SELECT) saves and returns to the menu. */
void vpad_edit_start(void);
void vpad_edit_end(void);
int vpad_editing(void);
void vpad_edit_keys(uint32_t keys);
/* The buttons changed there, as eggoftime.ini has them ("A 9320 6951 120, ...": the centre in 1/10000 of the window, -1
 * where it was, and the size in %), upright or across; write returns 0 when there are none. */
void vpad_places_read(int upright, const char *text);
int vpad_places_write(int upright, char *text, size_t size);
/* Tests: button b's box as last laid out; 0 when it is not shown. */
int vpad_shape(int b, SDL_FRect *r);
/* Moves box (output pixels), at the picture's top left, off the buttons shown over it, gap away from them: along the
 * top, else down, never past right or bottom (then left where it is). */
void vpad_clear(SDL_FRect *box, float gap, float right, float bottom);
int vpad_over_picture(void); /* the pad is shown on the game's window */
