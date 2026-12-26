/* A list of the game's items drawn from its own data (see game_list.h).
 *
 * An item's id: its kind (high nibble: 0 weapon, 1 armor, 2 helm, 3 accessory, 4 item...) and number; main
 * 0x02040204 turns it into the string of the item names' text (main 0x0205fb2c: the first by kind). The text file
 * (msg/big/item.msg, or msg/small/sfc_item.msg: whichever the game's buttons show) is read as the ROM's file table
 * holds it (a Steam translation's when one is served), in the slot of the language the game runs in; its codes are
 * the glyphs of the message font of its folder (msgcmn.fnt, 2 bits a pixel: 1 and 2 the letter, 3 its shadow), and
 * that font's ASCII table gives the digits of a count (the game played in Japanese: its small font's wide digits, the
 * first string of msg/small/system.msg).
 *
 * The buttons are the game's own steel: at each pixel, one shown whose letters do not cover it there. The names'
 * place (and the counts', right-aligned) and colours are found once by matching the buttons the game shows. Game
 * thread (single_screen.c's compose). */
#include "game_list.h"

#include <string.h>

#include <SDL3/SDL.h>

#include "gfx_font.h"
#include "gfx_rom.h"
#include "rt.h"
#include "single_screen.h"
#include "ui_text.h"

#define ITEM_BASE GAME_ADDR(0x0205fb2cu, 0x0205fb4cu) /* main: u16 by kind (id >> 12), its first item's string (main 0x02040204) */
#define WINDOW_DESIGN GAME_ADDR(0x02072909u, 0x02072929u) /* main: bits 0-2, the Window Design (0-7) */
/* The names the player gave: 16 bytes each, the 7 characters then the Epoch, Shift-JIS (full-width Latin in the USA and
 * European games). The text's name codes NAME_CODE + k stand for name k (main 0x02038c38: the name's pointer). */
#define NAMES GAME_ADDR(0x02073150u, 0x02073170u)
#define NAME_CODE 0x177u
enum { GLYPHS = 48, SOURCE_COUNT = 2 };

/* A text file of item names and the font its codes are glyphs of. */
typedef struct Source {
    GfxBlob font_blob;
    GfxFont font;
    const uint8_t *msg;
    uint32_t msg_size;
    int slots, strings, ok, small; /* small: the small folder's font */
} Source;
static const char *const SOURCES[SOURCE_COUNT][2] = {{"msg/big/msgcmn.fnt", "msg/big/item.msg"},
                                                     {"msg/small/msgcmn.fnt", "msg/small/sfc_item.msg"}};
static Source src[SOURCE_COUNT];
static int ready; /* 1 read, -1 none there */

static uint32_t le32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static int open_source(Source *o, const char *font, const char *msg) {
    const GfxFile *ff = gfx_find(font), *mf = gfx_find(msg);
    if (!ff || !mf) return 0;
    o->font_blob = gfx_open(ff), o->small = strstr(font, "/small/") != NULL;
    const uint8_t *m = rt_rom.data + mf->offset; /* a text file: as it is */
    if (!gfx_read_font(&o->font_blob, &o->font) || mf->size < 16 || memcmp(m, "\0\0\0\0TEXT", 8)) return 0;
    o->msg = m, o->msg_size = mf->size, o->slots = m[8], o->strings = m[9] | m[10] << 8 | m[11] << 16;
    return o->ok = o->slots && 16 + 4ull * (uint64_t)o->slots * (uint64_t)o->strings <= o->msg_size;
}

static int load(void) {
    if (ready) return ready > 0;
    ready = -1;
    if (!gfx_find(SOURCES[0][0])) gfx_list_files();
    for (int i = 0; i < SOURCE_COUNT; i++)
        if (open_source(&src[i], SOURCES[i][0], SOURCES[i][1])) ready = 1;
    return ready > 0;
}

/* The text file's slot for the language the game runs in (USA and Europe: English 1, French 3; Japan: Japanese 0, English 1). */
static int lang_slot(const Source *o) {
    if (o->slots < 4) return o->slots > 1 && rt_language() == LANGUAGE_ID_ENGLISH;
    return rt_language() == LANGUAGE_ID_FRENCH ? 3 : 1;
}

/* The glyphs of string s (at most GLYPHS); their count. */
/* The glyph of ASCII letter a in the font (its ASCII table, after the header); -1 if it lacks one. */
static int ascii_glyph(const Source *o, int a) {
    const uint8_t *t = o->font.data + 12 + 2 * (a & 0xFF);
    int gl = t[0] | t[1] << 8;
    return gl < o->font.count ? gl : -1;
}

