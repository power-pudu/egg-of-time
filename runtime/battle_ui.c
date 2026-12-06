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
#include <string.h>

#include <SDL3/SDL.h>

#include "ui_font.h"
#include "ui_panel.h"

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
            if (b.h < 6) { /* a triangle: its rows narrow towards the tip, below (down) or above (up) its widest */
                int y2 = y, y0 = y;
                for (int more = 1; more && y2 + 1 < H;) { /* down to the tip */
                    more = 0;
                    for (int xx = x0; xx < x && !more; xx++) more = cyan(s[(y2 + 1) * W + xx]);
                    y2 += more;
                }
                for (int more = 1; more && y0 > 0;) { /* up to it: rows narrower than MIN_RUN */
                    more = 0;
                    for (int xx = x0; xx < x && !more; xx++) more = cyan(s[(y0 - 1) * W + xx]);
                    y0 -= more;
                }
                b.y = (short)y0, b.h = (short)(y2 - y0 + 1), b.lit = 0, b.arrow = 1;
            }
            found[n++] = b;
        }
    }
    /* Every other button: its top rim, two pixels in from its outer edge; its bottom the first black row (within 96:
     * a party card, an item's target, is 80 high). */
    for (int y = 1; y < H && n < MAX_BUTTONS; y++) {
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
            int x1 = x; /* the right border: the rim stops further in on that side, so to the backdrop's first column */
            while (x1 < W && x1 - x < 6 && !black(s[(y + 2) * W + x1])) x1++;
            BuiButton b = {(short)(x0 - 2), (short)(y - 2), (short)(x1 - x0 + 2), 0, 0, (char)dim, 0};
            int y1 = y + 2;
            while (y1 < H && y1 - y < 96 && !black(s[y1 * W + x0])) y1++;
            b.h = (short)(y1 < H && y1 - y < 96 ? y1 - b.y + 1 : 24);
            if (b.y + b.h > H) b.h = (short)(H - b.y); /* no black row under it: to the screen's foot */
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
static int is_command(const BuiButton *b) { return is_choice_area(b) && b->w >= 60 && b->w <= 90 && b->h >= 30 && b->h < 60; }
static int is_card(const BuiButton *b) { return is_choice_area(b) && b->w >= 50 && b->w <= 90 && b->h >= 60; } /* a member's portrait and name */
static int is_row(const BuiButton *b) { return is_choice_area(b) && b->w >= 200 && b->y >= 50; }
static int is_header(const BuiButton *b) { return is_choice_area(b) && b->w >= 200 && b->y < 50; }
static int is_cell(const BuiButton *b) { return is_choice_area(b) && b->w >= 90 && b->w <= 130; }

static BuiState state_of(const BuiButton *b, int n) {
    int bar = 0, header = 0, rows = 0, cells = 0, commands = 0, cards = 0;
    for (int i = 0; i < n; i++) {
        bar |= is_bar(&b[i]);
        header |= is_header(&b[i]);
        rows += is_row(&b[i]);
        cells += is_cell(&b[i]);
        commands += is_command(&b[i]);
        cards += is_card(&b[i]);
    }
    if (!bar) return BUI_NONE;
    if (header && (cells || cards)) return BUI_TARGETS; /* enemies' names, or the party's cards (an item) */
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
                     : s == BUI_ITEMS || s == BUI_TARGETS ? (is_cell(&b[i]) || is_card(&b[i])) && !b[i].empty
                                                          : 0;
        if (!choice) continue;
        if (b[i].lit) return k;
        k++;
    }
    return -1;
}

/* ---- the layer ---- */

enum { MARGIN = 4, GAP = 2, PAD_X = 8, PAD_Y = 4, MIN_BUTTON_W = 56, PIECE_GAP = 10, INSET = 4, PANEL_H = 31 };
/* The commands' and targets' buttons at least as high as Run (a thumb's target); AUTO's bar just its letters' height and 3 rows. */
enum { MIN_COMMAND_H = 24, AUTO_H = UI_FONT_H + 6 };

typedef struct Out {
    uint32_t *l;
    int w, h;
    const uint32_t *s;
    BuiHit *hits;
    int n, max;
} Out;

