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
 * The Dojo (ov009) likewise, with its own geometry: four rows shown, bands from row 38. Row i is tech i, its title
 * string i + 1 in tech.msg, centred right of the faces of those who use it: a byte by tech at +0x4644 (main's tech
 * table made into bits by ov009 0x0212fd7c), a bit by character, their faces in its order in 16-column cells from
 * column 56 (ov009 0x0212f7e4); none (0): the tech not learned, "???". Each character's face is kept from a row the
 * game shows. Its rows are drawn by ov009 0x0212fbcc.
 *
 * The Item Encyclopedia (ov009) likewise, in the Dojo's geometry: row i is the item at +0x4134 + 4i (a u16: its kind
 * above bit 12, its number below; 0xfff: not yet found, "???"), its name string names[kind] + number in item.msg
 * (msg/small: sfc_item.msg; names: u16 by kind at ov009 0x0214180a), left-aligned right of its icon (a 16-column cell
 * from column 56). The icon is the game's choice (ov009 0x021339e8, 0x02133bcc): by kind from ov009 0x0214188e (10
 * bytes a kind: +4 locked, +6 found), a weapon's by who equips it (main 0x020403ec; a locked weapon's item from the
 * table main 0x0204018c gives), made once for the page by the scene's input; each icon is kept from a row the game
 * shows, as the Dojo's faces. Its rows are drawn by ov009 0x02133f8c.
 *
 * The Ending Log (ov009) likewise, in the Dojo's geometry: row i is ending i, its title string i + 0x1a in
 * ex_ending.msg, seen by a bit at 0x02072088 + 0x24d0 (main 0x0202dfc0); its rows drawn by ov009 0x021376c4.
 *
 * The Treasure Atlas (ov009) lists an era's maps in a page of its own (the scene's +0x19c8: its open page; the maps'
 * one's vtable 0x02155054): its buttons whole (no number), the titles centred on them, four shown from row 38. Its
 * count at +0xc, the chosen one at +0x510, its list widget at *(+8); row i's title string u16 *(+0x51c)[2i] in
 * map.msg. Its rows are drawn by ov009 0x0213a210, its frame ov009 0x021395dc (r0: the page).
 *
 * The menu's Bestiary (ov018) lists its monsters in the same scene layout (count, chosen one, list widget as above), four
 * shown from row 38: row i is the record at +0x79d2 + 20i (u16 the monster, +4 u16 its seen bit at 0x02072088 +
 * 0x24d3, main 0x0202e4f8), its name string the monster in ex_mon.msg, a boss's (from the u16 at +0x79c2 on) from
 * string 0xa0, with a "!" mark (a sprite, ov018 0x0219dfc8). Its frame is ov018 0x0219c858 (r0: the scene), its rows
 * drawn by ov018 0x0219dd68. On one screen its cards are drawn apart (beast_row): the panel's width, the mark a badge
 * at the right end, a long name on two lines.
 *
 * Game thread: the compose (ss_compose) and the scene's input (rt_ct_theater_input). Main thread: the finger, through
 * game_list.c. */
#include "extras_list.h"

#include <string.h>

#include <SDL3/SDL.h>

#include "dispatch.h"
#include "game_list.h"
#include "gfx_font.h"
#include "recomp.h"
#include "rt.h"
#include "single_screen.h"
#include "ui_text.h"

#define TH_ORDER 0x021410acu     /* ov009: u32 by row, the movie */
#define TH_COUNT 0x19ccu         /* the scene's: u16, the movies listed */
#define TH_CUR 0x1ed0u           /* u16 (twice): the chosen one */
#define TH_LIST 0x19c8u          /* its list widget: +0x578 u16 the chosen one's row among those shown */
#define TH_TITLE 30              /* ex_illust.msg: the first movie's title */
#define EXTRAS_SEEN GAME_ADDR(0x0207450eu, 0x0207452eu) /* bits by movie (main 0x0202dc0c: 0x02072088 + 0x2486) */
#define ART_SEEN (EXTRAS_SEEN + 2u)                     /* bits by illustration (main 0x0202dcb0: + 0x2488) */
#define MUSIC_SEEN (EXTRAS_SEEN + 6u)                   /* bits by track (main 0x0202ddd4: + 0x248c) */
#define ENDINGS_SEEN (EXTRAS_SEEN + 0x4au)              /* bits by ending (main 0x0202dfc0: + 0x24d0) */
#define ENDING_TITLE 0x1a                               /* ex_ending.msg: the first ending's title */
#define ATLAS_MAPS 0x02155054u /* the Treasure Atlas's maps page: vtable */
#define ATLAS_COUNT 0xcu       /* its u16s: the maps */
#define ATLAS_CUR 0x510u       /* the chosen one */
#define ATLAS_LIST 8u          /* *: its list widget */
#define ATLAS_TITLES 0x51cu    /* *: u16 by map (+4 each), its title in map.msg */
#define DOJO_USERS 0x4644u /* the Dojo's: a byte by tech, a bit by character who uses it */
#define LIST_ON 0x19f2u /* u16: the list widget on (0 while the Music Box plays a track: the rows dimmed) */
#define ITEM_IDS 0x4134u         /* the Item Encyclopedia's: u16 by row (+4 each), the item */
#define ITEM_NAMES 0x0214180au   /* ov009: u16 by kind, its first name in item.msg */
#define ITEM_KINDS 0x0214188eu   /* ov009: 10 bytes by kind (u16 kind, +4 its locked icon, +6 its icon) */
#define CAN_EQUIP GAME_ADDR(0x020403ecu, 0x0204041cu)      /* (character, item): 1 if they equip it */
#define LOCKED_WEAPONS GAME_ADDR(0x0204018cu, 0x020401bcu) /* (0): u16 by weapon, the item a locked row stands for */
#define BEAST_RECORDS 0x79d2u  /* the Bestiary's (ov018): 20 bytes by row, u16 the monster, +4 u16 its seen bit */
#define BEAST_FIRST_BOSS 0x79c2u /* u16: the first boss (bosses listed after the monsters: names from string 0xa0, a "!" mark) */
#define BEASTS_SEEN (EXTRAS_SEEN + 0x4du) /* bits by monster (main 0x0202e4f8: 0x02072088 + 0x24d3) */