/* Name k the player gave (a name code in a text, as the Bestiary's Magus) as glyphs, at most cap: its ASCII and
 * full-width Latin letters, digits and spaces through the font's ASCII table; their count. */
static int player_name_glyphs(const Source *o, int k, int *g, int cap) {
    int n = 0;
    for (uint32_t a = NAMES + 16u * (uint32_t)k, end = a + 16; a < end && n < cap;) {
        int c = rt_r8(a++);
        if (!c) break;
        if (c >= 0x80) { /* Shift-JIS: two bytes */
            int w = c << 8 | rt_r8(a++);
            c = w == 0x8140                  ? ' '
                : w >= 0x824F && w <= 0x8258 ? '0' + (w - 0x824F)
                : w >= 0x8260 && w <= 0x8279 ? 'A' + (w - 0x8260)
                : w >= 0x8281 && w <= 0x829A ? 'a' + (w - 0x8281)
                                             : -1;
        }
        int gl = c >= 0 ? ascii_glyph(o, c) : -1;
        if (gl >= 0) g[n++] = gl;
    }
    return n;
}

static int slot_glyphs(const Source *o, int s, int slot, int *g, int cap) {
    if (s < 0 || s >= o->strings) return 0;
    uint32_t i = (uint32_t)(s * o->slots + slot), total = (uint32_t)(o->slots * o->strings);
    uint32_t a = le32(o->msg + 16 + 4 * i), b = i + 1 < total ? le32(o->msg + 20 + 4 * i) : o->msg_size;
    if (a > b || b > o->msg_size) return 0;
    int n = 0;
    for (uint32_t p = a; p < b && n < cap;) { /* UTF-8 over the game's codes; the last byte ends it */
        const uint8_t *m = o->msg;
        uint32_t c = m[p];
        if (c < 0x80 || c >= 0xF0) p++;
        else if (c < 0xE0 && p + 1 < b) c = (c & 0x1F) << 6 | (m[p + 1] & 0x3F), p += 2;
        else if (p + 2 < b) c = (c & 0x0F) << 12 | (uint32_t)(m[p + 1] & 0x3F) << 6 | (m[p + 2] & 0x3F), p += 3;
        else p++;
        if (p >= b) break; /* the end code */
        if ((int)c < o->font.count) g[n++] = (int)c;
        else if (c >= NAME_CODE && c < NAME_CODE + 8) n += player_name_glyphs(o, (int)(c - NAME_CODE), g + n, cap - n);
        /* other control codes left out */
    }
    return n;
}

static Source *text_source(const char *msg, int fs);

static int name_glyphs(const Source *o, int s, int *g) { return slot_glyphs(o, s, lang_slot(o), g, GLYPHS); }

/* The glyphs of number v in the font; their count, 0 if it lacks a digit. */
static int number_glyphs(const Source *o, int v, int *g) {
    char s[12];
    int n = SDL_snprintf(s, sizeof s, "%d", v);
    for (int i = 0; i < n; i++)
        if ((g[i] = ascii_glyph(o, (uint8_t)s[i])) < 0) return 0;
    return n;
}

static int item_string(uint16_t id) { return (int)rt_r16(ITEM_BASE + 2u * (uint32_t)(id >> 12)) + (id & 0xFFF); }

/* Glyph g as the game draws it: a font mod's letter, else the ROM's; 0 if the font lacks it. */
typedef struct Letter { const uint8_t *drawn, *rom; int adv, w; } Letter;
static int letter(const Source *o, int g, Letter *l) {
    l->rom = gfx_font_glyph(&o->font, g);
    if (!l->rom) return 0;
    l->adv = l->rom[0], l->w = l->rom[1] * 8 / o->font.bpp;
    l->drawn = gfxfont_drawn(o->small, g, &l->adv);
    if (l->drawn) l->w = GFXFONT_DRAWN_W;
    return 1;
}

static int letter_px(const Source *o, const Letter *l, int x, int y) {
    return l->drawn ? l->drawn[y * GFXFONT_DRAWN_W + x] : gfx_font_px(&o->font, l->rom, x, y);
}

/* The HD art of pixel (x, y) of a letter whose art is tiles (gfxfont_art; 0: none), as ss_letter takes it. */
static uint32_t art_at(uint32_t tiles, int x, int y) {
    return tiles ? (tiles + (uint32_t)((y >> 3) * 2 + (x >> 3))) << 8 | (uint32_t)(x & 7) << 5 | (uint32_t)(y & 7) << 2 : 0;
}