typedef struct Rect { int x, y, w, h; } Rect;

/* The game's ink on a steel button: its letters, their outline, portraits, icons; not the steel (greys). */
static int white(uint32_t p) { return channel(p, 0) >= 240 && channel(p, 8) >= 240 && channel(p, 16) >= 240; }

/* White letters inside a button (a ready member's command; a waiting one's are grey). */
static int white_count(const uint32_t *s, const BuiButton *b) {
    int count = 0;
    for (int y = b->y + INSET; y < b->y + b->h - INSET && y < H; y++)
        for (int x = b->x + INSET; x < b->x + b->w - INSET && x < W; x++) count += white(s[y * W + x]);
    return count;
}
/* Not the steel's greys (its fill, rims and bevel lines): white letters, coloured letters, portraits, icons. The
 * steel's greys lean blue; a portrait's frame and background are a cream (222, 222, 206) that leans yellow. */
static int strong(uint32_t p) {
    int r = channel(p, 0), g = channel(p, 8), b = channel(p, 16);
    return white(p) || !(abs(r - g) <= 16 && abs(g - b) <= 24 && r >= 24) || (r >= 180 && b + 8 <= r);
}
static int dark(uint32_t p) { return channel(p, 0) < 24 && channel(p, 8) < 24 && channel(p, 16) < 24; }
/* Dark pixels count as the letters' outline beside one (not the buttons' black edges). */
static int ink_at(const uint32_t *s, int x, int y) {
    uint32_t p = s[y * W + x];
    if (strong(p)) return 1;
    if (!dark(p)) return 0;
    return (x > 0 && strong(s[y * W + x - 1])) || (x + 1 < W && strong(s[y * W + x + 1])) ||
           (y > 0 && strong(s[(y - 1) * W + x])) || (y + 1 < H && strong(s[(y + 1) * W + x]));
}

static void add_hit(Out *o, Rect r, int action, int bx, int by, int lit) {
    if (o->n >= o->max) return;
    o->hits[o->n++] = (BuiHit){(short)r.x, (short)r.y, (short)(r.x + r.w), (short)(r.y + r.h), (short)action, (short)bx, (short)by, (char)lit, 0};
}

static Rect clip(const Out *o, Rect r) {
    int x0 = SDL_max(r.x, 0), y0 = SDL_max(r.y, 0), x1 = SDL_min(r.x + r.w, o->w), y1 = SDL_min(r.y + r.h, o->h);
    return (Rect){x0, y0, SDL_max(x1 - x0, 0), SDL_max(y1 - y0, 0)};
}

/* A rectangle of the bottom screen copied as it is (the game's own panels and icons). */
static void copy_rect(Out *o, int sx, int sy, int sw, int sh, int dx, int dy) {
    for (int y = 0; y < sh; y++) {
        for (int x = 0; x < sw; x++) {
            int X = dx + x, Y = dy + y, SX = sx + x, SY = sy + y;
            if (X >= 0 && Y >= 0 && X < o->w && Y < o->h && SX >= 0 && SY >= 0 && SX < W && SY < H)
                o->l[Y * o->w + X] = o->s[SY * W + SX];
        }
    }
}

/* A button's content: its ink's pieces (groups apart by more than PIECE_GAP columns), to be pulled together. */
typedef struct Content { int x[4], w[4], n, y, h, width; } Content;

static Content content_in(const Out *o, int x0, int y0, int x1, int y1) {
    Content c = {0};
    x0 = SDL_max(x0, 0), y0 = SDL_max(y0, 0), x1 = SDL_min(x1, W), y1 = SDL_min(y1, H);
    int top = H, bottom = -1, run = -1, last = -1;
    for (int x = x0; x < x1; x++) {
        int any = 0;
        for (int y = y0; y < y1; y++) {
            if (!ink_at(o->s, x, y)) continue;
            any = 1, top = SDL_min(top, y), bottom = SDL_max(bottom, y);
        }
        if (!any) continue;
        if (run < 0 || x - last > PIECE_GAP) {
            if (c.n == 4) break;
            if (run >= 0) c.w[c.n - 1] = last - run + 1;
            run = x, c.x[c.n++] = x;
        }
        last = x;
    }
    if (run >= 0) c.w[c.n - 1] = last - run + 1;
    c.y = top, c.h = bottom >= top ? bottom - top + 1 : 0;
    for (int i = 0; i < c.n; i++) c.width += c.w[i] + (i ? PIECE_GAP / 2 : 0);
    return c;
}

