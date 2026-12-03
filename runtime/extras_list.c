/* The Extras pages' lists as phone lists: shown on one screen (single_screen.c), each scrolls whole under the
 * finger, drawn from the game's own data, the way game_list.c draws a shop's.
 *
 * The Theater (ov009): ten movies, five shown on the bottom screen as bands of 28 rows from row 14 (x 16-207: the
 * number's cell, x 16-47, and the title's button, x 48-207, each 24 rows tall between gaps of 2), the chosen one
 * framed in colour, its letters yellow. Row i is movie order[i] (ov009 0x021410ac); its title is string 30 + that
 * in ex_illust.msg (msg/big, msg/small), its number i + 1 in three digits; a movie not yet seen (main 0x0202dc0c: a bit by movie at
 * 0x02072088 + 0x2486) reads "???" on a darker button. The scene keeps the chosen movie (u16 at +0x1ed0, twice) and
 * the count (+0x19cc); its list's widget (*(+0x19c8)) the chosen one's row among those shown (+0x578).
 *
 * Drawn as the game draws them: the number and title in the font and colours of the game's own rows, matched once
 * where the game shows them (the big or the small folder's font, the number's place in its cell, the title's
 * centre), over the steel of the rows shown (at each pixel, a row's whose letters do not cover it): plain, the
 * chosen one's (with its frame) and a locked one's, each kept from a row the game shows in that state. A tapped
 * movie is made the chosen one (its place written, the rows drawn by the game's own routine, ov009 0x021271d4) and
 * touched there, as a finger chooses it; a tap on the chosen one touches it (the game plays it).
 *
 * The Art Gallery (ov009) lists its thirty illustrations the same way, in the same scene layout: row i is
 * illustration i, its title string i in ex_illust.msg, open by a bit at 0x02072088 + 0x2488 (main 0x0202dcb0); its
 * rows are drawn from the chosen one by ov009 0x021292c4 (which also has the chosen one's picture shown). Its list is
 * drawn narrow, for the picture beside it: the titles' buttons alone (no number), the middle of each left out as far
 * as the longest title allows.
 *
 * The Music Box (ov009) likewise: row i is track i, its title string i in bgm.msg, open by a bit at 0x02072088 +
 * 0x248c (main 0x0202ddd4); its rows drawn by ov009 0x0212bf78. While a track plays its list widget is off (u16 at
 * +0x19f2 0): the game shows the rows dimmed and the playing one (the chosen one) lit without a frame, two more
 * states kept as the others.
 *
 * Game thread: the compose (ss_compose) and the scene's input (rt_ct_theater_input). Main thread: the finger, through
 * game_list.c. */
#include "extras_list.h"

#include <string.h>

#include <SDL3/SDL.h>

#include "dispatch.h"
#include "game_list.h"
#include "recomp.h"
#include "rt.h"

#define TH_ORDER 0x021410acu     /* ov009: u32 by row, the movie */
#define TH_COUNT 0x19ccu         /* the scene's: u16, the movies listed */
#define TH_CUR 0x1ed0u           /* u16 (twice): the chosen one */
#define TH_LIST 0x19c8u          /* its list widget: +0x578 u16 the chosen one's row among those shown */
#define TH_TITLE 30              /* ex_illust.msg: the first movie's title */
#define EXTRAS_SEEN GAME_ADDR(0x0207450eu, 0x0207452eu) /* bits by movie (main 0x0202dc0c: 0x02072088 + 0x2486) */
#define ART_SEEN (EXTRAS_SEEN + 2u)                     /* bits by illustration (main 0x0202dcb0: + 0x2488) */
#define MUSIC_SEEN (EXTRAS_SEEN + 6u)                   /* bits by track (main 0x0202ddd4: + 0x248c) */
#define LIST_ON 0x19f2u /* u16: the list widget on (0 while the Music Box plays a track: the rows dimmed) */