static int width_of(const Source *o, const int *g, int n) {
    int w = 0;
    for (int k = 0; k < n; k++) {
        Letter l;
        if (letter(o, g[k], &l)) w += l.adv;
    }
    return w;
}

/* Glyphs g drawn as pixel values (0-3) into a band-sized mask (width w) from (x, y), inside the button's edge; their HD art into art
 * (as large; NULL: not asked). */
static void glyphs_mask(const Source *o, const int *g, int n, int x, int y0, int w, uint8_t *mask, uint32_t *art) {
    for (int k = 0; k < n; k++) {
        Letter l;
        if (!letter(o, g[k], &l)) continue;
        uint32_t tiles = art ? gfxfont_art(o->small, g[k]) : 0;
        for (int y = 0; y < o->font.height; y++)
            for (int gx = 0; gx < l.w; gx++) {
                int v = letter_px(o, &l, gx, y), px = x + gx, py = y0 + y;
                if (v && px >= GL_EDGE && px < w - GL_EDGE && py >= GL_GAP + GL_EDGE && py < GL_GAP + GL_BUTTON_H - GL_EDGE) {
                    mask[py * w + px] = (uint8_t)v;
                    if (art) art[py * w + px] = art_at(tiles, gx, y);
                }
            }
        x += l.adv;
    }
}

/* The glyphs of count v and, in *o, their font: the names' (*o as given), or (wide) that of the wide digits; how many, 0
 * if a digit is missing. */
static int count_glyphs(const Source **o, int wide, int v, int *g) {
    int n = number_glyphs(*o, v, g), digits[GLYPHS];
    if (!wide) return n;
    const Source *w = text_source("system.msg", 1);
    if (!w || name_glyphs(w, 0, digits) != 10) return 0;
    char s[12];
    n = SDL_snprintf(s, sizeof s, "%d", v);
    for (int i = 0; i < n; i++) g[i] = digits[s[i] - '0'];
    *o = w;
    return n;
}

/* Item i's name (at the place found, or the one given) and count into a band-sized mask. */
static void item_mask(const GameList *l, const Source *o, int i, int delta, int dx, int dy, int rx, int cdy, int wide, uint8_t *mask, uint32_t *art) {
    int g[GLYPHS], n = name_glyphs(o, item_string(l->ids[i]) + delta, g);
    memset(mask, 0, (size_t)(l->bw * GL_PITCH));
    glyphs_mask(o, g, n, dx, dy, l->bw, mask, art);
    if (rx >= 0 && l->counts[i] >= 0 && (n = count_glyphs(&o, wide, l->counts[i], g)) > 0)
        glyphs_mask(o, g, n, rx - width_of(o, g, n), cdy, l->bw, mask, art);
}

/* ---- matching the game's buttons ---- */

const uint32_t *gl_band(const GameList *l, const uint32_t *bottom, int k) {
    return &bottom[(l->first_y + k * GL_PITCH) * 256 + l->bx];
}

/* The chosen frame's teal (it glows up to 0xb5efef): no Window Design's button edge is. */
int gl_teal(uint32_t p) {
    int r = p & 0xFF, g = p >> 8 & 0xFF, b = p >> 16 & 0xFF;
    return g >= r + 40 && b >= r + 40;
}

int gl_lit_row(const GameList *l, const uint32_t *bottom) {
    int lit = -1;
    for (int k = 0; k < l->shown; k++) {
        if (!gl_teal(gl_band(l, bottom, k)[(GL_GAP + GL_BUTTON_H / 2) * 256])) continue;
        if (lit >= 0) return -1;
        lit = k;
    }
    return lit;
}

static int in_edge(const GameList *l, int x, int y) {
    return x < GL_EDGE || x >= l->bw - GL_EDGE || y < GL_GAP + GL_EDGE || y >= GL_GAP + GL_BUTTON_H - GL_EDGE;
}

/* How many of the masks' pixels the rows shown have in one colour per value (want: those colours, found as it
 * goes); total: the pixels looked at. */
static int agreement(const GameList *l, const uint32_t *bottom, uint8_t (*masks)[GL_MAX_W * GL_PITCH], int rows,
                     uint32_t *want, int *total) {
    int same = 0;
    *total = 0;
    for (int k = 0; k < rows; k++) {
        const uint32_t *s = gl_band(l, bottom, k);
        for (int i = 0; i < l->bw * GL_PITCH; i++) {
            int v = masks[k][i];
            if (!v) continue;
            uint32_t p = s[i / l->bw * 256 + i % l->bw];
            if (!want[v]) want[v] = p;
            (*total)++, same += p == want[v];
        }
    }
    return same;
}

