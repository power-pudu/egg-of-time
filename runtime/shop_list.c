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
 * Game thread: the compose (ss_compose), between the game's frames. Main thread: the finger (shop_list_place,
 * shop_list_set_offset, shop_list_pick), through atomics. */
#include "shop_list.h"

#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "gfx_rom.h"
#include "dispatch.h"
#include "recomp.h"
#include "rt.h"
#include "ui_text.h"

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
#define ITEM_BASE 0x0205fb2cu   /* main: u16 by kind (id >> 12), its first item's number (main 0x02040204) */

/* An item's button with the two rows of backdrop above and below it (buttons laid one under the other meet as the
 * game's rows do); its edge: EDGE pixels (the chosen one's frame). The bottom screen's first button row. Frames the
 * chosen frame may be missing before the list is the game's (its purchase box). */
enum { MAX_ITEMS = 256, ITEM_W = SHOP_LIST_W, ITEM_H = SHOP_LIST_PITCH, GAP = 2, BUTTON_H = 24, EDGE = 4, FIRST_Y = 38,
       NAME_GLYPHS = 48, AWAY_FRAMES = 8 };

/* A text file of item names and the font its codes are glyphs of. */
typedef struct Source {
    GfxBlob font_blob;
    GfxFont font;
    const uint8_t *msg;
    uint32_t msg_size;
    int slots, strings, ok;
} Source;
static const char *const SOURCES[][2] = {{"msg/big/msgcmn.fnt", "msg/big/item.msg"},
                                         {"msg/small/msgcmn.fnt", "msg/small/sfc_item.msg"}};
enum { SOURCE_COUNT = 2 };

static struct {
    int ready; /* the fonts and the texts read: 1, -1 none there */
    Source src[SOURCE_COUNT];
    const Source *use; /* the one the game's names match */
    /* found from the game's buttons */
    int matched, dx, dy, delta; /* the names' place in a button; the string: the item's number + delta */
    uint32_t colour[4];         /* by pixel value */
    uint32_t steel[ITEM_W * ITEM_H], lit_rim[ITEM_W * ITEM_H];
    int has_lit_rim;
    /* the list */
    int on, count, top, cur, away;
    uint16_t ids[MAX_ITEMS];
} S;

static SDL_AtomicInt pub;     /* on: 1 << 24 | count << 16 | top << 8 | cur; else 0 */
static SDL_AtomicInt pick;    /* 1 + an item to choose */
static SDL_AtomicInt offset8; /* the scroll, in 1/256 rows */
static SDL_AtomicInt touch_row; /* 1 + a row of the game's to touch (an item picked), 0 none */

static const uint32_t *band(const uint32_t *bottom, int k) { return &bottom[(FIRST_Y + k * ITEM_H) * 256 + SHOP_LIST_X]; }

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

static int in_edge(int x, int y) { return x < EDGE || x >= ITEM_W - EDGE || y < GAP + EDGE || y >= GAP + BUTTON_H - EDGE; }

int shop_list_arrow(const uint32_t *bottom, int y0) {
    int n = 0;
    for (int y = y0; y < y0 + 12; y++)
        for (int x = 180; x < 204; x++) n += saturated(bottom[y * 256 + x]);
    return n >= 20;
}

/* ---- the game's text and font ---- */

static uint32_t le32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static int open_source(Source *o, const char *font, const char *msg) {
    const GfxFile *ff = gfx_find(font), *mf = gfx_find(msg);
    if (!ff || !mf) return 0;
    o->font_blob = gfx_open(ff);
    const uint8_t *m = rt_rom.data + mf->offset; /* a text file: as it is (the file table: the language served) */
    if (!gfx_read_font(&o->font_blob, &o->font) || mf->size < 16 || memcmp(m, "\0\0\0\0TEXT", 8)) return 0;
    o->msg = m, o->msg_size = mf->size, o->slots = m[8], o->strings = m[9] | m[10] << 8 | m[11] << 16;
    return o->ok = o->slots && 16 + 4ull * (uint64_t)o->slots * (uint64_t)o->strings <= o->msg_size;
}

static int load(void) {
    if (S.ready) return S.ready > 0;
    S.ready = -1;
    if (!gfx_find(SOURCES[0][0])) gfx_list_files();
    for (int i = 0; i < SOURCE_COUNT; i++)
        if (open_source(&S.src[i], SOURCES[i][0], SOURCES[i][1])) S.ready = 1;
    return S.ready > 0;
}

