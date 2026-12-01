/* A shop's item list as a phone list: shown on one screen (single_screen.c's compose_shop), it scrolls whole under
 * the finger, with no arrows.
 *
 * The game draws only the four items its list shows, as steel buttons on the bottom screen (x 136-247, rows 40-63,
 * 68-91, ... ), the chosen one in a coloured frame, and an arrow above or under them while more items are that way.
 * It draws its rows only as its own cursor moves (its place written would not redraw them). So when a list longer than
 * four opens (or changes: another tab, Buy or Sell), the gathering walks it with the game's Down and Up (pressed by
 * main.c): to the first item, to the last (no arrow under the rows), then back where the cursor was. Every item shown
 * is copied as the game drew it (the chosen one's frame put back to the steel's own edge, the same on every button),
 * once the rows are still and one copied already shows as copied. Meanwhile the screens are held still (the moving
 * cursor changes the price and the members' stats). The list then shows the copies at the finger's scroll, the chosen
 * one in the frame the game draws around it. A tapped item is stepped to in the same way.
 *
 * While the game shows something else where its list is (its purchase box: no chosen frame there), the game's own
 * picture is shown and taps are its own. A list that changes under a still cursor is gathered again.
 *
 * Game thread: the compose (ss_compose), between the game's frames. Main thread: the finger (shop_list_place,
 * shop_list_set_offset, shop_list_pick, shop_list_press), through atomics. */
#include "shop_list.h"

#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "rt.h"
#include "video.h"

/* The shop's scene (ov012) */
#define SHOP_CUR 0x7350u   /* the chosen item */
#define SHOP_TOP 0x7354u   /* the first item shown */

/* An item's copy: its button and the two rows of backdrop above and below it (copies laid one under the other meet
 * as the game's rows do). Its button's edge: EDGE pixels (the chosen one's frame). The bottom screen's first button
 * row. */
enum { MAX_ITEMS = 200, ITEM_W = SHOP_LIST_W, ITEM_H = SHOP_LIST_PITCH, GAP = 2, BUTTON_H = 24, EDGE = 4, FIRST_Y = 38 };

/* Game frames a place stays the same before its items are taken (at least; more if the game took longer to begin
 * drawing it), a place that shows nothing new taken after SAME_FRAMES, given up after FAIL_FRAMES. */
enum { SETTLE = 4, SETTLE_MAX = 24, SAME_FRAMES = 40, RETRY_FRAMES = 30, FAIL_FRAMES = 180, AWAY_FRAMES = 8 };

enum { OFF, GATHER, RESTORE, READY, FAILED };

static struct {
    uint32_t px[MAX_ITEMS * ITEM_W * ITEM_H];
    uint32_t lit_rim[ITEM_W * ITEM_H]; /* the chosen one's frame, as last seen */
    uint32_t still_top[256 * 192], still_bottom[256 * 192];
    unsigned char have[MAX_ITEMS];
    uint32_t obj;
    int away; /* frames the game has shown something else than its list (its purchase box): drawn by the game */
    int final; /* the count is the list's: its end shown (no down arrow) */
    int phase, count, orig_top, orig_cur, want_top, want_cur, has_lit_rim, target; /* target: the cursor's goal */
    int step_frame; /* when the step under way began (its retries do not move it) */
    int frame, want_frame, changed, still_from, settle;
    uint32_t sum, want_sum;
} S;

static SDL_AtomicInt pub;      /* READY: 1 << 24 | count << 16 | top << 8 | cur; else 0 */
static SDL_AtomicInt pick;     /* 1 + an item to choose */
static SDL_AtomicInt offset8;  /* the scroll, in 1/256 rows */
static SDL_AtomicInt press;    /* a key for main.c to press once (KEY_DOWN, KEY_UP), 0 once taken */

static const uint32_t *band(const uint32_t *bottom, int k) { return &bottom[(FIRST_Y + k * ITEM_H) * 256 + SHOP_LIST_X]; }
static uint32_t *copy_of(int i) { return &S.px[(size_t)i * ITEM_W * ITEM_H]; }

static int saturated(uint32_t p) {
    int r = p & 0xFF, g = p >> 8 & 0xFF, b = p >> 16 & 0xFF;
    return SDL_max(r, SDL_max(g, b)) - SDL_min(r, SDL_min(g, b)) >= 60;
}

