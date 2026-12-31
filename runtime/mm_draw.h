/* How the modern menus are drawn (mm_draw.c): everything from one texture in one draw call. Host thread.
 *
 * Places and sizes are in stage units, a unit a pixel of the game's art: the page is 360 tall, and 640 wide or, on
 * screens narrower than 3:2, 480 (mmd.std). The rest of the window around it is backdrop (mmd.w x mmd.h in all).
 * By touch (mmd.touch) the units are larger: the page is 618 wide and down to 288 tall. */
#pragma once

#include <stdint.h>

#include <SDL3/SDL.h>

#include "mm_data.h"

typedef struct MmStage {
    int std;           /* the narrow page */
    int touch;         /* sizes for fingers */
    int snes;          /* the SNES style's page (mmd_snes_stage) */
    float w, h;        /* the whole window, in units; the page is centred in it */
    float pw, ph;      /* the page */
    float ox, oy;      /* its corner */
    float scale;       /* window pixels to a unit */
    uint32_t now;      /* ms */
    int design;        /* the game's Window Design, 0 to 7 */
} MmStage;
extern MmStage mmd;
SDL_FRect mmd_pixels(float x, float y, float w, float h); /* a box of the page in the menu's pixels, cut as the drawing is */

/* Colours of a design: the backdrop's sides and middle, the bars, the panels, a chosen panel, the edges. */
typedef struct MmLook { uint32_t mid, side, bar, panel, lit, edge, dim, cog2, cog3, hand, held; } MmLook;
extern MmLook mml;
#define MM_WHITE 0xffffff
#define MM_UP 0x7dffb0
#define MM_DOWN 0xffb0a3
#define MM_KEY_INK 0x111111

/* Pictures. MM_FACE to MM_WALK: + the character (Crono, Marle, Lucca, Robo, Frog, Ayla, Magus). */
enum {
    MM_FACE = 0x100 /* and 7, the Epoch */, MM_SMALL = 0x110, MM_BODY = 0x120, MM_WALK = 0x130 /* frame: of six, or MM_WEAK and the next: on its knees */, MM_WEAK = 6,
    MM_NAMED = 0x140 /* mmd_named's */,
    MM_ICON = 0x200 /* + a cell of the game's menu icons */, MM_ELEMENT = 0x300 /* + fire, water, dark, light */,
    MM_HAND = 0x310, MM_BOSS = 0x311,
    MM_STAT = 0x320 /* + a stat (MmStat) */, MM_STAR = 0x330, MM_PAW,
    MM_ENTRY = 0x340 /* + the main menu's entry (its page number) */,
    MM_LOGO = 0x350 /* + a part of the title's: C, H, R, O, N, O, TRIGGER, the hands, the (R) */,
    MM_PENDULUM = 0x360, MM_COPYRIGHT, MM_LICENSED, MM_SQUARE_ENIX, MM_CREDIT,
    MM_START = 0x370 /* + the title's entry, as the game numbers them: New Game, Load Game, New Game +, Extras, Arena */,
    MM_EXTRA = 0x378 /* + the Extras' that have none of the above: Art Gallery, Music Box, Ending Log, Treasure Atlas */,
    MM_MARK = 0x3c0 /* + one of the Treasure Atlas' marks */,
    MM_MONSTER = 0x380 /* + a monster of the Arena's kind; frame: of its step (mmd_monster) */,
};
/* The SNES style's: + a menu's (the face, ITEM, TEC, screen, arrows, pencil, Lavos; frame 1: dull), a setting's, a group of techs' (frame 1: chosen). */
enum { MM_SNES = 0x400, MM_SNES_SET = 0x410, MM_SNES_GROUP = 0x420, MM_STONE = 0x424, MM_PLATE = 0x428 /* + an element */,
       MM_MICON = 0x430 /* the DS menu's: menu, gear, items, techs, bestiary, settings, party, save (frame 1: dull) */,
       MM_MICON_CUT = 0x438 /* the last four of those, cut out of their squares, no larger than the SNES's */,
       MM_KANJI = 0x440 /* + an element: its kanji on its paper */ };
