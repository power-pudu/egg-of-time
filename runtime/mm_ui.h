/* What the modern menus' pages share (mm_pages.c). Host thread. */
#pragma once

#include "mm_data.h"
#include "mm_draw.h"
#include "mm_rules.h"
#include "modern_menu.h"
#include "rt.h"

typedef struct UiList { int cur, top, n; float at; uint32_t ms; int wide; /* its bar is, to be dragged */ float h; /* a row's height, 0: ROW_H */ } UiList;
typedef struct Page {
    void (*open)(void);
    void (*key)(uint32_t pressed);
    void (*draw)(void);
    void (*done)(int ok); /* the last request's answer; the state is the new one */
    uint32_t (*touch)(int id, float at); /* a tap on what it gave to ui_touch: its cursor goes there; the keys that then act */
    void (*drag)(int rows);              /* its list under a finger, down by so many rows */
    /* With both screens shown (display_both_shown), what the page has on the other one, not touched; and a number that
     * changes when it does: it is drawn again only then. Without them that screen has the page's name. */
    void (*above)(void);
    uint32_t (*above_key)(void);
} Page;
extern const Page equipment_page, inventory_page, techs_page, party_page, save_page, bestiary_page, settings_page, logos_page, title_page, new_page, shop_page, arena_page,
                  extras_page, theater_page, art_page, music_page, dojo_page, items_page, endings_page, atlas_page, name_page, clear_page;

extern const MmData *D; /* the state drawn and acted on */
enum { FACE_W = 48, FACE_H = 43 };
/* By touch the bars and the rows are taller, and the rest is what the page has room for. */
#define TOP_H (mmd.touch ? 32 : 27)
#define BAR_Y ((TOP_H - 10) / 2) /* its text's */
#define FOOT_H (mmd.touch ? 32 : 24)
#define TOP (mmd.touch ? 37 : 36)
#define FULL_H (mmd.touch ? (int)mmd.ph - 74 : 254)
#define ABOVE_FOOT 351 /* where a page on the other screen ends: it has no bar below */
#define ROW_H (mmd.snes ? mmd.touch ? 20 : 16 : mmd.touch ? 26 : 21)
#define ROW_Y (mmd.snes ? mmd.touch ? 5 : 3 : mmd.touch ? 7 : 5) /* a row's text's */
#define FIT ((FULL_H - 2) / ROW_H)
#define TARGET_H SDL_min((FULL_H - 8) / 3, 82)
/* menu.msg's strings */
enum {
    T_LV = 0, T_HP = 1, T_MP = 2, T_TIME = 5, T_G = 6, T_BACK = 10, T_MAIN_MENU = 30, T_EXP = 55, T_NEXT = 56, T_TABS = 61, T_SORT = 67, T_STOCK = 68, T_NONE = 69,
    T_IN_USE = 75, T_TECH_KINDS = 79, T_MP_COST = 82, T_TP_NEEDED = 83, T_ACCEPT = 103, T_BUY = 118 /* Sell, Equip */, T_FUNDS = 121, T_PRICE = 122, T_NOTHING = 123 /* + the tab; + 4 to sell */, T_EQUIPPED = 131, T_NO_PARTY = 149, T_NO_SAVE = 151, T_SELECT_MEMBERS = 168,
};
#define HP_COLOR 0x3fd0a8
#define MP_COLOR 0x69a8ff
#define MARK_COLOR 0x7dffe9

static inline int has(uint32_t pressed, uint32_t key) { return (pressed & key) != 0; }
static inline float page_x(void) { return mmd.std ? 20 : mmd.touch ? 14 : 25; }
static inline float page_w(void) { return mmd.std ? 440 : 590; }
static inline float page_gap(void) { return mmd.std ? 10 : 12; }

void ui_leave(void);         /* back from the page */
void ui_go(int page);        /* to another one; -1 out of this one */
void ui_close(int a, int b); /* out of them all: what the game does next (MM_REQ_CLOSE) */
void ui_ask(MmReq r);        /* a request; the keys wait for its answer */
void ui_old_page(int page);  /* the game's own page, then back to this one */
void ui_away(MmReq r);       /* a request that closes the menu for a while: then back to this page */
uint32_t ui_held(void);      /* the keys down */
int ui_finger(float *x, float *y); /* one is down, and where in the page; let go, where it was */
void ui_shake(void);         /* refused: its sound, and what is chosen shakes */
float ui_shaken(void);       /* what to add to its x */
void ui_flash(void);         /* done: what is chosen flashes */
int ui_flashing(void);

const uint32_t *T(int s);    /* menu.msg's */
const uint32_t *title_text(int page);
const uint32_t *ui_entry_name(int entry); /* the title's, by the game's numbers */
const uint32_t *ui_line(int page); /* what the main menu says of it */
float ui_top(const uint32_t *title); /* the bar above, with the title; the x after it. Not in the page (mmd_page(0)) */
float ui_separator(float x);
void ui_lr(float x, int left); /* the L or R key up there */
void ui_members(int c);      /* the bar above's right end: L, the members' faces, c's lit, R */
int ui_next_member(int c, int by);
float ui_foot(void);                                                        /* the bar below; the x its keys end at */
const char *ui_key_label(const char *key); /* "A" and "B" as the player set Accept and Cancel */
float ui_foot_key(const char *key, const uint32_t *word, float x, int off); /* the next one's end */
void ui_foot_line(const uint32_t *line, float right);
void ui_foot_usual(const uint32_t *line, int no_accept); /* B Back, A Accept and the line */

