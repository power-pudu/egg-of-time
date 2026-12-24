/* A shop's item list as a phone list: shown on one screen (single_screen.c's compose_shop), it scrolls whole under
 * the finger, with no arrows, drawn from the shop's own items.
 *
 * The shop's scene holds its lists: Buy or Sell (a byte), the tab (a byte), and per tab the items' count and their
 * ids (Buy: words, the id in the low half; Sell: pointers to the inventory's entries, the id first). An id's high
 * nibble is its kind; main 0x02040204 turns it into the item's number, the string of the item names' text file
 * (msg/big/sfc_item.msg, as the ROM's file table holds it: a Steam translation's when one is served; the slot of the
 * language the game runs in), whose codes are the message font's glyphs (msg/big/msgcmn.fnt, 2 bits a pixel: 1 and
 * 2 the letter, 3 its shadow).
 *
 * The game draws four items as steel buttons on the bottom screen (x 136-247, rows 40-63, 68-91, ...), the chosen
 * one in a coloured frame, each name a sprite of text over the steel. The list is drawn the same way: the steel of
 * the buttons the game shows (at each pixel, a button's whose name does not cover it), and the names drawn with the
 * font at the place and in the colours the game's own show (found once, by matching them). A tapped item is
 * brought into the game's rows (rt_ct_shop_input) and touched there, as a finger chooses it; a tap on the chosen
 * one is the game's (its purchase box).
 *
 * While the game shows something else where its list is (its purchase box: no chosen frame there), the game's own
 * picture is shown and taps are its own.
 *
 * Game thread: the compose (ss_compose), between the game's frames. Main thread: the finger (main.c), through
 * game_list.c. */
#include "shop_list.h"

#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "dispatch.h"
#include "game_list.h"
#include "recomp.h"
#include "rt.h"

/* The shop's scene (ov012) */
#define SHOP_MODE 0x5945u       /* byte: 1 Buy, 3 Sell (else no list) */
#define SHOP_TAB 0x5946u        /* byte: the tab (0 Consumables...) */
#define SHOP_BUY_IDS 0x5c38u    /* + tab * 0x50 + i * 4: an item's id (low half) */
#define SHOP_BUY_COUNT 0x5d78u  /* + tab * 4 */
#define SHOP_SELL_IDS 0x5d88u   /* + tab * 0x56c + i * 4: a pointer to the item's id */
#define SHOP_SELL_COUNT 0x7338u /* + tab * 4 */
#define SHOP_ROW 0x734cu        /* the chosen item's row among those shown (0-3) */
#define SHOP_CUR 0x7350u        /* the chosen item */
#define SHOP_TOP 0x7354u        /* the first item shown */
#define SHOP_ROWS_DRAW 0x0212a9d4u /* ov012 (thumb): the four rows drawn from the first shown */
#define SHOP_CHOSEN 0x0212ac24u    /* ov012 (thumb): the chosen item's panel and the members' stats drawn */

/* The bottom screen's first band row; frames the chosen frame may be missing (it slides a row in
 * about 10) before the list is the game's. */
enum { FIRST_Y = 38, AWAY_FRAMES = 20 };

static struct {
    GameList l;
    int on, top, cur, away, shown;
} S = {.l = {.bx = SHOP_LIST_X, .bw = SHOP_LIST_W, .first_y = FIRST_Y, .shown = SHOP_LIST_SHOWN, .mx = SHOP_LIST_X,
             .my0 = SHOP_LIST_TOP, .my1 = SHOP_LIST_BOTTOM}};


int shop_list_arrow(const uint32_t *bottom, int y0) {
    int n = 0;
    for (int y = y0; y < y0 + 12; y++)
        for (int x = 180; x < 204; x++) {
            uint32_t p = bottom[y * 256 + x];
            int r = p & 0xFF, g = p >> 8 & 0xFF, b = p >> 16 & 0xFF;
            n += g >= r + 60 && b >= r + 30; /* teal: no Window Design's stone or backdrop is */
        }
    return n >= 20;
}

static void publish(void) { gl_publish(&S.l, S.on && S.l.matched && S.away < AWAY_FRAMES, S.top, S.cur); }

void shop_list_leave(void) {
    if (!S.on) return;
    S.on = 0;
    publish();
}

int shop_list_open(uint32_t obj) {
    int mode = (int)rt_r8(obj + SHOP_MODE);
    return mode == 1 || mode == 3;
}