enum { MM_MARK_WAY, MM_MARK_TREASURE /* and three more, one after the other */, MM_MARK_PLACE = 5, MM_MARK_CHOSEN };
enum { MM_ICON_WEAPON = 16 /* + 2 x the character */, MM_ICON_HELM = 30, MM_ICON_ARMOR = 32, MM_ICON_BAG = 34, MM_ICON_RING = 36,
       MM_ICON_KEY = 38, MM_ICON_ATTACK = 44, MM_ICON_DEFENSE = 45 };

int mmd_begin(SDL_Renderer *ren, const SDL_Rect *area, int design, int pages); /* pages: larger by touch. 0: nothing can be drawn */
void mmd_other(int on); /* what is drawn next is the other screen's page: its pictures are kept apart */
void mmd_stage(int touch); /* the units for fingers, or the usual ones, for what is drawn from here on */
float mmd_unit(float w, float h, int pages); /* the window pixels to a unit there */
void mmd_end(void);
void mmd_drop(void); /* the texture's contents are made again (other letters) */

/* Drawn from here on: in the page (1) or from the window's corner (0); how opaque; only inside a box (w 0: all). */
void mmd_page(int in_page);
float mmd_alpha(float a); /* returns the one before */
void mmd_clip(float x, float y, float w, float h);

void mmd_backdrop(void);
void mmd_fill(float x, float y, float w, float h, uint32_t color);
void mmd_box(float x, float y, float w, float h, uint32_t fill, uint32_t edge); /* with an edge a unit wide */
void mmd_pane(float x, float y, float w, float h, uint32_t color); /* as opaque as Panel opacity says */
void mmd_panel(float x, float y, float w, float h);     /* one with an edge */
void mmd_lit(float x, float y, float w, float h);       /* a chosen one: its edge glows */
void mmd_bar(float x, float y, float w, float h, int value, int max, int more, uint32_t color); /* a gauge; more: what it would be */
void mmd_triangle(float x, float y, int up, uint32_t color); /* 6 x 5 */
void mmd_arrow(float x, float y, int right, uint32_t color); /* 5 x 8 */
void mmd_key(float x, float y, float w, const char *label, int round); /* a white key, 13 tall */

/* A picture at its own size; mmd_art_at: with its middle at (x, y). Returns its width. */
float mmd_art(int art, int frame, float x, float y);
float mmd_art_scaled(int art, int frame, float x, float y, float k); /* k times its size */
float mmd_art_at(int art, int frame, float cx, float cy);
float mmd_art_width(int art);
float mmd_art_height(int art);
/* Its point (px, py) at (x, y), turned about it by `turn` (radians), k times its size. */
void mmd_art_turned(int art, float x, float y, float px, float py, float k, float turn);
/* Only what is left (or right) of a line through (px, py), which is straight down turned by `turn`. */
void mmd_art_beside(int art, float x, float y, float k, float px, float py, float turn, int left);
/* Each of its columns moved down by rise * sin(its place + turn). */
void mmd_art_wave(int art, float x, float y, float k, float rise, float turn);
/* The part of it from (sx, sy), w x h. */
void mmd_body(int c, float x, float y, float w, float h, int from_foot); /* a portrait cut about the face; from_foot: the whole figure */
/* The Bestiary's picture of its entry k, 120 x 167: the last one asked for is kept. */
enum { MM_BEASTS = 246 };
/* The Arena's monster walking on the spot, its feet at y, up to three times its size within `most` units; its shadow. */
void mmd_monster(const MmMonster *of, float cx, float y, float most);
void mmd_beast(int k, float x, float y);
/* Who is named (0 to 6 a character, 7 the Epoch, 8 with its wings), k times their size, where they stand at (x, y): frame 0,
 * or of what they do once named, by how long ago that was (-1: it is over). */
void mmd_named(int c, int frame, float x, float y, float k);
int mmd_named_frame(int c, uint32_t ms);
/* The pose a character wins with, over and over; which of its frames it is at. */
void mmd_victory(int c, uint32_t ms, float x, float y, float k);
int mmd_victory_frame(int c, uint32_t ms);
/* A character of the field, its feet at (x, y): standing (-1), or so far into what it does, over and over, a tech only once. */
enum { MM_WALKS, MM_CHEERS, MM_CASTS, MM_KNEELS };
void mmd_does(int c, int what, uint32_t ms, float x, float y);
/* One of the game's own pictures, too large for the texture the rest is in: its files (its tiles, the screen they make up,
 * or none: `row` tiles a row, one after the other; its colours) and which part of it. The last one of each slot is kept. */