enum { MAX_SHOWN = 5, NUM_W = 32, TITLE_W = XL_W - NUM_W, MAX_ROWS = 260, STATES = 5, TONES = 7 };
/* Pictures in a row: the Dojo's faces, cells FACE wide (with their shadow) from column FACE_X of the band, rows
 * FACE_Y..; the Item Encyclopedia's icon, one cell from ICON_X; a mask's value for their pixels (the letters' are 1-6).
 * Kept by key: a character (0..6), or ICON_KEYS + found * 128 + the icon. */
enum { FACE_X = 40, FACE_Y = 6, FACE = 16, FACE_CELLS = 3, IN_FACE = 0xFF, CHARACTERS = 7, ICON_X = 56 };
/* The Bestiary's mark of a boss ("!"), a cell BEAST_ICON_W wide from column BEAST_ICON_X. */
enum { BEAST_ICON_X = 37, BEAST_ICON_W = 22, CELL_MAX = 22 };
/* On one screen its cards are BEAST_CARD_W wide (the panel's width): the number's cell and the button's left bevel as
 * the game's (columns 0 to BEAST_ICON_X - 1), the name moved left over the mark's place, the mark at the button's right
 * end (BEAST_BADGE_R columns from its edge) as a badge; a name too long for the card on two lines BEAST_LINE rows
 * apart. */
enum { BEAST_CARD_W = 136, BEAST_BADGE_R = 3, BEAST_LINE = 10, BEAST_END = 4 /* the button's right bevel */ };
enum { ICON_KEYS = 8, ICONS = 128, BEAST_ICON = ICON_KEYS + 2 * ICONS, PICTURES = BEAST_ICON + 1 };
enum { PLAIN, CHOSEN, LOCKED, DIMMED, LIT }; /* the last two: the Music Box's rows while a track plays */

typedef struct Page {
    int kind; /* XL_THEATER.. */
    const char *msg;
    int count, cur, top, off; /* off: the list widget switched off */
    int string[MAX_ROWS];
    uint8_t open[MAX_ROWS], users[MAX_ROWS]; /* users: the Dojo's, a bit by character */
    int16_t icon[MAX_ROWS];                  /* the Item Encyclopedia's: its picture's key */
} Page;

static struct {
    GameList l; /* the geometry and the finger (game_list.c) */
    Page p;
    int first_y, shown;                       /* the page's bands: the first one's row, how many shown */
    int on, fs, tfs, ny, nx, ty, tcx2, found; /* found: the fonts and places, from rows the game shows */
    uint32_t letters;                         /* the letters found with (gfxfont_stamp) */
    int cut;                                  /* columns left out of the middle of the titles' buttons */
    int have[STATES];                         /* the steel and colours of rows in that state, kept */
    uint32_t steel[STATES][XL_W * GL_PITCH];
    uint32_t colour[STATES][TONES]; /* by mask value: the number's 1-3, the title's 4-6 */
    int have_face[PICTURES];
    uint32_t face[PICTURES][CELL_MAX * FACE];
} X = {.l = {.bx = XL_X, .bw = XL_W}};

/* The Item Encyclopedia's icons, made by its input for the items it lists. */
static struct {
    int count;
    uint16_t item[MAX_ROWS];
    int16_t icon[MAX_ROWS];
} I;

/* The rows a page shows: four (from row 38, under its tabs) or five (from row 14). */
#define X_SHOWN(kind) \
    ((kind) == XL_DOJO || (kind) == XL_ITEMS || (kind) == XL_ENDINGS || (kind) == XL_ATLAS || (kind) == XL_BESTIARY ? 4 : 5)
/* Pages whose titles start at a column (right of an icon), not centred: their buttons cut at the right end. */
#define LEFT_ALIGNED(kind) ((kind) == XL_ITEMS || (kind) == XL_BESTIARY)

static int bit(uint32_t bits, int i, int n) { return i >= 0 && i < n && (rt_r8(bits + (uint32_t)(i >> 3)) >> (i & 7) & 1); }

/* The text file whose fonts the rows' numbers are in: the page's, or the small font's wide digits (the Japanese
 * game's), in system.msg (the pages' files are in the big font's folder alone). */
static const char *number_msg(const Page *p, int fs) { return fs ? "system.msg" : p->msg; }

/* msg's glyphs g into the band-sized mask from (x, y), within columns x0..x0 + w - 1 of the band, their values + add;
 * their HD art into art (as large; NULL: not asked). */
static void put_in(const char *msg, int fs, const int *g, int n, int x, int y, int x0, int w, int add, uint8_t *mask, uint32_t *art) {
    static uint8_t t[XL_W * GL_PITCH];
    static uint32_t a[XL_W * GL_PITCH];
    memset(t, 0, (size_t)w * GL_PITCH);
    gl_text_put(msg, fs, g, n, x, y, t, art ? a : NULL, w, GL_PITCH);
    for (int r = 0; r < GL_PITCH; r++)
        for (int c = 0; c < w; c++)
            if (t[r * w + c]) {
                mask[r * XL_W + x0 + c] = (uint8_t)(t[r * w + c] + add);
                if (art) art[r * XL_W + x0 + c] = a[r * w + c];
            }
}

/* The key of the picture in cell k of row i (the Dojo's k-th user, the Item Encyclopedia's icon), -1 if none. */
static int user_in(const Page *p, int i, int k);
static int cell_key(const Page *p, int i, int k) {
    if (p->kind == XL_ITEMS || p->kind == XL_BESTIARY) return k ? -1 : p->icon[i];
    return p->kind == XL_DOJO ? user_in(p, i, k) : -1;
}

static int cell_x(const Page *p, int k) {
    return p->kind == XL_ITEMS ? ICON_X : p->kind == XL_BESTIARY ? BEAST_ICON_X : FACE_X + k * FACE;
}
static int cell_w(const Page *p) { return p->kind == XL_BESTIARY ? BEAST_ICON_W : FACE; }