/* The text file's slot for the language the game runs in (USA and Europe: English 1, French 3; Japan: 0). */
static int lang_slot(const Source *o) {
    if (o->slots < 4) return 0;
    return rt_language() == LANGUAGE_ID_FRENCH ? 3 : 1;
}

/* The glyphs of item string s (at most NAME_GLYPHS); their count. */
static int name_glyphs(const Source *o, int s, int *g) {
    if (s < 0 || s >= o->strings) return 0;
    uint32_t i = (uint32_t)(s * o->slots + lang_slot(o)), total = (uint32_t)(o->slots * o->strings);
    uint32_t a = le32(o->msg + 16 + 4 * i), b = i + 1 < total ? le32(o->msg + 20 + 4 * i) : o->msg_size;
    if (a > b || b > o->msg_size) return 0;
    int n = 0;
    for (uint32_t p = a; p < b && n < NAME_GLYPHS;) { /* UTF-8 over the game's codes; the last byte ends it */
        const uint8_t *m = o->msg;
        uint32_t c = m[p];
        if (c < 0x80 || c >= 0xF0) p++;
        else if (c < 0xE0 && p + 1 < b) c = (c & 0x1F) << 6 | (m[p + 1] & 0x3F), p += 2;
        else if (p + 2 < b) c = (c & 0x0F) << 12 | (uint32_t)(m[p + 1] & 0x3F) << 6 | (m[p + 2] & 0x3F), p += 3;
        else p++;
        if (p >= b) break; /* the end code */
        if ((int)c < o->font.count) g[n++] = (int)c; /* control codes (none in names) left out */
    }
    return n;
}

static int item_string(uint16_t id) { return (int)rt_r16(ITEM_BASE + 2u * (uint32_t)(id >> 12)) + (id & 0xFFF); }

/* Item id's name as pixel values (0-3) in a button-sized mask, from (dx, dy). */
static void name_mask(const Source *o, uint16_t id, int delta, int dx, int dy, uint8_t *mask) {
    memset(mask, 0, ITEM_W * ITEM_H);
    int g[NAME_GLYPHS], n = name_glyphs(o, item_string(id) + delta, g), x = dx;
    for (int k = 0; k < n; k++) {
        const uint8_t *r = gfx_font_glyph(&o->font, g[k]);
        if (!r) continue;
        for (int y = 0; y < o->font.height; y++)
            for (int gx = 0; gx < r[1] * 8 / o->font.bpp; gx++) {
                int v = gfx_font_px(&o->font, r, gx, y), px = x + gx, py = dy + y;
                if (v && px >= EDGE && px < ITEM_W - EDGE && py >= GAP + EDGE && py < GAP + BUTTON_H - EDGE)
                    mask[py * ITEM_W + px] = (uint8_t)v;
            }
        x += r[0];
    }
}

/* ---- matching the game's buttons ---- */

/* The place and colours of the names in the buttons shown (items top.. in rows 0-3, lit the chosen one's), and the
 * steel under them: 0 if the names shown are not found. */