enum { SHOWN = 5, FIRST_Y = 14, NUM_W = 32, TITLE_W = XL_W - NUM_W, MAX_ROWS = 128, STATES = 5 };
enum { PLAIN, CHOSEN, LOCKED, DIMMED, LIT }; /* the last two: the Music Box's rows while a track plays */

typedef struct Page {
    int kind; /* XL_THEATER.. */
    const char *msg;
    int count, cur, top, off; /* off: the list widget switched off */
    int string[MAX_ROWS];
    uint8_t open[MAX_ROWS];
} Page;

static struct {
    GameList l; /* the geometry and the finger (game_list.c) */
    Page p;
    int on, fs, tfs, ny, nx, ty, tcx2, found; /* found: the fonts and places, from rows the game shows */
    int cut;                                  /* columns left out of the middle of the titles' buttons */
    int have[STATES];                         /* the steel and colours of rows in that state, kept */
    uint32_t steel[STATES][XL_W * GL_PITCH];
    uint32_t colour[STATES][4];
} X = {.l = {.bx = XL_X, .bw = XL_W, .first_y = FIRST_Y, .shown = SHOWN}};

static int bit(uint32_t bits, int i, int n) { return i >= 0 && i < n && (rt_r8(bits + (uint32_t)(i >> 3)) >> (i & 7) & 1); }

/* Glyphs g into the band-sized mask from (x, y), within columns x0..x0 + w - 1 of the band. */
static void put_in(const Page *p, int fs, const int *g, int n, int x, int y, int x0, int w, uint8_t *mask) {
    static uint8_t t[XL_W * GL_PITCH];
    memset(t, 0, (size_t)w * GL_PITCH);
    gl_text_put(p->msg, fs, g, n, x, y, t, w, GL_PITCH);
    for (int r = 0; r < GL_PITCH; r++)
        for (int c = 0; c < w; c++)
            if (t[r * w + c]) mask[r * XL_W + x0 + c] = t[r * w + c];
}

/* Row i's number and title (or "???") as pixel values into a band-sized mask, at the places given: the number from
 * (nx, ny) in its cell, the title centred on half-column tcx2 of its button from row ty (an odd tcx2: an odd width's
 * spare column to the left; the pages round apart). */
static void row_mask(const Page *p, int i, int fs, int tfs, int nx, int ny, int ty, int tcx2, uint8_t *mask) {
    int g[48], n;
    char num[8];
    memset(mask, 0, XL_W * GL_PITCH);
    SDL_snprintf(num, sizeof num, "%03d", i + 1);
    if ((n = gl_text_number(p->msg, fs, num, g)) > 0) put_in(p, fs, g, n, nx, ny, 0, NUM_W, mask);
    n = p->open[i] ? gl_text_glyphs(p->msg, tfs, p->string[i], g) : gl_text_number(p->msg, tfs, "???", g);
    if (n > 0) put_in(p, tfs, g, n, (tcx2 - gl_text_width(p->msg, tfs, g, n)) >> 1, ty, NUM_W, XL_W - NUM_W, mask);
}

static const uint32_t *band(const uint32_t *bottom, int k) { return &bottom[(FIRST_Y + k * GL_PITCH) * 256 + XL_X]; }

static int state_of(const Page *p, int i) {
    if (p->off) return i == p->cur ? LIT : DIMMED;
    return i == p->cur ? CHOSEN : p->open[i] ? PLAIN : LOCKED;
}

/* How many of the masked pixels the rows given show in one colour per value, of total (want: found as it goes). */
static int agreement(const uint32_t *bottom, uint8_t (*masks)[XL_W * GL_PITCH], const int *rows, int nrows,
                     uint32_t (*want)[4], const int *state, int region_x0, int region_x1, int *total) {
    int same = 0;
    *total = 0;
    for (int k = 0; k < nrows; k++) {
        const uint32_t *s = band(bottom, rows[k]);
        for (int y = 0; y < GL_PITCH; y++)
            for (int x = region_x0; x < region_x1; x++) {
                int v = masks[k][y * XL_W + x];
                if (!v) continue;
                uint32_t px = s[y * 256 + x];
                uint32_t *w = &want[state[k]][v];
                if (!*w) *w = px;
                (*total)++, same += px == *w;
            }
    }
    return same;
}

