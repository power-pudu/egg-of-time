/* The battle menu's lists as phone lists: the tech list (one column) and the item list (two) scroll whole, at a
 * fixed height, under the finger, with no arrows.
 *
 * The game draws only the entries its list shows (three rows of techs, eight items), as sprites. Its list's place
 * is two bytes of ov000 (the first entry shown, the chosen one among those shown), and written they take effect at
 * once: the game draws the entries from there on the next frame. So when a list opens, the gathering walks it:
 * the first entry shown is written further and further on, every entry the bottom screen then shows (but the
 * chosen one, in its teal frame) is copied as the game drew it, and the place is put back. The layer scrolls over
 * the copies (battle_ui.c), and the copies keep following the game's drawing of the entries it shows (an MP cost
 * turned grey). A tapped entry is written as the chosen one (the first shown moved only to bring it into view), and
 * once the bottom screen shows it chosen, a touch on it picks it, as a finger would.
 *
 * What is read is checked against the screen: the chosen entry shown where the bytes say. When they disagree for
 * long (another menu, another version's layout), the list is left to the game's own rows and arrows.
 *
 * Main thread (display.c's battle UI frame and main.c's input): the game thread reads the bytes it is given between
 * its frames. */
#include "battle_list.h"

#include <string.h>

#include <SDL3/SDL.h>

#include "dispatch.h"
#include "rt.h"
#include "video.h"

/* ov000 (Japan: 0x20 on, as its battle data) */
#define LIST_SLOT GAME_ADDR(0x0211af6bu, 0x0211af8bu)  /* the acting member's place in the party (0-2) */
#define TECH_ROW GAME_ADDR(0x0211af75u, 0x0211af95u)   /* + slot: the chosen row among those shown (0-2) */
#define TECH_TOP GAME_ADDR(0x0211af7eu, 0x0211af9eu)   /* + slot: the first tech shown */
#define TECH_COUNT GAME_ADDR(0x0211b0a2u, 0x0211b0c2u) /* + slot: the member's techs (its own, then Dual and Triple) */
#define ITEM_CUR GAME_ADDR(0x0211af7bu, 0x0211af9bu)   /* the chosen item among those shown (0-7) */
#define ITEM_TOP GAME_ADDR(0x0211af7cu, 0x0211af9cu)   /* the first item shown (a row's first) */

/* The game draws a changed place some frames later (more on a slow phone, while a monster acts), so the entries
 * shown are taken for the place's only once they changed since it did and then stayed the same SETTLE game frames
 * (the bottom screen is drawn every other one); a place that shows nothing new is taken after SAME_FRAMES. Frames the
 * chosen entry may be shown elsewhere than the bytes say before the list is given up; game frames a write may take to
 * show. */
enum { SETTLE = 4, SAME_FRAMES = 40, MISMATCH_FRAMES = 40, WRITE_FRAMES = 120, MAX_ENTRIES = 128, ENTRY_W = 244, ENTRY_H = 30 };

enum { OFF, GATHER, RESTORE, READY, FAILED };

static struct {
    BuiList l;
    uint32_t px[MAX_ENTRIES * ENTRY_W * ENTRY_H];
    unsigned char have[MAX_ENTRIES];
    BuiState kind;
    int slot, phase, final; /* final: the count is the list's (items: once its end was shown) */
    int top_seen, cur_seen, waiting, mismatch, fresh; /* fresh: the entries shown changed since the place did */
    uint32_t shown, before; /* the entries shown (entries_sum), now and when the place changed */
    uint64_t serial, change_serial, still_serial, write_serial; /* the game's latest frame; when the place changed, when
                                                                  * the entries shown last changed; our write */
    int orig_top, orig_cur, safe_top; /* safe_top: the furthest first entry known to show entries */
    int pick, touch, tbx, tby, last_lit;
    BuiScroll scroll;
} L;

static uint32_t top_addr(void) { return L.kind == BUI_TECHS ? TECH_TOP + (uint32_t)L.slot : ITEM_TOP; }
static uint32_t cur_addr(void) { return L.kind == BUI_TECHS ? TECH_ROW + (uint32_t)L.slot : ITEM_CUR; }

static void place_changed(void) { L.before = L.shown, L.fresh = 0, L.change_serial = L.serial; }

