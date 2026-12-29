/* Font mods: HD message fonts and TrueType / OpenType fonts (mods/graphics/fonts, read by gfx_mod.c).
 *
 * The game draws text letter by letter into tile buffers in RAM, which it copies to VRAM later: main 0x0203d518
 * (font, buffer, width in tiles, glyph, then on the stack x, y and colour) puts one glyph of a message font
 * (msgcmn.fnt, 2 bits per pixel; format: gfx_rom.c) at pixel (x, y) of a buffer of 4-bit tiles laid in rows of
 * `width` tiles, and returns its advance width; main 0x0203d4fc (font, glyph) returns the advance width alone, which
 * every layout of text asks for. A font object's first word points at the font file in RAM. Each glyph row (16
 * pixels at most) is spread over the 3 tiles from x / 8 on; per pixel value: 0 leaves the buffer's pixel, 1 and 2
 * become colours 2c + 2 and 2c + 3 of the call's colour c, 3 (the shadow) is ORed with colour 1 (with c = 6: 15, on
 * every 4th pixel of a tile row). rt_font_draw_glyph and rt_font_advance wrap them while a font mod is loaded.
 *
 * A .ttf / .otf in a font's folder replaces its glyphs that show a character it has: the font's ASCII table, and
 * characters the .txt's third column gives (gfxfont_set_char). Its letters are drawn in the game's style: pixels
 * at least half covered (a quarter at the original size) are the letter, the shadow follows it one pixel right
 * and down, the advance is the font's own plus that pixel. Their height is the font's ascent to descent: System
 * Settings' Big / Small font size in half pixels, else its folder's font.ini (gfxfont_set_size), else the line's
 * rows 1 to height - 2 (a pixel font: the nearest height on its grid, letter_px); centred there. Glyphs it does not replace stay the ROM's.
 *
 * HD letters: what each draw puts in each tile is kept, by the tile's RAM address: the tile's pixels before the
 * first draw and the draws since (glyph, place, colour), started again when the tile no longer holds what the last
 * draw left (the buffer was cleared or written otherwise). After each draw the touched tiles' HD art is composed
 * from them, the HD glyphs (a TrueType font's at the screens' scale, an HD .png's, or the ROM's upscaled) drawn
 * over the tile's pixels by the same rules, and kept in a table of its own keyed on the tile's bytes, which
 * gfxmod_find looks in after the HD images' table: the tile is found again wherever the buffer is copied to. Letters
 * alike at the DS's size (an l and an i of thin strokes) would give one tile two arts: the later one has a letter's
 * pixel changed in the buffer, hidden under its HD art, so its bytes are its own (compose). The
 * table holds FT_SLOTS tiles; when it is full, those the screens have not shown for a second are dropped (else the
 * older half). Their pixels are never freed, so a frame being drawn from them (display.c) reads stale art at worst. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "dispatch.h"
#include "display.h"
#include "gfx_font.h"
#include "gfx_rom.h"
#include "mm_dialog.h"
#include "rt.h"

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif
#include "third_party/stb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#define DRAW_GLYPH GAME_ADDR(0x0203d518u, 0x0203d548u)
#define ADVANCE GAME_ADDR(0x0203d4fcu, 0x0203d52cu)
#define FONTS 4
#define GLYPH_W 16 /* pixels of a glyph row the game draws */
#define HEIGHT_MAX 16
#define SCALE_MAX 8
#define TTF_SCALE_MAX 4 /* TrueType letters: sharp enough, and the frames drawn from HD art stay cheap */

/* ---- the fonts ---- */

typedef struct Glyph {
    uint32_t gen;                          /* built for this generation of its font (0: not yet) */
    int adv;
    uint8_t native[HEIGHT_MAX][GLYPH_W];   /* pixel values 0-3 */
    uint8_t *hd;                           /* GLYPH_W * scale x height * scale; NULL: no HD */
    int scale;
} Glyph;

typedef struct Font {
    char path[128];
    int height, count, cell_w;
    uint16_t ascii[128];
    uint32_t *chars;               /* by glyph: a character, 0 none */
    uint8_t *png;                  /* HD .png: the glyph sheet at png_scale, values 0-3 */
    int png_scale, png_w;
    uint8_t *ttf;                  /* TrueType file */
    stbtt_fontinfo info;
    int ascent, descent;
    Glyph *glyphs;
    uint32_t gen, key, data;       /* key: what the glyphs were built for; data: the font file in RAM */
    int small;                     /* the small font (msg/small): its own size setting */
    int size;                      /* font.ini's height of the letters, in half pixels; 0 none */
    int grid;                      /* TrueType: the pixel grid its outlines and advances keep, in units; 0 none */
    uint32_t *extra;               /* letters past the font's own (gfxfont_extra): their characters */
    Glyph *extra_glyphs;
    int extra_count, extra_cap;
    uint16_t *extra_of;            /* by character (BMP): its extra letter + 1, 0 none */
} Font;

/* A letter's HD art as tiles (gfxfont_art); its pixels never freed, as ft's. */
typedef struct Art { GfxHdTile tile[4]; uint8_t *px; uint32_t gen; } Art;

static Font fonts[FONTS];
static uint32_t ft_gen; /* changes with any font's glyphs: older HD tiles are drawn over (ft_put) */
static Art *arts[FONTS]; /* by font, by glyph */
static int font_count, any_ttf[2];

/* TrueType fonts for letters past the fonts' own, tried in order after a font mod's own .ttf. */
typedef struct Face { uint8_t *data; stbtt_fontinfo info; int ascent, descent; } Face;
#define FACES 6
static Face faces[FACES];
static int face_count;
static SDL_SpinLock faces_lock; /* the modern menus read them on the host thread (gfxfont_menu_glyph) */
static SDL_AtomicInt extras_on;
static SDL_AtomicInt view_scale;

