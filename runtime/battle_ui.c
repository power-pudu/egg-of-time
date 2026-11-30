/* The one-screen DS-mode battle UI (battle_ui.h).
 *
 * The bottom screen's battle menu is built of steel buttons (captured 2026-11-30, the Blue Imp battle in DS mode):
 * each has a bright top rim (206, 206, 214) a row below its outer edge, and ends in a black row; an unusable slot
 * (an empty target) has a dark rim (99, 99, 99); the chosen one is framed in the game's pulsing cyan (24, 198, 173
 * up to 181, 239, 239), which hides its rim; a list's scroll arrow is a small cyan triangle. The states:
 *   - every battle state: the party panels at the top (rows 0-31) and the bottom bar (L+R icon, help text, B icon:
 *     rows 167-191);
 *   - commands: Attack / Tech / Item, 76 x 36 under the ready member's panel;
 *   - techs: a 16-row tab ("Single Tech"), then full-width rows (240 x 24);
 *   - items: two columns of 116 x 24 cells;
 *   - targets: a full-width header (the command) at row 31, then two columns of cells (36 rows). */
#include "battle_ui.h"

#include <stdlib.h>

enum { W = 256, H = 192, MIN_RUN = 16, MAX_BUTTONS = 48 };

static int channel(uint32_t p, int shift) { return (int)(p >> shift & 0xFF); }

static int near(uint32_t p, int r, int g, int b, int t) {
    return abs(channel(p, 0) - r) <= t && abs(channel(p, 8) - g) <= t && abs(channel(p, 16) - b) <= t;
}

static int rim(uint32_t p) { return near(p, 206, 206, 214, 12); }
static int dark_rim(uint32_t p) { return near(p, 99, 99, 99, 6); }
/* The black row under a button, or the near-black one under an unusable slot. */
static int black(uint32_t p) { return channel(p, 0) <= 20 && channel(p, 8) <= 20 && channel(p, 16) <= 20; }
static int cyan(uint32_t p) {
    int r = channel(p, 0), g = channel(p, 8), b = channel(p, 16);
    return g >= 150 && b >= 140 && abs(g - b) <= 50 && g - r >= 40;
}

static int inside(const BuiButton *b, int x, int y) { return x >= b->x && x < b->x + b->w && y >= b->y && y < b->y + b->h; }

static int overlaps(const BuiButton *a, const BuiButton *b) {
    return a->x < b->x + b->w && b->x < a->x + a->w && a->y < b->y + b->h && b->y < a->y + a->h;
}

/* Rows first (tops within a few pixels: a chosen button's frame starts above its neighbours' rims), then left to right. */
static int by_place(const void *a, const void *b) {
    const BuiButton *p = a, *q = b;
    return abs(p->y - q->y) > 4 ? p->y - q->y : p->x - q->x;
}