float ui_stat(int stat, int v, float x, float y, int right, uint32_t color); /* a number, or two stars; its width */
/* A stat's icon, its value and, when it would change, what to. */
void ui_stat_change(int stat, int now, int then, float x, float y);
void ui_gauge(float x, float y, float w, int label, int v, int max, uint32_t color);
void ui_gauge_change(float x, float y, float w, int label, int v, int then, int max, uint32_t color); /* the numbers over the bar */
void ui_tall(int c, float x, float y, float w, float art_h, int from_foot); /* portrait and name; from_foot: its feet show */
void ui_exp(int c, float x, float y, float w);
void ui_reserve(int c, float x, float y, float w);
void ui_item_icon(int item, int c, float cx, float cy); /* c: whose weapon, -1 its first bearer's */
void ui_piece(int item, float x, float y, float w); /* its name, power and effects, 38 tall */
void ui_bearers(int item, float x, float y, float w); /* that, and who can wear it: what it would do to its first stat */
float ui_marked(const uint32_t *t, const uint32_t *end, float x, float y, float max_w, uint32_t color); /* letters up to `end`, the elements' marks as their icons, what follows a slash dimmed; the width. max_w 0: only that */
const uint32_t *ui_kept(uint32_t *to, const uint32_t *t); /* a copy that lasts: mm_text's are used again after eight; to: MMT_CAP + 1 */
void ui_tabs(int touch, int n, int on); /* the bar above's right end: L, the first n kinds of the Inventory, R; touch: + which */
/* A member as an item or a tech would leave them (use NULL: as they are; pays: MP). */
void ui_target(int c, float x, float y, float w, int small, int on, const MmUse *use, int pays);

/* The Arena's monster on its stage, `stage` tall, its name, HP and wins below (item: what it takes along, 0 nothing; hp: it
 * will grow): how tall they are. */
extern const int8_t mm_training_element[MM_TRAININGS]; /* the element each teaches, -1 none */
float ui_monster(float x, float y, float w, float stage, int item, int hp);

/* Touch: what is drawn at a box, the last given on top. Acted on when let go there; UI_LIVE at once, and following the
 * finger (at: how far across it is, 0 to 1). A press that moves on a UI_LIST drags the page's list. */
enum { UI_KEYS = 1 << 24 /* | keys: as those pressed */, UI_FACE = 1 << 25 /* | a member */, UI_LIST = 1 << 26, UI_YES = 1 << 27, UI_NO = UI_YES | 1, UI_LIVE = 1 << 28, UI_BAR = 1 << 29 /* a list's */ };
enum { UI_PAGE, UI_BARE /* without the bar below */, UI_OVER /* what is there already, dimmed */ };
void ui_page(int kind); /* a page's backdrop, with nothing to touch yet */
void ui_deaf(int on); /* what is drawn meanwhile cannot be touched */
int ui_touched(float x, float y); /* the id there (the menu's pixels), or -1 */
void ui_touch(int id, float x, float y, float w, float h);
void ui_list_drag(UiList *l, int fit, int rows);

/* A box over everything, dimmed: n texts, a line of one below the other (-1: only the first line of the one), and Yes and
 * No, yes chosen or not (-1: without them). lead: the first line is the question, those after it dim (else the first is). */
void ui_question(const uint32_t *const *text, int n, int yes, int lead);

/* A name in w, in the middle of h: large where that is asked for and it fits, on two lines if need be. */
void ui_name(const uint32_t *t, float x, float y, float h, float w, int big, uint32_t color);
int title_waits(void); /* the title without its menu yet: any key brings it */
const uint32_t *mm_extras_name(int page); /* the Extras' (mm_extras.c) */

const Page *ui_page_of(int page); /* in the UI Style there is */

/* The game's own settings (MM_CFG_*): the value there is, a value's name, the setting's; the buttons, 0 to 3 A, B, X, Y,
 * of Accept, Cancel, Main Menu, Warp: given to another action the two change places, counted from how they were at ui_config_row. */
int ui_config(int id);
const char *ui_config_label(int id, int v);
const uint32_t *ui_config_title(int id);
int ui_config_button(int action);
void ui_config_give(int action, int button);
void ui_config_row(void);

/* Settings (mm_settings.c). */
int mm_settings_asks(uint32_t pressed); /* a question is open: it has the keys */
int mm_settings_grabs(void);            /* a text is typed, or a key given to a control: no key is the menu's */
void mm_settings_question(void);        /* draws it */

/* A list with rows of ROW_H, `fit` of them seen. */
int ui_list_move(UiList *l, uint32_t pressed); /* up and down; 1 if it moved */
int ui_snes_move(UiList *l, int fit, uint32_t pressed); /* the SNES's way, L and R too; 1 if the key was the list's */
int ui_sliding(void); /* a list of the SNES style's is on its way: held, the key goes on as it arrives */
float ui_list_height(int n, int fit);
int ui_list_rows(UiList *l, int fit, int *last, float *off); /* where it is scrolled to now: the first and the last row seen, and how far, in units */
/* Its panel; rows from the return value to *last are to be drawn, at y + 1 + i * ROW_H - *off. Then ui_list_end. */
int ui_list_begin(UiList *l, float x, float y, float w, int fit, int *last, float *off);
void ui_list_end(const UiList *l, float x, float y, float w, int fit);
