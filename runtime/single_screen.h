/* Single screen mode (single_screen.c): the game laid out for one screen. */
#pragma once

#include <stdint.h>

#include "rt.h"

/* Build option (CMake EGG_SINGLE_SCREEN, default ON). Off keeps the DS's two-screen presentation and
 * defaults, for ports to devices with two screens. */
#ifndef EGG_SINGLE_SCREEN
#define EGG_SINGLE_SCREEN 1
#endif

/* Any thread: single screen mode is on: the build option, unless turned off at run time (the second screen
 * window shows both DS screens as they are). Off, the scenes are still told apart for the System Settings
 * menu, but the main screen is the top screen and the keys reach the game unchanged. */
int ss_enabled(void);
/* Game thread: the keys besides START that stop a movie now (B in the Theater on one screen). */
uint32_t ss_movie_skip_keys(void);
void ss_set_enabled(int on);
/* Any thread: the one-screen layouts apply: single screen mode on, with the main screen shown alone
 * (display_main_only). */
int ss_main_alone(void);
/* Main thread: A on the title's System Settings (the DS style's) is SELECT, which opens them. */
uint32_t ss_title_a(uint32_t keys, int menu_open);
/* Any thread: Game Mode is held at Classic (its one-screen battle interface) and its row left out: the main screen
 * shown alone, except on Android, where the row is shown and Game Mode is the player's (the one-screen DS-mode
 * battle interface). With both screens shown, the game's Game Mode is the player's. */
int ss_classic_only(void);

/* Game thread only. */
uint32_t ss_game_keys(uint32_t keys); /* keys as the game reads them */
int ss_in_field(void);                /* the field (towns, maps) is running: widescreen applies */
int ss_in_warp(void);                 /* the warp through a time gate is running (widescreen, stretched sprites) */
int ss_in_overworld(void);            /* the world map is running (widescreen) */
int ss_in_epoch_ride(void);           /* the Epoch's cockpit over the lava (widescreen, dashboard widened) */
int ss_paused(void);                  /* the field is paused (START) */
int ss_in_map_view(void);             /* the world map's whole era map */
int ss_in_ages(void);                 /* the age selector (the Epoch's time travel screen) */
int ss_in_lavos_fall(void);           /* Lavos falling through space to the planet (widescreen) */
int ss_in_extras(void);               /* the title's Extras menu or one of its pages (ov009) */
int ss_in_race(void);                 /* the race against Johnny is running (widescreen, sky layers repeated) */
int ss_play_started(void);            /* the player has left the logos and title screen since the game last showed them */
/* Columns the bottom screen's sprites starting above row *rows move left in a second picture for the main
 * screen (the age selector; 0: none). */
int ss_bottom_shift(int *rows);
/* Any thread: whether the System Settings menu (system_menu.c) may open now, and from where: the game's
 * Game Settings screen, the field paused, or the title screen's menu (New Game...). */
enum { SS_MENU_NONE, SS_MENU_GAME_SETTINGS, SS_MENU_PAUSE, SS_MENU_TITLE };
int ss_menu_place(void);
int ss_in_play(void); /* the field or a map, not in a battle */
/* SELECT opens the runtime's System Settings now (a settings scene, main screen alone). Game thread. */
enum { SS_SELECT_NEW_GAME = 1, SS_SELECT_MENU }; /* New Game's Game Settings, the menu's Settings page */
int ss_select_opens_menu(void); /* which page, or 0 */
/* UI Style on the DS's Game Settings, in the free rows over the bottom screen's options: with the cursor there Left and
 * Right change it, as a touch on either half of its value does. Any thread. */
int ss_style_row(void);                /* it is shown */
int ss_style_cursor(void);             /* the cursor is there, not on the game's rows */
void ss_style_enter(void);             /* puts it there */
void ss_style_open(void);              /* game thread: the scene opens with it there */
int ss_style_draws(int new_frame);     /* game thread: whether it is there in the frame the game draws, which starts */
uint32_t ss_style_touch(int x, int y); /* a touch of the bottom screen there: KEY_L or KEY_R, as its taps are (main.c); 0: the game's */
int ss_restyled(void);                 /* game thread, once: that scene was left for the modern page to take its place */
/* The game drew the SELECT button's label as "System settings" (patches.c): no label painted over it. */
void ss_set_select_drawn(int drawn);
void ss_state(RtStateIO *s); /* save states: whether the game drew it (optional, after ws_state) */
/* Any thread: the virtual pad (vpad.c) belongs on screen now: the main screen shown alone, in play where the DS takes
 * no touch (the field and world map, the warp, the race, the Epoch's ride) and in their Classic-mode battles (a DS-mode
 * battle is played by touch). Set as each frame is composed. */