int battle_ui_buttons(const uint32_t *s, BuiButton *out, int max) {
    BuiButton found[MAX_BUTTONS];
    int n = 0;
    /* The chosen button's cyan frame and the scroll arrows, first: they hide the rim under them. */
    for (int y = 1; y < H && n < MAX_BUTTONS; y++) {
        for (int x = 0; x < W;) {
            if (!cyan(s[y * W + x])) {
                x++;
                continue;
            }
            int x0 = x;
            while (x < W && cyan(s[y * W + x])) x++;
            if (x - x0 < MIN_RUN || cyan(s[(y - 1) * W + x0 + 4])) continue;
            int done = 0;
            for (int i = 0; i < n; i++) done |= inside(&found[i], x0, y);
            if (done) continue;
            int y1 = y; /* the frame's left side, or the triangle's rows */
            while (y1 + 1 < H && cyan(s[(y1 + 1) * W + x0])) y1++;
            BuiButton b = {(short)x0, (short)y, (short)(x - x0), (short)(y1 - y + 1), 1, 0, 0};
            if (b.h < 6) { /* a triangle: its rows narrow towards the tip */
                int y2 = y;
                while (y2 + 1 < H && cyan(s[(y2 + 1) * W + x0 + b.w / 2])) y2++;
                b.h = (short)(y2 - y + 1), b.lit = 0, b.arrow = 1;
            }
            found[n++] = b;
        }
    }
    /* Every other button: its top rim, two pixels in from its outer edge; its bottom the first black row. */
    for (int y = 2; y < H && n < MAX_BUTTONS; y++) {
        for (int x = 2; x < W;) {
            uint32_t p = s[y * W + x];
            int lit_rim = rim(p), dim = !lit_rim && dark_rim(p);
            if (!lit_rim && !dim) {
                x++;
                continue;
            }
            int x0 = x;
            while (x < W && (lit_rim ? rim(s[y * W + x]) : dark_rim(s[y * W + x]))) x++;
            if (x - x0 < MIN_RUN) continue;
            BuiButton b = {(short)(x0 - 2), (short)(y - 2), (short)(x - x0 + 4), 0, 0, (char)dim, 0};
            int y1 = y + 2;
            while (y1 < H && y1 - y < 48 && !black(s[y1 * W + x0])) y1++;
            b.h = (short)(y1 < H && y1 - y < 48 ? y1 - b.y + 1 : 24);
            int done = 0;
            for (int i = 0; i < n; i++) done |= overlaps(&found[i], &b) && inside(&found[i], x0, y);
            if (!done) found[n++] = b;
        }
    }
    qsort(found, (size_t)n, sizeof *found, by_place);
    if (n > max) n = max;
    for (int i = 0; i < n; i++) out[i] = found[i];
    return n;
}

/* The sorts of button, by their size and place. */
static int is_bar(const BuiButton *b) { return b->y >= 150 && b->w >= 150; }
static int is_choice_area(const BuiButton *b) { return !b->arrow && b->y >= 28 && b->y < 160; }
static int is_command(const BuiButton *b) { return is_choice_area(b) && b->w >= 60 && b->w <= 90 && b->h >= 30; }
static int is_row(const BuiButton *b) { return is_choice_area(b) && b->w >= 200 && b->y >= 50; }
static int is_header(const BuiButton *b) { return is_choice_area(b) && b->w >= 200 && b->y < 50; }
static int is_cell(const BuiButton *b) { return is_choice_area(b) && b->w >= 90 && b->w <= 130; }

static BuiState state_of(const BuiButton *b, int n) {
    int bar = 0, header = 0, rows = 0, cells = 0, commands = 0;
    for (int i = 0; i < n; i++) {
        bar |= is_bar(&b[i]);
        header |= is_header(&b[i]);
        rows += is_row(&b[i]);
        cells += is_cell(&b[i]);
        commands += is_command(&b[i]);
    }
    if (!bar) return BUI_NONE;
    if (header && cells) return BUI_TARGETS;
    if (rows) return BUI_TECHS;
    if (cells) return BUI_ITEMS;
    if (commands >= 2) return BUI_COMMANDS;
    return BUI_IDLE;
}

BuiState battle_ui_state(const uint32_t *bottom) {
    BuiButton b[MAX_BUTTONS];
    return state_of(b, battle_ui_buttons(bottom, b, MAX_BUTTONS));
}

int battle_ui_lit(const uint32_t *bottom, BuiState s) {
    BuiButton b[MAX_BUTTONS];
    int n = battle_ui_buttons(bottom, b, MAX_BUTTONS), k = 0;
    for (int i = 0; i < n; i++) {
        int choice = s == BUI_COMMANDS ? is_command(&b[i])
                     : s == BUI_TECHS  ? is_row(&b[i])
                     : s == BUI_ITEMS || s == BUI_TARGETS ? is_cell(&b[i]) && !b[i].empty
                                                          : 0;
        if (!choice) continue;
        if (b[i].lit) return k;
        k++;
    }
    return -1;
}