/* The font and places of the number and title, matched on the rows the game shows (top.. on the bottom screen). */
static int match(const uint32_t *bottom) {
    static uint8_t masks[SHOWN][XL_W * GL_PITCH];
    int rows[SHOWN], state[SHOWN], n = 0;
    for (int k = 0; k < SHOWN && X.p.top + k < X.p.count; k++) rows[n] = k, state[n] = state_of(&X.p, X.p.top + k), n++;
    int best = 0;
    for (int fs = 0; fs < 2; fs++) {
        int h = gl_text_height(X.p.msg, fs);
        if (!h) continue;
        for (int ny = GL_GAP; ny + h <= GL_GAP + GL_BUTTON_H; ny++)
            for (int nx = 0; nx < NUM_W - 8; nx++) {
                uint32_t want[STATES][4] = {{0}};
                for (int k = 0; k < n; k++) row_mask(&X.p, X.p.top + rows[k], fs, fs, nx, ny, -100, 0, masks[k]);
                int total, same = agreement(bottom, masks, rows, n, want, state, 0, NUM_W, &total);
                if (total < 30 || same * 100 < total * 97 || same <= best) continue;
                best = same, X.fs = fs, X.nx = nx, X.ny = ny;
            }
    }
    if (!best) return 0;
    int tbest = 0; /* the title in either font (the Art Gallery's: not the number's) */
    for (int tfs = 0; tfs < 2; tfs++) {
        int h = gl_text_height(X.p.msg, tfs);
        if (!h) continue;
        for (int ty = GL_GAP; ty + h <= GL_GAP + GL_BUTTON_H; ty++)
            for (int tcx = TITLE_W - 16; tcx <= TITLE_W + 16; tcx++) {
                uint32_t want[STATES][4] = {{0}};
                for (int k = 0; k < n; k++) row_mask(&X.p, X.p.top + rows[k], X.fs, tfs, -100, 0, ty, tcx, masks[k]);
                int total, same = agreement(bottom, masks, rows, n, want, state, NUM_W, XL_W, &total);
                if (total < 30 || same * 100 < total * 97 || same <= tbest) continue;
                tbest = same, X.tfs = tfs, X.ty = ty, X.tcx2 = tcx;
            }
    }
    return X.found = tbest > 0;
}

/* The steel and colours of each state the rows shown are in, kept anew each frame (the chosen one's frame glows, and
 * the page fades in). */
static void keep_states(const uint32_t *bottom) {
    for (int s = 0; s < STATES; s++) {
        int rows[SHOWN], n = 0;
        for (int k = 0; k < SHOWN && X.p.top + k < X.p.count; k++)
            if (state_of(&X.p, X.p.top + k) == s) rows[n++] = k;
        if (!n) continue;
        uint32_t want[STATES][4] = {{0}};
        int state[SHOWN] = {0}, total;
        static uint8_t masks[SHOWN][XL_W * GL_PITCH];
        for (int k = 0; k < n; k++) row_mask(&X.p, X.p.top + rows[k], X.fs, X.tfs, X.nx, X.ny, X.ty, X.tcx2, masks[k]);
        int same = agreement(bottom, masks, rows, n, want, state, 0, XL_W, &total);
        if (!total || same * 100 < total * 95) continue; /* not as matched (the game drawing it anew) */
        memcpy(X.colour[s], want[0], sizeof X.colour[s]);
        for (int y = 0; y < GL_PITCH; y++)
            for (int x = 0; x < XL_W; x++) {
                int got = 0;
                for (int k = 0; k < n && !got; k++)
                    if (!masks[k][y * XL_W + x]) X.steel[s][y * XL_W + x] = band(bottom, rows[k])[y * 256 + x], got = 1;
                if (!got) /* letters on every row there: the plain steel, else the pixel beside */
                    X.steel[s][y * XL_W + x] = s != PLAIN && X.have[PLAIN] ? X.steel[PLAIN][y * XL_W + x]
                                               : x ? X.steel[s][y * XL_W + x - 1] : 0;
            }
        X.have[s] = 1;
    }
}