int ss_pad_wanted(void);
/* A DS-mode battle shown on one screen: its menu, on the hidden bottom screen, is laid out over the picture
 * (battle_ui.c, drawn by display.c). Set by ss_compose. */
int ss_battle_ui_wanted(void);
/* Such a battle won: its results ("Earned 6 EXP."), with no menu left and no pad; a tap anywhere is the A button
 * (main.c), to hurry the messages. Set by ss_compose. */
int ss_battle_results(void);
int ss_battle_touch(void); /* a battle with the modern menus, played by touch: mm_battle.c's buttons, no pad */
/* The Minimap setting (display.c) shows this rectangle of the bottom screen: the field's and the world map's
 * map panel. Any thread: the rows at the top of the main screen the map may cover now (0: it is not shown). */
enum { SS_MAP_X = 26, SS_MAP_Y = 26, SS_MAP_W = 204, SS_MAP_H = 140 };
int ss_minimap_rows(void);
/* Builds the main screen from both screens of a finished frame (each 256x192 ABGR8888) and the top screen
 * with its widescreen margins (wide_w columns), and the bottom screen with sprites moved and the same margins
 * (ss_bottom_shift; NULL when not drawn) with which of its pixels are sprites; returns the main screen's width
 * (256, or wide_w in the field and the age selector). *from: the picture main is a copy of (SS_FROM_*; texts the
 * runtime draws over it aside), SS_FROM_NONE when it is put together from both. It also draws on the bottom screen:
 * SELECT's label in Game Settings and the field menu's Settings page. origin (SCREEN_W x SCREEN_H, or NULL): where each
 * pixel of a main screen put together from both was taken from: an index into top, SCREEN_W * SCREEN_H plus one into
 * bottom, SS_LETTER, or -1 (HD sources follow it); under (the same size): for a letter's pixel moved alone, the colour it was put
 * over (0: none), shown by its HD art's clear texels. */
enum { SS_FROM_NONE, SS_FROM_TOP, SS_FROM_BOTTOM, SS_FROM_WIDE };
/* Taps on the main screen the runtime answers itself, before a tap is traced back to the bottom screen (video.c):
 * SS_TAP_MENU opens System Settings (the runtime's SELECT buttons, and the game's SELECT button relabelled, whose
 * own touch would be "Defaults"); SS_TAP_TOUCH touches the bottom screen at (bx, by) (the title's "Press any
 * button": the DS's "Touch to Start" is on the bottom screen, not shown). Rectangles in main screen pixels. */
/* SS_TAP_KEYS holds the keys in bx while touched (the age selector's arrows, Warp and B); SS_TAP_DRAG reports the
 * finger (bx, by: the main screen point), a drag turning the age selector's ring (main.c: one Up or Down per step). */
/* SS_TAP_LIST: a shop's list (bx, by) the bottom screen's point (the main screen's, by rows lower); main.c scrolls
 * it under the finger (shop_list.c), or on a tap touches or chooses the item. */
enum { SS_TAP_NONE, SS_TAP_TOUCH, SS_TAP_MENU, SS_TAP_KEYS, SS_TAP_DRAG, SS_TAP_LIST };
typedef struct SsTap { short x0, y0, x1, y1, action, bx, by; } SsTap;
typedef struct SsTaps { int n; SsTap tap[8]; } SsTaps;
/* While the main screen is put together: another file draws n pixels at d in it (within a row), no longer taken from where
 * those there were. */
void ss_painted(const uint32_t *d, int n);
/* Then, for a letter's pixel among them: its HD art (gfxmod tile and texel, as VideoHd's tile), the colour under it and
 * its letter's colours, by pixel value (1-3). */
enum { SS_LETTER = -2 };
void ss_letter(const uint32_t *d, uint32_t art, uint32_t under, const uint32_t *colours);
/* The source of main pixel i (its origin SS_LETTER), unless something was drawn over it since (now: its colour). */
struct VideoHd;
void ss_letter_source(int i, uint32_t now, struct VideoHd *hd);
const uint16_t *ss_letter_palette(void); /* 16 rows of 16 colours (BGR555) */
int ss_compose(uint32_t *main, uint32_t *top, uint32_t *bottom, const uint32_t *wide, int wide_w, int wide_h,
               const uint32_t *bottom_shifted, const uint8_t *shifted_sprite, int *from, int32_t *origin, uint32_t *under,
               SsTaps *taps);
