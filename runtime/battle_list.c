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
 * Techs a member cannot use now (its partner down, say) are shaded, in the frame of an unusable slot: they are
 * copied as they are, and a tap on one does nothing. The tech list's tabs (Single, Dual, Triple Tech) move the game's
 * chosen tech to their first; the layer shows only the techs of the chosen one's kind, told by the portraits on each
 * (one, two, three members).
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
#include "single_screen.h"
#include "video.h"

/* ov000 (Japan: 0x20 on, as its battle data) */
#define LIST_SLOT GAME_ADDR(0x0211af6bu, 0x0211af8bu)  /* the acting member's place in the party (0-2) */
#define TECH_ROW GAME_ADDR(0x0211af75u, 0x0211af95u)   /* + slot: the chosen row among those shown (0-2) */
#define TECH_TOP GAME_ADDR(0x0211af7eu, 0x0211af9eu)   /* + slot: the first tech shown */
#define TECH_COUNT GAME_ADDR(0x0211b0a2u, 0x0211b0c2u) /* + slot: the member's techs (its own, then Dual and Triple) */
#define ITEM_CUR GAME_ADDR(0x0211af7bu, 0x0211af9bu)   /* the chosen item among those shown (0-7) */
#define ITEM_TOP GAME_ADDR(0x0211af7cu, 0x0211af9cu)   /* the first item shown (a row's first) */

/* The game draws a changed place some frames later, a few entries at a time (the names, the chosen one, then the
 * portraits and shading), so the entries shown are taken for the place's only once they changed since it did and
 * then stayed the same SETTLE game frames (the bottom screen is drawn every other one), or as many as the game took
 * to begin drawing our write: its pace (2 frames on a PC, 11 and more on the J7, whose game draws the pieces that
 * much further apart); a place that shows nothing new is taken after SAME_FRAMES. That is
 * not enough on the J7, whose game may hold an earlier place's entries still for a while: each place the gathering
 * writes shows an entry copied already (the one before the first missing), and the entries shown are taken only
 * once those copied agree with the screen; with none to tell by, after SETTLE_UNSURE still frames. Frames the
 * chosen entry may be shown elsewhere than the bytes say before the list is given up; game frames a write may take to
 * show. */
enum { SETTLE = 4, SETTLE_UNSURE = 12, SAME_FRAMES = 40, MISMATCH_FRAMES = 40, WRITE_FRAMES = 120, MAX_ENTRIES = 128, ENTRY_W = 244, ENTRY_H = 30 };

enum { OFF, GATHER, RESTORE, READY, FAILED };