static Content content(const Out *o, const BuiButton *b) {
    return content_in(o, b->x + INSET, b->y + INSET, b->x + b->w - INSET, b->y + b->h - INSET);
}

/* The content's ink drawn at (dx, dy). */
static void draw_content(Out *o, const Content *c, int dx, int dy) {
    for (int i = 0; i < c->n; i++) {
        for (int y = 0; y < c->h; y++) {
            for (int x = 0; x < c->w[i]; x++) {
                int X = dx + x, Y = dy + y;
                if (ink_at(o->s, c->x[i] + x, c->y + y) && X >= 0 && Y >= 0 && X < o->w && Y < o->h)
                    o->l[Y * o->w + X] = o->s[(c->y + y) * W + c->x[i] + x];
            }
        }
        dx += c->w[i] + PIECE_GAP / 2;
    }
}

/* A steel button of ours (the battle's bevel), the chosen one in the game's teal frame, holding a content; with hit,
 * a tap on it touches the source button's centre. */
static void button(Out *o, Rect r, const BuiButton *src, const Content *c, int hit) {
    r = clip(o, r);
    if (r.w < 6 || r.h < 6) return;
    ui_panel_in(o->l, o->w, (UiRect){r.x, r.y, r.w, r.h}, &UI_BAR);
    if (src->lit) ui_frame_in(o->l, o->w, (UiRect){r.x, r.y, r.w, r.h}, UI_TEAL);
    draw_content(o, c, r.x + (r.w - c->width) / 2, r.y + (r.h - c->h) / 2);
    if (hit) add_hit(o, r, BUI_HIT_TOUCH, src->x + src->w / 2, src->y + src->h / 2, src->lit);
}

/* The acting member's panel (its column, from the last commands shown): shown while a list is open. Compose runs on
 * one thread (the presenting one). */
static int acting_x = 8, acting_slot = -1;

void battle_ui_set_acting(int slot) { acting_slot = slot; }

static int auto_on;

void battle_ui_set_auto(int on) { auto_on = on; }

/* Auto Battle's button (the Steam release and the official Android version have one): AUTO on a low bar (AUTO_H),
 * left aligned, its bottom at bottom (above the party's panels, as on Android; with a list open, under the
 * acting member's panel), framed in teal with yellow letters while it is on. Not top right: the virtual pad's
 * buttons are there. */
static void auto_button(Out *o, int top) {
    const char *label = "AUTO";
    Rect r = {MARGIN, top, ui_text_width(label) + 2 * PAD_X, AUTO_H};
    ui_panel_in(o->l, o->w, (UiRect){r.x, r.y, r.w, r.h}, &UI_BAR);
    if (auto_on) ui_frame_in(o->l, o->w, (UiRect){r.x, r.y, r.w, r.h}, UI_TEAL);
    ui_draw_text_in(o->l, o->w, label, r.x + PAD_X, r.y + (r.h - UI_FONT_H) / 2, auto_on ? UI_YELLOW : UI_WHITE);
    add_hit(o, r, BUI_HIT_AUTO, 0, 0, auto_on);
}

/* A scrolling list's rows: all of them, their pitch, those shown (fixed for a list), the view's height. */
static int list_rows(const BuiList *l) { return (l->count + l->cols - 1) / l->cols; }
static int list_pitch(const BuiList *l) { return l->eh + GAP; }
static int list_shown(const BuiList *l) { (void)l; return BUI_LIST_ROWS; } /* fixed: a tab with fewer leaves room */
static int list_view_h(const BuiList *l) { return list_shown(l) * list_pitch(l) - GAP; }