/* The list the shop shows, read: 0 if none (another page) or not read right. */
static int read_list(uint32_t obj) {
    int mode = (int)rt_r8(obj + SHOP_MODE), tab = (int)(int8_t)rt_r8(obj + SHOP_TAB);
    if (!shop_list_open(obj) || tab < 0 || tab > 4) return 0;
    int count = (int)rt_r32(obj + (mode == 1 ? SHOP_BUY_COUNT : SHOP_SELL_COUNT) + 4u * (uint32_t)tab);
    if (count <= 0 || count > (mode == 1 ? 0x50 / 4 : GL_MAX)) return 0;
    for (int i = 0; i < count; i++) {
        uint32_t id;
        if (mode == 1) {
            id = rt_r32(obj + SHOP_BUY_IDS + 0x50u * (uint32_t)tab + 4u * (uint32_t)i) & 0xFFFF;
        } else {
            uint32_t p = rt_r32(obj + SHOP_SELL_IDS + 0x56cu * (uint32_t)tab + 4u * (uint32_t)i);
            if (p >> 24 != 0x02) return 0;
            id = rt_r16(p);
        }
        S.l.ids[i] = (uint16_t)id, S.l.counts[i] = -1;
    }
    S.l.count = count;
    return 1;
}

void shop_list_frame(uint32_t obj, const uint32_t *bottom) {
    int top = (int)rt_r32(obj + SHOP_TOP), cur = (int)rt_r32(obj + SHOP_CUR);
    int lit = gl_lit_row(&S.l, bottom), read = read_list(obj);
    S.shown = read && lit >= 0 && lit == cur - top;
    if (!read || S.l.count <= SHOP_LIST_SHOWN || top < 0 || top > S.l.count - SHOP_LIST_SHOWN || cur < top
        || cur >= top + SHOP_LIST_SHOWN) { /* four items at most: the game's own */
        shop_list_leave();
        return;
    }
    S.on = 1, S.top = top, S.cur = cur;
    S.away = S.shown ? 0 : SDL_min(S.away + 1, AWAY_FRAMES);
    if (S.shown) {
        gl_match(&S.l, bottom, top, lit);
        gl_keep_rim(&S.l, bottom, lit);
    }
    publish();
}

int shop_list_shown(void) { return S.shown; }

int shop_list_sliding(void) { return S.on && S.away > 0 && S.away < AWAY_FRAMES; }

int shop_list_chosen(uint32_t obj) {
    static int id = -1; /* kept in the purchase box: another mode, no list */
    int cur = (int)rt_r32(obj + SHOP_CUR);
    if (read_list(obj)) id = cur >= 0 && cur < S.l.count ? S.l.ids[cur] : -1;
    return id;
}

void shop_list_draw(uint32_t *main) {
    if (!S.on || !S.l.matched || S.away >= AWAY_FRAMES) return;
    gl_draw(&S.l, main, gl_offset(&S.l), S.cur);
}

/* ov012 0x0212877c, the shop's input each frame (r0 the scene): a tapped item outside the game's four rows is
 * brought into them first (the first shown written, the rows and the panel drawn by the game's own routines), then
 * touched there by main.c, which the game takes as a finger choosing it (its help bar too). */
RT_API void rt_ct_shop_input(CPU *cpu);
void rt_ct_shop_input(CPU *cpu) {
    uint32_t obj = R[0];
    int i = S.on ? gl_take_pick() : -1;
    if (i >= 0 && i < S.l.count) {
        int top = (int)rt_r32(obj + SHOP_TOP), t = SDL_clamp(top, i - SHOP_LIST_SHOWN + 1, i);
        if (t != top) { /* brought into the game's rows: its place written, its rows and panel drawn by the game */
            int cur = SDL_clamp((int)rt_r32(obj + SHOP_CUR), t, t + SHOP_LIST_SHOWN - 1);
            rt_w32(obj + SHOP_TOP, (uint32_t)t);
            rt_w32(obj + SHOP_CUR, (uint32_t)cur);
            rt_w32(obj + SHOP_ROW, (uint32_t)(cur - t));
            rt_call_game(cpu, SHOP_ROWS_DRAW | 1, obj, 0, 0);
            rt_call_game(cpu, SHOP_CHOSEN | 1, obj, 0, 0);
            R[0] = obj;
        }
        gl_touch_row(i - t); /* then touched there, as a finger chooses it */
    }
    rt_call_wrapped(cpu, "ov012", 0x0212877cu);
}
