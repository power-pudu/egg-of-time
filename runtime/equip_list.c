/* The Equipment page's item list as a phone list: shown on one screen (single_screen.c's compose_equip), it scrolls
 * whole under the finger, drawn from the page's own items.
 *
 * The page holds the list: pointers to the inventory's entries (an id, then how many), ending with 0, their count,
 * the first item shown and the chosen one's row among the four shown. The game draws four items as steel buttons on
 * the bottom screen (x 128-247, rows 40-63, 68-91, ...), the chosen one framed in colour; the list is drawn as
 * game_list.c draws one, two rows at a time on the main screen.
 *
 * A tapped item is chosen the game's way: the page's own scroll a row at a time (its states 6 and 7, each drawn by
 * the game) until the item is among the four shown, then its row written (the game moves its frame and the
 * description). A tap on the chosen one touches it (the game equips it).
 *
 * Game thread: the compose (ss_compose). Main thread: the finger (main.c), through game_list.c. */
#include "equip_list.h"

#include <SDL3/SDL.h>

#include "game_list.h"
#include "rt.h"

/* The Equipment page */
#define PAGE_STATE 0x4u   /* halfword: 5 choosing an item, 6 and 7 its list scrolling up and down a row (the word
                           * written: from its first step) */
#define PAGE_ROW 0x32eu   /* byte: the chosen item's row among those shown (0-3) */
#define PAGE_TOP 0x330u   /* halfword: the first item shown */
#define PAGE_ITEMS 0x39cu /* pointers to the inventory's entries (u16 id, u16 how many), ending with 0 */
#define PAGE_COUNT 0x908u /* halfword: how many */
enum { PICKING = 5, SCROLL_UP = 6, SCROLL_DOWN = 7, SHOWN = 4, FIRST_Y = 38, AWAY_FRAMES = 8 };

static struct {
    GameList l;
    int on, top, cur, away, tried, want; /* want: 1 + an item tapped, being brought into the game's rows */
} S = {.l = {.bx = EQUIP_LIST_X, .bw = EQUIP_LIST_W, .first_y = FIRST_Y, .shown = SHOWN, .mx = EQUIP_LIST_X,
             .my0 = EQUIP_LIST_TOP, .my1 = EQUIP_LIST_BOTTOM}};

static int shows(void) { return S.on && S.l.matched && S.away < AWAY_FRAMES; }

void equip_list_leave(void) {
    if (!S.on) return;
    S.on = 0, S.want = 0;
    gl_publish(&S.l, 0, 0, 0);
}

/* The page's items, read: 0 if not read right. */
static int read_list(uint32_t page) {
    int count = (int)rt_r16(page + PAGE_COUNT);
    if (count <= 0 || count > GL_MAX) return 0;
    for (int i = 0; i < count; i++) {
        uint32_t p = rt_r32(page + PAGE_ITEMS + 4u * (uint32_t)i);
        if (p >> 24 != 0x02) return 0;
        S.l.ids[i] = (uint16_t)rt_r16(p), S.l.counts[i] = (int16_t)rt_r16(p + 2);
    }
    S.l.count = count;
    return 1;
}

/* A tapped item brought into the game's rows a row at a time, then chosen there. */
static void choose(uint32_t page, uint32_t state) {
    int i = gl_take_pick();
    if (i >= 0 && i < S.l.count) S.want = 1 + i;
    if (!S.want || state != PICKING) return; /* the game scrolls: wait for it */
    int want = S.want - 1;
    if (want < S.top) {
        rt_w32(page + PAGE_STATE, SCROLL_UP);
    } else if (want >= S.top + SHOWN) {
        rt_w32(page + PAGE_STATE, SCROLL_DOWN);
    } else {
        if (want != S.cur) gl_touch_row(want - S.top); /* touched there, as a finger chooses it */
        S.want = 0;
    }
}

int equip_list_frame(uint32_t page, const uint32_t *bottom) {
    uint32_t state = rt_r16(page + PAGE_STATE); /* the high half: the step within it */
    int top = (int)rt_r16(page + PAGE_TOP), row = (int)rt_r8(page + PAGE_ROW);
    if ((state != PICKING && state != SCROLL_UP && state != SCROLL_DOWN) || !read_list(page) || S.l.count <= 2
        || top >= S.l.count || row >= SHOWN) { /* two items at most: the game's own rows */
        equip_list_leave();
        return 0;
    }
    S.on = 1, S.top = top, S.cur = SDL_min(top + row, S.l.count - 1);
    int lit = state == PICKING ? gl_lit_row(&S.l, bottom) : -1;
    if (lit == row) {
        S.away = 0;
        if (!S.l.matched && S.tried++ < 3) gl_match(&S.l, bottom, top, lit);
        gl_keep_rim(&S.l, bottom, lit);
    } else if (state == PICKING) {
        S.away = SDL_min(S.away + 1, AWAY_FRAMES);
    }
    gl_publish(&S.l, shows(), top, S.cur);
    if (shows()) choose(page, state);
    return shows();
}

void equip_list_draw(uint32_t *main) {
    if (shows()) gl_draw(&S.l, main, gl_offset(&S.l), S.cur);
}