/* The header or tabs (Combo: three) in a row above the list at gy, from gx, inside the right margin. */
static void labels(Out *o, const BuiButton *const *label, int nl, int gx, int gy) {
    Content lc[3];
    int row_w = -GAP;
    for (int k = 0; k < nl; k++) lc[k] = content(o, label[k]), row_w += SDL_max(lc[k].width + 2 * PAD_X, MIN_BUTTON_W) + GAP;
    for (int k = 0, lx = SDL_min(gx, o->w - MARGIN - row_w); k < nl; k++) {
        Rect r = {lx, gy - GAP - (lc[k].h + 2 * PAD_Y), SDL_max(lc[k].width + 2 * PAD_X, MIN_BUTTON_W), lc[k].h + 2 * PAD_Y};
        button(o, r, label[k], &lc[k], !is_header(label[k])); /* a tab switches; the header only names the command */
        lx += r.w + GAP;
    }
}

/* A scrolling list (BuiList): its rows above Back's left side, a fixed BUI_LIST_ROWS high, each entry the game's own
 * button (a frame of the game's teal on the chosen one); the part of an entry outside the view is cut. Each shown
 * entry is a hit (BUI_HIT_ENTRY). */
static void scroll_list(Out *o, const BuiList *l, const Rect *br, const BuiButton *const *label, int nl) {
    int pitch = list_pitch(l), vh = list_view_h(l), vw = l->cols * (l->ew + GAP) - GAP;
    int vx = br->x - GAP - vw, vy = o->h - MARGIN - vh, off = (int)SDL_floorf(l->offset);
    for (int i = 0; i < l->count; i++) {
        int ex = vx + i % l->cols * (l->ew + GAP), ey = vy + i / l->cols * pitch - off;
        int y0 = SDL_max(ey, vy), y1 = SDL_min(ey + l->eh, vy + vh);
        if (y1 <= y0) continue;
        int ei = l->map ? l->map[i] : i;
        const uint32_t *e = l->px + (size_t)ei * (size_t)(l->ew * l->eh);
        if (!l->have[ei]) ui_panel_in(o->l, o->w, (UiRect){ex, y0, l->ew, y1 - y0}, &UI_BAR); /* not drawn yet */
        for (int y = y0; y < y1 && y < o->h; y++) {
            for (int x = 0; x < l->ew && ex + x < o->w; x++) {
                int fx = x < 2 || x >= l->ew - 2 || y - ey < 2 || ey + l->eh - y <= 2; /* the chosen one's frame */
                uint32_t p = i == l->lit && fx ? UI_TEAL : l->have[ei] ? e[(y - ey) * l->ew + x] : 0;
                if (p) o->l[y * o->w + ex + x] = p;
            }
        }
        add_hit(o, (Rect){ex, y0, l->ew, y1 - y0}, BUI_HIT_ENTRY, i, 0, i == l->lit);
    }
    labels(o, label, nl, vx, vy);
}

/* A list or the targets: a grid along the bottom, in the game's columns, Back at its right end, the scroll arrows
 * above Back, the targets' header (or the tech list's tab) above the grid; with l, that list scrolling instead. */