static int match(GameList *l, const uint32_t *bottom, int top, int lit) {
    static uint8_t masks[8][GL_MAX_W * GL_PITCH];
    if (!load() || l->bw > GL_MAX_W) return 0;
    int rows = SDL_min(SDL_min(l->shown, 8), l->count - top), best = 0, bsrc = 0, bdx = 0, bdy = 0, bdelta = 0, total;
    for (int si = 0; si < SOURCE_COUNT; si++)
        for (int delta = -1; delta <= 0 && src[si].ok; delta++)
            for (int dy = GL_GAP; dy <= GL_GAP + GL_BUTTON_H - src[si].font.height; dy++)
                for (int dx = GL_EDGE; dx <= 40; dx++) {
                    uint32_t want[4] = {0};
                    for (int k = 0; k < rows; k++) item_mask(l, &src[si], top + k, delta, dx, dy, -1, 0, 0, masks[k], NULL);
                    int same = agreement(l, bottom, masks, rows, want, &total);
                    if (total >= 40 && same * 100 >= total * 97 && same > best)
                        best = same, bsrc = si, bdx = dx, bdy = dy, bdelta = delta;
                }
    if (!best) return 0;
    const Source *o = &src[bsrc];
    uint32_t colour[4] = {0};
    for (int k = 0; k < rows; k++) item_mask(l, o, top + k, bdelta, bdx, bdy, -1, 0, 0, masks[k], NULL);
    agreement(l, bottom, masks, rows, colour, &total);
    /* the counts, right-aligned: where all the masks keep the names' colours with the most pixels */
    int brx = -1, bcdy = bdy, cbest = 0, any = 0, wide = 0;
    for (int k = 0; k < rows; k++) any |= l->counts[top + k] >= 0;
    for (int w = 0; w < 2 && any && brx < 0; w++) {
        const Source *ds = o;
        int g[GLYPHS];
        if (w && !count_glyphs(&ds, 1, 0, g)) break; /* no wide digits */
        wide = w;
        for (int cdy = bdy - 2; cdy <= bdy + 2; cdy++)
            for (int rx = l->bw / 2; rx <= l->bw - GL_EDGE; rx++) {
                uint32_t want[4];
                memcpy(want, colour, sizeof want);
                for (int k = 0; k < rows; k++) item_mask(l, o, top + k, bdelta, bdx, bdy, rx, cdy, w, masks[k], NULL);
                int same = agreement(l, bottom, masks, rows, want, &total);
                if (same * 100 >= total * 97 && same > cbest) cbest = same, brx = rx, bcdy = cdy;
            }
    }
    if (any && brx < 0) return 0;
    l->src = bsrc, l->dx = bdx, l->dy = bdy, l->delta = bdelta, l->count_rx = brx, l->count_dy = bcdy, l->count_wide = wide;
    memcpy(l->colour, colour, sizeof colour);
    for (int k = 0; k < rows; k++) item_mask(l, o, top + k, bdelta, bdx, bdy, brx, bcdy, wide, masks[k], NULL);
    for (int y = 0; y < GL_PITCH; y++) /* the steel: a button's showing no letter there (the edge: an unlit one's) */
        for (int x = 0; x < l->bw; x++) {
            int got = 0;
            for (int k = 0; k < rows && !got; k++) {
                if (masks[k][y * l->bw + x] || (k == lit && in_edge(l, x, y))) continue;
                l->steel[y * l->bw + x] = gl_band(l, bottom, k)[y * 256 + x], got = 1;
            }
            if (!got) l->steel[y * l->bw + x] = x ? l->steel[y * l->bw + x - 1] : 0; /* letters on all: beside */
        }
    l->matched = 1;
    return 1;
}

void gl_match(GameList *l, const uint32_t *bottom, int top, int lit) {
    int look = 1 + ((rt_r8(WINDOW_DESIGN) & 7) | rt_language() << 3);
    uint32_t letters = gfxfont_stamp();
    if (l->look != look || l->letters != letters) l->look = look, l->letters = letters, l->matched = l->tried = 0;
    if (!l->matched && l->tried < 3) l->tried++, match(l, bottom, top, lit);
}

