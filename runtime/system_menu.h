/* System Settings menu (system_menu.c): the runtime's display settings, opened with SELECT from the game's
 * Game Settings screen, the title screen's menu or the paused field, or with F1 anywhere. Host thread only, except sysmenu_is_open. */
#pragma once

#include <stdint.h>

#include <SDL3/SDL.h>

/* Takes this frame's DS keys (keyboard, gamepad, automation) and returns the keys the game gets: none while
 * the menu is open, and none of the keys still held from closing it. */
uint32_t sysmenu_input(uint32_t keys);
int sysmenu_is_open(void); /* any thread */
/* F1 was pressed: opens the menu wherever the game is, or closes it; taken at the next sysmenu_input. */
void sysmenu_f1(void);
/* Keyboard text, keys and gamepad buttons while a text field of the menu is being typed in (RetroAchievements
 * login); returns 1 if the event was used. */
int sysmenu_text_event(const SDL_Event *e);
/* A small button reading SELECT, in the menu's look, ending left of column x1 and above row y1: the hint that
 * SELECT opens the menu. */
#define SELECT_BUTTON_W 36
#define SELECT_BUTTON_H 13
void sysmenu_draw_select_button(uint32_t *screen, int x1, int y1);

/* The menu's rows for a second screen drawn for touch (touch_menu.c): the same pages, values and actions as the keys'.
 * Pages: the settings, the Connect Steam version page, Cheats, Controls, Achievements, Audio settings (by touch, its
 * rows are in the Sound section instead). */
enum { SM_PAGE_SETTINGS, SM_PAGE_STEAM, SM_PAGE_CHEATS, SM_PAGE_CONTROLS, SM_PAGE_ACHIEVEMENTS, SM_PAGE_AUDIO };
/* A row's kind: a setting of several values or of two (Off/On, No/Yes), an action (A on it), a text field, a
 * heading, an achievement, a control's binding (value: the key, value2: the gamepad button), a slider
 * (a volume: current of count - 1). */
enum { SM_ROW_CHOICE, SM_ROW_SWITCH, SM_ROW_ACTION, SM_ROW_FIELD, SM_ROW_HEADING, SM_ROW_ACHIEVEMENT, SM_ROW_BINDING, SM_ROW_SLIDER };
/* The touch screen's sections: the settings page's rows split by what they change (sysmenu_section_of). */
enum { SM_SEC_GAME, SM_SEC_SCREENS, SM_SEC_PICTURE, SM_SEC_SOUND, SM_SEC_PAD, SM_SEC_STEAM, SM_SEC_CHEATS, SM_SEC_CONTROLS,
       SM_SEC_ACHIEVEMENTS, SM_SEC_TOOLS, SM_SEC_COUNT };
typedef struct SmRow {
    int kind;                                /* SM_ROW_* */
    const char *title, *value, *description; /* translated; "" when none. Valid until the next call. */
    int count, current; /* a setting's choices and value; a binding: its gamepad cell chosen; a field: typed in */
    int lit;            /* the menu's cursor is on it */
    const char *value2; /* a binding's gamepad button; an achievement's description */
    const uint32_t *badge; /* an achievement's (CHEEVOS_BADGE square), or NULL */
    int unlocked, grey;
} SmRow;
/* The modern Settings page's: opened and closed as with F1, at once. */
void sysmenu_open(void);
void sysmenu_close(void);
int sysmenu_page(void);
void sysmenu_go(int page);               /* to that page, as A on its row (SM_PAGE_SETTINGS: back from one) */
int sysmenu_rows(int *rows, int max);    /* the page's rows in order: their ids, for the calls below */
SmRow sysmenu_row(int row, int value_w); /* the value cut to value_w pixels */
const char *sysmenu_choice_label(int row, int value);
/* The cursor put on row (Controls: | 0x100 for the gamepad cell), then keys pressed once, as from a pad. */
void sysmenu_press(int row, uint32_t keys);
void sysmenu_pick(int row, int value); /* a setting set to value, as Left/Right would */
/* An open question's lines (max >= 3; yes: Yes is chosen); 0: none. sysmenu_answer answers it. */
int sysmenu_question(const char **lines, int max, int *yes);
void sysmenu_answer(int yes);
/* The virtual pad's Quick load: the menu opens on "Load the quick save?" alone (Yes loads, No keeps playing). Any
 * thread. sysmenu_asking_load: that question is open. */
void sysmenu_ask_load(void);
int sysmenu_asking_load(void);
int sysmenu_section_of(int row);
const char *sysmenu_section_title(int sec);
int sysmenu_typing(void);
void sysmenu_stop_typing(void);