static Font *font_for(const char *path) {
    for (int i = 0; i < font_count; i++) {
        if (!strcmp(fonts[i].path, path)) return &fonts[i];
    }
    const GfxFile *file = gfx_find(path);
    if (!file || font_count == FONTS) return NULL;
    GfxBlob b = gfx_open(file);
    GfxFont gf;
    Font *f = NULL;
    if (gfx_read_font(&b, &gf) && gf.height <= HEIGHT_MAX && gf.bpp == 2) {
        f = &fonts[font_count++];
        memset(f, 0, sizeof *f);
        snprintf(f->path, sizeof f->path, "%s", path);
        f->small = strstr(path, "/small/") != NULL;
        f->height = gf.height, f->count = gf.count, f->cell_w = gf.cell_w;
        f->chars = calloc((size_t)gf.count, sizeof *f->chars);
        f->glyphs = calloc((size_t)gf.count, sizeof *f->glyphs);
        for (int c = 0; c < 128; c++) f->ascii[c] = (uint16_t)gfx_le16(gf.data + 12 + c * 2);
        for (int c = 32; c < 127; c++) {
            if (f->ascii[c] < gf.count && !f->chars[f->ascii[c]]) f->chars[f->ascii[c]] = (uint32_t)c;
        }
    }
    gfx_close(&b);
    return f;
}

void gfxfont_set_hd(const char *path, int scale, uint8_t *px) {
    Font *f = font_for(path);
    if (!f || scale < 2 || scale > SCALE_MAX) {
        free(px);
        return;
    }
    free(f->png);
    f->png = px, f->png_scale = scale, f->png_w = GFX_FONT_COLUMNS * f->cell_w * scale;
}

static int gcd(int a, int b) {
    a = SDL_abs(a), b = SDL_abs(b);
    while (b) { int t = a % b; a = b, b = t; }
    return a;
}

/* A pixel font's grid (units): what every printable ASCII letter's outline points and advance are a multiple of,
 * with the letters' height (em, ascent to descent) at most 64 of it; 0 for other fonts. */
static int pixel_grid(const stbtt_fontinfo *info, int em) {
    int g = 0;
    for (int c = 33; c < 127; c++) {
        int aw, lsb;
        stbtt_GetCodepointHMetrics(info, c, &aw, &lsb);
        g = gcd(gcd(g, aw), lsb);
        stbtt_vertex *v;
        int n = stbtt_GetCodepointShape(info, c, &v);
        for (int i = 0; i < n; i++) g = gcd(gcd(gcd(gcd(g, v[i].x), v[i].y), v[i].cx), v[i].cy);
        stbtt_FreeShape(info, v);
    }
    return g && em / g <= 64 ? g : 0;
}

int gfxfont_set_ttf(const char *path, const char *file) {
    Font *f = font_for(path);
    size_t n;
    void *data = f ? SDL_LoadFile(file, &n) : NULL;
    if (!data) return 0;
    stbtt_fontinfo info;
    int at = stbtt_GetFontOffsetForIndex(data, 0);
    if (at < 0 || !stbtt_InitFont(&info, data, at)) {
        SDL_free(data);
        return 0;
    }
    SDL_free(f->ttf);
    f->ttf = data, f->info = info;
    int gap;
    stbtt_GetFontVMetrics(&info, &f->ascent, &f->descent, &gap);
    if (f->ascent <= f->descent) f->ascent = f->descent + 1;
    f->grid = pixel_grid(&info, f->ascent - f->descent);
    any_ttf[f->small] = 1;
    return 1;
}

void gfxfont_set_char(const char *path, int g, uint32_t c) {
    Font *f = font_for(path);
    if (f && g >= 0 && g < f->count) f->chars[g] = c;
}

void gfxfont_set_size(const char *path, int half_px) {
    Font *f = font_for(path);
    if (f && half_px > 0) f->size = half_px;
}

int gfxfont_fallback(const char *file) {
    size_t n;
    void *data = face_count < FACES ? SDL_LoadFile(file, &n) : NULL;
    if (!data) return 0;
    SDL_LockSpinlock(&faces_lock);
    Face *fc = &faces[face_count];
    int at = stbtt_GetFontOffsetForIndex(data, 0), gap;
    if (at < 0 || !stbtt_InitFont(&fc->info, data, at)) {
        SDL_UnlockSpinlock(&faces_lock);
        SDL_free(data);
        return 0;
    }
    fc->data = data;
    stbtt_GetFontVMetrics(&fc->info, &fc->ascent, &fc->descent, &gap);
    if (fc->ascent <= fc->descent) fc->ascent = fc->descent + 1;
    face_count++;
    SDL_UnlockSpinlock(&faces_lock);
    return 1;
}

/* The glyph number of character c: the character itself from 0x1000 up, those below at 0xE000 + c (where the
 * private use characters were, which get none); -1 none. A fixed function of the character, so the game's text in
 * RAM (a save state's too) means the same letters whatever order a session met them in. */
static int extra_number(uint32_t c) {
    if (c >= 0xE000 && c <= 0xEFFF) return -1;
    return c < 0x1000 ? 0xE000 + (int)c : c <= 0xFFFD ? (int)c : -1;
}

static Glyph *extra_glyph(Font *f, int i);

/* Font f's extra letter for glyph number g (>= GFXFONT_EXTRA); NULL when this session has none. */
static Glyph *extra_for(Font *f, int g) {
    uint32_t c = g >= 0xE000 && g <= 0xEFFF ? (uint32_t)(g - 0xE000) : (uint32_t)g;
    if (g > 0xFFFF || !f->extra_of || !f->extra_of[c]) return NULL;
    return extra_glyph(f, f->extra_of[c] - 1);
}