/* The row (0-3) whose button is framed in colour, -1 if none or more than one. */
static int lit_row(const uint32_t *bottom) {
    int lit = -1;
    for (int k = 0; k < SHOP_LIST_SHOWN; k++) {
        if (!saturated(band(bottom, k)[(GAP + BUTTON_H / 2) * 256])) continue;
        if (lit >= 0) return -1;
        lit = k;
    }
    return lit;
}

/* The list's arrow above (row 26) or under it (row 150), x 180-203: coloured pixels. */
int shop_list_arrow(const uint32_t *bottom, int y0) {
    int n = 0;
    for (int y = y0; y < y0 + 12; y++)
        for (int x = 180; x < 204; x++) n += saturated(bottom[y * 256 + x]);
    return n >= 20;
}

static int in_edge(int x, int y) { return x < EDGE || x >= ITEM_W - EDGE || y < GAP + EDGE || y >= GAP + BUTTON_H - EDGE; }

/* The rows shown, summed (FNV-1a), but the chosen one's frame (it glows). */
static uint32_t rows_sum(const uint32_t *bottom) {
    uint32_t h = 2166136261u;
    for (int y = FIRST_Y; y < FIRST_Y + SHOP_LIST_SHOWN * ITEM_H; y++)
        for (int x = SHOP_LIST_X; x < SHOP_LIST_X + ITEM_W; x++)
            if (!saturated(bottom[y * 256 + x])) h = (h ^ bottom[y * 256 + x]) * 16777619u;
    return h;
}

/* Another button's edge for a copy of the chosen one i (all buttons are the same steel but their name): one copied
 * already (pitch ITEM_W), else NULL. */
static const uint32_t *plain_edge(int i) {
    for (int j = 0; j < S.count; j++)
        if (S.have[j] && j != i) return copy_of(j);
    return NULL;
}

static void capture(const uint32_t *bottom, int top, int lit) {
    for (int k = 0; k < SHOP_LIST_SHOWN && top + k < S.count; k++) {
        int i = top + k;
        uint32_t *d = copy_of(i);
        const uint32_t *s = band(bottom, k);
        for (int y = 0; y < ITEM_H; y++) memcpy(&d[y * ITEM_W], &s[y * 256], ITEM_W * 4);
        if (k == lit) {
            for (int y = 0; y < ITEM_H; y++) memcpy(&S.lit_rim[y * ITEM_W], &s[y * 256], ITEM_W * 4);
            S.has_lit_rim = 1;
            const uint32_t *e = plain_edge(i), *o = band(bottom, (lit + 1) % SHOP_LIST_SHOWN); /* no copy yet: a
                                                                                                 * button shown unlit */
            for (int y = 0; y < ITEM_H; y++)
                for (int x = 0; x < ITEM_W; x++)
                    if (in_edge(x, y)) d[y * ITEM_W + x] = e ? e[y * ITEM_W + x] : o[y * 256 + x];
        }
        S.have[i] = 1;
    }
}

/* The unlit items shown against their copies: 0 when one differs (another list, or one still being drawn), 1 when
 * one at least is the same, -1 with none to tell by. */
static int agrees(const uint32_t *bottom, int top, int lit) {
    int same = -1;
    for (int k = 0; k < SHOP_LIST_SHOWN && top + k < S.count; k++) {
        if (k == lit || !S.have[top + k]) continue;
        const uint32_t *d = copy_of(top + k), *s = band(bottom, k);
        for (int y = GAP + EDGE; y < GAP + BUTTON_H - EDGE; y++)
            if (memcmp(&d[y * ITEM_W + EDGE], &s[y * 256 + EDGE], (ITEM_W - 2 * EDGE) * 4)) return 0;
        same = 1;
    }
    return same;
}

/* One step of the game's cursor towards S.target (its Down or Up, pressed by main.c): the game scrolls its list and
 * draws its rows itself (its place written would not redraw them). */
static void step(int cur) {
    int dir = S.target > cur ? 1 : -1;
    SDL_SetAtomicInt(&press, dir > 0 ? KEY_DOWN : KEY_UP);
    S.step_frame = S.frame;
    S.want_top = -1, S.want_cur = cur + dir, S.want_frame = S.frame, S.want_sum = S.sum, S.changed = -1;
}