static int match(const uint32_t *bottom, int top, int lit) {
    static uint8_t masks[SHOP_LIST_SHOWN][ITEM_W * ITEM_H];
    int rows = SDL_min(SHOP_LIST_SHOWN, S.count - top), best = 0, bdx = 0, bdy = 0, bdelta = 0;
    const Source *bsrc = NULL;
    for (int si = 0; si < SOURCE_COUNT; si++)
    for (int delta = -1; delta <= 0 && S.src[si].ok; delta++)
        for (int dy = GAP; dy <= GAP + BUTTON_H - S.src[si].font.height; dy++)
            for (int dx = EDGE; dx <= 40; dx++) {
                int total = 0, same = 0;
                uint32_t want[4] = {0};
                for (int k = 0; k < rows; k++) {
                    name_mask(&S.src[si], S.ids[top + k], delta, dx, dy, masks[0]);
                    const uint32_t *s = band(bottom, k);
                    for (int i = 0; i < ITEM_W * ITEM_H; i++) {
                        int v = masks[0][i];
                        if (!v) continue;
                        uint32_t p = s[i / ITEM_W * 256 + i % ITEM_W];
                        if (!want[v]) want[v] = p;
                        total++, same += p == want[v];
                    }
                }
                if (total >= 40 && same * 100 >= total * 97 && same > best) best = same, bdx = dx, bdy = dy, bdelta = delta, bsrc = &S.src[si];
            }
    if (!best) return 0;
    S.dx = bdx, S.dy = bdy, S.delta = bdelta, S.use = bsrc;
    memset(S.colour, 0, sizeof S.colour);
    for (int k = 0; k < rows; k++) name_mask(bsrc, S.ids[top + k], bdelta, bdx, bdy, masks[k]);
    for (int k = 0; k < rows; k++)
        for (int i = 0; i < ITEM_W * ITEM_H; i++)
            if (masks[k][i] && !S.colour[masks[k][i]]) S.colour[masks[k][i]] = band(bottom, k)[i / ITEM_W * 256 + i % ITEM_W];
    for (int y = 0; y < ITEM_H; y++) /* the steel: a button's showing no letter there (the edge: an unlit one's) */
        for (int x = 0; x < ITEM_W; x++) {
            int got = 0;
            for (int k = 0; k < rows && !got; k++) {
                if (masks[k][y * ITEM_W + x] || (k == lit && in_edge(x, y))) continue;
                S.steel[y * ITEM_W + x] = band(bottom, k)[y * 256 + x], got = 1;
            }
            if (!got) S.steel[y * ITEM_W + x] = x ? S.steel[y * ITEM_W + x - 1] : 0; /* letters on all: beside */
        }
    return 1;
}

/* ---- the list ---- */

static void publish(void) {
    int on = S.on && S.matched && S.away < AWAY_FRAMES;
    SDL_SetAtomicInt(&pub, on ? 1 << 24 | SDL_min(S.count, 255) << 16 | (S.top & 0xFF) << 8 | (S.cur & 0xFF) : 0);
}

void shop_list_leave(void) {
    if (!S.on) return;
    S.on = 0;
    publish();
    SDL_SetAtomicInt(&pick, 0);
}

/* The list the shop shows, read: 0 if none (another page) or not read right. */
static int read_list(uint32_t obj) {
    int mode = (int)rt_r8(obj + SHOP_MODE), tab = (int)(int8_t)rt_r8(obj + SHOP_TAB);
    if ((mode != 1 && mode != 3) || tab < 0 || tab > 4) return 0;
    int count = (int)rt_r32(obj + (mode == 1 ? SHOP_BUY_COUNT : SHOP_SELL_COUNT) + 4u * (uint32_t)tab);
    if (count <= 0 || count > (mode == 1 ? 0x50 / 4 : MAX_ITEMS)) return 0;
    for (int i = 0; i < count; i++) {
        uint32_t id;
        if (mode == 1) {
            id = rt_r32(obj + SHOP_BUY_IDS + 0x50u * (uint32_t)tab + 4u * (uint32_t)i) & 0xFFFF;
        } else {
            uint32_t p = rt_r32(obj + SHOP_SELL_IDS + 0x56cu * (uint32_t)tab + 4u * (uint32_t)i);
            if (p >> 24 != 0x02) return 0;
            id = rt_r16(p);
        }
        S.ids[i] = (uint16_t)id;
    }
    S.count = count;
    return 1;
}

void shop_list_frame(uint32_t obj, const uint32_t *bottom) {
    int top = (int)rt_r32(obj + SHOP_TOP), cur = (int)rt_r32(obj + SHOP_CUR);
    if (!load() || !read_list(obj) || S.count <= SHOP_LIST_SHOWN || top < 0 || top > S.count - SHOP_LIST_SHOWN
        || cur < top || cur >= top + SHOP_LIST_SHOWN) { /* four items at most: the game's own */
        if (getenv("EGG_SHOP_DEBUG")) {
            static int n;
            if (n++ % 60 == 0) SDL_Log("SHOPDBG off: ready %d mode %d tab %d count %d top %d cur %d", S.ready, rt_r8(obj + SHOP_MODE), (int8_t)rt_r8(obj + SHOP_TAB), S.count, top, cur);
        }
        shop_list_leave();
        return;
    }
    S.on = 1, S.top = top, S.cur = cur;
    int lit = lit_row(bottom);
    S.away = lit == cur - top ? 0 : SDL_min(S.away + 1, AWAY_FRAMES);
    if (!S.matched && lit == cur - top) S.matched = match(bottom, top, lit);
    if (lit == cur - top) { /* the chosen one's frame as the game draws it now (it glows) */
        for (int y = 0; y < ITEM_H; y++) memcpy(&S.lit_rim[y * ITEM_W], &band(bottom, lit)[y * 256], ITEM_W * 4);
        S.has_lit_rim = 1;
    }
    if (getenv("EGG_SHOP_DEBUG")) {
        static int last = -1;
        int key = S.matched << 16 | S.count << 8 | cur;
        if (key != last) SDL_Log("SHOPDBG count %d top %d cur %d lit %d matched %d dx %d dy %d delta %d", S.count, top, cur, lit, S.matched, S.dx, S.dy, S.delta), last = key;
    }
    publish();
}