int gfxfont_extra(int small, uint32_t c) {
    Font *f = font_for(small ? "msg/small/msgcmn.fnt" : "msg/big/msgcmn.fnt");
    int g = extra_number(c);
    if (!f || g < 0) return -1;
    if (!f->extra_of && !(f->extra_of = calloc(0x10000, sizeof *f->extra_of))) return -1;
    if (f->extra_of[c]) return g;
    int have = f->ttf && stbtt_FindGlyphIndex(&f->info, (int)c);
    for (int k = 0; !have && k < face_count; k++) have = stbtt_FindGlyphIndex(&faces[k].info, (int)c) != 0;
    if (!have || f->extra_count == 0xFFFF) return -1;
    if (f->extra_count == f->extra_cap) {
        int cap = f->extra_cap ? f->extra_cap * 2 : 256;
        uint32_t *e = realloc(f->extra, (size_t)cap * sizeof *e);
        if (e) f->extra = e;
        Glyph *g = e ? realloc(f->extra_glyphs, (size_t)cap * sizeof *g) : NULL;
        if (!g) return -1;
        memset(g + f->extra_cap, 0, (size_t)(cap - f->extra_cap) * sizeof *g);
        f->extra_glyphs = g, f->extra_cap = cap;
    }
    f->extra[f->extra_count] = c;
    f->extra_of[c] = (uint16_t)(f->extra_count + 1);
    f->extra_count++;
    SDL_SetAtomicInt(&extras_on, 1);
    return g;
}

void gfxfont_extra_reset(void) {
    for (int i = 0; i < font_count; i++) {
        Font *f = &fonts[i];
        for (int k = 0; k < f->extra_count; k++) free(f->extra_glyphs[k].hd), f->extra_glyphs[k].hd = NULL, f->extra_glyphs[k].gen = 0;
        f->extra_count = 0;
        if (f->extra_of) memset(f->extra_of, 0, 0x10000 * sizeof *f->extra_of);
    }
    SDL_LockSpinlock(&faces_lock);
    for (int k = 0; k < face_count; k++) SDL_free(faces[k].data);
    face_count = 0;
    SDL_UnlockSpinlock(&faces_lock);
    ft_gen++;
    SDL_SetAtomicInt(&extras_on, 0);
}

int gfxfont_has_ttf(int small) { return any_ttf[!!small]; }

int gfxfont_extras(void) { return SDL_GetAtomicInt(&extras_on); }

int gfxfont_hd_scale(void) {
    int s = 0;
    for (int i = 0; i < font_count; i++) s = SDL_max(s, fonts[i].ttf || fonts[i].extra_count ? TTF_SCALE_MAX : fonts[i].png_scale);
    return s;
}

void gfxfont_view_scale(int scale) { SDL_SetAtomicInt(&view_scale, SDL_clamp(scale, 1, SCALE_MAX)); }

/* The height of a font file's letters (ascent to descent), in pixels. By default the line's rows 1 to height - 2, or for
 * a pixel font (pixel_grid) the nearest height at which its grid is a whole number of pixels, or a half, third or
 * quarter of one: between, its letters rounded unevenly (ChronoType's 64-unit grid at the small font's 6 px: a 4 two
 * pixels wider than a 5, so LV 51 came out squashed and LV 45 not; at 6.5 px each grid step is half a pixel). */
static float letter_px(const Font *f) {
    int v = display_setting_get(f->small ? SET_FONT_SMALL : SET_FONT_BIG);
    if (v) return (float)(FONT_SIZE_MIN2 + v - 1) / 2;
    if (f->size) return (float)f->size / 2;
    float fit = (float)(f->height - 2);
    if (!f->grid) return fit;
    static const float per_cell[] = {1.0f / 4, 1.0f / 3, 1.0f / 2, 1, 2, 3};
    float cells = (float)(f->ascent - f->descent) / (float)f->grid, best = fit, off = 1e9f;
    for (size_t i = 0; i < SDL_arraysize(per_cell); i++) {
        float px = cells * per_cell[i];
        if (SDL_fabsf(px - fit) < off - 0.01f) best = px, off = SDL_fabsf(px - fit);
    }
    return best;
}

/* The scale a font's HD glyphs are drawn at (0: none). */
static int font_scale(const Font *f) {
    if (f->ttf || f->extra_count) {
        int s = SDL_GetAtomicInt(&view_scale);
        return s ? SDL_min(s, TTF_SCALE_MAX) : 2;
    }
    return f->png_scale;
}

/* A TrueType glyph at `scale`, drawn into px (GLYPH_W * scale x height * scale, values 0-3); its advance. */
static int ttf_glyph(const Font *f, const stbtt_fontinfo *info, int ascent, int descent, int gi, int scale, uint8_t *px) {
    int h = f->height, w = GLYPH_W * scale, rows = h * scale;
    float k = letter_px(f) / (float)(ascent - descent); /* pixels per unit */
    float base = (1 + (float)(h - 2) / 2 + (float)(ascent + descent) / 2 * k) * (float)scale; /* the baseline */
    float sc = k * (float)scale, shift = base - floorf(base);
    int x0, y0, x1, y1;
    stbtt_GetGlyphBitmapBoxSubpixel(info, gi, sc, sc, 0, shift, &x0, &y0, &x1, &y1);
    uint8_t *letter = calloc((size_t)w, (size_t)rows);
    if (x1 > x0 && y1 > y0) {
        int bw = x1 - x0, bh = y1 - y0;
        uint8_t *bmp = malloc((size_t)bw * bh);
        stbtt_MakeGlyphBitmapSubpixel(info, bmp, bw, bh, bw, sc, sc, 0, shift, gi);
        int top = (int)floorf(base) + y0;
        for (int j = 0; j < bh; j++) {
            for (int i = 0; i < bw; i++) {
                int x = x0 + i, y = top + j;
                if (x >= 0 && y >= 0 && x < w && y < rows && bmp[j * bw + i] >= (scale > 1 ? 128 : 64)) letter[y * w + x] = 1;
            }
        }
        free(bmp);
    }
    /* The shadow: the letter moved by 0 to `scale` texels right and down. */
    uint8_t *right = calloc((size_t)w, (size_t)rows);
    for (int y = 0; y < rows; y++) {
        for (int x = 0; x < w; x++) {
            for (int i = 0; i <= scale && i <= x && !right[y * w + x]; i++) right[y * w + x] = letter[y * w + x - i];
        }
    }
    for (int y = 0; y < rows; y++) {
        for (int x = 0; x < w; x++) {
            int shadow = 0;
            for (int j = 0; j <= scale && j <= y && !shadow; j++) shadow = right[(y - j) * w + x];
            px[y * w + x] = letter[y * w + x] ? 1 : shadow ? 3 : 0;
        }
    }
    free(letter);
    free(right);
    int aw, lsb;
    stbtt_GetGlyphHMetrics(info, gi, &aw, &lsb);
    return SDL_clamp((int)lroundf((float)aw * k) + 1, 1, GLYPH_W);
}