static void write_place(int top, int cur) {
    rt_w8(top_addr(), (uint32_t)top);
    rt_w8(cur_addr(), (uint32_t)cur);
    L.write_serial = L.serial, L.waiting = 1;
    place_changed();
}

/* The entries shown: their pixels (the chosen one's place only: its frame glows), summed (FNV-1a). */
static uint32_t entries_sum(const uint32_t *bottom, const BuiButton *e, int n) {
    uint32_t h = 2166136261u;
    for (int k = 0; k < n; k++) {
        h = (h ^ (uint32_t)(k << 8 | e[k].lit)) * 16777619u;
        if (e[k].lit) continue;
        for (int y = SDL_max(e[k].y, 0); y < SDL_min(e[k].y + e[k].h, 192); y++)
            for (int x = SDL_max(e[k].x, 0); x < SDL_min(e[k].x + e[k].w, 256); x++) h = (h ^ bottom[y * 256 + x]) * 16777619u;
    }
    return h;
}

/* The furthest first entry: the last row's first entry with a screenful shown from it. */
static int max_top(int vis) {
    int last_row = (L.l.count + L.l.cols - 1) / L.l.cols * L.l.cols;
    return SDL_max(0, last_row - vis);
}

static void capture(const uint32_t *bottom, const BuiButton *e, int n, int top) {
    for (int k = 0; k < n; k++) {
        int i = top + k;
        if (e[k].lit || e[k].empty || i >= MAX_ENTRIES) continue;
        if (!L.l.ew) L.l.ew = SDL_min(e[k].w, ENTRY_W), L.l.eh = SDL_min(e[k].h, ENTRY_H);
        if (SDL_abs(e[k].w - L.l.ew) > 3 || SDL_abs(e[k].h - L.l.eh) > 3) continue; /* not an entry like the others */
        uint32_t *d = L.px + (size_t)i * (size_t)(L.l.ew * L.l.eh);
        for (int y = 0; y < L.l.eh; y++)
            for (int x = 0; x < L.l.ew; x++) {
                int sx = e[k].x + x, sy = e[k].y + y;
                d[y * L.l.ew + x] = sx >= 0 && sy >= 0 && sx < 256 && sy < 192 ? bottom[sy * 256 + sx] : 0;
            }
        L.have[i] = 1;
    }
}

/* Given up: the game's own rows and arrows; the place it had put back if the gathering moved it. */
static void fail(void) {
    if (L.phase == GATHER || L.phase == RESTORE) {
        rt_w8(top_addr(), (uint32_t)L.orig_top);
        rt_w8(cur_addr(), (uint32_t)L.orig_cur);
    }
    L.phase = FAILED;
}

static void reset(void) {
    L.phase = OFF, L.kind = BUI_NONE, L.pick = -1, L.touch = 0;
    L.scroll = (BuiScroll){0};
}

