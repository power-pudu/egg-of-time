/* Window presentation of the two screens and the display settings (display.c). Host thread only. */
#pragma once

#include <stdint.h>

#include <SDL3/SDL.h>

#include "video.h"

int display_init(void); /* window, renderer, saved settings; 0 on failure */
void display_reload_settings(void); /* the saved settings read again, from the data folder now (it moved: Android) */
/* Draws a window frame; new_frame uploads the latest screens: top, bottom (256x192), main (`height` rows of
 * `width` columns) and the main screen's party layer (NULL: none), as video_copy_frame returns them; ui: its UI
 * layer (NULL: none), drawn at the scale of 192 rows over the whole picture. slide_dx/dy:
 * camera smoothing, where the field picture is shown from (pixels; the party layer does not slide). still: the main
 * screen's still layer (NULL: none), drawn as still_at says (video_copy_frame). */
/* hd: the screens' sources for HD graphics mods (NULL: none), drawn from HD art while Mods is on. */
void display_frame(const uint32_t *const screens[3], const uint32_t *party, const uint32_t *still, const uint32_t *ui,
                   int width, int height, int new_frame, float slide_dx, float slide_dy, const VideoStill *still_at,
                   const VideoHdFrame *hd);
/* Whether the framerate setting asks for camera smoothing (above 60). */
int display_camera_smoothing(void);
/* F2 layout, F3 swap screens, F4 filter, F11 fullscreen; returns 1 if the key was used. */
int display_key(SDL_Scancode sc);
/* Window events: the second screen window's closing, moves and monitor changes. */
void display_event(const SDL_Event *e);
/* A window point (the pointer's window) on a shown screen (0 top / main, 1 bottom), as its native pixels; 0 when
 * that screen is not under it. display_window_point: the inverse, in the main window (tests' logs). */
int display_screen_point(float wx, float wy, int screen, int *x, int *y);
int display_window_point(int screen, int x, int y, float *wx, float *wy);
/* Pointer position in the window it is over -> bottom-screen pixel, when the bottom screen is shown there. */
int display_touch(float wx, float wy, int *x, int *y);
/* The one-screen DS-mode battle UI (battle_ui.c): shown this frame; a window point on it -> BUI_HIT_* (TOUCH: the
 * bottom screen's (bx, by); ENTRY: a list's entry, bx its number), BUI_HIT_NONE elsewhere; a layer pixel -> window
 * point (tests). */
int display_battle_ui_shown(void);
int display_battle_tap(float wx, float wy, int *bx, int *by, int *lit, float *row); /* row: the point's, of the layer */
/* A chosen (teal-framed) button of the bottom screen holds its point (bx, by). */
int display_battle_lit_at(int bx, int by);
/* The battle menu's state the battle UI shows (a BuiState; BUI_NONE when not shown). */
int display_battle_state(void);
int display_battle_layer_point(int lx, int ly, float *wx, float *wy);
/* System Settings drawn by touch_menu.c on that layer: the layer point of a window point (ly: rows, with the part);
 * 0 when it is not shown. */
int display_menu_point(float wx, float wy, int *lx, float *ly);
const uint8_t *display_color_curve(void); /* the Color setting: what each value of a channel becomes; NULL: itself */
int display_smooth(void); /* the filter is Smooth */
void display_scale2x(const uint32_t *src, int w, int h, uint32_t *dst); /* its rounding: twice the size */
/* A modern page's picture into a texture of its own, with the Color setting and the Smooth filter; 0: nothing there. */
void display_picture(SDL_Renderer *ren, SDL_Texture **t, const uint32_t *px, int w, int h);
/* Part `from` of the top screen at `to` of the renderer's target; lit: the lighter of it and what is there. */
void display_top_part(SDL_Renderer *ren, const SDL_FRect *from, const SDL_FRect *to, int lit);
/* The finger (or the mouse, at a point of the window, down or not) on the modern menus, in the pixels they are drawn in, on
 * whichever screen has them; 1: down there. */