void shop_list_draw(uint32_t *main) {
    if (!S.on || !S.matched || S.away >= AWAY_FRAMES) return;
    static uint8_t mask[ITEM_W * ITEM_H];
    static int mask_item = -1, mask_id = -1;
    float max = (float)((S.count - SHOP_LIST_SHOWN) * ITEM_H);
    int off = (int)SDL_clamp(SDL_GetAtomicInt(&offset8) / 256.0f, 0.0f, max);
    for (int y = SHOP_LIST_TOP; y < SHOP_LIST_BOTTOM; y++) {
        int c = y - SHOP_LIST_TOP + off, i = c / ITEM_H, r = c % ITEM_H;
        if (i >= S.count) continue;
        if (i != mask_item || S.ids[i] != mask_id) name_mask(S.use, S.ids[i], S.delta, S.dx, S.dy, mask), mask_item = i, mask_id = S.ids[i];
        uint32_t *d = &main[y * 256 + SHOP_LIST_X];
        const uint32_t *steel = &S.steel[r * ITEM_W], *rim = &S.lit_rim[r * ITEM_W];
        int chosen = i == S.cur && S.has_lit_rim && r >= GAP && r < GAP + BUTTON_H; /* the gaps: steel's backdrop (the glow reaches them) */
        for (int x = 0; x < ITEM_W; x++) {
            int v = mask[r * ITEM_W + x];
            d[x] = v ? S.colour[v] : chosen && in_edge(x, r) ? rim[x] : steel[x];
        }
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

int shop_list_touch(int *bx, int *by) {
    int r = SDL_SetAtomicInt(&touch_row, 0);
    if (!r) return 0;
    *bx = SHOP_LIST_X + ITEM_W / 2, *by = FIRST_Y + (r - 1) * ITEM_H + ITEM_H / 2;
    return 1;
}

/* ov012 0x0212877c, the shop's input each frame (r0 the scene): a tapped item outside the game's four rows is
 * brought into them first (the first shown written, the rows and the panel drawn by the game's own routines), then
 * touched there by main.c, which the game takes as a finger choosing it (its help bar too). */
RT_API void rt_ct_shop_input(CPU *cpu);
void rt_ct_shop_input(CPU *cpu) {
    uint32_t obj = R[0];
    int p = SDL_GetAtomicInt(&pick);
    if (p && SDL_CompareAndSwapAtomicInt(&pick, p, 0) && S.on && p - 1 < S.count) {
        int i = p - 1, top = (int)rt_r32(obj + SHOP_TOP), t = SDL_clamp(top, i - SHOP_LIST_SHOWN + 1, i);
        if (t != top) { /* brought into the game's rows: its place written, its rows and panel drawn by the game */
            int cur = SDL_clamp((int)rt_r32(obj + SHOP_CUR), t, t + SHOP_LIST_SHOWN - 1);
            rt_w32(obj + SHOP_TOP, (uint32_t)t);
            rt_w32(obj + SHOP_CUR, (uint32_t)cur);
            rt_w32(obj + SHOP_ROW, (uint32_t)(cur - t));
            rt_call_game(cpu, SHOP_ROWS_DRAW | 1, obj, 0, 0);
            rt_call_game(cpu, SHOP_CHOSEN | 1, obj, 0, 0);
            R[0] = obj;
        }
        SDL_SetAtomicInt(&touch_row, 1 + i - t); /* then touched there, as a finger chooses it */
    }
    rt_call_wrapped(cpu, "ov012", 0x0212877cu);
}