static void list(Out *o, const BuiButton *b, int n, const BuiButton *back, const BuiList *l) {
    Rect br = {o->w - MARGIN - (back ? back->w : 28), o->h - MARGIN - (back ? back->h : 24), back ? back->w : 28,
               back ? back->h : 24};
    if (back) copy_rect(o, back->x, back->y, back->w, back->h, br.x, br.y);
    else ui_panel_in(o->l, o->w, (UiRect){br.x, br.y, br.w, br.h}, &UI_BAR);
    add_hit(o, br, BUI_HIT_BACK, 0, 0, 0);
    const BuiButton *cell[16], *label[3];
    Content cc[16];
    int col[16], row[16], nc = 0, nl = 0, ncard = 0, cols = 1, rows = 0, cw = MIN_BUTTON_W, ch = MIN_COMMAND_H, last_y = -100;
    for (int i = 0; i < n; i++) {
        const BuiButton *x = &b[i];
        if (x->arrow || x->y < 28 || x->y >= 160) continue;
        if (is_header(x) || (x->h < 30 && x->w <= 90 && x->y < 60)) { /* the header, or the tabs (Combo: three) */
            if (nl < 3) label[nl++] = x;
            continue;
        }
        if (is_card(x) && nc < 16) { /* the party's cards: their names in a row, in the game's order */
            cell[nc] = x, cc[nc] = content_in(o, x->x + INSET, x->y + x->h * 3 / 4 - INSET, x->x + x->w - INSET, x->y + x->h - INSET);
            col[nc] = ncard++, row[nc] = 0, rows = 1, cols = SDL_max(cols, ncard);
            cw = SDL_max(cw, cc[nc].width + 2 * PAD_X), ch = SDL_max(ch, cc[nc].h + 2 * PAD_Y);
            nc++;
            continue;
        }
        if (x->w < 90 || x->empty || nc == 16) continue;
        if (x->y - last_y > 6) rows++, last_y = x->y;
        cell[nc] = x, cc[nc] = content(o, x), col[nc] = x->x >= W / 2, row[nc] = rows - 1;
        cols = SDL_max(cols, col[nc] + 1);
        cw = SDL_max(cw, cc[nc].width + 2 * PAD_X), ch = SDL_max(ch, cc[nc].h + 2 * PAD_Y);
        nc++;
    }
    if (l && l->count > 0) {
        scroll_list(o, l, &br, label, nl);
        return;
    }
    int gx = br.x - GAP - cols * (cw + GAP) + GAP, gy = o->h - MARGIN - rows * (ch + GAP) + GAP;
    for (int k = 0; k < nc; k++) button(o, (Rect){gx + col[k] * (cw + GAP), gy + row[k] * (ch + GAP), cw, ch}, cell[k], &cc[k], 1);
    labels(o, label, nl, gx, gy);
    int ay = br.y - GAP, first_row = nc ? cell[0]->y : 96;
    for (int i = n - 1; i >= 0; i--) {
        if (!b[i].arrow) continue;
        Content ac = content_in(o, b[i].x, b[i].y, b[i].x + b[i].w, b[i].y + b[i].h);
        Rect r = {br.x, ay - (ac.h + 2 * PAD_Y), br.w, ac.h + 2 * PAD_Y};
        BuiButton src = b[i];
        src.lit = 0;
        int had = o->n;
        button(o, r, &src, &ac, 1);
        if (o->n > had) o->hits[had].arrow = (char)(b[i].y < first_row ? -1 : 1); /* above the rows: up */
        ay = r.y - GAP;
    }
}

/* ---- scrolling lists ---- */

int battle_ui_entries(const uint32_t *bottom, BuiState *s, BuiButton *out, int max, int *down, int *up) {
    BuiButton b[MAX_BUTTONS];
    int n = battle_ui_buttons(bottom, b, MAX_BUTTONS), k = 0, first_y = -1;
    *down = *up = 0;
    *s = state_of(b, n);
    if (*s != BUI_TECHS && *s != BUI_ITEMS) return 0;
    for (int i = 0; i < n && k < max; i++) { /* from the top, then left to right (battle_ui_buttons' order) */
        if (*s == BUI_TECHS ? !is_row(&b[i]) : !is_cell(&b[i])) continue;
        if (first_y < 0) first_y = b[i].y;
        out[k++] = b[i];
    }
    for (int i = 0; i < n && k; i++)
        if (b[i].arrow) *(b[i].y < first_y ? up : down) = 1;
    return k;
}

float battle_ui_list_max(const BuiList *l) { return (float)(SDL_max(list_rows(l) - list_shown(l), 0) * list_pitch(l)); }

float battle_ui_list_reveal(const BuiList *l, int i, float offset) {
    float top = (float)(i / l->cols * list_pitch(l)), bottom = top + (float)l->eh;
    if (top < offset) offset = top;
    if (bottom > offset + (float)list_view_h(l)) offset = bottom - (float)list_view_h(l);
    return SDL_clamp(offset, 0.0f, battle_ui_list_max(l));
}

/* A fling slows to 1/e every FLING_MS; under STOP_SPEED rows per ms it stops. The speed is the finger's over its
 * last few updates (each update's weighs half). */
#define FLING_MS 325.0f
#define STOP_SPEED 0.02f