/* The cell column x of a band is in (-1: none). */
static int cell_at(const Page *p, int x) {
    int k = p->kind == XL_ITEMS || p->kind == XL_BESTIARY ? 0 : (x - FACE_X) / FACE;
    return x >= cell_x(p, k) && x < cell_x(p, k) + cell_w(p) && k < FACE_CELLS ? k : -1;
}

/* Row i's title in font tfs, or "???": in Japanese the big font's full-width ones, which its ASCII table lacks. */
static int title_glyphs(const Page *p, int i, int tfs, int *g) {
    enum { WIDE_QUESTION = 71 };
    if (p->open[i]) return gl_text_glyphs(p->msg, tfs, p->string[i], g);
    if (tfs || !RT_JAPAN || rt_language() != LANGUAGE_ID_JAPANESE) return gl_text_number(p->msg, tfs, "???", g);
    g[0] = g[1] = g[2] = WIDE_QUESTION;
    return 3;
}

/* Row i's number and title (or "???") as pixel values into a band-sized mask, at the places given: the number
 * centred on half-column nx of its cell from row ny ("116", its ones narrow, a column right of "001"), the title
 * centred on half-column tcx2 of its button from row ty (an odd tcx2: an odd width's spare column to the left; the
 * pages round apart), or the Item Encyclopedia's from its column tcx2. */
static void row_mask(const Page *p, int i, int fs, int tfs, int nx, int ny, int ty, int tcx2, uint8_t *mask, uint32_t *art) {
    int g[48], n;
    char num[8];
    memset(mask, 0, XL_W * GL_PITCH);
    SDL_snprintf(num, sizeof num, "%03d", i + 1);
    if (p->kind != XL_ATLAS && (n = gl_text_number(number_msg(p, fs), fs, num, g)) > 0)
        put_in(number_msg(p, fs), fs, g, n, (nx - gl_text_width(number_msg(p, fs), fs, g, n)) >> 1, ny, 0, NUM_W, 0, mask, art);
    n = title_glyphs(p, i, tfs, g);
    if (!p->open[i] && p->kind == XL_DOJO) tcx2 = TITLE_W; /* without faces, its "???" on the whole button */
    int tx = LEFT_ALIGNED(p->kind) ? tcx2 : (tcx2 - gl_text_width(p->msg, tfs, g, n)) >> 1;
    if (n > 0) put_in(p->msg, tfs, g, n, tx, ty, NUM_W, XL_W - NUM_W, 3, mask, art);
    for (int k = 0; k < FACE_CELLS && cell_key(p, i, k) >= 0; k++) /* a cell by picture */
        for (int y = FACE_Y; y < FACE_Y + FACE; y++)
            memset(&mask[y * XL_W + cell_x(p, k)], IN_FACE, (size_t)cell_w(p));
}

/* The character in face cell k of row i (its k-th user), -1 if none. */
static int user_in(const Page *p, int i, int k) {
    for (int c = 0, n = 0; c < CHARACTERS; c++)
        if (p->users[i] >> c & 1 && n++ == k) return c;
    return -1;
}

static const uint32_t *band(const uint32_t *bottom, int k) { return &bottom[(X.first_y + k * GL_PITCH) * 256 + XL_X]; }

static int state_of(const Page *p, int i) {
    if (p->off) return i == p->cur ? LIT : DIMMED;
    return i == p->cur ? CHOSEN : p->open[i] ? PLAIN : LOCKED;
}