int display_modern_finger(float wx, float wy, int down, float *x, float *y);
/* The same on the other screen, where the menu's name is: how far across and down it, 0 to 1. */
int display_cover_finger(float wx, float wy, int down, float *x, float *y);
/* The same of the main screen's picture alone, or of the whole window (whole). */
void display_hint_point(float wx, float wy, int whole, float *x, float *y);
void display_picture_point(float wx, float wy, float *x, float *y); /* of the picture in the window, 0 to 1 */
int display_screen_keyboard_shown(void); /* the system's on-screen keyboard (phones) */
/* Shows text in the window's message box for ms milliseconds (replacing any current message). */
void display_message(const char *text, unsigned ms);
/* The same box, centred at the bottom of the window (a hint: "Tap again to skip"); ms 0 takes it away. */
void display_hint(const char *text, unsigned ms);
/* Shows a popup in the window's top right corner for ms milliseconds (replacing any current one), sliding in and out:
 * an image (size pixels square, ABGR8888 with alpha; NULL: none) left of two lines of text, the first bright. */
void display_popup(const uint32_t *image, int size, const char *line1, const char *line2, unsigned ms);
/* Starts (1) or stops (0) text input in the main window: SDL_EVENT_TEXT_INPUT events, and the on-screen keyboard
 * where the system has one. */
void display_text_input(int on);
void display_save_settings(void); /* eggoftime.ini, after the pad's places changed (vpad.c) */
float display_ui_opacity(void); /* the modern menus' panels (Panel opacity) */
/* Saves the next presented window as a BMP file. */
void display_capture(const char *path);

/* Settings of the System Settings menu, in its order; values are indexes into each setting's choices.
 * Setting one applies it at once and saves eggoftime.ini. The volumes, from SET_AUDIOS on, are listed on the menu's
 * Audio settings page, the Steam version's (steam_edges.c), from SET_STEAMS on,
 * are listed on the menu's Connect Steam version page, and the cheats (cheats.c), from SET_CHEATS on, on its Cheats
 * page. */
enum { SET_LANGUAGE, SET_LANGUAGE_JP, SET_UI_STYLE, SET_UI_ICONS, SET_UI_OPACITY, SET_UI_CLOCK, SET_UI_ELEMENTS, SET_WINDOW, SET_LAYOUT, SET_SECOND, SET_RESOLUTION, SET_ASPECT, SET_PIXEL, SET_ZOOM, SET_ZOOM_UI, SET_FILL, SET_MINIMAP, SET_MINIMAP_SIZE, SET_MINIMAP_BG, SET_FRAMERATE, SET_VSYNC, SET_FRAMESKIP, SET_FILTER, SET_SHADER, SET_COLOR, SET_MODS, SET_FONT_BIG, SET_FONT_SMALL, SET_FF_MUSIC, SET_FF_SOUND, SET_BATTLE_FLASH, SET_SKIP_LOGOS, SET_SKIP_MOVIE, SET_TITLE_DEMO, SET_RESUME, SET_DISCORD,
       SET_MENU_SCREEN /* System Settings on the touch screen, or on the other (its Toggle; no row of its own) */,
       SET_PAD_LAYOUT, SET_PAD_SIZE, SET_PAD_OPACITY, SET_PAD_SAVE, SET_PAD_LOAD, SET_PAD_MENU, SET_PAD_FF,
       SET_VOL_MASTER, SET_VOL_MUSIC, SET_VOL_EFFECTS,
       SET_STEAM, SET_STEAM_ACHIEVEMENTS, SET_STEAM_MOVIES, SET_STEAM_MUSIC, SET_STEAM_SOUNDS, SET_STEAM_TEXT, SET_STEAM_LANG,
       SET_CHEAT_EXP, SET_CHEAT_TP, SET_CHEAT_HP, SET_CHEAT_MP, SET_CHEAT_GOLD, SET_CHEAT_TURNS, SET_CHEAT_ENCOUNTERS,
       SET_COUNT };
#define SET_AUDIOS SET_VOL_MASTER /* the first volume, up to the Steam version's */
#define SET_STEAMS SET_STEAM      /* the first of the Steam version's, up to the cheats */
#define SET_CHEATS SET_CHEAT_EXP /* the first cheat */
enum { LANGUAGE_ENGLISH, LANGUAGE_FRENCH }; /* SET_LANGUAGE values: the USA and European games' languages */
enum { LANGUAGE_JP_JAPANESE, LANGUAGE_JP_ENGLISH }; /* SET_LANGUAGE_JP values: the Japanese game's */
/* SET_FONT_BIG / SET_FONT_SMALL: 0 the font's default (its font.ini, else what fits the line), else the letters'
 * height in half pixels, FONT_SIZE_MIN2 + value - 1 (gfx_font.c). */