int battle_ui_scroll(BuiScroll *s, float *offset, float max, int down, float ly, uint64_t ms) {
    float dt = s->t && ms > s->t ? (float)(ms - s->t) : 0.0f;
    if (down && !s->down) { /* a press: it stops a fling */
        s->down = 1, s->dragging = 0, s->y = ly, s->vel = 0;
        s->t = ms;
        return 0;
    }
    s->t = ms;
    if (down) {
        float moved = s->y - ly; /* up: later entries */
        if (!s->dragging && SDL_fabsf(moved) < BUI_DRAG_START) return 0;
        if (!s->dragging) moved = moved > 0 ? moved - BUI_DRAG_START : moved + BUI_DRAG_START; /* no jump */
        s->dragging = 1;
        if (dt > 0) s->vel = 0.5f * s->vel + 0.5f * moved / dt;
        *offset = SDL_clamp(*offset + moved, 0.0f, max);
        s->y = ly;
        return 1;
    }
    if (s->down) { /* let go: a drag flings on at its speed */
        s->down = 0;
        if (!s->dragging) s->vel = 0;
        s->dragging = 0;
        return 0;
    }
    if (s->vel != 0 && dt > 0) {
        *offset += s->vel * dt;
        s->vel *= SDL_expf(-dt / FLING_MS);
        if (*offset <= 0 || *offset >= max || SDL_fabsf(s->vel) < STOP_SPEED) s->vel = 0;
        *offset = SDL_clamp(*offset, 0.0f, max);
    }
    return 0;
}

void battle_ui_size(int cw, int ch, int zoom_ui, int *w, int *h) {
    *w = zoom_ui ? (cw * H + ch / 2) / ch : cw; /* rounded: 4:3 zoomed out the most is 255.5 */
    *h = zoom_ui ? H : ch;
    if (*w < W) *w = W;
    if (*h < H) *h = H;
}