void gl_keep_rim(GameList *l, const uint32_t *bottom, int lit) {
    if (lit < 0) return;
    for (int y = 0; y < GL_PITCH; y++) memcpy(&l->lit_rim[y * l->bw], &gl_band(l, bottom, lit)[y * 256], (size_t)l->bw * 4);
    l->has_lit_rim = 1;
}

void gl_draw(const GameList *l, uint32_t *main, int off, int cur) {
    if (!l->matched) return;
    static uint8_t mask[GL_MAX_W * GL_PITCH];
    static uint32_t art[GL_MAX_W * GL_PITCH], mask_letters;
    static const GameList *mask_list;
    static int mask_item = -1, mask_id = -1, mask_n = -2;
    for (int y = l->my0; y < l->my1; y++) {
        int c = y - l->my0 + off, i = c / GL_PITCH, r = c % GL_PITCH;
        if (i >= l->count) continue;
        if (mask_list != l || mask_letters != l->letters || i != mask_item || l->ids[i] != mask_id || l->counts[i] != mask_n) {
            item_mask(l, &src[l->src], i, l->delta, l->dx, l->dy, l->count_rx, l->count_dy, l->count_wide, mask, art);
            mask_list = l, mask_letters = l->letters, mask_item = i, mask_id = l->ids[i], mask_n = l->counts[i];
        }
        uint32_t *d = &main[y * 256 + l->mx];
        const uint32_t *steel = &l->steel[r * l->bw], *rim = &l->lit_rim[r * l->bw];
        int chosen = i == cur && l->has_lit_rim && r >= GL_GAP && r < GL_GAP + GL_BUTTON_H; /* the gaps: backdrop */
        ss_painted(d, l->bw);
        for (int x = 0; x < l->bw; x++) {
            int v = mask[r * l->bw + x];
            d[x] = v ? l->colour[v] : chosen && in_edge(l, x, r) ? rim[x] : steel[x];
            if (v) ss_letter(&d[x], art[r * l->bw + x], steel[x], l->colour);
        }
    }
}

/* ---- text from any of the game's text files, for other lists (extras_list.c) ---- */

enum { TEXT_FILES = 9 };
static struct { char msg[48]; Source o[SOURCE_COUNT]; int tried; } texts[TEXT_FILES];

/* The text file msg (a name in msg/big and msg/small) with each folder's font; NULL if neither is read. */
static Source *text_source(const char *msg, int fs) {
    for (int i = 0; i < TEXT_FILES; i++) {
        if (!texts[i].tried) {
            SDL_strlcpy(texts[i].msg, msg, sizeof texts[i].msg);
            texts[i].tried = 1;
            if (!gfx_find("msg/big/msgcmn.fnt")) gfx_list_files();
            static const char *const dirs[SOURCE_COUNT] = {"msg/big/", "msg/small/"};
            for (int k = 0; k < SOURCE_COUNT; k++) {
                char font[64], path[96];
                SDL_snprintf(font, sizeof font, "%smsgcmn.fnt", dirs[k]);
                /* the small folder's items: sfc_item.msg */
                SDL_snprintf(path, sizeof path, "%s%s%s", dirs[k], k && !SDL_strcmp(msg, "item.msg") ? "sfc_" : "", msg);
                open_source(&texts[i].o[k], font, path);
            }
        }
        if (!SDL_strcmp(texts[i].msg, msg)) return texts[i].o[fs].ok ? &texts[i].o[fs] : NULL;
    }
    return NULL;
}

int gl_text_glyphs(const char *msg, int fs, int s, int *g) {
    const Source *o = text_source(msg, fs);
    return o ? name_glyphs(o, s, g) : 0;
}

int gl_text_number(const char *msg, int fs, const char *digits, int *g) {
    const Source *o = text_source(msg, fs);
    int n = 0, wide[GLYPHS];
    if (o && fs && !SDL_strcmp(msg, "system.msg") && name_glyphs(o, 0, wide) == 10) { /* its string 0: the wide digits */
        for (; digits[n] && n < GLYPHS; n++) g[n] = wide[digits[n] - '0'];
        return n;
    }
    for (; o && digits[n] && n < GLYPHS; n++)
        if ((g[n] = ascii_glyph(o, (uint8_t)digits[n])) < 0) return 0;
    return o ? n : 0;
}

int gl_text_width(const char *msg, int fs, const int *g, int n) {
    const Source *o = text_source(msg, fs);
    return o ? width_of(o, g, n) : 0;
}

int gl_text_height(const char *msg, int fs) {
    const Source *o = text_source(msg, fs);
    return o ? o->font.height : 0;
}