#define FONT_SIZE_MIN2 6
enum { TITLE_DEMO_BOTH, TITLE_DEMO_MOVIE, TITLE_DEMO_SNES }; /* SET_TITLE_DEMO values */
enum { UI_MODERN, UI_SNES, UI_DS }; /* SET_UI_STYLE values */
enum { PAD_MODERN, PAD_CLASSIC }; /* SET_PAD_LAYOUT values */
enum { MINIMAP_BG_OFF, MINIMAP_BG_PARCHMENT, MINIMAP_BG_SHADOW }; /* SET_MINIMAP_BG values */
enum { FF_MUSIC_FAST, FF_MUSIC_NORMAL };    /* SET_FF_MUSIC values */
enum { FF_SOUND_ALL, FF_SOUND_MUSIC };      /* SET_FF_SOUND values */
/* The language chosen for this ROM's game, by its DS firmware id (LANGUAGE_ID_*, ui_text.h). */
int display_language(void);
/* The menu's language: the Steam translation chosen (System Settings, Language or Connect Steam version), else
 * display_language(). */
int display_ui_language(void);
/* The Steam translation chosen and available (a code of the copy's Localize folders), "" none. */
const char *display_steam_text_language(void);
const char *display_setting_title(int id);
int display_setting_count(int id);
int display_setting_get(int id);
/* The menu lists it: Fill screen sides only with a wide aspect ratio, the Steam version's only with a Steam copy
 * connected (Translation language only with Use Steam translation), Minimap only where the main screen of single
 * screen mode is shown, Minimap size and background only with Minimap on, Shader only with shaders in mods/shaders,
 * Internal resolution and Graphics filter only without a shader, Big / Small font size only with a font file in
 * mods/graphics/fonts/msg/big (small) and Mods on. */
int display_setting_shown(int id);
/* Any thread: the main window shows the main screen alone (layout Top screen only, screens not swapped, no second
 * screen window): the screen single screen mode lays out for one. */
int display_main_only(void);
/* Any thread: the main window shows Portrait (Android: both screens upright, the pad below). */
int display_portrait(void);
/* Any thread: both screens are shown, each in a place of its own: Portrait, a second display or window. */
int display_main_columns(void); /* and its columns */
int display_main_rows(void); /* the main screen's shown rows: SCREEN_H, more zoomed out */
int display_touch_page(void); /* the modern bottom screen is shown (mm_touch.h), its touches to be told to the game as the DS one's. Host thread. */
int display_both_shown(void);
/* Display thread: the window y (render pixels) where the strip below Portrait's screens starts; -1 when not Portrait. */
float display_pad_strip(void);
/* The virtual pad's button size and opacity settings, as factors (1: 100%). */
float display_pad_size(void);
float display_pad_opacity(void);
/* Any thread: the volumes chosen, as gains (1: 100%), Master's included. */
float display_music_volume(void);
float display_effects_volume(void);
/* Any thread: a second display (Android) shows the bottom screen. */
int display_second_display(void);
/* The chosen shader's path under mods/shaders (e.g. "glsl/crt/crt-geom.glslp"); NULL when Shader is Off. */
const char *display_shader_path(void);
const char *display_setting_label(int id, int value); /* may use a buffer shared by every call */
void display_setting_set(int id, int value);
/* Connect Steam version (main thread): opens the system's folder picker for the folder of a Steam copy. */
void display_steam_pick(void);
/* Main thread, each frame: 1 when a folder was picked since (not when cancelled); *ok: it holds a Steam copy, kept in
 * eggoftime.ini as the copy's place (connected now, or at the next start when another one already is). */
int display_steam_picked(int *ok);
/* Window frame interval for the chosen framerate, in nanoseconds; 0 for unlimited. */
uint64_t display_frame_ns(void);
/* The framerate is the game's own: a frame is presented as it arrives (60 fps). */
int display_follows_game(void);
