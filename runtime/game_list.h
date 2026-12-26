/* A list of the game's items drawn from its own data (game_list.c), for the one-screen lists that scroll under the
 * finger (shop_list.c, equip_list.c): each item a steel button of the game's with its name (and how many), the names
 * in the game's message font from its item text, at the place and in the colours the game's own buttons show. */
#ifndef EGG_GAME_LIST_H
#define EGG_GAME_LIST_H

#include <stdint.h>

/* A button's band: the button (GL_BUTTON_H rows) with GL_GAP rows of backdrop above and below, GL_PITCH rows in all
 * (bands laid one under the other meet as the game's rows do); its edge, GL_EDGE pixels, is the chosen one's frame. */
enum { GL_MAX = 256, GL_MAX_W = 128, GL_PITCH = 28, GL_GAP = 2, GL_BUTTON_H = 24, GL_EDGE = 4 };

typedef struct GameList {
    /* set by the user: the game's buttons on the bottom screen (columns bx.., bw wide; the first band's row; how many
     * rows it shows), and where the list goes on the main screen (columns mx.., rows my0 to my1 - 1) */
    int bx, bw, first_y, shown, mx, my0, my1;
    /* the items, set by the user: ids (the game's: kind << 12 | number) and how many of each (-1: not shown) */
    int count;
    uint16_t ids[GL_MAX];
    int16_t counts[GL_MAX];
    /* found from the game's buttons (gl_match) */
    int look, tried; /* the Window Design and language they were found in; how often it was tried */
    uint32_t letters; /* the letters they were found with (gfxfont_stamp) */
    int matched, src, dx, dy, delta, count_rx, count_dy, count_wide, has_lit_rim;
    uint32_t colour[4];
    uint32_t steel[GL_MAX_W * GL_PITCH], lit_rim[GL_MAX_W * GL_PITCH];
} GameList;

/* The chosen frame's colour (it glows): no Window Design's button edge has it. */
int gl_teal(uint32_t p);
/* The row (0 to shown - 1) whose button the game frames in colour (the chosen one), -1 if none or more than one. */
int gl_lit_row(const GameList *l, const uint32_t *bottom);
/* The bottom screen's band of row k. */
const uint32_t *gl_band(const GameList *l, const uint32_t *bottom, int k);
/* Game thread, each frame with a chosen row: the place and colours of the names (and counts) in the buttons the game
 * shows (items top.., lit the chosen row), and the steel under them, found once per Window Design and language
 * (matched: 0 if text or font not readable, or another layout). */
void gl_match(GameList *l, const uint32_t *bottom, int top, int lit);
/* The chosen frame as the game draws it now (it glows), from row lit. */
void gl_keep_rim(GameList *l, const uint32_t *bottom, int lit);
/* The list over the main screen, scrolled off rows past its first item, item cur in the chosen frame. */
void gl_draw(const GameList *l, uint32_t *main, int off, int cur);

/* ---- text of any of the game's text files (msg: a file name in msg/big and msg/small; fs: 0 the big folder's,
 * 1 the small one's, each with its folder's font), for other lists drawn from the game's data ---- */

/* String s's glyphs (at most 48), in the language the game runs in; their count (0: none, or not read). */
int gl_text_glyphs(const char *msg, int fs, int s, int *g);
/* The glyphs of ASCII text (digits, "???") from the font's ASCII table (the small system.msg, digits alone: its wide
 * ones); their count, 0 if it lacks one. */
int gl_text_number(const char *msg, int fs, const char *digits, int *g);
int gl_text_width(const char *msg, int fs, const int *g, int n);
int gl_text_height(const char *msg, int fs);
/* Glyphs as pixel values (1-2 the letter, 3 its shadow) into a w x h mask from (x, y), clipped. */
void gl_text_put(const char *msg, int fs, const int *g, int n, int x, int y, uint8_t *mask, uint32_t *art, int w, int h);

/* Item id's text in msg (item_mes.msg: its description), found drawn at (x, y) on the bottom screen left of column x1,
 * letters white and shadows black: whole, as pixel values into the w x h mask from the same x, row 0. Its end column; 0
 * if another text is there. */
int gl_item_text(const char *msg, uint16_t id, const uint32_t *bottom, int x, int y, int x1, uint8_t *mask, int w, int h);

/* ---- the finger (main.c), on the list shown now (one at a time) ---- */

/* Game thread, each frame of a list's scene: published (on: it scrolls, items top.. shown by the game, cur chosen),
 * else not. */
void gl_publish(const GameList *l, int on, int top, int cur);
/* Main thread: the list shown, 0 if none. view: its rows on the main screen (my0 the first); touch_x and row_y(k):
 * where the bottom screen is touched to touch the game's row k. */
typedef struct GlPlace { int count, top, cur, my0, view, touch_x, first_y; } GlPlace;
int gl_place(GlPlace *p);
/* Main thread: the scroll, in rows past the first item's place; game thread: it, clamped. */
void gl_set_offset(float offset);
int gl_offset(const GameList *l);
/* Main thread: an item tapped (not the chosen one); game thread: it taken once (-1 none). */
void gl_pick(int item);
int gl_take_pick(void);
/* Game thread: the game's row k to be touched (an item picked, brought there); main thread: where, once. */
void gl_touch_row(int k);
int gl_touch(int *bx, int *by);

#endif