int battle_ui_compose(uint32_t *layer, int w, int h, const uint32_t *bottom, const BuiList *l, BuiHit *hits, int max_hits,
                      BuiState *state) {
    for (int i = 0; i < w * h; i++) layer[i] = 0;
    /* While a list is gathered (battle_list.c) the game's chosen entry walks the list, and its tabs light with it
     * (Dual Tech, say): the layer is composed from the bottom screen as it was when the gathering began. */
    static uint32_t frozen[W * H];
    static int have_frozen;
    if (l && l->busy) {
        if (!have_frozen) memcpy(frozen, bottom, sizeof frozen), have_frozen = 1;
        bottom = frozen;
    } else {
        have_frozen = 0;
    }
    BuiButton b[MAX_BUTTONS];
    int n = battle_ui_buttons(bottom, b, MAX_BUTTONS);
    BuiState st = state_of(b, n);
    if (state) *state = st;
    if (st == BUI_NONE) return 0;
    Out o = {layer, w, h, bottom, hits, 0, max_hits};
    const BuiButton *run = NULL, *back = NULL, *help = NULL;
    for (int i = 0; i < n; i++) {
        if (b[i].y < 150) continue;
        if (b[i].x < 32) run = &b[i];
        else if (b[i].x >= 220) back = &b[i];
        else help = &b[i];
    }
    /* Run (the game's L+R icon, held) top left; the help bar beside it, while it says something. */
    Rect rr = {MARGIN, MARGIN, run ? run->w : 28, run ? run->h : 24};
    if (run) copy_rect(&o, run->x, run->y, run->w, run->h, rr.x, rr.y);
    else ui_panel_in(layer, w, (UiRect){rr.x, rr.y, rr.w, rr.h}, &UI_BAR);
    add_hit(&o, rr, BUI_HIT_RUN, 0, 0, 0);
    int says = 0; /* white letters on the help bar */
    for (int y = help ? help->y + INSET : H; y < (help ? help->y + help->h - INSET : 0); y++)
        for (int x = help->x + INSET; x < help->x + help->w - INSET; x++) says += white(bottom[y * W + x]);
    if (says >= 8 && !(l && l->busy)) copy_rect(&o, help->x, help->y, help->w, help->h, rr.x + rr.w + GAP, MARGIN);
    /* The party panels (portrait, HP, MP, ATB: rows 0-30). */
    int panels[3], np = 0;
    for (int i = 0; i < n && np < 3; i++)
        if (b[i].y < 10 && b[i].w >= 60 && b[i].w <= 90) panels[np++] = i;
    if (st == BUI_IDLE || st == BUI_COMMANDS) { /* stacked bottom left, the first on top */
        for (int k = 0; k < np; k++) {
            const BuiButton *p = &b[panels[k]];
            Rect r = {MARGIN, h - MARGIN - (np - k) * (PANEL_H + GAP) + GAP, p->w, PANEL_H};
            copy_rect(&o, p->x, 0, p->w, PANEL_H, r.x, r.y);
            /* a ready member's card (its column of commands under it, bright or dimmed): commands that member */
            const BuiButton *top = NULL;
            for (int i = 0; st == BUI_COMMANDS && i < n; i++)
                if (is_command(&b[i]) && abs(b[i].x - p->x) <= 20 && (!top || b[i].y < top->y)) top = &b[i];
            if (top && !top->lit) add_hit(&o, r, BUI_HIT_SWITCH, top->x + top->w / 2, top->y + top->h / 2, 0);
        }
        auto_button(&o, h - MARGIN - np * (PANEL_H + GAP) - AUTO_H);
    } else { /* a list open: the acting member's panel under Run */
        for (int k = 0; k < np; k++) {
            const BuiButton *p = &b[panels[k]];
            int slot = l && l->slot >= 0 ? l->slot : acting_slot; /* the game's, else the last commands' column */
            if (np > 1 && (slot >= 0 ? k != slot : abs(p->x - acting_x) > 20)) continue;
            copy_rect(&o, p->x, 0, p->w, PANEL_H, MARGIN, rr.y + rr.h + GAP);
            break;
        }
        auto_button(&o, rr.y + rr.h + GAP + (np ? PANEL_H + GAP : 0));
    }
    if (st == BUI_COMMANDS) { /* each ready member's column (white letters; the others' are grey), side by side in
                                * the bottom-right corner in the game's order */
        enum { MAX_CMD = 12 };
        const BuiButton *c[MAX_CMD];
        Content cc[MAX_CMD];
        int nc = 0, bw = MIN_BUTTON_W, bh = MIN_COMMAND_H, colx[3], ncol = 0, col[MAX_CMD], row[MAX_CMD], rows = 0, used[3] = {0};
        for (int i = 0; i < n && nc < MAX_CMD; i++) {
            if (!is_command(&b[i]) || white_count(o.s, &b[i]) < 8) continue;
            int k = 0;
            while (k < ncol && abs(colx[k] - b[i].x) > 20) k++;
            if (k == ncol) {
                if (ncol == 3) continue;
                colx[ncol++] = b[i].x;
            }
            c[nc] = &b[i], cc[nc] = content(&o, &b[i]), col[nc] = k, row[nc] = used[k]++;
            rows = SDL_max(rows, used[k]);
            bw = SDL_max(bw, cc[nc].width + 2 * PAD_X), bh = SDL_max(bh, cc[nc].h + 2 * PAD_Y);
            if (b[i].lit || nc == 0) acting_x = b[i].x; /* the chosen command's member opens the list */
            nc++;
        }
        int lit_col = -1; /* the member being commanded: its chosen command's column */
        for (int k = 0; k < nc; k++) if (c[k]->lit) lit_col = col[k];
        for (int k = 0; k < nc; k++) {
            int x = w - MARGIN - (ncol - col[k]) * (bw + GAP) + GAP, y = h - MARGIN - (rows - row[k]) * (bh + GAP) + GAP, had = o.n;
            button(&o, (Rect){x, y, bw, bh}, c[k], &cc[k], 1);
            if (o.n > had && col[k] == lit_col) o.hits[had].action = BUI_HIT_COMMAND, o.hits[had].bx = (short)row[k], o.hits[had].by = 0;
        }
    } else if (st != BUI_IDLE) {
        list(&o, b, n, back, l && (st == BUI_TECHS || st == BUI_ITEMS) ? l : NULL);
    }
    return o.n;
}
