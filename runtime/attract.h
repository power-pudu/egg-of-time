/* The SNES version's attract mode on the title (attract.c): the demo's rooms and scripts are in the DS game's files, but
 * the DS game never goes there. */
#pragma once

#include <stddef.h>
#include <stdint.h>

void attract_ask(void);     /* any thread: the front end leaves for the demo in place of its next movie */
int attract_asked(void);    /* game thread, for the front end: taken once */
int attract_running(void);  /* any thread: from its start until the title is back */
int attract_leaving(void);  /* game thread: the next location is set, the last one still shows */
int attract_entering(void); /* game thread: its next room is not loaded yet */
void attract_object(uint32_t object); /* game thread: a field object about to be drawn */
void attract_sprites(void); /* game thread: a frame about to be drawn, its sprites in OAM */
int attract_map(void);      /* any thread: one of its world maps */
int attract_held(void);     /* game thread: its game gets no VBlank interrupt, so it waits */
#define ATTRACT_TRACK "BGM_61" /* the Steam release's own track for it: the DS's BGM_18 loops, with no ending */
int attract_lavos(void);    /* any thread: its map of 1999 */
int attract_bright(int bright); /* any thread: the main screen's brightness, given the game's */
struct SDL_Renderer;
struct SDL_Rect;
void attract_wipe(struct SDL_Renderer *ren, const struct SDL_Rect *area); /* host thread, over the screens */
int attract_steam_music(void); /* game thread: the Steam release's track plays there, its music chosen */
float attract_music(void);  /* game thread: the volume of a music with no end (a mod's), faded out with the demo */
int attract_omen(void);     /* any thread: its Black Omen appears */
void attract_leave(void);   /* any thread: ends it, back to the title */
void attract_drop(void);    /* any thread: asked for but not begun: no more (a state is loaded, the game powers on) */
int attract_over(void);     /* any thread: ended, its reboot still to come */
int attract_back(int *menu); /* game thread, for the front end: it comes back from the demo; menu: a button ended it */
void attract_frame(void);   /* game thread, each VBlank */
int attract_shown(void);    /* host thread: it draws the window itself (a credit card) */
void attract_draw(void);    /* host thread, between mmd_begin and mmd_end */

/* attract_data.c */
int attract_step(int left, int step); /* the step the hub plays as it comes up: left, the one it named as it was left
                                       * (0 the first time), step what its flag byte holds now; -1: the demo is over */

/* A line of a staff credit card, in the SNES's 256 x 224 picture. */
typedef struct AttractLine { int x, y, small; char text[33]; } AttractLine;
enum { ATTRACT_LINES = 8 };
/* Card 0 to 4 from PS_BIN/SpecialEvent.bin: how many lines, 0 if the file does not hold it. */
int attract_card(const uint8_t *file, size_t size, int card, AttractLine out[ATTRACT_LINES]);