/* Where the HD glyph has pixels the native one lacks (thin strokes, a dot), the native pixel becomes shadow (3), so
 * the tiles under every part of the HD letter change when it is drawn and get its HD art. */
static void cover(Glyph *gl, int h) {
    int s = gl->scale, w = GLYPH_W * s;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < GLYPH_W; x++) {
            int any = 0;
            for (int v = 0; v < s && !any; v++) {
                for (int u = 0; u < s && !any; u++) any = gl->hd[(y * s + v) * w + x * s + u] != 0;
            }
            if (any && !gl->native[y][x]) gl->native[y][x] = 3;
        }
    }
}

/* Extra letter i of font f: from the font mod's .ttf if it has the character, else the first fallback face that
 * does (gfxfont_extra only hands out letters one of them has). */
static Glyph *extra_glyph(Font *f, int i) {
    Glyph *gl = &f->extra_glyphs[i];
    if (gl->gen == f->gen) return gl;
    int scale = font_scale(f), h = f->height, w = GLYPH_W * scale, gi = 0;
    const stbtt_fontinfo *info = NULL;
    int ascent = 0, descent = 0;
    if (f->ttf && (gi = stbtt_FindGlyphIndex(&f->info, (int)f->extra[i]))) info = &f->info, ascent = f->ascent, descent = f->descent;
    for (int k = 0; !info && k < face_count; k++) {
        if ((gi = stbtt_FindGlyphIndex(&faces[k].info, (int)f->extra[i]))) info = &faces[k].info, ascent = faces[k].ascent, descent = faces[k].descent;
    }
    gl->gen = f->gen, gl->scale = scale;
    free(gl->hd);
    gl->hd = scale > 1 ? calloc((size_t)w, (size_t)h * scale) : NULL;
    memset(gl->native, 0, sizeof gl->native);
    gl->adv = 0;
    if (!info) return gl;
    uint8_t px[GLYPH_W * HEIGHT_MAX];
    gl->adv = ttf_glyph(f, info, ascent, descent, gi, 1, px);
    for (int y = 0; y < h; y++) memcpy(gl->native[y], px + y * GLYPH_W, GLYPH_W);
    if (gl->hd) ttf_glyph(f, info, ascent, descent, gi, scale, gl->hd), cover(gl, h);
    return gl;
}

/* Glyph g of font f (its file in RAM at f->data), built for the current generation; NULL past its last glyph. */
static Glyph *glyph(Font *f, int g) {
    if (g >= GFXFONT_EXTRA) return extra_for(f, g);
    if (g < 0 || g >= f->count) return NULL;
    Glyph *gl = &f->glyphs[g];
    if (gl->gen == f->gen) return gl;
    int scale = font_scale(f), h = f->height, w = GLYPH_W * scale;
    gl->gen = f->gen;
    gl->scale = scale;
    free(gl->hd);
    gl->hd = scale > 1 ? calloc((size_t)w, (size_t)h * scale) : NULL;
    memset(gl->native, 0, sizeof gl->native);
    int gi = f->ttf && f->chars[g] ? stbtt_FindGlyphIndex(&f->info, (int)f->chars[g]) : 0;
    if (gi) {
        uint8_t px[GLYPH_W * HEIGHT_MAX];
        gl->adv = ttf_glyph(f, &f->info, f->ascent, f->descent, gi, 1, px);
        for (int y = 0; y < h; y++) memcpy(gl->native[y], px + y * GLYPH_W, GLYPH_W);
        if (gl->hd) ttf_glyph(f, &f->info, f->ascent, f->descent, gi, scale, gl->hd), cover(gl, h);
        return gl;
    }
    /* The ROM's (as the game holds it), and its HD .png's or itself upscaled. */
    uint32_t rec = f->data + rt_r32(f->data + GFX_FONT_TABLE + 4u * (uint32_t)g);
    int bpr = (int)rt_r8(rec + 1);
    gl->adv = (int)rt_r8(rec);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < GLYPH_W && x < bpr * 4; x++) gl->native[y][x] = (uint8_t)(rt_r8(rec + 2 + (uint32_t)(y * bpr + x / 4)) >> (x % 4 * 2) & 3);
    }
    if (!gl->hd) return gl;
    for (int y = 0; y < h * scale; y++) {
        for (int x = 0; x < w; x++) {
            uint8_t v = gl->native[y / scale][x / scale];
            if (f->png && x < f->cell_w * scale) {
                int px = g % GFX_FONT_COLUMNS * f->cell_w * f->png_scale + x * f->png_scale / scale;
                int py = g / GFX_FONT_COLUMNS * h * f->png_scale + y * f->png_scale / scale;
                v = f->png[(size_t)py * f->png_w + px];
            }
            gl->hd[y * w + x] = v;
        }
    }
    cover(gl, h);
    return gl;
}