const BuiList *battle_list_frame(const uint32_t *bottom) {
    BuiButton e[16];
    BuiState s;
    int down, up, n = battle_ui_entries(bottom, &s, e, 16, &down, &up);
    if (!n || !rt_overlay_resident(0)) {
        reset();
        return NULL;
    }
    int slot = s == BUI_TECHS ? (int)rt_r8(LIST_SLOT) : 0;
    if (slot > 2) {
        reset();
        return NULL;
    }
    if (L.phase == OFF || s != L.kind || slot != L.slot) { /* a list opened */
        reset();
        L.kind = s, L.slot = slot, L.phase = GATHER;
        memset(L.have, 0, sizeof L.have);
        L.l = (BuiList){L.px, L.have, 0, s == BUI_TECHS ? 1 : 2, 0, 0, -1, slot, 0, 1};
        L.orig_top = (int)rt_r8(top_addr()), L.orig_cur = (int)rt_r8(cur_addr());
        L.safe_top = L.orig_top, L.final = 0, L.waiting = 0, L.mismatch = 0;
        L.top_seen = L.cur_seen = -1, L.write_serial = 0, L.last_lit = -1, L.shown = 0;
        if (s == BUI_TECHS) L.l.count = (int)rt_r8(TECH_COUNT + (uint32_t)slot), L.final = 1;
        if (L.l.count > MAX_ENTRIES) L.phase = FAILED;
    }
    if (L.phase == FAILED) return NULL;

    int top = (int)rt_r8(top_addr()), cur = (int)rt_r8(cur_addr()), lit = -1, filled = 0, dx, dy, cut;
    uint64_t t;
    L.serial = video_frame_serial(&dx, &dy, &cut, &t);
    if (top != L.top_seen || cur != L.cur_seen) L.top_seen = top, L.cur_seen = cur, place_changed();
    for (int k = 0; k < n; k++) {
        if (e[k].lit) lit = k;
        if (!e[k].empty) filled = k + 1;
    }
    uint32_t shown = entries_sum(bottom, e, n);
    if (shown != L.shown) L.shown = shown, L.still_serial = L.serial;
    if (!L.fresh && (shown != L.before || L.serial >= L.change_serial + SAME_FRAMES)) L.fresh = 1;
    if (!L.fresh || L.serial < L.still_serial + SETTLE) {
        if (L.waiting && L.serial > L.write_serial + WRITE_FRAMES) fail(); /* a write that never showed */
        return L.l.ew ? &L.l : NULL;
    }
    if (lit != cur) { /* the bytes are not this list's */
        if (++L.mismatch > MISMATCH_FRAMES) fail();
        return L.l.ew ? &L.l : NULL;
    }
    L.mismatch = 0, L.waiting = 0;
    if (!L.final) { /* items: the count grows as their rows show; their end: empty cells (the arrows the game draws
                     * do not follow a written place) */
        L.l.count = SDL_max(L.l.count, top + filled);
        if (filled < n || !down) L.final = 1;
        else L.safe_top = SDL_max(L.safe_top, top + L.l.cols);
    }
    if (top + filled > L.l.count) L.l.count = SDL_min(top + filled, MAX_ENTRIES); /* techs: more than said */
    capture(bottom, e, n, top);

    if (L.phase == GATHER) {
        int need = 0;
        while (need < L.l.count && L.have[need]) need++;
        if (need < L.l.count) { /* show it, not chosen: the chosen one at the far end of the screenful from it */
            int t = need / L.l.cols * L.l.cols;
            t = SDL_min(t, L.final ? max_top(n) : L.safe_top);
            int c = need - t >= n - L.l.cols ? 0 : SDL_min(n, L.l.count - t) - 1; /* an entry, not an empty cell */
            if (t == top && c == cur) fail(); /* it would show the same: something else is wrong */
            else write_place(t, c);
        } else if (!L.final) { /* items: all those shown so far copied, more below: the next row */
            write_place(L.safe_top, 0); /* chosen: the row before's, copied already */
        } else {
            write_place(L.orig_top, L.orig_cur);
            L.phase = RESTORE;
        }
    } else if (L.phase == RESTORE) {
        L.phase = READY, L.l.busy = 0;
    }
    if (L.phase == READY) {
        L.l.lit = top + cur;
        if (L.l.lit != L.last_lit) L.l.offset = battle_ui_list_reveal(&L.l, L.l.lit, L.l.offset); /* the game moved */
        L.last_lit = L.l.lit;
        if (L.pick >= 0 && L.pick < L.l.count) {
            if (L.pick == top + cur) { /* chosen, shown: touch it */
                L.tbx = e[cur].x + e[cur].w / 2, L.tby = e[cur].y + e[cur].h / 2, L.touch = 1;
                L.pick = -1;
            } else {
                int t = L.pick >= top && L.pick < top + n ? top : SDL_min(L.pick / L.l.cols * L.l.cols, max_top(n));
                write_place(t, L.pick - t);
            }
        }
    } else {
        L.l.lit = L.orig_top + L.orig_cur;
    }
    return L.l.ew ? &L.l : NULL;
}

int battle_list_finger(int down, int on_list, float ly, uint64_t ms) {
    if (L.phase == OFF || L.phase == FAILED || !L.l.ew) {
        L.scroll = (BuiScroll){0};
        return 0;
    }
    if (down && !L.scroll.down && !on_list) return 0; /* a press elsewhere: not the list's */
    return battle_ui_scroll(&L.scroll, &L.l.offset, battle_ui_list_max(&L.l), down, ly, ms);
}

void battle_list_pick(int entry) {
    if (L.phase == GATHER || L.phase == RESTORE || L.phase == READY) L.pick = entry, L.touch = 0;
}

int battle_list_touch(int *bx, int *by) {
    if (!L.touch) return 0;
    L.touch = 0;
    *bx = L.tbx, *by = L.tby;
    return 1;
}