typedef struct MmPicture { char tiles[56], screen[56], colors[56]; int x, y, w, h, row, clear; /* its black is clear */ } MmPicture;
enum { MM_PICTURES = 2 };
void mmd_picture(int slot, const MmPicture *p, float x, float y, float k);
int mmd_beast_part(int k, int field); /* its record's, -1: 2 the monster's number */
uint32_t mmd_design(int design, uint32_t *edge, uint32_t *lit); /* a Window Design's panel, edge and chosen panel */
SDL_FColor mmd_color(uint32_t rgb, float a); /* with the Color setting, not premultiplied */
/* White with a black shadow or line, in a surface of its own: a word in the menus' letters, k times as fine; the touch
 * gamepad's icons (Quick save, Quick load, System Settings, Fast forward). NULL: none. */
SDL_Surface *mmd_word_image(const char *word, int k);
SDL_Surface *mmd_pad_icon(int i);
void mmd_badge(const uint32_t *px, int size, int grey, float x, float y); /* an achievement's: ABGR8888, size square */
void mmd_tint(uint32_t color, float dim); /* the pictures' colour after this (0xffffff, 1: their own) */

/* Text: codes (mm_data.h), 10 units tall. Past max_w (0: any) its spaces, then its letters, are narrowed. Returns the
 * width. mmd_text_right: ending at x. */
float mmd_text_middle(void); /* a capital's middle, from its text's top */
float mmd_text(const uint32_t *t, float x, float y, float max_w, uint32_t color);
float mmd_text_right(const uint32_t *t, float x, float y, float max_w, uint32_t color);
float mmd_text_flat(const uint32_t *t, float x, float y, uint32_t color); /* without its shadow, for light grounds */
float mmd_text_big(const uint32_t *t, float x, float y, uint32_t color);  /* twice the size */
float mmd_letter(uint32_t c, float x, float y, float k, uint32_t color);   /* one, k times its size */
float mmd_text_width(const uint32_t *t);
/* The same with the port's words (UTF-8, translated: ui_text) and numbers. */
float mmd_label(const char *s, float x, float y, float max_w, uint32_t color);
float mmd_label_right(const char *s, float x, float y, float max_w, uint32_t color);
float mmd_number(int v, float x, float y, uint32_t color);       /* starting at x */
float mmd_number_right(int v, float x, float y, uint32_t color); /* ending at x */

void mmd_cursor(float x, float y); /* the hand, its tip at x, swaying; glides to a new place */
void mmd_cursor_more(float x, float y); /* one more, of what else is chosen with it: comes and goes as the battles' do */
void mmd_cursor_jump(void);        /* the next place at once (another page) */
void mmd_clock(uint32_t seconds, int running, int foot); /* the clockwork at the window's bottom right (foot: over the page's bar below), and the great one at its left edge */

int mmd_quads(void); /* drawn in the last frame */

/* The SNES style: a page of 256 x 224 in the middle of a stone wall, windows on a grid of 8. */
void mmd_snes_stage(void);
void mmd_snes_units(void); /* its 256 x 224, without its stone */
void mmd_snes_window(int x, int y, int w, int h, int at, int of, int dim); /* its colours fall over `of`, this one from `at` on */
void mmd_snes_popup(float x, float y, float w, float h); /* a dark blue one with a white line, as its icons are on */
float mmd_snes_text(const uint32_t *t, float x, float y, float max_w, uint32_t color);
void mmd_snes_right(const char *s, float x, float y, uint32_t color);
enum { SNES_STAR, SNES_WEAPON /* + the character */, SNES_HELM = 8, SNES_ARMOR, SNES_RING, SNES_SHIELD };
void mmd_snes_small(int a, float x, float y, uint32_t color); /* 7 x 7 */
int mmd_snes_plate(int e, float x, float y); /* an element's; 1: the player's own, its word on it */
void mmd_snes_hand(float x, float y, int left);