/* Glyph g of the big font for the modern menus (gfx_font.h): made anew from the ROM's font rom or the font mod's files,
 * which do not change while the game runs, so any thread may ask while the game draws its own. */
int gfxfont_menu_glyph(const GfxFont *rom, int g, uint32_t c, int scale, uint8_t *px, int *adv) {
    static const char big[] = "msg/big/msgcmn.fnt";
    const Font *f = NULL;
    for (int i = 0; i < font_count && !f; i++) if (!strcmp(fonts[i].path, big)) f = &fonts[i];
    if (f && g >= f->count) f = NULL;
    int w = GLYPH_W * scale, rows = rom->height * scale, mods = display_setting_get(SET_MODS);
    memset(px, 0, (size_t)w * (size_t)rows);
    if (f && g >= 0 && f->chars[g]) c = f->chars[g];
    int gi = f && f->ttf && c && mods ? stbtt_FindGlyphIndex(&f->info, (int)c) : 0;
    if (gi) return *adv = ttf_glyph(f, &f->info, f->ascent, f->descent, gi, scale, px), 1;
    if (f && g < 0 && c >= GFXFONT_EXTRA) { /* a letter past the font's (gfxfont_extra); the accents have the port's own */
        SDL_LockSpinlock(&faces_lock);
        for (int k = 0; k < face_count && !gi; k++)
            if ((gi = stbtt_FindGlyphIndex(&faces[k].info, (int)c)) != 0) *adv = ttf_glyph(f, &faces[k].info, faces[k].ascent, faces[k].descent, gi, scale, px);
        SDL_UnlockSpinlock(&faces_lock);
        if (gi) return 1;
    }
    const uint8_t *rec = g >= 0 ? gfx_font_glyph(rom, g) : NULL;
    if (!rec) return 0;
    *adv = rec[0];
    int png = f && f->png && mods;
    for (int y = 0; y < rows; y++) {
        for (int x = 0; x < w; x++) {
            uint8_t v = (uint8_t)(x / scale < rec[1] * 4 ? gfx_font_px(rom, rec, x / scale, y / scale) : 0);
            if (png && x < f->cell_w * scale) {
                int sx = g % GFX_FONT_COLUMNS * f->cell_w * f->png_scale + x * f->png_scale / scale;
                int sy = g / GFX_FONT_COLUMNS * f->height * f->png_scale + y * f->png_scale / scale;
                v = f->png[(size_t)sy * f->png_w + sx];
            }
            px[y * w + x] = v;
        }
    }
    return 1;
}
int gfxfont_menu_hd(void) {
    if (gfxfont_extras()) return 1;
    if (!display_setting_get(SET_MODS)) return 0;
    for (int i = 0; i < font_count; i++) if (!fonts[i].small && (fonts[i].ttf || fonts[i].png)) return 1;
    return 0;
}

/* ---- the HD tiles ---- */

#define FT_SLOTS 4096
#define FT_INDEX (FT_SLOTS * 2)
typedef struct FtTile { GfxHdTile hd; uint8_t bytes[32], *px; uint64_t hash, used; uint32_t gen; int live; } FtTile;
static FtTile ft[FT_SLOTS];
static uint32_t ft_index[FT_INDEX]; /* slot + 1, 0 empty */
static uint32_t ft_free[FT_SLOTS], ft_free_count;
static int ft_ready;

static uint64_t tile_hash(const uint8_t *t) {
    uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < 32; i++) h = (h ^ t[i]) * 1099511628211ull;
    return h;
}

/* A hash's first slot in ft_index: from its high bits, which FNV mixes best. */
static uint32_t ft_slot(uint64_t h) { return (uint32_t)(h >> 32) & (FT_INDEX - 1); }

static uint32_t ft_lookup(const uint8_t *t, uint64_t h) {
    for (uint32_t s = ft_slot(h);; s = (s + 1) & (FT_INDEX - 1)) {
        uint32_t n = ft_index[s];
        if (!n) return 0;
        if (ft[n - 1].hash == h && !memcmp(ft[n - 1].bytes, t, 32)) return n;
    }
}

static void ft_place(uint32_t i) {
    uint32_t s = ft_slot(ft[i].hash);
    while (ft_index[s]) s = (s + 1) & (FT_INDEX - 1);
    ft_index[s] = i + 1;
}

static int by_used(const void *a, const void *b) {
    uint64_t x = ft[*(const uint32_t *)a].used, y = ft[*(const uint32_t *)b].used;
    return x < y ? -1 : x > y;
}

/* Frees the tiles not shown for a second, else the older half. */
static void ft_evict(void) {
    static uint32_t order[FT_SLOTS];
    uint32_t n = 0;
    for (uint32_t i = 0; i < FT_SLOTS; i++) {
        if (ft[i].live && rt_frame_count - ft[i].used > 60) ft[i].live = 0;
        if (ft[i].live) order[n++] = i;
    }
    if (n > FT_SLOTS / 2) {
        qsort(order, n, sizeof *order, by_used);
        for (uint32_t i = 0; i < n - FT_SLOTS / 2; i++) ft[order[i]].live = 0;
    }
    memset(ft_index, 0, sizeof ft_index);
    ft_free_count = 0;
    for (uint32_t i = FT_SLOTS; i-- > 0;) {
        if (ft[i].live) ft_place(i);
        else ft_free[ft_free_count++] = i;
    }
}

/* Keeps the HD art px (8 * scale square) for native tile bytes t; 0 if they have another art and it is not to be
 * replaced. */