/* How many of the masked pixels the rows given show in one colour per value, of total (want: found as it goes). */
static int agreement(const uint32_t *bottom, uint8_t (*masks)[XL_W * GL_PITCH], const int *rows, int nrows,
                     uint32_t (*want)[TONES], const int *state, int region_x0, int region_x1, int *total) {
    int same = 0;
    *total = 0;
    for (int k = 0; k < nrows; k++) {
        const uint32_t *s = band(bottom, rows[k]);
        for (int y = 0; y < GL_PITCH; y++)
            for (int x = region_x0; x < region_x1; x++) {
                int v = masks[k][y * XL_W + x];
                if (!v || v == IN_FACE) continue;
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
    static uint8_t masks[MAX_SHOWN][XL_W * GL_PITCH];
    int rows[MAX_SHOWN], state[MAX_SHOWN], n = 0;
    for (int k = 0; k < X.shown && X.p.top + k < X.p.count; k++) rows[n] = k, state[n] = state_of(&X.p, X.p.top + k), n++;
    int best = X.p.kind == XL_ATLAS; /* no numbers there */
    for (int fs = 0; fs < 2 && X.p.kind != XL_ATLAS; fs++) {
        int h = gl_text_height(number_msg(&X.p, fs), fs);
        if (!h) continue;
        for (int ny = GL_GAP; ny + h <= GL_GAP + GL_BUTTON_H; ny++)
            for (int nx = 16; nx < 2 * NUM_W - 8; nx++) {
                uint32_t want[STATES][TONES] = {{0}};
                for (int k = 0; k < n; k++) row_mask(&X.p, X.p.top + rows[k], fs, fs, nx, ny, -100, 0, masks[k], NULL);
                int total, same = agreement(bottom, masks, rows, n, want, state, 0, NUM_W, &total);
                if (total < 30 || same * 100 < total * 97 || same <= best) continue;
                best = same, X.fs = fs, X.nx = nx, X.ny = ny;
            }
    }
    if (!best) return 0;
    int tbest = 0; /* the title in either font (the Art Gallery's: not the number's), centred on the button or right
                    * of the Dojo's faces */
    for (int tfs = 0; tfs < 2; tfs++) {
        int h = gl_text_height(X.p.msg, tfs);
        if (!h) continue;
        for (int ty = GL_GAP; ty + h <= GL_GAP + GL_BUTTON_H; ty++)
            for (int tcx = LEFT_ALIGNED(X.p.kind) ? 0 : X.p.kind == XL_ATLAS ? TITLE_W - 64 : TITLE_W - 16;
                 tcx <= (LEFT_ALIGNED(X.p.kind) ? 64 : TITLE_W + 80); tcx++) {
                uint32_t want[STATES][TONES] = {{0}};
                for (int k = 0; k < n; k++) row_mask(&X.p, X.p.top + rows[k], X.fs, tfs, -100, 0, ty, tcx, masks[k], NULL);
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
        int rows[MAX_SHOWN], n = 0;
        for (int k = 0; k < X.shown && X.p.top + k < X.p.count; k++)
            if (state_of(&X.p, X.p.top + k) == s) rows[n++] = k;
        if (!n) continue;
        uint32_t want[STATES][TONES] = {{0}};
        int state[MAX_SHOWN] = {0}, total;
        static uint8_t masks[MAX_SHOWN][XL_W * GL_PITCH];
        for (int k = 0; k < n; k++) row_mask(&X.p, X.p.top + rows[k], X.fs, X.tfs, X.nx, X.ny, X.ty, X.tcx2, masks[k], NULL);
        int same = agreement(bottom, masks, rows, n, want, state, 0, XL_W, &total);
        if (!total || same * 100 < total * 95) continue; /* not as matched (the game drawing it anew) */
        memcpy(X.colour[s], want[0], sizeof X.colour[s]);
        /* The steel never from 2 pixels round any letter of ours: the game's letters there can be others than ours
         * (a row it is drawing anew, or a frame behind ours, its number placed otherwise) and would stay behind every
         * card; there the steel beside, from the left (the button's face is plain round its letters), or from above
         * where the letters start by the button's edge (the Japanese numbers: left of them, the chosen one's frame). */
        static uint8_t near[XL_W * GL_PITCH];
        memset(near, 0, sizeof near);
        for (int k = 0; k < n; k++)
            for (int y = 0; y < GL_PITCH; y++)
                for (int x = 0; x < XL_W; x++) {
                    int v = masks[k][y * XL_W + x];
                    if (!v || v == IN_FACE) continue;
                    for (int dy = -2; dy <= 2; dy++)
                        for (int dx = -2; dx <= 2; dx++)
                            if (y + dy >= 0 && y + dy < GL_PITCH && x + dx >= 0 && x + dx < XL_W) near[(y + dy) * XL_W + x + dx] = 1;
                }
        for (int y = 0; y < GL_PITCH; y++)
            for (int x = 0, start = 0; x < XL_W; x++) { /* start: where the letters' run began */
                int i = y * XL_W + x, got = 0;
                if (near[i] && (!x || !near[i - 1])) start = x;
                for (int k = 0; k < n && !got && !near[i]; k++)
                    if (!masks[k][i]) X.steel[s][i] = band(bottom, rows[k])[y * 256 + x], got = 1;
                if (!got) /* by letters: the steel beside (in a picture's cell, on this state's button, the plain
                           * steel) */
                    X.steel[s][i] = s != PLAIN && X.have[PLAIN] && masks[0][i] == IN_FACE ? X.steel[PLAIN][i]
                                  : near[i] && start <= GL_EDGE && y ? X.steel[s][i - XL_W]
                                  : x ? X.steel[s][i - 1] : 0;
            }
        X.have[s] = 1;
    }
}

/* Each picture (a character's face, an icon), kept from a plain, chosen or locked row the game shows with it as matched (its
 * letters in place: not one the game is drawing anew). */
static void keep_faces(const uint32_t *bottom) {
    static uint8_t mask[1][XL_W * GL_PITCH];
    for (int k = 0; k < X.shown && X.p.top + k < X.p.count; k++) {
        int i = X.p.top + k, st = state_of(&X.p, i), total;
        if (st == DIMMED || st == LIT || !X.have[st]) continue; /* pictures as plain on these (the frame not on them) */
        uint32_t want[STATES][TONES] = {{0}};
        memcpy(want[st], X.colour[st], sizeof want[st]);
        row_mask(&X.p, i, X.fs, X.tfs, X.nx, X.ny, X.ty, X.tcx2, mask[0], NULL);
        if (agreement(bottom, mask, &k, 1, want, &st, 0, XL_W, &total) * 100 < total * 95) continue;
        for (int j = 0, c; j < FACE_CELLS && (c = cell_key(&X.p, i, j)) >= 0; j++) {
            for (int y = 0, w = cell_w(&X.p); y < FACE; y++)
                memcpy(&X.face[c][y * w], &band(bottom, k)[(FACE_Y + y) * 256 + cell_x(&X.p, j)], (size_t)w * 4);
            X.have_face[c] = 1;
        }
    }
}

static int saturated(uint32_t p) {
    int r = p & 0xFF, g = p >> 8 & 0xFF, b = p >> 16 & 0xFF;
    return SDL_max(r, SDL_max(g, b)) - SDL_min(r, SDL_min(g, b)) >= 60;
}

/* The game shows its rows as read: the chosen one framed in teal (its left edge), the others not; none framed
 * while a track plays. */
static int rows_as_read(const uint32_t *bottom) {
    for (int k = 0; k < X.shown && X.p.top + k < X.p.count; k++)
        if (gl_teal(band(bottom, k)[(GL_GAP + GL_BUTTON_H / 2) * 256]) != (!X.p.off && X.p.top + k == X.p.cur))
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
    uint32_t list = rt_r32(obj + TH_LIST), titles = 0;
    if (kind == XL_ATLAS) { /* its maps page */
        uint32_t page = list;
        if (page >> 24 != 0x02 || rt_r32(page) != ATLAS_MAPS) return 0;
        count = (int)rt_r16(page + ATLAS_COUNT), cur = (int)rt_r16(page + ATLAS_CUR);
        list = rt_r32(page + ATLAS_LIST), titles = rt_r32(page + ATLAS_TITLES);
        if (titles >> 24 != 0x02) return 0;
    }
    if (count <= 0 || count > MAX_ROWS || cur >= count || list >> 24 != 0x02) return 0;
    int row = (int)rt_r16(list + 0x578);
    if (row < 0 || row >= X_SHOWN(kind) || row > cur) return 0;
    if (kind == XL_ITEMS && I.count != count) return 0; /* its icons not made yet */
    int first_boss = kind == XL_BESTIARY ? (int)rt_r16(obj + BEAST_FIRST_BOSS) : 0;
    p->kind = kind;
    p->msg = kind == XL_MUSIC     ? "bgm.msg"
             : kind == XL_DOJO    ? "tech.msg"
             : kind == XL_ITEMS   ? "item.msg"
             : kind == XL_ENDINGS ? "ex_ending.msg"
             : kind == XL_ATLAS   ? "map.msg"
             : kind == XL_BESTIARY ? "ex_mon.msg"
                                  : "ex_illust.msg";
    p->count = count, p->cur = cur, p->top = cur - row;
    p->off = kind == XL_MUSIC && rt_r16(obj + LIST_ON) == 0; /* the Dojo's is off too while it loads a tech */
    for (int i = 0; i < count; i++)
        if (kind == XL_DOJO) {
            p->users[i] = rt_r8(obj + DOJO_USERS + (uint32_t)i), p->string[i] = i + 1, p->open[i] = p->users[i] != 0;
        } else if (kind == XL_ITEMS) {
            int item = (int)rt_r16(obj + ITEM_IDS + 4u * (uint32_t)i), sort = item >> 12;
            if (item != I.item[i]) return 0; /* another tab: its icons not made yet */
            p->open[i] = (item & 0xfff) != 0xfff, p->icon[i] = I.icon[i];
            p->string[i] = sort < 6 ? (int)rt_r16(ITEM_NAMES + 2u * (uint32_t)sort) + (item & 0xfff) : 0;
        } else if (kind == XL_BESTIARY) {
            uint32_t rec = obj + BEAST_RECORDS + 20u * (uint32_t)i;
            int beast = (int)rt_r16(rec);
            p->open[i] = (uint8_t)bit(BEASTS_SEEN, (int)rt_r16(rec + 4), 0x800);
            p->string[i] = beast < first_boss ? beast : beast - first_boss + 0xa0;
            p->icon[i] = (int16_t)(p->open[i] && beast >= first_boss ? BEAST_ICON : -1);
        } else if (kind == XL_ATLAS) {
            p->string[i] = (int)rt_r16(titles + 4u * (uint32_t)i), p->open[i] = 1;
        } else if (kind == XL_ENDINGS) {
            p->string[i] = ENDING_TITLE + i, p->open[i] = (uint8_t)bit(ENDINGS_SEEN, i, 16);
        } else if (kind == XL_THEATER) {
            int movie = (int)rt_r32(TH_ORDER + 4u * (uint32_t)i);
            p->string[i] = TH_TITLE + movie, p->open[i] = (uint8_t)bit(EXTRAS_SEEN, movie, 16);
        } else
            p->string[i] = i, p->open[i] = (uint8_t)bit(kind == XL_MUSIC ? MUSIC_SEEN : ART_SEEN, i, 72);
    if (kind != XL_DOJO) memset(p->users, 0, (size_t)count);
    return 1;
}

/* The columns to leave out of the titles' buttons on a page with a picture: as many as the longest title leaves
 * free, 4 from the button's end and from its start or the Dojo's faces (which stay left of the cut), even; the Item
 * Encyclopedia's (its titles left-aligned) from the button's right end. */
static int cut_for(const Page *p) {
    if (p->kind != XL_GALLERY && p->kind != XL_DOJO && p->kind != XL_ITEMS && p->kind != XL_ENDINGS &&
        p->kind != XL_ATLAS && p->kind != XL_BESTIARY)
        return 0;
    int g[48], wmax = 0;
    for (int i = 0; i < p->count; i++) {
        int n = title_glyphs(p, i, X.tfs, g);
        if (n > 0) wmax = SDL_max(wmax, gl_text_width(p->msg, X.tfs, g, n));
    }
    if (p->kind == XL_BESTIARY) return XL_W - BEAST_CARD_W; /* its cards drawn apart (beast_row) */
    if (LEFT_ALIGNED(p->kind)) return SDL_clamp(TITLE_W - 4 - X.tcx2 - wmax, 0, XL_MAX_CUT) & ~1;
    int c0 = X.tcx2 / 2, from = p->kind == XL_DOJO ? FACE_X - NUM_W + FACE_CELLS * FACE + 4
                               : p->kind == XL_ATLAS ? 8 - NUM_W /* the whole button, clear of the chosen one's frame */
                                                      : 4; /* on the button */
    int cut = SDL_min(2 * (TITLE_W - 4 - c0) - wmax, 2 * (c0 - from) - wmax);
    if (p->kind == XL_DOJO) cut = SDL_min(cut, TITLE_W - 2 * (from - 4)); /* the faces left of the cut */
    return SDL_clamp(cut, 0, XL_MAX_CUT) & ~1;
}

int xl_frame(int kind, uint32_t obj, const uint32_t *bottom, int x0, int y0, int y1) {
    Page p;
    if (!read_page(kind, obj, &p)) {
        xl_leave();
        return 0;
    }
    uint32_t letters = gfxfont_stamp();
    if (X.p.kind != p.kind || X.p.msg != p.msg || X.letters != letters) X.found = 0, memset(X.have, 0, sizeof X.have);
    X.letters = letters;
    X.first_y = X_SHOWN(kind) == 4 ? 38 : 14, X.shown = X_SHOWN(kind);
    X.p = p, X.l.count = p.count, X.l.mx = x0, X.l.my0 = y0, X.l.my1 = y1;
    X.l.first_y = X.first_y, X.l.shown = X.shown;
    int read = rows_as_read(bottom);
    if (!X.found && (!read || !match(bottom))) {
        xl_leave();
        return 0;
    }
    if (!X.on && X.found) X.cut = cut_for(&X.p);
    if (read) keep_states(bottom), keep_faces(bottom);
    X.on = 0; /* on once a state is kept (the Ending Log may show none plain: the chosen one alone seen) */
    for (int st = 0; st < STATES; st++) X.on |= X.have[st];
    publish();
    return X.on;
}

/* The first column drawn: the number's cell left out on a page with a picture. */
static int first_col(void) { return X.p.kind == XL_GALLERY || X.p.kind == XL_ITEMS ? NUM_W : 0; }

int xl_width(void) { return XL_W - X.cut - first_col(); }

/* The Bestiary's card of row i as a mask BEAST_CARD_W wide: the number as the game's, the name from the mark's place
 * (on two lines, broken at the space that best balances them, when it would reach the badge or the card's end). */
static void beast_mask(int i, uint8_t *mask, uint32_t *art) {
    enum { W = BEAST_CARD_W };
    const Page *p = &X.p;
    int g[48], n, sp[1];
    char num[8];
    memset(mask, 0, W * GL_PITCH);
    SDL_snprintf(num, sizeof num, "%03d", i + 1);
    const char *nm = number_msg(p, X.fs);
    if ((n = gl_text_number(nm, X.fs, num, g)) > 0)
        gl_text_put(nm, X.fs, g, n, (X.nx - gl_text_width(nm, X.fs, g, n)) >> 1, X.ny, mask, art, W, GL_PITCH);
    n = title_glyphs(p, i, X.tfs, g);
    if (n <= 0) return;
    int x0 = BEAST_ICON_X + 4, x1 = W - BEAST_END - 2 - (p->icon[i] >= 0 ? BEAST_ICON_W + BEAST_BADGE_R : 0);
    static uint8_t t[W * GL_PITCH];
    static uint32_t a[W * GL_PITCH];
    int lines = 1, cut = n, space = gl_text_number(p->msg, X.tfs, " ", sp) == 1 ? sp[0] : -1;
    if (gl_text_width(p->msg, X.tfs, g, n) > x1 - x0) {
        int best = 1 << 30;
        for (int k = 1; k < n - 1; k++) {
            if (g[k] != space) continue;
            int w = SDL_max(gl_text_width(p->msg, X.tfs, g, k), gl_text_width(p->msg, X.tfs, g + k + 1, n - k - 1));
            if (w < best) best = w, cut = k;
        }
        if (cut < n) lines = 2;
    }
    for (int l = 0; l < lines; l++) {
        const int *lg = l ? g + cut + 1 : g;
        int ln = lines == 1 ? n : l ? n - cut - 1 : cut, y = X.ty + (lines == 1 ? 0 : (2 * l - 1) * BEAST_LINE / 2);
        memset(t, 0, sizeof t);
        gl_text_put(p->msg, X.tfs, lg, ln, x0, y, t, a, x1, GL_PITCH);
        for (int r = 0; r < GL_PITCH; r++)
            for (int c = 0; c < x1; c++)
                if (t[r * x1 + c]) mask[r * W + c] = (uint8_t)(t[r * x1 + c] + 3), art[r * W + c] = a[r * x1 + c];
    }
}

/* The colours of the letters value v (of a mask) is of, in state s: the number's or the title's. */
static const uint32_t *letter_colours(int s, int v) { return &X.colour[s][v > 3 ? 3 : 0]; }

/* Row r of the Bestiary's card of row i (in state s) at d: the steel of the game's button, its middle drawn across
 * the card's, the letters, and the badge (the game's mark, as kept) at its right end. */
static int saturated(uint32_t p);
static void beast_row(uint32_t *d, int i, int s, int r, const uint8_t *mask, const uint32_t *art) {
    enum { W = BEAST_CARD_W, MID0 = BEAST_ICON_X + BEAST_ICON_W, MID1 = XL_W - BEAST_END };
    const uint32_t *st = &X.steel[s][r * XL_W];
    for (int x = 0; x < W; x++) {
        int sx = x < BEAST_ICON_X ? x : x >= W - BEAST_END ? XL_W - (W - x)
                                                            : MID0 + (x - BEAST_ICON_X) * (MID1 - MID0) / (W - BEAST_END - BEAST_ICON_X);
        int v = mask[r * W + x];
        if (!v && (r < GL_GAP || r >= GL_GAP + GL_BUTTON_H) && !saturated(st[sx]))
            continue; /* between buttons: the screen's backdrop seen (the chosen one's frame drawn) */
        d[x] = v ? X.colour[s][v] : st[sx];
        if (v) ss_letter(&d[x], art[r * W + x], st[sx], letter_colours(s, v));
    }
    int ch = X.p.icon[i], fy = r - FACE_Y;
    if (ch >= 0 && X.have_face[ch] && fy >= 0 && fy < FACE)
        memcpy(&d[W - BEAST_END - BEAST_BADGE_R - BEAST_ICON_W], &X.face[ch][fy * BEAST_ICON_W], BEAST_ICON_W * 4);
}

void xl_place(int x0) {
    X.l.mx = x0;
    publish();
}

/* A state not seen yet drawn as a kept one framed alike: a plain row never with the chosen one's frame (a list held
 * scrolling from rows locked or chosen only shows the game's rows still for no frame to keep a plain one from). */
static int kept_state(int s) {
    static const int framed[] = {CHOSEN, LIT, PLAIN, LOCKED, DIMMED}, plain[] = {PLAIN, LOCKED, DIMMED, CHOSEN, LIT};
    const int *order = s == CHOSEN || s == LIT ? framed : plain;
    for (int t = 0; !X.have[s] && t < STATES; t++) s = order[t];
    return s;
}

void xl_draw(uint32_t *main) {
    if (!X.on) return;
    static uint8_t mask[XL_W * GL_PITCH];
    static uint32_t art[XL_W * GL_PITCH];
    int off = gl_offset(&X.l), mi = -1;
    for (int y = X.l.my0; y < X.l.my1; y++) {
        int c = y - X.l.my0 + off, i = c / GL_PITCH, r = c % GL_PITCH;
        if (i >= X.p.count) continue;
        int beast = X.p.kind == XL_BESTIARY;
        if (i != mi) (beast ? beast_mask(i, mask, art) : row_mask(&X.p, i, X.fs, X.tfs, X.nx, X.ny, X.ty, X.tcx2, mask, art)), mi = i;
        int s = state_of(&X.p, i);
        s = kept_state(s);
        uint32_t *d = &main[y * 256 + X.l.mx];
        if (beast) {
            beast_row(d, i, s, r, mask, art);
            continue;
        }
        const uint32_t *st = &X.steel[s][r * XL_W];
        const uint8_t *m = &mask[r * XL_W];
        /* the number's cell and the button's left part (with the faces) as they are, its right part moved left by
         * the cut; the title by half the cut (the Item Encyclopedia's: the cut at the button's right end, the
         * titles left of it) */
        int items = LEFT_ALIGNED(X.p.kind), whole = X.p.kind == XL_ATLAS; /* the Atlas: the cut in the whole button */
        int left = items ? XL_W - 4 - X.cut : whole ? (XL_W - X.cut) / 2 : NUM_W + (TITLE_W - X.cut) / 2;
        int c0 = first_col(), w = XL_W - X.cut;
        for (int x = c0; x < w; x++) {
            int sx = x < left ? x : x + X.cut, mx = items ? sx : x < NUM_W && !whole ? x : x + X.cut / 2, ch, k;
            uint32_t px = m[mx] && m[mx] != IN_FACE ? X.colour[s][m[mx]] : st[sx];
            if (m[sx] == IN_FACE && (k = cell_at(&X.p, sx)) >= 0 && (ch = cell_key(&X.p, i, k)) >= 0 && X.have_face[ch])
                px = X.face[ch][(r - FACE_Y) * cell_w(&X.p) + sx - cell_x(&X.p, k)];
            d[x - c0] = px;
            if (m[mx] && m[mx] != IN_FACE) ss_letter(&d[x - c0], art[r * XL_W + mx], st[sx], letter_colours(s, m[mx]));
        }
    }
}

/* A page's frame (r0: its scene's base + 4): a row tapped outside those shown is made the chosen one first (its
 * place written, the rows drawn by the game's routine rows_draw), then touched there by main.c, as a finger chooses
 * it. */
static void scene_input(CPU *cpu, uint32_t rows_draw, const char *module, uint32_t frame, uint32_t base, uint32_t obj) {
    int i = X.on ? gl_take_pick() : -1;
    if (X.p.off) i = -1; /* the list is the game's to leave alone then */
    uint32_t list = rt_r32(obj + TH_LIST);
    if (i >= 0 && i < X.p.count && list >> 24 == 0x02) {
        int cur = (int)rt_r16(obj + TH_CUR), row = (int)rt_r16(list + 0x578), top = cur - row;
        int t = SDL_clamp(top, i - X.shown + 1, i);
        if (t != top) { /* its place written: chosen the row nearest, the rows drawn from it */
            int c = SDL_clamp(cur, t, t + X.shown - 1);
            rt_w16(obj + TH_CUR, (uint16_t)c), rt_w16(obj + TH_CUR + 2, (uint16_t)c);
            rt_w16(list + 0x578, (uint16_t)(c - t));
            rt_call_game(cpu, rows_draw, base, 0, 0);
            R[0] = base;
        }
        gl_touch_row(i - t);
    }
    rt_call_wrapped(cpu, module, frame);
}

static void page_input(CPU *cpu, uint32_t rows_draw, uint32_t frame) { scene_input(cpu, rows_draw, "ov009", frame, R[0], R[0] - 4); }

/* ov018 0x0219c858, the Bestiary's frame (r0: its scene); its rows drawn by ov018 0x0219dd68 (r0 the scene, once
 * the chosen monster changes). */
RT_API void rt_ct_bestiary_input(CPU *cpu);
void rt_ct_bestiary_input(CPU *cpu) { scene_input(cpu, 0x0219dd68u, "ov018", 0x0219c858u, R[0], R[0]); }

/* ov009 0x02125bc8, the Theater's frame; its rows drawn by ov009 0x021271d4. */
RT_API void rt_ct_theater_input(CPU *cpu);
void rt_ct_theater_input(CPU *cpu) { page_input(cpu, 0x021271d4u, 0x02125bc8u); }

/* ov009 0x02127c20, the Art Gallery's frame; its rows drawn by ov009 0x021292c4. */
RT_API void rt_ct_gallery_input(CPU *cpu);
void rt_ct_gallery_input(CPU *cpu) { page_input(cpu, 0x021292c4u, 0x02127c20u); }

/* ov009 0x02129d34, the Music Box's frame; its rows drawn by ov009 0x0212bf78. */
RT_API void rt_ct_music_input(CPU *cpu);
void rt_ct_music_input(CPU *cpu) { page_input(cpu, 0x0212bf78u, 0x02129d34u); }

/* ov009 0x0212cc70, the Dojo's frame; its rows drawn by ov009 0x0212fbcc. */
RT_API void rt_ct_dojo_input(CPU *cpu);
/* The Dojo's frame: a move to another tech draws its rows (ov009 0x0212fbcc), which load the new tech's demo and stop
 * every sound effect (main 0x02044608), the move's sound the list played earlier in the frame with them: cut short.
 * So the menu sounds the frame plays (main 0x020445f0) are held and played once it is done, after the stop. */
static int dojo_held = -1, dojo_holding;
void rt_ct_dojo_input(CPU *cpu) {
    dojo_holding = 1, dojo_held = -1;
    page_input(cpu, 0x0212fbccu, 0x0212cc70u);
    dojo_holding = 0;
    if (dojo_held >= 0) {
        uint32_t r0 = R[0];
        rt_call_game(cpu, GAME_ADDR(0x020445f0u, 0x02044620u), (uint32_t)dojo_held, 0, 0);
        R[0] = r0;
    }
}

/* main 0x020445f0: a menu sound (r0 its number). */
RT_API void rt_ct_menu_sound(CPU *cpu);
void rt_ct_menu_sound(CPU *cpu) {
    if (dojo_holding) {
        dojo_held = (int)R[0];
        return;
    }
    rt_call_wrapped(cpu, "main", GAME_ADDR(0x020445f0u, 0x02044620u));
}

/* The Item Encyclopedia's icons for the items it lists, as ov009 0x021339e8 (found) and 0x02133bcc (locked) choose
 * them: made anew when the list changes (another tab). */
static void make_icons(CPU *cpu, uint32_t obj) {
    int count = (int)rt_r16(obj + TH_COUNT), same = count == I.count;
    if (count <= 0 || count > MAX_ROWS) return;
    for (int i = 0; i < count && same; i++) same = rt_r16(obj + ITEM_IDS + 4u * (uint32_t)i) == I.item[i];
    if (same) return;
    uint32_t r[4] = {R[0], R[1], R[2], R[3]}, locked = 0;
    int first_weapon = -1;
    for (int i = 0; i < count; i++) {
        int item = (int)rt_r16(obj + ITEM_IDS + 4u * (uint32_t)i), sort = item >> 12, open = (item & 0xfff) != 0xfff;
        uint32_t e = ITEM_KINDS;
        for (int k = 0; k < 16 && rt_r16(e) != (uint32_t)sort; k++) e += 10;
        int icon = rt_r16(e) == (uint32_t)sort ? (int)rt_r16(e + (open ? 6u : 4u)) : -1;
        if (sort == 0 && icon >= 0) { /* a weapon: the icon of the first who equips it */
            if (first_weapon < 0) first_weapon = i, locked = open ? 0 : rt_call_game(cpu, LOCKED_WEAPONS, 0, 0, 0);
            if (!open && !locked) locked = rt_call_game(cpu, LOCKED_WEAPONS, 0, 0, 0);
            uint32_t w = open ? (uint32_t)item : rt_r16(locked + 2u * (uint32_t)(i - first_weapon));
            int c = 1;
            while (c < 7 && !rt_call_game(cpu, CAN_EQUIP, (uint32_t)c, w, 0)) c++;
            icon = c < 7 ? 0x3e + 3 * (c - 1) : rt_call_game(cpu, CAN_EQUIP, 0, w, 0) ? icon : 0x50;
        }
        I.item[i] = (uint16_t)item;
        I.icon[i] = (int16_t)(icon >= 0 && icon < ICONS ? ICON_KEYS + open * ICONS + icon : -1);
    }
    I.count = count;
    R[0] = r[0], R[1] = r[1], R[2] = r[2], R[3] = r[3];
}

/* ov009 0x02130c7c, the Item Encyclopedia's frame; its rows drawn by ov009 0x02133f8c. */
RT_API void rt_ct_items_input(CPU *cpu);
void rt_ct_items_input(CPU *cpu) {
    make_icons(cpu, R[0] - 4);
    page_input(cpu, 0x02133f8cu, 0x02130c7cu);
}

/* ov009 0x02135124, the Ending Log's frame; its rows drawn by ov009 0x021376c4. */
RT_API void rt_ct_endings_input(CPU *cpu);
void rt_ct_endings_input(CPU *cpu) { page_input(cpu, 0x021376c4u, 0x02135124u); }

/* ov009 0x021395dc, the Treasure Atlas's maps page's frame (r0: the page): a tapped map made the chosen one as
 * page_input does (its place at +0x510 and in its list widget, the rows drawn by ov009 0x0213a210), then touched. */
RT_API void rt_ct_atlas_input(CPU *cpu);
void rt_ct_atlas_input(CPU *cpu) {
    uint32_t page = R[0], list = rt_r32(page + ATLAS_LIST);
    int i = X.on && X.p.kind == XL_ATLAS ? gl_take_pick() : -1;
    if (i >= 0 && i < X.p.count && list >> 24 == 0x02) {
        int cur = (int)rt_r16(page + ATLAS_CUR), row = (int)rt_r16(list + 0x578), top = cur - row;
        int t = SDL_clamp(top, i - X.shown + 1, i);
        if (t != top) {
            uint32_t r[4] = {R[0], R[1], R[2], R[3]};
            int c = SDL_clamp(cur, t, t + X.shown - 1);
            rt_w16(page + ATLAS_CUR, (uint16_t)c), rt_w16(list + 0x578, (uint16_t)(c - t));
            rt_call_game(cpu, 0x0213a210u, page, 0, 0);
            R[0] = r[0], R[1] = r[1], R[2] = r[2], R[3] = r[3];
        }
        gl_touch_row(i - t);
    }
    rt_call_wrapped(cpu, "ov009", 0x021395dcu);
}

/* ov009 0x0213577c, the Ending Log's tab moved by r1 (-1: L, 1: R) among its three (Timing, Notes, Image: their
 * states at +0x3914, 0x9c apart, 2 the one shown, 1 the others), the move's sound (main 0x020445f0) and the tab drawn
 * (ov009 0x02137098, r1 the new, r2 the old). Done here as the game does, but on one screen Image (its picture the
 * top screen's in high resolution) is passed over: one move, one sound, from Notes to Timing. */
RT_API void rt_ct_ending_tab(CPU *cpu);
void rt_ct_ending_tab(CPU *cpu) {
    enum { TABS = 3, IMAGE = 2 };
    uint32_t obj = R[0];
    int dir = (int32_t)R[1], from = 0, to = 0;
    for (int k = 0; k < TABS; k++) {
        uint32_t state = obj + 0x3914u + 0x9cu * (uint32_t)k;
        if ((rt_r32(state) & 0xFF) == 1) continue;
        from = k, to = ((k + TABS + dir) % TABS + TABS) % TABS;
        if (to == IMAGE && ss_enabled()) to = ((to + TABS + dir) % TABS + TABS) % TABS;
        rt_w32(state, 1);
        rt_w32(obj + 0x3914u + 0x9cu * (uint32_t)to, 2);
        break;
    }
    if (to != from) rt_call_game(cpu, GAME_ADDR(0x020445f0u, 0x02044620u), 0, 0, 0);
    rt_call_game(cpu, 0x02137098u, obj, (uint32_t)to, (uint32_t)from);
}
