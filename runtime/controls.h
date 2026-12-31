/* Button mapping (controls.c): which keyboard key and which gamepad button press each DS button, fast forward, the
 * save state slots, System Settings and Exit game; changed in System Settings > Controls and saved in controls.ini. Host thread only. */
#pragma once

#include <stdint.h>

#include <SDL3/SDL.h>

/* The mapped actions, in the menu's order. */
enum { CTL_A, CTL_B, CTL_X, CTL_Y, CTL_L, CTL_R, CTL_START, CTL_SELECT, CTL_UP, CTL_DOWN, CTL_LEFT, CTL_RIGHT,
       CTL_FAST_FORWARD, CTL_SAVE_STATE, CTL_LOAD_STATE, CTL_SETTINGS, CTL_EXIT_GAME, CTL_COUNT };

/* The gamepad inputs past SDL's buttons: the triggers, which SDL reports as axes. */
enum { CTL_PAD_LT = SDL_GAMEPAD_BUTTON_COUNT, CTL_PAD_RT };
/* Button icons (ui_buttons.c): chosen in Controls, or Auto: the family of the gamepad last used (a Nintendo pad's
 * with none, the DS's layout). Saved in controls.ini as "icons = <name>". */
enum { CTL_ICONS_AUTO, CTL_ICONS_NINTENDO, CTL_ICONS_XBOX, CTL_ICONS_PLAYSTATION, CTL_ICONS_STEAM, CTL_ICONS_COUNT };

void controls_init(void); /* loads controls.ini */
/* The DS keys (KEY_*) held on the keyboard and on pad (NULL: none); the left stick also moves the D-pad. */
uint32_t controls_read(SDL_Gamepad *pad);
int controls_held(SDL_Gamepad *pad, int action); /* the action's key or button is held */
/* Android's Back is a key here (SDL_SCANCODE_AC_BACK), System Settings' by default. */
void controls_back_pressed(void); /* a press of it: held a moment, as a gesture's goes down and up at once */
int controls_back_action(void);   /* the action it is mapped to, -1: none */

const char *controls_name(int action);
const char *controls_key_label(int action);
const char *controls_pad_label(int action); /* "{PAD:n}" (ui_buttons.h), or "-" */
int controls_pad_input(int action);         /* its gamepad input (an SDL button, CTL_PAD_LT, CTL_PAD_RT), -1: none */
int controls_pad_default(int action);       /* its gamepad input by default */
int controls_icons(void);                   /* the icons chosen (CTL_ICONS_*) */
void controls_set_icons(int icons);
int controls_icons_shown(void); /* the family shown: Auto resolved, never CTL_ICONS_AUTO */
const char *controls_icons_name(int icons);

/* Rebinding: the next key press (pad 0) or gamepad button or trigger press (pad 1), taken by controls_capture
 * from the event loop, becomes the action's. An input another action had swaps with this action's old one, so
 * every action keeps an input. The save state slots and System Settings (F1 always opens it) are the exception: they have no input until one is given to
 * them, so one taken from a slot leaves it empty, and an empty slot cannot take an input from an action that would
 * be left without one (the capture keeps waiting; controls_capture_conflict names that action until the next
 * capture). Exit game is held, not pressed, so it shares its input with any action: neither takes from the other.
 * Android's Back is taken in either column, as a key. Escape, or CAPTURE_MS without a press, cancels. Function keys (the hotkeys) are not taken. */
void controls_capture_start(int action, int pad);
void controls_capture_cancel(void);
int controls_capturing(void);
const char *controls_capture_conflict(void); /* NULL: none */
int controls_capture(const SDL_Event *e); /* returns 1 if it used the event */
void controls_reset(void);                /* the default mapping */