static int ft_put(const uint8_t *t, const uint8_t *px, int scale, int replace) {
    if (!ft_ready) {
        for (uint32_t i = 0; i < FT_SLOTS; i++) ft_free[i] = FT_SLOTS - 1 - i;
        ft_free_count = FT_SLOTS;
        ft_ready = 1;
    }
    size_t size = (size_t)(64 * scale * scale);
    uint64_t h = tile_hash(t);
    uint32_t n = ft_lookup(t, h);
    if (n && ft[n - 1].gen == ft_gen && !replace && (ft[n - 1].hd.scale != scale || memcmp(ft[n - 1].px, px, size))) return 0;
    if (!n) {
        if (!ft_free_count) ft_evict();
        uint32_t i = ft_free[--ft_free_count];
        if (!ft[i].px && !(ft[i].px = malloc(8 * SCALE_MAX * 8 * SCALE_MAX))) {
            ft_free_count++;
            return 1;
        }
        memcpy(ft[i].bytes, t, 32);
        ft[i].hash = h, ft[i].live = 1;
        ft_place(i);
        n = i + 1;
    }
    FtTile *e = &ft[n - 1];
    memcpy(e->px, px, size);
    e->used = rt_frame_count, e->gen = ft_gen;
    e->hd = (GfxHdTile){scale, 1, 0, e->px};
    return 1;
}

uint32_t gfxfont_find(const uint8_t *t) {
    if (!ft_ready) return 0;
    uint32_t n = ft_lookup(t, tile_hash(t));
    if (!n) return 0;
    ft[n - 1].used = rt_frame_count;
    return GFXFONT_TILES + n;
}

const GfxHdTile *gfxfont_tile(uint32_t n) {
    if (n >= GFXFONT_LETTERS) {
        n -= GFXFONT_LETTERS;
        uint32_t f = n >> 16, g = (n & 0xFFFF) >> 2;
        return f < FONTS && arts[f] && g < (uint32_t)fonts[f].count && arts[f][g].px ? &arts[f][g].tile[n & 3] : NULL;
    }
    n -= GFXFONT_TILES;
    return n >= 1 && n <= FT_SLOTS && ft[n - 1].px ? &ft[n - 1].hd : NULL;
}

/* ---- what the draws put in each tile ---- */

#define DRAWS 8
#define RECS 16384
typedef struct Draw { uint16_t glyph; uint8_t font, color; int8_t dx, dy; } Draw; /* the glyph's place in the tile */
/* base: the tile before the draws; drawn: as they left it; now: as it is, drawn or with a pixel changed (compose) */
typedef struct Rec { uint32_t addr; uint8_t base[32], drawn[32], now[32]; int n; Draw d[DRAWS]; } Rec;
static Rec *recs;
static int rec_count;

static void recs_clear(void) {
    if (recs) memset(recs, 0, RECS * sizeof *recs);
    rec_count = 0;
}

static Rec *rec_for(uint32_t addr) {
    if (!recs && !(recs = calloc(RECS, sizeof *recs))) return NULL;
    for (uint32_t s = (addr >> 5) * 2654435761u & (RECS - 1);; s = (s + 1) & (RECS - 1)) {
        if (recs[s].addr == addr) return &recs[s];
        if (!recs[s].addr) {
            if (rec_count >= RECS * 3 / 4) {
                recs_clear();
                return rec_for(addr);
            }
            rec_count++;
            recs[s].addr = addr;
            recs[s].n = -1; /* not known */
            return &recs[s];
        }
    }
}

static void read_tile(uint32_t addr, uint8_t *t) {
    for (int i = 0; i < 8; i++) {
        uint32_t w = rt_r32(addr + 4u * i);
        memcpy(t + 4 * i, &w, 4);
    }
}

static void write_tile(uint32_t addr, const uint8_t *t) {
    for (int i = 0; i < 8; i++) {
        uint32_t w;
        memcpy(&w, t + 4 * i, 4);
        rt_w32(addr + 4u * i, w);
    }
}

/* The tile's HD art at `scale`, from its pixels before the draws and the draws; the tile itself with a drawn pixel
 * changed (the last one, or the first before it that will do) if another art has its bytes. */
static void compose(Rec *r, int scale) {
    static uint8_t px[8 * SCALE_MAX * 8 * SCALE_MAX];
    int n = 8 * scale;
    for (int v = 0; v < n; v++) {
        for (int u = 0; u < n; u++) px[v * n + u] = r->base[(v / scale) * 4 + u / scale / 2] >> (u / scale % 2 * 4) & 15;
    }
    for (int i = 0; i < r->n; i++) {
        const Draw *d = &r->d[i];
        Font *f = &fonts[d->font];
        const Glyph *gl = glyph(f, d->glyph);
        if (!gl) continue;
        int gs = gl->scale, gw = GLYPH_W * gs, gh = f->height * gs;
        for (int v = 0; v < n; v++) {
            int gy = (v - d->dy * scale) * gs / scale;
            if (v < d->dy * scale || gy >= gh) continue;
            for (int u = 0; u < n; u++) {
                int gx = (u - d->dx * scale) * gs / scale;
                if (u < d->dx * scale || gx >= gw) continue;
                int val = gl->hd ? gl->hd[gy * gw + gx] : gl->native[gy / gs][gx / gs];
                uint8_t *p = &px[v * n + u];
                if (val == 1 || val == 2) *p = (uint8_t)((2 * d->color + 1 + val) & 15);
                else if (val == 3) *p |= d->color == 6 ? (u / scale % 4 ? 0 : 15) : 1;
            }
        }
    }
    memcpy(r->now, r->drawn, 32);
    if (ft_put(r->now, px, scale, 0)) return;
    for (int i = 63; i >= 0; i--) {
        int s = i % 2 * 4, v = r->drawn[i / 2] >> s & 15;
        if (!v || v == (r->base[i / 2] >> s & 15)) continue; /* clear pixels show no HD art: those stay */
        r->now[i / 2] = (uint8_t)(r->drawn[i / 2] ^ (v == 1 ? 3 : 1) << s);
        if (ft_put(r->now, px, scale, 0)) {
            write_tile(r->addr, r->now);
            return;
        }
        r->now[i / 2] = r->drawn[i / 2];
    }
    ft_put(r->now, px, scale, 1);
}