void gl_text_put(const char *msg, int fs, const int *g, int n, int x, int y, uint8_t *mask, uint32_t *art, int w, int h) {
    const Source *o = text_source(msg, fs);
    for (int k = 0; o && k < n; k++) {
        Letter l;
        if (!letter(o, g[k], &l)) continue;
        uint32_t tiles = art ? gfxfont_art(o->small, g[k]) : 0;
        for (int gy = 0; gy < o->font.height; gy++)
            for (int gx = 0; gx < l.w; gx++) {
                int v = letter_px(o, &l, gx, gy), px = x + gx, py = y + gy;
                if (!v || px < 0 || px >= w || py < 0 || py >= h) continue;
                mask[py * w + px] = (uint8_t)v;
                if (art) art[py * w + px] = art_at(tiles, gx, gy);
            }
        x += l.adv;
    }
}

int gl_item_text(const char *msg, uint16_t id, const uint32_t *bottom, int x, int y, int x1, uint8_t *mask, int w, int h) {
    const Source *o = text_source(msg, 0);
    int g[96], s = (int)rt_r16(ITEM_BASE + 2u * (uint32_t)(id >> 12)) + (id & 0xFFF);
    for (int slot = 0; o && slot < o->slots; slot++) { /* each language's: the Japanese game's English is its slot 1 */
        int n = slot_glyphs(o, s, slot, g, (int)SDL_arraysize(g)), seen = 0, same = 0;
        if (!n) continue;
        memset(mask, 0, (size_t)(w * h));
        gl_text_put(msg, 0, g, n, x, 0, mask, NULL, w, h);
        for (int i = 0; i < w * h; i++) {
            if (!mask[i] || i % w >= x1) continue;
            seen++, same += bottom[(y + i / w) * 256 + i % w] == (mask[i] == 3 ? 0xFF000000u : 0xFFFFFFFFu);
        }
        if (seen >= 40 && same == seen) return x + width_of(o, g, n);
    }
    return 0;
}

/* ---- the finger ---- */

static SDL_AtomicInt pub;       /* on: 1 << 24 | count << 16 | top << 8 | cur; else 0 */
static SDL_AtomicInt geometry;  /* my0 | view << 8 | touch_x << 16 | first_y << 24 */
static SDL_AtomicInt offset8;   /* the scroll, in 1/256 rows */
static SDL_AtomicInt pick;      /* 1 + an item */
static SDL_AtomicInt touch_row; /* 1 + a row */

void gl_publish(const GameList *l, int on, int top, int cur) {
    if (on) SDL_SetAtomicInt(&geometry, l->my0 | (l->my1 - l->my0) << 8 | (l->bx + l->bw / 2) << 16 | l->first_y << 24);
    SDL_SetAtomicInt(&pub, on ? 1 << 24 | SDL_min(l->count, 255) << 16 | (top & 0xFF) << 8 | (cur & 0xFF) : 0);
    if (!on) SDL_SetAtomicInt(&pick, 0);
}

int gl_place(GlPlace *p) {
    int v = SDL_GetAtomicInt(&pub), g = SDL_GetAtomicInt(&geometry);
    if (!v) return 0;
    *p = (GlPlace){v >> 16 & 0xFF, v >> 8 & 0xFF, v & 0xFF, g & 0xFF, g >> 8 & 0xFF, g >> 16 & 0xFF, g >> 24 & 0xFF};
    return 1;
}

void gl_set_offset(float offset) { SDL_SetAtomicInt(&offset8, (int)(offset * 256.0f)); }

int gl_offset(const GameList *l) {
    float max = (float)SDL_max(l->count * GL_PITCH - (l->my1 - l->my0), 0);
    return (int)SDL_clamp(SDL_GetAtomicInt(&offset8) / 256.0f, 0.0f, max);
}

void gl_pick(int item) { SDL_SetAtomicInt(&pick, 1 + item); }

int gl_take_pick(void) { return SDL_SetAtomicInt(&pick, 0) - 1; }

void gl_touch_row(int k) { SDL_SetAtomicInt(&touch_row, 1 + k); }

int gl_touch(int *bx, int *by) {
    int r = SDL_SetAtomicInt(&touch_row, 0), g = SDL_GetAtomicInt(&geometry);
    if (!r) return 0;
    *bx = g >> 16 & 0xFF, *by = (g >> 24 & 0xFF) + (r - 1) * GL_PITCH + GL_PITCH / 2;
    return 1;
}