static void publish(void) {
    SDL_SetAtomicInt(&pub, S.phase == READY && S.away < AWAY_FRAMES ? 1 << 24 | S.count << 16 | (S.want_top & 0xFF) << 8 | (S.want_cur & 0xFF) : 0);
}

void shop_list_leave(void) {
    if (S.phase == OFF) return;
    S.phase = OFF, S.target = -1;
    publish();
    SDL_SetAtomicInt(&pick, 0);
}

static void start(uint32_t obj, int count, int top, int cur, const uint32_t *t, const uint32_t *b) {
    memcpy(S.still_top, t, sizeof S.still_top);
    memcpy(S.still_bottom, b, sizeof S.still_bottom);
    memset(S.have, 0, sizeof S.have);
    S.obj = obj, S.count = count, S.orig_top = top, S.orig_cur = cur, S.has_lit_rim = 0;
    S.phase = GATHER, S.target = 0, S.final = 0; /* walked to the first, the end, then back */
    S.want_top = top, S.want_cur = cur, S.want_frame = S.frame, S.want_sum = S.sum ^ 1, S.changed = S.frame, S.settle = SETTLE;
    publish();
}

void shop_list_frame(uint32_t obj, const uint32_t **top_screen, const uint32_t **bottom_screen) {
    const uint32_t *bottom = *bottom_screen;
    int top = (int)rt_r32(obj + SHOP_TOP), cur = (int)rt_r32(obj + SHOP_CUR), count = top + SHOP_LIST_SHOWN;
    S.frame++;
    if (top < 0 || count > MAX_ITEMS || cur < top || cur >= count
        || (S.phase == OFF && !shop_list_arrow(bottom, 26) && !shop_list_arrow(bottom, 150))) { /* no list to scroll (four items at most;
                                                                              * or not one read right) */
        shop_list_leave();
        return;
    }
    uint32_t sum = rows_sum(bottom);
    if (sum != S.sum) S.sum = sum, S.still_from = S.frame;
    if (S.phase == OFF || obj != S.obj) start(obj, count, top, cur, *top_screen, bottom);
    if (S.phase == FAILED) { /* until a list without arrows (another tab) */
        if (!shop_list_arrow(bottom, 26) && !shop_list_arrow(bottom, 150)) shop_list_leave();
        return;
    }
    if (S.phase == GATHER || S.phase == RESTORE) *top_screen = S.still_top, *bottom_screen = S.still_bottom;

    int away = S.target < 0 && lit_row(bottom) != cur - top; /* not stepping, and no chosen frame where it would be */
    S.away = away ? SDL_min(S.away + 1, AWAY_FRAMES) : 0;
    if (S.phase == READY && S.target < 0 && !away && agrees(bottom, top, cur - top) == 0) S.away = AWAY_FRAMES; /* rows
                                                                     * not the copies' (another tab): the game's own */
    if (S.phase == READY) publish();
    /* The place written shown: the chosen one framed where it says, the rows changed since (or long the same), then
     * still a while. */
    int lit = lit_row(bottom);
    if (S.changed < 0 && S.sum != S.want_sum) S.changed = S.frame, S.settle = SDL_clamp(S.frame - S.want_frame, SETTLE, SETTLE_MAX);
    int placed = (S.want_top < 0 || top == S.want_top) && cur == S.want_cur && lit == cur - top
              && (S.changed >= 0 || S.frame >= S.want_frame + SAME_FRAMES)
              && S.frame >= S.still_from + (S.changed >= 0 ? S.settle : SETTLE);
    int ag = placed ? agrees(bottom, top, lit) : 0;
    if (placed && !ag) placed = 0; /* the game still draws the rows: one copied shows otherwise */
    if (!placed && getenv("EGG_SHOP_DEBUG") && S.frame % 6 == 0) SDL_Log("SHOPWAIT f%d ph%d want%d/%d top%d cur%d lit%d ch%d still%d ag%d tg%d", S.frame, S.phase, S.want_top, S.want_cur, top, cur, lit, S.changed, S.still_from, agrees(bottom, top, lit), S.target);
    if (!placed) {
        if (S.target >= 0 && S.frame > S.step_frame + FAIL_FRAMES) { /* a step never shown: the game's own list */
            S.phase = FAILED, S.target = -1;
            publish();
        } else if (cur != S.want_cur && S.frame > S.want_frame + RETRY_FRAMES && S.want_cur == cur + (S.target > cur ? 1 : -1)) {
            SDL_SetAtomicInt(&press, S.target > cur ? KEY_DOWN : KEY_UP); /* the press not taken: again */
            S.want_frame = S.frame;
        } else if (S.phase == READY && cur == S.want_cur && lit == cur - top && S.frame >= S.still_from + SAME_FRAMES
                   && agrees(bottom, top, lit) == 0) { /* long so: another list (a tab, Buy or Sell) */
            start(obj, count, top, cur, *top_screen, bottom);
            *top_screen = S.still_top, *bottom_screen = S.still_bottom;
        } else if (S.phase == READY && cur != S.want_cur && S.target < 0) { /* the game moved (its pad) */
            S.want_top = -1, S.want_cur = cur, S.want_frame = S.frame, S.want_sum = S.sum ^ 1, S.changed = S.frame;
        }
        return;
    }
    if (!shop_list_arrow(bottom, 26) && !shop_list_arrow(bottom, 150)) { /* four items at most (another tab) */
        shop_list_leave();
        return;
    }
    S.want_top = top;
    if (getenv("EGG_SHOP_DEBUG")) SDL_Log("SHOPDBG f%d ph%d count%d top%d cur%d lit%d settle%d", S.frame, S.phase, S.count, top, cur, lit, S.settle);
    if (!S.final) S.count = SDL_max(S.count, top + SHOP_LIST_SHOWN), S.final = !shop_list_arrow(bottom, 150);
    capture(bottom, top, lit);
    if (S.phase == READY && S.target == cur) S.target = -1;
    if (S.phase == GATHER) {
        int need = 0;
        while (need < S.count && S.have[need]) need++;
        S.target = !S.have[0] ? 0 : !S.final ? cur + 1 : need;
        if (S.final && need == S.count) S.phase = RESTORE, S.target = S.orig_cur;
    }
    if (S.phase == RESTORE && cur == S.target) S.phase = READY, S.target = -1;
    if (S.phase == READY) {
        int p = SDL_GetAtomicInt(&pick);
        if (p && SDL_CompareAndSwapAtomicInt(&pick, p, 0) && p - 1 < S.count && p - 1 != cur) S.target = p - 1;
    }
    publish();
    if (S.target >= 0 && S.target != cur) step(cur);
}