/* ---- the game's calls ---- */

/* Font f's glyphs to be built anew if its size or the screens' scale changed. */
static void refresh(Font *f) {
    uint32_t key = (uint32_t)SDL_lroundf(letter_px(f) * 64) << 8 | (uint32_t)font_scale(f);
    if (f->key == key) return;
    f->key = key;
    f->gen++;
    ft_gen++;
    recs_clear(); /* the tiles' records refer to glyphs as they were */
}

/* The font whose file in RAM is at `data` (by its height and glyph count), its glyphs built for the current size
 * and screens' scale. */
static Font *font_at(uint32_t data) {
    if (!data) return NULL;
    int height = (int)rt_r8(data + 8), count = (int)rt_r16(data + 10);
    for (int i = 0; i < font_count; i++) {
        Font *f = &fonts[i];
        if (f->height != height || f->count != count) continue;
        f->data = data; /* the game may hold more than one copy of a font: the same file */
        refresh(f);
        return f;
    }
    return NULL;
}

uint32_t gfxfont_stamp(void) {
    if (!display_setting_get(SET_MODS) && !SDL_GetAtomicInt(&extras_on)) return 0;
    uint32_t stamp = 0;
    for (int i = 0; i < font_count; i++) refresh(&fonts[i]), stamp += fonts[i].gen;
    return stamp;
}

const uint8_t *gfxfont_drawn(int small, int g, int *adv) {
    if (!display_setting_get(SET_MODS) && !SDL_GetAtomicInt(&extras_on)) return NULL;
    for (int i = 0; i < font_count; i++) {
        Font *f = &fonts[i];
        if (f->small != small || g < 0 || g >= f->count) continue;
        if (!f->gen) refresh(f);
        /* a letter of the ROM's is read from the game's copy of the font, known once the game has drawn with it */
        if (!f->data && !(f->ttf && f->chars[g] && stbtt_FindGlyphIndex(&f->info, (int)f->chars[g]))) return NULL;
        const Glyph *gl = glyph(f, g);
        *adv = gl->adv;
        return gl->native[0];
    }
    return NULL;
}

uint32_t gfxfont_art(int small, int g) {
    int adv, i = 0;
    if (!gfxfont_drawn(small, g, &adv)) return 0;
    while (fonts[i].small != small || g >= fonts[i].count) i++; /* gfxfont_drawn's */
    Font *f = &fonts[i];
    const Glyph *gl = glyph(f, g);
    if (!gl->hd) return 0;
    if (!arts[i] && !(arts[i] = calloc((size_t)f->count, sizeof *arts[i]))) return 0;
    Art *a = &arts[i][g];
    int most = SDL_max(TTF_SCALE_MAX, f->png_scale), s = gl->scale, n = 8 * s, room = 64 * most * most;
    if (!a->px && !(a->px = malloc((size_t)room * 4))) return 0;
    if (a->gen != f->gen) {
        a->gen = f->gen;
        for (int k = 0; k < 4; k++) {
            uint8_t *px = a->px + k * room;
            for (int y = 0; y < n; y++) {
                int from = (k >> 1) * n + y;
                if (from < f->height * s) memcpy(px + y * n, gl->hd + from * GLYPH_W * s + (k & 1) * n, (size_t)n);
                else memset(px + y * n, 0, (size_t)n);
            }
            a->tile[k] = (GfxHdTile){s, 1, 0, px};
        }
    }
    return GFXFONT_LETTERS + ((uint32_t)i << 16 | (uint32_t)g << 2);
}