static struct {
    BuiList l;
    uint32_t px[MAX_ENTRIES * ENTRY_W * ENTRY_H];
    unsigned char have[MAX_ENTRIES], dis[MAX_ENTRIES], kind_of[MAX_ENTRIES]; /* drawn; shaded; members on it */
    unsigned char got[MAX_ENTRIES]; /* copied since the list opened (have: also kept from its last opening) */
    BuiState last_kind;
    int last_slot, last_count, last_ew, last_eh; /* the list last open: its copies are shown again while gathered */
    int map[MAX_ENTRIES], count; /* the entries shown (L.l.count of them); the list's */
    BuiState kind;
    int slot, phase, final; /* final: the count is the list's (items: once its end was shown) */
    int top_seen, cur_seen, waiting, mismatch, fresh, settle; /* fresh: the entries shown changed since the place did;
                                                               * settle: the still frames that take them */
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

/* A place to write, for the game thread at VBlank (battle_list_vblank): written from here, while the game draws a
 * frame (a slow phone's game thread seldom waits), it drew the rows' names from one place and their portraits from
 * the other. PLACE_PENDING | top << 8 | cur; 0: none. */
enum { PLACE_PENDING = 1 << 16 };
static SDL_AtomicInt place_write;

static void queue_place(int top, int cur) { SDL_SetAtomicInt(&place_write, PLACE_PENDING | (top & 0xFF) << 8 | (cur & 0xFF)); }

/* Where the battle's messages are shown on the top screen: 0 at its bottom, 1 at its top (the game's Y button turns it
 * over, and the game moves it by itself when fighters stand under it). At its bottom the one-screen battle UI's
 * corners hide them, so while that UI is on they are held at the top, every frame; once it is off, they go back
 * where they were. */
#define MESSAGE_PLACE GAME_ADDR(0x02075e30u, 0x02075e50u)

static void place_messages(void) {
    static int before = -1; /* the place found when the battle UI came on; -1 while it is off */
    int on = ss_battle_ui_wanted() && rt_overlay_resident(3);
    if (on) {
        if (before < 0) before = (int)rt_r8(MESSAGE_PLACE);
        rt_w8(MESSAGE_PLACE, 1);
    } else if (!on && before >= 0) rt_w8(MESSAGE_PLACE, (uint32_t)before), before = -1;
}

/* ov000: the command chosen in each member's column (+ its place in the party: 0 Attack, 1 Combo or Tech, 2 Item) */
#define COMMAND_CUR GAME_ADDR(0x0211af72u, 0x0211af92u)
static SDL_AtomicInt command_write, command_written; /* 1 + the command to write; 1 once written */

void battle_list_command(int row) { SDL_SetAtomicInt(&command_written, 0), SDL_SetAtomicInt(&command_write, 1 + row); }
int battle_list_command_written(void) { return SDL_CompareAndSwapAtomicInt(&command_written, 1, 0); }

int battle_list_acting(void) {
    if (!rt_overlay_resident(0)) return -1;
    int slot = (int)rt_r8(LIST_SLOT);
    return slot <= 2 ? slot : -1;
}

void battle_list_vblank(void) {
    place_messages();
    int c = SDL_GetAtomicInt(&command_write);
    if (c && SDL_CompareAndSwapAtomicInt(&command_write, c, 0)) {
        int slot = battle_list_acting();
        if (slot >= 0) rt_w8(COMMAND_CUR + (uint32_t)slot, (uint32_t)(c - 1));
        SDL_SetAtomicInt(&command_written, 1);
    }
    int w = SDL_GetAtomicInt(&place_write);
    if (!w || !SDL_CompareAndSwapAtomicInt(&place_write, w, 0) || !rt_overlay_resident(0)) return;
    rt_w8(top_addr(), (uint32_t)(w >> 8 & 0xFF));
    rt_w8(cur_addr(), (uint32_t)(w & 0xFF));
}

static void write_place(int top, int cur) {
    queue_place(top, cur);
    L.write_serial = L.serial, L.waiting = 1;
    place_changed();
}

/* The entries shown: their pixels (the chosen one's white letters only: its frame glows), summed (FNV-1a). */
static uint32_t entries_sum(const uint32_t *bottom, const BuiButton *e, int n) {
    uint32_t h = 2166136261u;
    for (int k = 0; k < n; k++) {
        h = (h ^ (uint32_t)(k << 8 | e[k].lit)) * 16777619u;
        for (int y = SDL_max(e[k].y, 0); y < SDL_min(e[k].y + e[k].h, 192); y++)
            for (int x = SDL_max(e[k].x, 0); x < SDL_min(e[k].x + e[k].w, 256); x++) {
                uint32_t p = bottom[y * 256 + x];
                if (e[k].lit) p = (p & 0xF0F0F0u) == 0xF0F0F0u;
                h = (h ^ p) * 16777619u;
            }
    }
    return h;
}

/* The furthest first entry: the last row's first entry with a screenful shown from it. */
static int max_top(int vis) {
    int last_row = (L.count + L.l.cols - 1) / L.l.cols * L.l.cols;
    return SDL_max(0, last_row - vis);
}

/* The members' portraits on a tech: runs of columns, right of its name, holding colourful pixels (not the steel's
 * greys nor the white letters), at least PORTRAIT_W wide. */
enum { PORTRAIT_W = 10 };
static int portraits(const uint32_t *px, int w, int h) {
    int count = 0, run = 0;
    for (int x = w / 3; x <= w; x++) {
        int colour = 0;
        for (int y = 2; x < w && y < h - 2; y++) {
            uint32_t p = px[y * w + x];
            int r = p & 0xFF, g = p >> 8 & 0xFF, b = p >> 16 & 0xFF;
            colour += SDL_max(r, SDL_max(g, b)) - SDL_min(r, SDL_min(g, b)) >= 40;
        }
        if (colour >= 3) run++;
        else count += run >= PORTRAIT_W, run = 0;
    }
    return count;
}

/* The entries shown against their copies of this opening: 1 one at least the same and none other, 0 one other (the
 * screen still shows an earlier place), -1 none to tell by. Inside them (their corners show the backdrop, which
 * differs row by row); the chosen one's white letters only (its frame and steel glow). */
static int agrees(const uint32_t *bottom, const BuiButton *e, int n, int top) {
    int same = 0;
    for (int k = 0; k < n && L.l.ew; k++) {
        int i = top + k;
        if (i >= MAX_ENTRIES || !L.got[i] || (e[k].empty && L.kind != BUI_TECHS)) continue;
        const uint32_t *d = L.px + (size_t)i * (size_t)(L.l.ew * L.l.eh);
        int r = e[k].lit ? 2 : 0, ok = 0; /* the chosen one's frame is found a pixel or two off the steel's rim */
        for (int dy = -r; dy <= r && !ok; dy++)
            for (int dx = -r; dx <= r && !ok; dx++) {
                ok = 1;
                for (int y = 4; y < L.l.eh - 4 && ok; y++)
                    for (int x = 4; x < L.l.ew - 4 && ok; x++) {
                        int sx = e[k].x + dx + x, sy = e[k].y + dy + y;
                        uint32_t want = d[y * L.l.ew + x];
                        if (e[k].lit && (want & 0xF0F0F0u) != 0xF0F0F0u) continue;
                        ok = sx < 0 || sy < 0 || sx >= 256 || sy >= 192 || bottom[sy * 256 + sx] == want;
                    }
            }
        if (!ok) return 0;
        same++;
    }
    return same ? 1 : -1;
}

static void capture(const uint32_t *bottom, const BuiButton *e, int n, int top) {
    for (int k = 0; k < n; k++) {
        int i = top + k;
        if (e[k].lit || (e[k].empty && L.kind != BUI_TECHS) || i >= MAX_ENTRIES) continue; /* items: an empty cell */
        if (!L.l.ew) L.l.ew = SDL_min(e[k].w, ENTRY_W), L.l.eh = SDL_min(e[k].h, ENTRY_H);
        if (SDL_abs(e[k].w - L.l.ew) > 3 || SDL_abs(e[k].h - L.l.eh) > 3) continue; /* not an entry like the others */
        uint32_t *d = L.px + (size_t)i * (size_t)(L.l.ew * L.l.eh);
        for (int y = 0; y < L.l.eh; y++)
            for (int x = 0; x < L.l.ew; x++) {
                int sx = e[k].x + x, sy = e[k].y + y;
                d[y * L.l.ew + x] = sx >= 0 && sy >= 0 && sx < 256 && sy < 192 ? bottom[sy * 256 + sx] : 0;
            }
        L.have[i] = L.got[i] = 1, L.dis[i] = e[k].empty;
        if (L.kind == BUI_TECHS) L.kind_of[i] = (unsigned char)SDL_min(portraits(d, L.l.ew, L.l.eh), 3);
    }
}

/* The entries shown: a tech list's of the chosen tech's kind (all while that is not known yet), else all; the
 * chosen one among them. */
static void make_view(int lit_entry) {
    int k = lit_entry >= 0 && lit_entry < L.count && L.have[lit_entry] ? L.kind_of[lit_entry] : 0, n = 0;
    L.l.lit = -1;
    for (int i = 0; i < L.count; i++) {
        if (L.kind == BUI_TECHS && k && L.have[i] && L.kind_of[i] != k) continue;
        if (i == lit_entry) L.l.lit = n;
        L.map[n++] = i;
    }
    L.l.count = n;
}

/* Given up: the game's own rows and arrows; the place it had put back if the gathering moved it. */
static void fail(void) {
    if (L.phase == GATHER || L.phase == RESTORE) {
        queue_place(L.orig_top, L.orig_cur);
    }
    L.phase = FAILED;
}

static void reset(void) {
    SDL_SetAtomicInt(&place_write, 0); /* not for another menu */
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
    if (L.phase == OFF || s != L.kind || slot != L.slot) { /* a list opened (again: back from its targets, say) */
        int count = s == BUI_TECHS ? (int)rt_r8(TECH_COUNT + (uint32_t)slot) : L.last_count;
        int keep = s == L.last_kind && slot == L.last_slot && count == L.last_count && L.last_ew;
        reset();
        L.kind = s, L.slot = slot, L.phase = GATHER;
        if (!keep) memset(L.have, 0, sizeof L.have), memset(L.dis, 0, sizeof L.dis);
        memset(L.got, 0, sizeof L.got);
        L.l = (BuiList){L.px, L.have, 0, s == BUI_TECHS ? 1 : 2, keep ? L.last_ew : 0, keep ? L.last_eh : 0, -1, slot, 0, 1, L.map};
        /* the entries' size and (items) a count from the rows shown at once: the layer's list from the first frame,
         * its rows empty steel until copied, never the game's rows meanwhile */
        if (!L.l.ew) L.l.ew = SDL_min(e[0].w, ENTRY_W), L.l.eh = SDL_min(e[0].h, ENTRY_H);
        L.count = keep ? count : n;
        L.orig_top = (int)rt_r8(top_addr()), L.orig_cur = (int)rt_r8(cur_addr());
        L.safe_top = L.orig_top, L.final = 0, L.waiting = 0, L.mismatch = 0;
        L.top_seen = L.cur_seen = -1, L.write_serial = 0, L.last_lit = -1, L.shown = 0, L.settle = SETTLE;
        if (s == BUI_TECHS) L.count = (int)rt_r8(TECH_COUNT + (uint32_t)slot), L.final = 1;
        if (L.count > MAX_ENTRIES) L.phase = FAILED;
        else make_view(L.orig_top + L.orig_cur);
    }
    if (L.phase == FAILED) return NULL;

    int top = (int)rt_r8(top_addr()), cur = (int)rt_r8(cur_addr()), lit = -1, filled = 0, dx, dy, cut;
    uint64_t t;
    L.serial = video_frame_serial(&dx, &dy, &cut, &t);
    if (top != L.top_seen || cur != L.cur_seen) L.top_seen = top, L.cur_seen = cur, place_changed();
    for (int k = 0; k < n; k++) {
        if (e[k].lit) lit = k;
        if (!e[k].empty || s == BUI_TECHS) filled = k + 1; /* a shaded tech is one */
    }
    uint32_t shown = entries_sum(bottom, e, n);
    if (shown != L.shown) L.shown = shown, L.still_serial = L.serial;
    if (!L.fresh && (shown != L.before || L.serial >= L.change_serial + SAME_FRAMES)) {
        L.fresh = 1;
        L.settle = L.waiting ? (int)SDL_clamp(L.serial - L.write_serial, SETTLE, SETTLE_UNSURE * 2) : SETTLE;
    }
    if (!L.fresh || L.serial < L.still_serial + (uint64_t)L.settle) {
        if (L.waiting && L.serial > L.write_serial + WRITE_FRAMES) fail(); /* a write that never showed */
        return L.l.ew ? &L.l : NULL;
    }
    if (lit != cur) { /* the bytes are not this list's */
        if (++L.mismatch > MISMATCH_FRAMES) fail();
        return L.l.ew ? &L.l : NULL;
    }
    L.mismatch = 0;
    int long_still = L.serial >= L.change_serial + SAME_FRAMES, ag = agrees(bottom, e, n, top);
    if (L.phase == READY ? ag == 0 && !long_still : ag == 0 || (ag < 0 && L.serial < L.still_serial + SETTLE_UNSURE)) {
        if (L.waiting && L.serial > L.write_serial + WRITE_FRAMES) fail(); /* never showed as written */
        return L.l.ew ? &L.l : NULL;
    }
    L.waiting = 0;
    if (!L.final) { /* items: the count grows as their rows show; their end: empty cells (the arrows the game draws
                     * do not follow a written place) */
        L.count = SDL_max(L.count, top + filled);
        if (filled < n || !down) L.final = 1, L.count = top + filled; /* exact: one used up is gone */
        else L.safe_top = SDL_max(L.safe_top, top + L.l.cols);
    }
    if (top + filled > L.count) L.count = SDL_min(top + filled, MAX_ENTRIES); /* techs: more than said */
    if (L.phase != READY || long_still) capture(bottom, e, n, top); /* the game's own moves (a tab): taken again once
                                                                    * long still */

    if (L.phase == GATHER) {
        int need = 0;
        while (need < L.count && L.got[need]) need++;
        if (need < L.count) { /* show it, not chosen, after the row before (copied: it tells when the screen shows
                               * the place), the chosen one there */
            int t = SDL_max(need / L.l.cols * L.l.cols - L.l.cols, 0);
            t = SDL_min(t, L.final ? max_top(n) : L.safe_top);
            int c = need - t >= L.l.cols ? 0 : SDL_min(n, L.count - t) - 1; /* on the row before, else the last entry */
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
        make_view(top + cur);
        if (top + cur != L.last_lit && L.l.lit >= 0) L.l.offset = battle_ui_list_reveal(&L.l, L.l.lit, L.l.offset); /* the
                                                                                         * game moved (a tab) */
        L.last_lit = top + cur;
        if (L.pick >= 0 && L.pick < L.count) {
            if (L.pick == top + cur) { /* chosen, shown: touch it */
                L.tbx = e[cur].x + e[cur].w / 2, L.tby = e[cur].y + e[cur].h / 2, L.touch = 1;
                L.pick = -1;
            } else {
                int t = L.pick >= top && L.pick < top + n ? top : SDL_min(L.pick / L.l.cols * L.l.cols, max_top(n));
                write_place(t, L.pick - t);
            }
        }
    } else {
        make_view(L.orig_top + L.orig_cur);
    }
    L.l.offset = SDL_clamp(L.l.offset, 0.0f, battle_ui_list_max(&L.l));
    L.last_kind = L.kind, L.last_slot = L.slot, L.last_count = L.count, L.last_ew = L.l.ew, L.last_eh = L.l.eh;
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

void battle_list_pick(int shown) {
    if (L.phase != GATHER && L.phase != RESTORE && L.phase != READY) return;
    if (shown < 0 || shown >= L.l.count || L.dis[L.map[shown]]) return; /* shaded: not usable now */
    L.pick = L.map[shown], L.touch = 0;
}

int battle_list_touch(int *bx, int *by) {
    if (!L.touch) return 0;
    L.touch = 0;
    *bx = L.tbx, *by = L.tby;
    return 1;
}