uint32_t shop_list_press(void) { return (uint32_t)SDL_SetAtomicInt(&press, 0); }

void shop_list_draw(uint32_t *main, const uint32_t *bottom) {
    if (S.phase != READY || S.away >= AWAY_FRAMES) return;
    float max = (float)((S.count - SHOP_LIST_SHOWN) * ITEM_H);
    int off = (int)SDL_clamp(SDL_GetAtomicInt(&offset8) / 256.0f, 0.0f, max);
    /* the chosen one's frame: the game's own (its glow) while it shows it chosen, else as last seen */
    int k = S.want_cur - S.want_top, live = lit_row(bottom) == k && (int)rt_r32(S.obj + SHOP_CUR) == S.want_cur;
    for (int y = SHOP_LIST_TOP; y < SHOP_LIST_BOTTOM; y++) {
        int c = y - SHOP_LIST_TOP + off, i = c / ITEM_H, r = c % ITEM_H;
        if (i >= S.count || !S.have[i]) continue;
        uint32_t *d = &main[y * 256 + SHOP_LIST_X];
        memcpy(d, &copy_of(i)[r * ITEM_W], ITEM_W * 4);
        if (i != S.want_cur || (!live && !S.has_lit_rim)) continue;
        const uint32_t *rim = live ? &band(bottom, k)[r * 256] : &S.lit_rim[r * ITEM_W];
        for (int x = 0; x < ITEM_W; x++)
            if (in_edge(x, r)) d[x] = rim[x];
    }
}

int shop_list_place(int *count, int *top, int *cur) {
    int p = SDL_GetAtomicInt(&pub);
    if (!p) return 0;
    *count = p >> 16 & 0xFF, *top = p >> 8 & 0xFF, *cur = p & 0xFF;
    return 1;
}

void shop_list_set_offset(float offset) { SDL_SetAtomicInt(&offset8, (int)(offset * 256.0f)); }

void shop_list_pick(int entry) { SDL_SetAtomicInt(&pick, 1 + entry); }