static int saturated(uint32_t p) {
    int r = p & 0xFF, g = p >> 8 & 0xFF, b = p >> 16 & 0xFF;
    return SDL_max(r, SDL_max(g, b)) - SDL_min(r, SDL_min(g, b)) >= 60;
}

/* The game shows its rows as read: the chosen one framed in colour (its left edge), the others not; none framed
 * while a track plays. */
static int rows_as_read(const uint32_t *bottom) {
    for (int k = 0; k < SHOWN && X.p.top + k < X.p.count; k++)
        if (saturated(band(bottom, k)[(GL_GAP + GL_BUTTON_H / 2) * 256]) != (!X.p.off && X.p.top + k == X.p.cur))
            return 0;
    return 1;
}

static void publish(void) { gl_publish(&X.l, X.on, X.p.top, X.p.cur); }

void xl_leave(void) {
    if (!X.on) return;
    X.on = 0;
    publish();
}

/* The page's rows (the pages' scenes keep them alike). */
static int read_page(int kind, uint32_t obj, Page *p) {
    int count = (int)rt_r16(obj + TH_COUNT), cur = (int)rt_r16(obj + TH_CUR);
    uint32_t list = rt_r32(obj + TH_LIST);
    if (count <= 0 || count > MAX_ROWS || cur >= count || list >> 24 != 0x02) return 0;
    int row = (int)rt_r16(list + 0x578);
    if (row < 0 || row >= SHOWN || row > cur) return 0;
    p->kind = kind, p->msg = kind == XL_MUSIC ? "bgm.msg" : "ex_illust.msg";
    p->count = count, p->cur = cur, p->top = cur - row;
    p->off = rt_r16(obj + LIST_ON) == 0;
    for (int i = 0; i < count; i++)
        if (kind == XL_THEATER) {
            int movie = (int)rt_r32(TH_ORDER + 4u * (uint32_t)i);
            p->string[i] = TH_TITLE + movie, p->open[i] = (uint8_t)bit(EXTRAS_SEEN, movie, 16);
        } else
            p->string[i] = i, p->open[i] = (uint8_t)bit(kind == XL_MUSIC ? MUSIC_SEEN : ART_SEEN, i, 72);
    return 1;
}

/* The columns to leave out of the titles' buttons: as many as the longest title leaves free (4 each side), even. */
static int cut_for(const Page *p) {
    if (p->kind != XL_GALLERY) return 0;
    int g[48], wmax = 0;
    for (int i = 0; i < p->count; i++) {
        int n = p->open[i] ? gl_text_glyphs(p->msg, X.tfs, p->string[i], g) : gl_text_number(p->msg, X.tfs, "???", g);
        if (n > 0) wmax = SDL_max(wmax, gl_text_width(p->msg, X.tfs, g, n));
    }
    return SDL_clamp(TITLE_W - 8 - wmax, 0, XL_MAX_CUT) & ~1;
}

int xl_frame(int kind, uint32_t obj, const uint32_t *bottom, int x0, int y0, int y1) {
    Page p;
    if (!read_page(kind, obj, &p)) {
        xl_leave();
        return 0;
    }
    if (X.p.kind != p.kind || X.p.msg != p.msg) X.found = 0, memset(X.have, 0, sizeof X.have);
    X.p = p, X.l.count = p.count, X.l.mx = x0, X.l.my0 = y0, X.l.my1 = y1;
    int read = rows_as_read(bottom);
    if (!X.found && (!read || !match(bottom))) {
        xl_leave();
        return 0;
    }
    if (!X.on && X.found) X.cut = cut_for(&X.p);
    if (read) keep_states(bottom);
    X.on = X.have[PLAIN];
    publish();
    return X.on;
}