void rt_font_advance(CPU *cpu);
void rt_font_draw_glyph(CPU *cpu) {
    if (mm_dialog_letter(R[3], (int)rt_r16(R[13]), (int)rt_r16(R[13] + 4), (int)rt_r8(R[13] + 8))) { /* the modern box draws it */
        R[1] = R[3];
        rt_font_advance(cpu);
        return;
    }
    /* an extra letter's number is always taken (a save state's text may hold one this session has not): past the
     * game's glyph table, its own routine would draw whatever lies there */
    int on = display_setting_get(SET_MODS) || SDL_GetAtomicInt(&extras_on) || (int)R[3] >= GFXFONT_EXTRA;
    Font *f = on ? font_at(rt_r32(R[0])) : NULL;
    if (!f) {
        rt_call_wrapped(cpu, "main", DRAW_GLYPH);
        return;
    }
    uint32_t buf = R[1], wt = R[2], sp = R[13];
    int x = (int)rt_r16(sp), y = (int)rt_r16(sp + 4), color = (int)rt_r8(sp + 8);
    Glyph *gl = glyph(f, (int)R[3]);
    if (!gl) {
        R[0] = 0;
        return;
    }
    int hd = font_scale(f) > 1, h = f->height;
    int tx0 = x >> 3, ty0 = y >> 3, ty1 = (y + h - 1) >> 3, tiles = 0;
    Rec *touched[3 * (HEIGHT_MAX / 8 + 2)];
    int at_x[3 * (HEIGHT_MAX / 8 + 2)], at_y[3 * (HEIGHT_MAX / 8 + 2)];
    for (int ty = ty0; hd && ty <= ty1; ty++) {
        for (int tx = tx0; tx < tx0 + 3; tx++) {
            Rec *r = rec_for(buf + (uint32_t)tx * 32 + (uint32_t)ty * wt * 32);
            if (!r) continue;
            uint8_t cur[32];
            read_tile(r->addr, cur);
            if (r->n < 0 || memcmp(cur, r->now, 32)) memcpy(r->base, cur, 32), memcpy(r->drawn, cur, 32), memcpy(r->now, cur, 32), r->n = 0;
            else if (memcmp(r->now, r->drawn, 32)) write_tile(r->addr, r->drawn);
            at_x[tiles] = tx, at_y[tiles] = ty;
            touched[tiles++] = r;
        }
    }
    /* The game's own drawing (main 0x0203d518), word by word. */
    uint32_t shadow = color == 6 ? 0x000F000Fu : 0x11111111u, add = (uint32_t)((2 * color + 1) & 0xFF) * 0x11111111u;
    uint32_t at = buf + (uint32_t)tx0 * 32 + (uint32_t)(y & 7) * 4 + (uint32_t)ty0 * wt * 32;
    int s = (x & 7) * 4;
    for (int row = 0; row < h; row++) {
        uint32_t lo = 0, hi = 0;
        for (int i = 0; i < 8; i++) lo |= (uint32_t)gl->native[row][i] << 4 * i, hi |= (uint32_t)gl->native[row][8 + i] << 4 * i;
        if (lo | hi) {
            uint32_t words[3] = {lo << s, hi << s | (s ? lo >> (32 - s) : 0), s ? hi >> (32 - s) : 0};
            for (int i = 0; i < 3; i++) {
                uint32_t w = words[i];
                if (!w) continue;
                uint32_t m3 = ((w + 0x11111111u) & 0x44444444u) >> 2;
                m3 *= 15;
                uint32_t keep = shadow & m3, v = w & ~m3;
                uint32_t m12 = ((((v & 0x77777777u) + 0x77777777u) | v) & 0x88888888u) >> 3;
                m12 *= 15;
                v = (v + (add & m12)) | keep;
                uint32_t a = at + 32u * (uint32_t)i;
                rt_w32(a, (rt_r32(a) & ~m12) | v);
            }
        }
        at += (y + row + 1) & 7 ? 4 : (wt - 1) * 32 + 4;
    }
    for (int i = 0; i < tiles; i++) {
        Rec *r = touched[i];
        uint8_t cur[32];
        read_tile(r->addr, cur);
        if (!memcmp(cur, r->drawn, 32)) { /* nothing drawn there */
            if (memcmp(r->now, cur, 32)) write_tile(r->addr, r->now);
            continue;
        }
        memcpy(r->drawn, cur, 32), memcpy(r->now, cur, 32);
        if (r->n == DRAWS) {
            r->n = -1; /* too many to keep: no HD art for this tile */
            continue;
        }
        r->d[r->n++] = (Draw){(uint16_t)R[3], (uint8_t)(f - fonts), (uint8_t)color, (int8_t)(x - at_x[i] * 8), (int8_t)(y - at_y[i] * 8)};
        compose(r, font_scale(f));
    }
    R[0] = (uint32_t)gl->adv;
}

static uint32_t utf8_next(const char **p) {
    const uint8_t *s = (const uint8_t *)*p;
    uint32_t c = *s++;
    int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (more) c &= 0x3Fu >> more;
    while (more-- && (*s & 0xC0) == 0x80) c = c << 6 | (*s++ & 0x3F);
    *p = (const char *)s;
    return c;
}

int gfxfont_game_text(CPU *cpu, uint32_t slot, uint32_t buf, int wt, int right, const char *text, int x, int y, int colour) {
    uint32_t data = rt_r32(slot);
    if (!data) return 0;
    const Font *f = font_at(data);
    int count = (int)rt_r16(data + 10), glyphs[64], adv[64], space[64], n = 0, width = x, spaces = 0;
    for (const char *p = text; *p;) {
        if (n == 64) return 0;
        uint32_t c = utf8_next(&p), g = c < 128 ? rt_r16(data + 12 + 2 * c) : 0xFFFF;
        for (int i = 0; f && f->chars && g == 0xFFFF && i < f->count; i++) if (f->chars[i] == c) g = (uint32_t)i;
        if (g >= (uint32_t)count) return 0;
        glyphs[n] = (int)g, adv[n] = (int)rt_call_game(cpu, ADVANCE, slot, g, 0), space[n] = c == ' ', spaces += c == ' ';
        width += adv[n++];
    }
    /* Past the right edge (its last advance is the shadow's column): the spaces narrowed, down to a pixel. */
    for (int i = 0; width > right && spaces && i < n * 8; i++) {
        int k = i % n;
        if (space[k] && adv[k] > 1) adv[k]--, width--;
    }
    if (width > right) return 0;
    for (int i = 0; i < n; i++) {
        R[13] -= 12;
        rt_w16(R[13], (uint16_t)x), rt_w16(R[13] + 4, (uint16_t)y), rt_w8(R[13] + 8, (uint8_t)colour);
        uint32_t lr = R[14];
        R[0] = slot, R[1] = buf, R[2] = (uint32_t)wt, R[3] = (uint32_t)glyphs[i];
        RT_CALL_ADDR(DRAW_GLYPH, 0xFFFF0000u); /* a call from the runtime (thread.c's HOST_RETURN) */
        R[14] = lr;
        R[13] += 12;
        x += adv[i];
    }
    return 1;
}

void rt_font_advance(CPU *cpu) {
    int extra = (int)R[1] >= GFXFONT_EXTRA, on = display_setting_get(SET_MODS) || SDL_GetAtomicInt(&extras_on) || extra;
    Font *f = on ? font_at(rt_r32(R[0])) : NULL;
    Glyph *gl = f && (f->ttf || extra) ? glyph(f, (int)R[1]) : NULL;
    if (gl) R[0] = (uint32_t)gl->adv;
    else if (f && extra) R[0] = 0; /* an extra letter this session has not: nothing */
    else rt_call_wrapped(cpu, "main", ADVANCE);
}