/* The first column drawn: the number's cell left out on a page with a picture. */
static int first_col(void) { return X.p.kind == XL_GALLERY ? NUM_W : 0; }

int xl_width(void) { return XL_W - X.cut - first_col(); }

void xl_draw(uint32_t *main) {
    if (!X.on) return;
    static uint8_t mask[XL_W * GL_PITCH];
    int off = gl_offset(&X.l), mi = -1;
    for (int y = X.l.my0; y < X.l.my1; y++) {
        int c = y - X.l.my0 + off, i = c / GL_PITCH, r = c % GL_PITCH;
        if (i >= X.p.count) continue;
        if (i != mi) row_mask(&X.p, i, X.fs, X.tfs, X.nx, X.ny, X.ty, X.tcx2, mask), mi = i;
        int s = state_of(&X.p, i);
        if (!X.have[s]) s = PLAIN;
        uint32_t *d = &main[y * 256 + X.l.mx];
        const uint32_t *st = &X.steel[s][r * XL_W];
        const uint8_t *m = &mask[r * XL_W];
        /* the number's cell and the button's left part as they are, its right part moved left by the cut; the title
         * (centred on the whole button) by half the cut */
        int left = NUM_W + (TITLE_W - X.cut) / 2, c0 = first_col(), w = XL_W - X.cut;
        for (int x = c0; x < w; x++) {
            int sx = x < left ? x : x + X.cut, mx = x < NUM_W ? x : x + X.cut / 2;
            d[x - c0] = m[mx] ? X.colour[s][m[mx]] : st[sx];
        }
    }
}

/* A page's frame (r0: its scene's base + 4): a row tapped outside the five shown is made the chosen one first (its
 * place written, the rows drawn by the game's routine rows_draw), then touched there by main.c, as a finger chooses
 * it. */
static void page_input(CPU *cpu, uint32_t rows_draw, uint32_t frame) {
    uint32_t base = R[0], obj = base - 4;
    int i = X.on ? gl_take_pick() : -1;
    if (X.p.off) i = -1; /* the list is the game's to leave alone then */
    uint32_t list = rt_r32(obj + TH_LIST);
    if (i >= 0 && i < X.p.count && list >> 24 == 0x02) {
        int cur = (int)rt_r16(obj + TH_CUR), row = (int)rt_r16(list + 0x578), top = cur - row;
        int t = SDL_clamp(top, i - SHOWN + 1, i);
        if (t != top) { /* its place written: chosen the row nearest, the rows drawn from it */
            int c = SDL_clamp(cur, t, t + SHOWN - 1);
            rt_w16(obj + TH_CUR, (uint16_t)c), rt_w16(obj + TH_CUR + 2, (uint16_t)c);
            rt_w16(list + 0x578, (uint16_t)(c - t));
            rt_call_game(cpu, rows_draw, base, 0, 0);
            R[0] = base;
        }
        gl_touch_row(i - t);
    }
    rt_call_wrapped(cpu, "ov009", frame);
}

/* ov009 0x02125bc8, the Theater's frame; its rows drawn by ov009 0x021271d4. */
RT_API void rt_ct_theater_input(CPU *cpu);
void rt_ct_theater_input(CPU *cpu) { page_input(cpu, 0x021271d4u, 0x02125bc8u); }

/* ov009 0x02127c20, the Art Gallery's frame; its rows drawn by ov009 0x021292c4. */
RT_API void rt_ct_gallery_input(CPU *cpu);
void rt_ct_gallery_input(CPU *cpu) { page_input(cpu, 0x021292c4u, 0x02127c20u); }

/* ov009 0x02129d34, the Music Box's frame; its rows drawn by ov009 0x0212bf78. */
RT_API void rt_ct_music_input(CPU *cpu);
void rt_ct_music_input(CPU *cpu) { page_input(cpu, 0x0212bf78u, 0x02129d34u); }
