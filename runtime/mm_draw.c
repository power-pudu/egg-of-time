/* The modern menus' drawing (mm_draw.h).
 *
 * One texture holds what has been needed so far, each picture put in it the first time it is drawn: the game's own
 * pictures and letters read from the ROM at their own size (the letters of a font mod at the window's), our shapes
 * (mm_art.inc) at the window's. A page is a list of quads over it, handed over in one call. The texture's pixels are
 * premultiplied, so its scaling mixes no black into the edges. When it is full it is emptied, and the next frame puts
 * back what that frame draws; if one frame alone fills it (large windows) it is made taller. */
#include "mm_draw.h"
#include "display.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "gfx_font.h"
#include "gfx_rom.h"
#include "modern_menu.h"
#include "ui_font.h"
#include "ui_text.h"
#include "vpad.h"

#include "mm_art.inc"
#include "mm_snes_art.inc"
#include "rt.h"
#include "steam_edges.h"

#define ATLAS 2048 /* the texture's width, and its height at first */
#define QUADS 4096
#define SLOTS 4096 /* a power of two */
#define PI 3.14159265f

MmStage mmd;
MmLook mml;

typedef struct Sprite { uint32_t key; int16_t x, y, w, h; float unit; /* units to a pixel */ int16_t adv; uint8_t fine; /* the texture's pixels to one */ int8_t at; /* an own SNES letter's place in its 8, -1 the middle */ uint8_t own; /* the player's file */ } Sprite;
/* The texture and what it holds: one for the menu, one for the other screen's page (mmd_other), which has its own scale. */
static struct Atlas {
    Sprite slots[SLOTS];
    int used, pen_x, pen_y, pen_h, full, fresh /* emptied for this frame */, tall;
    SDL_Texture *tex;
    float scale;
    int filter; /* the Color setting and Smooth the pictures were made with */
    int font;   /* the font settings the letters were made with */
    int design;
    int beast;  /* whose picture KEY_BEAST is */
    struct Kept { MmPicture is; SDL_Texture *tex; int w, h; } picture[MM_PICTURES];
} atlases[2], *A = atlases;
static SDL_Renderer *renderer;

static SDL_Vertex vertices[QUADS * 4];
static int indices[QUADS * 6], quads, drawn_quads, last_quads;

static float base_x, base_y, alpha = 1, opacity = 1, clip_x0, clip_y0, clip_x1, clip_y1, tint_dim = 1;
static uint32_t tint = MM_WHITE;
static float hand_x, hand_y;
static int hand_known;
static uint32_t hand_ms;

/* ---- pixels ---- */

typedef struct Image { int w, h; uint32_t *px; } Image; /* R, G, B, A bytes, premultiplied */

static uint32_t pack(uint32_t rgb, float a) {
    a = SDL_clamp(a, 0.0f, 1.0f);
    uint32_t r = (uint32_t)((float)(rgb >> 16 & 255) * a + 0.5f), g = (uint32_t)((float)(rgb >> 8 & 255) * a + 0.5f), b = (uint32_t)((float)(rgb & 255) * a + 0.5f);
    return r | g << 8 | b << 16 | (uint32_t)(a * 255 + 0.5f) << 24;
}
static void over(uint32_t *d, uint32_t rgb, float a) {
    if (a <= 0) return;
    uint32_t s = pack(rgb, a), o = *d, r = 0;
    for (int k = 0; k < 32; k += 8) r |= SDL_min((s >> k & 255) + (uint32_t)((float)(o >> k & 255) * (1 - a) + 0.5f), 255u) << k;
    *d = r;
}
static int image(Image *m, int w, int h) {
    *m = (Image){w, h, calloc((size_t)w * (size_t)h, 4)};
    return m->px != NULL;
}

/* ---- the game's pictures ---- */

static uint32_t rgb_of(SDL_Color c) { return (uint32_t)c.r << 16 | (uint32_t)c.g << 8 | c.b; }

/* A file kept open while the pictures of one are asked for in turn. */
static GfxBlob *open_kept(int which, const char *path) {
    static struct { char path[64]; GfxBlob b; } kept[2];
    if (strcmp(kept[which].path, path)) {
        gfx_close(&kept[which].b);
        SDL_strlcpy(kept[which].path, path, sizeof kept[which].path);
        const GfxFile *f = gfx_find(path);
        if (f) kept[which].b = gfx_open(f);
    }
    return &kept[which].b;
}

/* Cell `cell` of the sheet at `path` (without its ending), in the colours of `palette` from row `row` on. */
static int cell_image_at(Image *m, const char *path, const char *palette, int cell, int row, int *x, int *y) {
    char name[64];
    SDL_snprintf(name, sizeof name, "%s.NCGR", path);
    GfxBlob *cg = open_kept(0, name);
    SDL_snprintf(name, sizeof name, "%s.NCER", path);
    GfxBlob *ce = open_kept(1, name);
    const GfxFile *pf = gfx_find(palette);
    GfxTiles t;
    GfxPalette pal;
    GfxLayout l;
    if (!cg->data || !ce->data || !pf || !gfx_read_tiles(cg, &t) || !gfx_read_palette(pf, &pal) || !gfx_cell_layout(ce, (uint32_t)cell, &l)) return 0;
    uint8_t *px = calloc((size_t)l.w, (size_t)l.h);
    int ok = px && image(m, l.w, l.h);
    if (ok) {
        gfx_draw(&l, &t, px);
        for (int i = 0; i < l.w * l.h; i++) if (px[i]) m->px[i] = pack(rgb_of(pal.c[(px[i] + 16 * row) & 255]), 1);
    }
    *x = l.x, *y = l.y;
    free(px);
    free(l.tiles);
    return ok;
}
static int cell_image(Image *m, const char *path, const char *palette, int cell, int row) {
    int x, y;
    return cell_image_at(m, path, palette, cell, row, &x, &y);
}

/* Without the clear lines around what is drawn: some cells are wider than their picture. */
static int trim(Image *m) {
    int x0 = m->w, y0 = m->h, x1 = 0, y1 = 0;
    for (int i = 0; i < m->w * m->h; i++) if (m->px[i]) x0 = SDL_min(x0, i % m->w), x1 = SDL_max(x1, i % m->w + 1), y0 = SDL_min(y0, i / m->w), y1 = i / m->w + 1;
    for (int y = y0; y < y1; y++) memmove(m->px + (y - y0) * (x1 - x0), m->px + y * m->w + x0, (size_t)(x1 - x0) * 4);
    if (x1 > x0) m->w = x1 - x0, m->h = y1 - y0;
    return 1;
}

/* Without its paper, what the first pixel is and all of it that is reached from there: the same colour inside the drawing
 * stays. */
static int no_paper(Image *m) {
    uint32_t paper = m->px[0];
    m->px[0] = 0;
    for (int more = 1; more;) {
        more = 0;
        for (int i = 0; i < m->w * m->h; i++) {
            if (m->px[i] != paper) continue;
            for (int k = 0; k < 9 && m->px[i]; k++) {
                int x = i % m->w + k % 3 - 1, y = i / m->w + k / 3 - 1;
                if (x >= 0 && x < m->w && y >= 0 && y < m->h && !m->px[y * m->w + x]) m->px[i] = 0, more = 1;
            }
        }
    }
    return 1;
}

/* A walking character's picture, or on its knees, its feet in the middle of a 32 x 36 one's bottom. */
static int walk_image(Image *m, int c, int frame) {
    static const uint8_t first[] = {4, 10, 10, 4, 10, 11, 4} /* of the six that walk to the front */, weak[] = {73, 73, 94, 68, 73, 80, 72};
    int two = c == 0 || c == 3; /* Crono's and Robo's knees have two */
    char path[32], palette[40];
    SDL_snprintf(path, sizeof path, "Chara/Chara_%04d", c), SDL_snprintf(palette, sizeof palette, "Chara/ObjPlt_%04d.NCLR", c);
    Image a;
    if (!cell_image(&a, path, palette, frame < MM_WEAK ? first[c] + frame : weak[c] + (two ? frame - MM_WEAK : 0), 0)) return 0;
    int x0 = a.w, x1 = 0, y1 = 0; /* what of it is drawn */
    for (int i = 0; i < a.w * a.h; i++) if (a.px[i]) x0 = SDL_min(x0, i % a.w), x1 = SDL_max(x1, i % a.w + 1), y1 = i / a.w + 1;
    int ok = image(m, 32, 36);
    for (int y = 0; ok && y < 36; y++)
        for (int x = 0; x < 32; x++) {
            int sx = x - (32 - (x1 - x0)) / 2 + x0, sy = y - 36 + y1;
            if (sx >= x0 && sx < x1 && sy >= 0 && sy < y1) m->px[y * 32 + x] = a.px[sy * a.w + sx];
        }
    free(a.px);
    return ok;
}

/* The lightning without the yellow at its points' sides, a shine for the light paper: on a dark panel it is brighter than
 * the points and hides their shape. The glow in the middle, inside the drawing, stays. */
static int no_rim(Image *m) {
    uint32_t yellow = m->px[SDL_min(2, m->h - 1) * m->w + 1];
    for (int i = 0; yellow && i < m->w * m->h; i++) {
        int x = i % m->w, y = i / m->w;
        if (m->px[i] == yellow && (!x || !y || x == m->w - 1 || y == m->h - 1 || !m->px[i - 1] || !m->px[i + 1] || !m->px[i - m->w] || !m->px[i + m->w])) m->px[i] = 0;
    }
    return 1;
}

/* The darkness without its light blue and cream, which are for the light paper too. */
static int no_shine(Image *m) {
    for (int i = 0; i < m->w * m->h; i++) if (m->px[i] == pack(0x52e7e7, 1) || m->px[i] == pack(0xefefc6, 1)) m->px[i] = 0;
    return 1;
}

/* The kanji, drawn for a light paper, on our dark panels: their dark tones lighter, and a black line around them. */
static int stand_out(Image *m) {
    for (int i = 0; i < m->w * m->h; i++) {
        uint32_t p = m->px[i];
        int r = p & 255, g = p >> 8 & 255, b = p >> 16 & 255, most = SDL_max(SDL_max(r, g), b);
        if (!(p >> 24) || !most) continue;
        float k = (110 + (float)most * 145 / 255) / (float)most;
        m->px[i] = pack((uint32_t)((float)r * k) << 16 | (uint32_t)((float)g * k) << 8 | (uint32_t)((float)b * k), 1);
    }
    for (int i = 0; i < m->w * m->h; i++) {
        if (m->px[i]) continue;
        for (int k = 0; k < 4; k++) {
            int x = i % m->w + (k == 0) - (k == 1), y = i / m->w + (k == 2) - (k == 3);
            uint32_t p = x >= 0 && x < m->w && y >= 0 && y < m->h ? m->px[y * m->w + x] : 0;
            if (p && p != pack(0, 1)) m->px[i] = pack(0, 1);
        }
    }
    return 1;
}

/* A character's portrait: the Theater's illustration, cut out of its white paper by our outline: the paper's share is
 * taken out of the pixels it shows through. */
enum { BODY_X = 62, BODY_Y = 1, BODY_W = 132, BODY_H = 191 }; /* where the illustrations have anything */
static int body_image(Image *m, int c) {
    static const uint8_t *const outlines[] = {outline_0, outline_1, outline_2, outline_3, outline_4, outline_5, outline_6};
    char name[64];
    SDL_snprintf(name, sizeof name, "menu/Extra/illust/%03d_ncg.bin", c);
    const GfxFile *gf = gfx_find(name), *sf = gfx_find("menu/Extra/illust/bg_pct_illust_nsc.bin");
    SDL_snprintf(name, sizeof name, "menu/Extra/illust/%03d_ncl.bin", c);
    const GfxFile *pf = gfx_find(name);
    if (!gf || !sf || !pf) return 0;
    GfxBlob g = gfx_open(gf), s = gfx_open(sf);
    GfxTiles t;
    GfxPalette pal;
    GfxLayout l = {0};
    uint8_t *px = NULL;
    int ok = gfx_read_tiles(&g, &t) && gfx_read_palette(pf, &pal) && gfx_screen_layout(&s, t.bpp8, &l) && (px = calloc((size_t)l.w, (size_t)l.h)) != NULL
             && image(m, BODY_W, BODY_H);
    if (ok) {
        gfx_draw(&l, &t, px);
        const uint8_t *o = outlines[c];
        int left = 0, a = 0;
        for (int i = 0; i < BODY_W * BODY_H; i++) {
            if (!left) left = (*o >> 4) + 1, a = *o++ & 15;
            left--;
            int x = BODY_X + i % BODY_W, y = BODY_Y + i / BODY_W;
            if (!a || x >= l.w || y >= l.h) continue;
            SDL_Color p = pal.c[px[y * l.w + x]];
            int v[3] = {p.r, p.g, p.b};
            for (int k = 0; k < 3; k++) v[k] = SDL_max(255 - (255 - v[k]) * 15 / a, 0);
            m->px[i] = pack((uint32_t)(v[0] << 16 | v[1] << 8 | v[2]), (float)a / 15);
        }
    }
    free(px), free(l.tiles);
    gfx_close(&g), gfx_close(&s);
    return ok;
}

/* A screen of the title's files, without what is clear around it. */
static int screen_image(Image *m, const char *name) {
    char path[3][48];
    static const char *const kind[] = {"ncg", "nsc", "ncl"};
    for (int i = 0; i < 3; i++) SDL_snprintf(path[i], sizeof path[i], "title/bg/%s_%s.bin", name, kind[i]);
    const GfxFile *gf = gfx_find(path[0]), *sf = gfx_find(path[1]), *pf = gfx_find(path[2]);
    if (!gf || !sf || !pf) return 0;
    GfxBlob g = gfx_open(gf), s = gfx_open(sf);
    GfxTiles t;
    GfxPalette pal;
    GfxLayout l = {0};
    uint8_t *px = NULL;
    int ok = gfx_read_tiles(&g, &t) && gfx_read_palette(pf, &pal) && gfx_screen_layout(&s, t.bpp8, &l) && (px = calloc((size_t)l.w, (size_t)l.h)) != NULL && image(m, l.w, l.h);
    if (ok) {
        gfx_draw(&l, &t, px);
        for (int i = 0; i < l.w * l.h; i++) if (px[i]) m->px[i] = pack(rgb_of(pal.c[px[i]]), 1);
    }
    free(px), free(l.tiles);
    gfx_close(&g), gfx_close(&s);
    return ok && trim(m);
}
/* "Licensed by Nintendo" without its black ground. */
static int licensed_image(Image *m) {
    if (!screen_image(m, "licensed")) return 0;
    for (int i = 0; i < m->w * m->h; i++) if ((m->px[i] & 255) + (m->px[i] >> 8 & 255) + (m->px[i] >> 16 & 255) < 90) m->px[i] = 0;
    return trim(m);
}
/* The port's line among the logos, in the letters of "Licensed by Nintendo": the font's without their shadow. It has no u
 * with an accent: ours is over its u. */
static int credit_image(Image *m) {
    const GfxFont *f = mm_font();
    if (!image(m, 200, f->height + 2)) return 0;
    int x = 0;
    for (const char *s = "Recomped by Power Pud\xC3\xBA"; *s;) {
        uint32_t c = SDL_StepUTF8(&s, NULL), g = mm_letter(c == 0xFA ? 'u' : c);
        const uint8_t *glyph = g < MMT_CHAR ? gfx_font_glyph(f, (int)g) : NULL;
        if (!glyph || x + 16 > m->w) continue;
        int top = f->height;
        for (int i = 0; i < 16 * f->height; i++) if (gfx_font_px(f, glyph, i % 16, i / 16) == 1) m->px[(i / 16 + 2) * m->w + x + i % 16] = 0xffffffffu, top = SDL_min(top, i / 16);
        if (c == 0xFA) m->px[(top - 1) * m->w + x + 2] = m->px[top * m->w + x + 1] = 0xffffffffu;
        x += glyph[0];
    }
    return trim(m);
}

/* The game's copyright lines are a picture: the port's goes under the middle of the last, in letters like theirs. */
static int copyright_image(Image *m) {
    enum { W = 59, H = 6, GAP = 2 };
    static const char line[] =
        "###.###.###.###......###....................###.......#...."
        "..#.#.#...#.#........#.#.###.#.#.#.###.##...#.#.#.#.###.#.#"
        ".##.#.#..##.###......###.#.#.#.#.#.##..#....###.#.#.#.#.#.#"
        "#...#.#.#...#.#......#...#.#.#####.#...#....#...#.#.#.#.#.#"
        "###.###.###.###..#...#...###..#.#..###.#....#...###.###.###"
        "................#..........................................";
    Image a;
    if (!screen_image(&a, RT_JAPAN ? "kenri" : "kenri_us")) return 0;
    int ok = image(m, SDL_max(a.w, W), a.h + GAP + H), x0 = a.w, x1 = 0;
    for (int i = (a.h - H) * a.w; i < a.w * a.h; i++) if (a.px[i]) x0 = SDL_min(x0, i % a.w), x1 = SDL_max(x1, i % a.w + 1);
    x0 = SDL_clamp((x0 + x1 - W) / 2, 0, m->w - W);
    for (int i = 0; ok && i < a.w * a.h; i++) m->px[i / a.w * m->w + i % a.w] = a.px[i];
    for (int i = 0; ok && i < W * H; i++) if (line[i] == '#') m->px[(a.h + GAP + i / W) * m->w + x0 + i % W] = 0xffffffffu;
    free(a.px);
    return ok;
}

/* The Steam version's title logo, drawn again at twice the size, its parts in one picture: smoothly, at the window's own
 * pixels where the title shows it (1.6 units to a DS pixel). Placed in the DS's cells so that
 * the parts stand to each other as in that version. */
#define STEAM_LOGO "titlelogo.png"
static int steam_logo_image(Image *m, int part, float *unit) {
    static const struct { SDL_Rect from; int x, y; /* in the cell, in halves of a DS pixel */ } parts[] = {
        {{0, 0, 110, 177}, 0, 6}, {{115, 0, 33, 43}, 8, 2}, {{151, 0, 35, 43}, 6, 2}, {{187, 0, 42, 42}, 6, 2}, {{234, 0, 33, 43}, 5, 2}, {{270, 0, 44, 43}, 3, 2},
        {{0, 180, 407, 60}, 5, 0}, {{110, 53, 75, 75}, 8, 4}, {{320, 2, 18, 18}, 11, 1}};
    static SDL_Surface *all;
    if (!all) {
        size_t size = 0;
        uint8_t *file = se_read(STEAM_LOGO, &size);
        SDL_Surface *png = file ? SDL_LoadPNG_IO(SDL_IOFromConstMem(file, size), true) : NULL;
        if (png && png->w == 416 && png->h == 240 && (all = SDL_ConvertSurface(png, SDL_PIXELFORMAT_RGBA32)) != NULL) {
            SDL_PremultiplySurfaceAlpha(all, false);
            SDL_SetSurfaceBlendMode(all, SDL_BLENDMODE_NONE);
        }
        SDL_DestroySurface(png);
        free(file);
    }
    if (!all) return 0;
    const SDL_Rect *r = &parts[part].from;
    float k = SDL_min(1.6f * A->scale, 8.0f) / 2; /* the largest still fits the texture */
    SDL_Rect to = {(int)lroundf((float)parts[part].x * k), (int)lroundf((float)parts[part].y * k), (int)lroundf((float)r->w * k), (int)lroundf((float)r->h * k)};
    if (!image(m, to.x + to.w, to.y + to.h)) return 0;
    SDL_Surface *s = SDL_CreateSurfaceFrom(m->w, m->h, SDL_PIXELFORMAT_RGBA32, m->px, m->w * 4);
    int ok = s && SDL_BlitSurfaceScaled(all, r, s, &to, SDL_SCALEMODE_LINEAR);
    SDL_DestroySurface(s);
    if (!ok) free(m->px), m->px = NULL;
    *unit = 0.5f / k;
    return ok;
}

static int picture_image(Image *m, const MmPicture *p) {
    const GfxFile *gf = gfx_find(p->tiles), *sf = *p->screen ? gfx_find(p->screen) : NULL, *pf = gfx_find(p->colors);
    if (!gf || !pf || (*p->screen && !sf)) return 0;
    GfxBlob g = gfx_open(gf), s = sf ? gfx_open(sf) : (GfxBlob){0};
    GfxTiles t;
    GfxPalette pal;
    GfxLayout l = {0};
    uint8_t *px = NULL;
    int ok = gfx_read_tiles(&g, &t) && gfx_read_palette(pf, &pal) && (!sf || gfx_screen_layout(&s, t.bpp8, &l)) && image(m, p->w, p->h);
    if (ok && sf && (ok = (px = calloc((size_t)l.w, (size_t)l.h)) != NULL)) gfx_draw(&l, &t, px);
    for (int i = 0; ok && i < p->w * p->h; i++) {
        int x = p->x + i % p->w, y = p->y + i / p->w, c;
        if (sf) c = x < l.w && y < l.h ? px[y * l.w + x] : 0;
        else c = gfx_tile_px(&t, (uint32_t)(y / 8 * p->row + x / 8) * 64, 1, x & 7, y & 7);
        if (!c) continue;
        uint32_t rgb = rgb_of(pal.c[c]);
        m->px[i] = pack(rgb, p->clear ? SDL_min((float)SDL_max(rgb >> 16 & 255, SDL_max(rgb >> 8 & 255, rgb & 255)) / 48, 1) : 1);
    }
    free(px), free(l.tiles);
    gfx_close(&g), gfx_close(&s);
    return ok;
}

/* The Bestiary's pictures (overlay 18's 0x02199bb8). An entry's record, ten numbers: 2 the monster, 3 the cell of its
 * sprite, 4 what is drawn with it (3: the entries of the same number at 5 are its other parts), 7 and 8 where its origin
 * goes on the screen, 9 its place among the parts. The bosses' table is before the others', which the list has first. */
enum { BEAST_W = 120, BEAST_H = 167, BEAST_TOP = 24, BOSSES = 88 };
int mmd_beast_part(int k, int field) {
    static int16_t *all;
    static int tried;
    if (!tried) {
        static const uint8_t start[] = {1, 0, 41, 0, 144, 0, 17, 0};
        uint32_t size = 0;
        uint8_t *code = gfx_overlay(18, &size);
        tried = 1;
        for (uint32_t o = 0; code && !all && o + MM_BEASTS * 20 <= size; o += 2)
            if (!memcmp(code + o, start, sizeof start) && (all = malloc(MM_BEASTS * 20)) != NULL)
                for (uint32_t i = 0; i < MM_BEASTS * 10; i++) all[i] = (int16_t)gfx_le16(code + o + 2 * i);
        SDL_free(code);
    }
    if (!all || k < 0 || k >= MM_BEASTS) return -1;
    return all[(k < MM_BEASTS - BOSSES ? k + BOSSES : k - (MM_BEASTS - BOSSES)) * 10 + field];
}
/* A cell onto the picture, its origin at (x, y) of the DS's screen. */
static void beast_cell(Image *m, const char *path, const char *palette, int cell, int x, int y, float a) {
    Image c;
    int ox, oy;
    if (!cell_image_at(&c, path, palette, cell, 0, &ox, &oy)) return;
    for (int i = 0; i < c.w * c.h; i++) {
        int px = x + ox + i % c.w, py = y - BEAST_TOP + oy + i / c.w;
        uint32_t p = c.px[i];
        if (p && px >= 0 && px < BEAST_W && py >= 0 && py < BEAST_H) over(&m->px[py * BEAST_W + px], (p & 255) << 16 | (p & 0xff00) | (p >> 16 & 255), a);
    }
    free(c.px);
}
static void beast_sprite(Image *m, int monster, int cell, int x, int y, float a) { /* the battle's */
    char path[40], palette[40];
    SDL_snprintf(path, sizeof path, "Chara/Chara_%04d", monster + 0x107);
    SDL_snprintf(palette, sizeof palette, "Chara/ObjPlt_%04d.NCLR", (int)rt_r16(GAME_ADDR(0x02058d48u, 0x02058d78u) + 12 * (uint32_t)monster + 2));
    beast_cell(m, path, palette, cell, x, y, a);
}
static void beast_drawn(Image *m, int monster, int x, int y, float a) { /* the Bestiary's own */
    char path[40], palette[40];
    int n = monster == 0xe7 || monster == 0xec ? 0xeb : monster;
    SDL_snprintf(path, sizeof path, "menu/obj/mon_%d", n + 0x107), SDL_snprintf(palette, sizeof palette, "%s.NCLR", path);
    beast_cell(m, path, palette, 0, x, y, a);
}
static int is_one_of(int v, const int16_t *list, int n) {
    for (int i = 0; i < n; i++) if (list[i] == v) return 1;
    return 0;
}
static int beast_image(Image *m, int k) {
    static const int16_t drawn[] = {9, 10, 0xad, 0xbe, 0xcb, 0xd1, 0xf7}, backed[] = {0xbc, 0xbd, 0xd4, 0xe7, 0xeb, 0xec, 0x128};
    enum { ROOM = 7 /* the parts seen in their room */ };
    if (!image(m, BEAST_W, BEAST_H)) return 0;
    int parts = mmd_beast_part(k, 4) == 3 ? mmd_beast_part(k, 5) : 0, e = mmd_beast_part(k, 2);
    if (parts == ROOM) {
        const GfxFile *gf = gfx_find("menu/bg/monBG_ncg.bin"), *sf = gfx_find("menu/bg/monBG_nsc.bin"), *pf = gfx_find("menu/bg/monBG_ncl.bin");
        GfxBlob g = gf ? gfx_open(gf) : (GfxBlob){0}, s = sf ? gfx_open(sf) : (GfxBlob){0};
        GfxTiles t;
        GfxPalette pal;
        GfxLayout l = {0};
        uint8_t *px = NULL;
        if (g.data && s.data && pf && gfx_read_tiles(&g, &t) && gfx_read_palette(pf, &pal) && gfx_screen_layout(&s, t.bpp8, &l) && (px = calloc((size_t)l.w, (size_t)l.h)) != NULL) {
            gfx_draw(&l, &t, px);
            for (int i = 0; i < BEAST_W * BEAST_H; i++)
                if (i % BEAST_W < l.w && i / BEAST_W + BEAST_TOP < l.h) m->px[i] = pack(rgb_of(pal.c[px[(i / BEAST_W + BEAST_TOP) * l.w + i % BEAST_W]]), 1);
        }
        free(px), free(l.tiles);
        gfx_close(&g), gfx_close(&s);
    }
    if (is_one_of(e, backed, 7)) { /* its body behind it */
        int x = mmd_beast_part(k, 7), y = mmd_beast_part(k, 8);
        if (e >= 0xe7) x = 61, y = 95;
        else if (e == 0xd4) x = 60, y = 100;
        beast_drawn(m, e, x, y, 1);
        if (e == 0x128) beast_sprite(m, 0x103, 0, 60, 80, 1);
    }
    for (int order = parts ? 9 : 0; order >= 0; order--) /* the first on top */
        for (int i = parts ? 0 : k; i < (parts ? MM_BEASTS : k + 1); i++) {
            if (parts && (mmd_beast_part(i, 4) != 3 || mmd_beast_part(i, 5) != parts || mmd_beast_part(i, 9) != order)) continue;
            int n = mmd_beast_part(i, 2), x = mmd_beast_part(i, 7), y = mmd_beast_part(i, 8);
            float a = i == k ? 1 : 0.5f; /* the other parts fainter */
            if (is_one_of(n, drawn, 7)) beast_drawn(m, n, x, y, a);
            else beast_sprite(m, n, mmd_beast_part(i, 3), x, y, a);
        }
    return 1;
}

/* An animation of a .NANR's, from 24 on: how many it has, 4 bytes on where they, their frames and the frames' cells are; 16
 * bytes each (its frames, 12 on the first), 8 a frame (its cell, 4 on how many 60ths it lasts). A character's has four of
 * each, a way they may face: which is counted from the second of these. */
enum { STEPS = 8 };
typedef struct Steps { int n, total, cell[STEPS], lasts[STEPS]; } Steps;
static void read_steps(Steps *s, const char *path, int which, int of_character) {
    const GfxFile *f = gfx_find(path);
    GfxBlob b = f ? gfx_open(f) : (GfxBlob){0};
    memset(s, 0, sizeof *s);
    if (b.data && b.size >= 40) {
        uint32_t all = gfx_le16(b.data + 24), at = (uint32_t)which + (of_character ? all / 4 : 0), of = 24 + gfx_le32(b.data + 28) + 16 * at, cells = 24 + gfx_le32(b.data + 36);
        uint32_t n = at < all && of + 16 <= b.size ? gfx_le16(b.data + of) : 0, frames = n ? 24 + gfx_le32(b.data + 32) + gfx_le32(b.data + of + 12) : 0;
        for (uint32_t i = 0; i < n && i < STEPS && frames + 8 * i + 8 <= b.size; i++) {
            uint32_t c = cells + gfx_le32(b.data + frames + 8 * i);
            if (c + 2 > b.size) break;
            s->cell[i] = (int)gfx_le16(b.data + c), s->lasts[i] = SDL_max((int)gfx_le16(b.data + frames + 8 * i + 4), 1);
            s->total += s->lasts[i], s->n++;
        }
    }
    gfx_close(&b);
}
static int step_at(const Steps *s, int t) {
    int i = 0;
    while (t >= s->lasts[i]) t -= s->lasts[i++];
    return i;
}

/* Who is named, where they stand at NAMED_X, NAMED_Y of the picture: standing, then the steps of what they do. Those are
 * told in Chara_Trans; its cells are the same as Chara's, but there their tiles are not where the cells say. */
enum { NAMED_W = 96, NAMED_H = 80, NAMED_X = 48, NAMED_Y = 56, SHIP_W = 240, SHIP_H = 180 };
enum { LUCCA = 2, LUCCA_WINS = 9 /* she has another one when named */, DOING /* + 7 x what one does in the SNES style's menu (MM_WALKS...) + the character */ };
enum { DOES_W = 56, DOES_H = 56, DOES_X = 28, DOES_Y = 48 };
static Steps named[DOING + 7 * 4];
static void named_read(int c) {
    char path[40];
    if (named[c].n) return;
    static const uint8_t does[] = {1, 11, 16, 18};
    int steps = c >= DOING ? does[(c - DOING) / 7] : c == LUCCA ? 10 : 11, of = c;
    c = c >= DOING ? (c - DOING) % 7 : c == LUCCA_WINS ? LUCCA : c;
    SDL_snprintf(path, sizeof path, "Chara_Trans/Chara_%04d.NANR", c);
    if (c < 7) read_steps(&named[of], path, steps, 1);
}
static int named_image(Image *m, int c, int frame) {
    static const uint8_t standing[] = {0, 1, 1, 0, 1, 2, 0};
    char path[40], palette[40];
    Image a;
    const Steps *steps = &named[c];
    int x, y;
    named_read(c);
    int doing = c >= DOING;
    c = doing ? (c - DOING) % 7 : c == LUCCA_WINS ? LUCCA : c;
    int ship = c >= 7, w = doing ? DOES_W : ship ? SHIP_W : NAMED_W, h = doing ? DOES_H : ship ? SHIP_H : NAMED_H;
    SDL_snprintf(path, sizeof path, ship ? "menu/obj/obj_slv_name_%02d" : "Chara/Chara_%04d", ship ? c - 7 : c);
    SDL_snprintf(palette, sizeof palette, ship ? "menu/obj/obj_slv_name.NCLR" : "Chara/ObjPlt_%04d.NCLR", c);
    if (!cell_image_at(&a, path, palette, ship ? 0 : frame ? steps->cell[frame - 1] : standing[c], 0, &x, &y)) return 0;
    x += doing ? DOES_X : ship ? w / 2 : NAMED_X, y += doing ? DOES_Y : ship ? h / 2 : NAMED_Y;
    int ok = image(m, w, h);
    for (int i = 0; ok && i < a.w * a.h; i++) {
        int px = x + i % a.w, py = y + i / a.w;
        if (px >= 0 && px < w && py >= 0 && py < h) m->px[py * w + px] = a.px[i];
    }
    free(a.px);
    return ok;
}

/* The Arena's monster (chara_trans/obj_cmu_mon_NN) in its second animation, its step to the front. */
enum { MONSTER_W = 72, MONSTER_H = 68, MONSTER_FOOT = 66 };
static struct { int sprite, palette, top, w; Steps steps; } monster = {.sprite = -1};
static int monster_image(Image *m, int frame) {
    char path[48], palette[40];
    Image c;
    int ox, oy;
    SDL_snprintf(path, sizeof path, "Chara_Trans/obj_cmu_mon_%02d", monster.sprite), SDL_snprintf(palette, sizeof palette, "Chara/ObjPlt_%04d.NCLR", monster.palette);
    if (!cell_image_at(&c, path, palette, monster.steps.cell[frame], 0, &ox, &oy)) return 0;
    int ok = image(m, MONSTER_W, MONSTER_H);
    for (int i = 0; ok && i < c.w * c.h; i++) {
        int x = MONSTER_W / 2 + ox + i % c.w, y = MONSTER_FOOT + oy + i / c.w;
        if (x >= 0 && x < MONSTER_W && y >= 0 && y < MONSTER_H) m->px[y * MONSTER_W + x] = c.px[i];
    }
    free(c.px);
    return ok;
}
static void monster_read(int sprite, int palette) {
    char path[48];
    memset(&monster, 0, sizeof monster);
    monster.sprite = sprite, monster.palette = palette;
    SDL_snprintf(path, sizeof path, "Chara_Trans/obj_cmu_mon_%02d.NANR", sprite);
    read_steps(&monster.steps, path, 1, 0);
    if (!monster.steps.n) monster.steps.n = monster.steps.total = monster.steps.lasts[0] = 1;
    Image m = {0};
    int x0 = MONSTER_W, x1 = 0;
    monster.top = MONSTER_FOOT - 1;
    if (monster_image(&m, 0))
        for (int i = 0; i < MONSTER_W * MONSTER_H; i++) if (m.px[i]) monster.top = SDL_min(monster.top, i / MONSTER_W), x0 = SDL_min(x0, i % MONSTER_W), x1 = SDL_max(x1, i % MONSTER_W + 1);
    monster.w = SDL_max(x1 - x0, 1);
    free(m.px);
}

/* ---- our pictures ---- */

/* W white, o grey, g darker, d dark; each gets a black line around. By MmStat, then the star. */
static const char *const small_art[] = {
    NULL, NULL,
    "WWWWWWWWW|WWWWdWWWW|WWWdddWWW|WdddddddW|WWWdddWWW|WWWWdWWWW|.WWWWWWW.|..WWWWW..|....W....",
    ".........|.W.....W.|WW.....WW|WW.....WW|WWWWWWWWW|WW.....WW|WW.....WW|.W.....W.|.........",
    "....W....|...WW....|...WWW...|.W.WWWW..|WWWWWWWW.|WWWWoWWWW|WWWooWWWW|.WWoooWW.|..WWWWW..",
    ".........|.WW...WW.|WWWW.WWWW|WWWWWWWoW|WWWWWWWoW|.WWWWWoW.|..WWWWW..|...WWW...|....W....",
    "...WWWW..|...oooo..|WW.WWWW..|...WWWW..|WW.WWWWW.|...WWWWWW|WW.WWWWWW|...oooooo|.........",
    "....W....|..WWWWW..|.WW.W.WW.|.W.....W.|WWW.W.WWW|.W.....W.|.WW.W.WW.|..WWWWW..|....W....",
    "....oo.WW|....oo.WW|..oooWWW.|.oooWWWW.|o.oW.WW.W|..oo.WW..|.oooWWWW.|.o..W..W.|oo.WW..WW",
    ".........|....W....|....W....|.WWWWWWW.|..WWWWW..|..WWWWW..|..WW.WW..|.........|.........",
};
/* The Arena's Trust: p pink. */
static const char paw_art[] = "..pp.pp..|..pp.pp..|pp.....pp|pp.ppp.pp|...ppp...|..ppppp..|.ppppppp.|.ppppppp.|..pp.pp..";
/* The Settings entry's cog, 28 x 28: finer than the other entries, or its teeth are lost. */
static const char cog_art[] =
    "............WWoo............|...........WWWWoo...........|...........WWWWoo...........|.....oo....WWWWoo....oo.....|"
    "....WWWWWWWWWWWWWWWWWWoo....|...oWWWWWWWWWWWWWWWWWWWoo...|...oWWWWWWWWWWWWWWWWWWWoo...|....WWWWWWWWWooWWWWWWWoo....|"
    "....WWWWWWWooooooWWWWWoo....|....WWWWWWooo..oooWWWWoo....|....WWWWWoo......oWWWWoo....|.WWWWWWWoo........oWWWWWWoo.|"
    "WWWWWWWWoo........oWWWWWWWoo|WWWWWWWoo..........WWWWWWWoo|oWWWWWWoo..........WWWWWWWoo|ooooWWWWoo........WWWWWWoooo|"
    ".oooWWWWoo........WWWWWoooo.|....WWWWWoo......WWWWWoo....|....WWWWWWWoo..WWWWWWWoo....|....WWWWWWWWWWWWWWWWWWoo....|"
    "....WWWWWWWWWWWWWWWWWWoo....|...oWWWWWWWWWWWWWWWWWWWoo...|...ooWWooooWWWWWWooooWWoo...|....oooooooWWWWWoooooooo....|"
    ".....oo....WWWWoo....oo.....|...........oWWWoo...........|...........oooooo...........|............oooo............";
/* The menu's entries by their page, 14 x 14, in the manner of the game's own icons: lit from above left. */
static const char *const entry_art[] = {
    NULL,
    "...........WWW|..........WWoW|.........WWoWo|........WWoWo.|.......WWoWo..|......WWoWo...|.WW..WWoWo....|.oWW.WoWo.....|..oWWoWo......|...oWWo.......|..WWoWWo......|.WWo.oWWo.....|WWo...oWo.....|Wo.....o......",
    "....WWoWWo....|.....WWWo.....|.....gggg.....|.....WWWo.....|....WWWWoo....|...WWWWWWoo...|..WWWWWWWWoo..|.WWWWWWWWWWoo.|.WWWWWWWWWWoo.|WWWWWWWWWWWWoo|WWWWWWWWWWWWoo|WWWWWWWWWWWooo|.WWWWWWWWWooo.|..oooooooooo..",
    "......WWWWWWW.|.....WWWWWWWo.|....WWWWWWWo..|....WWWWWWo...|...WWWWWWo....|..WWWWWWWWWWW.|..WWWWWWWWWWo.|.ooooWWWWWWo..|.....WWWWWo...|....WWWWWo....|....WWWWo.....|...WWWo.......|...WWo........|..Wo..........",
    "..............|.WWWW....WWWW.|WWWWWWooWWWWWW|WggggWooWggggW|WWWWWWooWWWWWW|WggggWooWggggW|WWWWWWooWWWWWW|WgggWWooWgggWW|WWWWWWooWWWWWW|WWWWWWooWWWWWW|oWWWWWooWWWWWo|ooooWWooWWoooo|....oooooo....|..............",
    NULL, /* cog_art */
    ".....WWWW.....|....WWWWWo....|....WWWWWo....|.oo.WWWWWo.oo.|oooo.WWWo.oooo|oooo......oooo|.oo.WWWWWW.oo.|...WWWWWWWo...|oo.WWWWWWWo.oo|oo.WWWWWWWo.oo|oo.WWWWWWWo.oo|oo.WWWWWWoo.oo|oo.WWWWWWoo.oo|...oooooooo...",
    "WWgWWWWWWgWo..|WWgWWWgWWgWWo.|WWgWWWgWWgWWWo|WWgWWWgWWgWWWo|WWggggggggWWWo|WWWWWWWWWWWWWo|WWWWWWWWWWWWWo|WWggggggggggWo|WWgWWWWWWWWgWo|WWgWooooooWgWo|WWgWWWWWWWWgWo|WWgWooooooWgWo|WWgWWWWWWWWgWo|oooooooooooooo",
};
/* The title's, by MM_START; Load Game's is the Save entry's. */
static const char *const start_art[] = {
    ".....WWWo.....|....WWWWWo....|...WWWWWWWo...|..WWWWWWWWWo..|..WWWWWWWWWo..|.WWWWWWWWWWWo.|.WWWWWWWWWWWo.|.WWWWWWWWWWWo.|.WWWWWWWWWWWo.|.WWWWWWWWWWoo.|..WWWWWWWWWo..|..oWWWWWWWoo..|...oWWWWWoo...|....ooooo.....",
    NULL,
    ".....WWdd.....|....WWWddo....|...WWWddWWo...|..WWWddWWWWo..|..WWdddWWWWo..|.WWdWWddWWWWo.|.WWWWWWdddWWo.|.WWWWWddWWdWo.|.WWWWddWWWWWo.|.WWWWWWWWWWoo.|..WWWWWWWWWo..|..oWWWWWWWoo..|...oWWWWWoo...|....ooooo.....",
    "WWWWWWWWWWWWWo|WgWgWgWgWgWgWo|WWWWWWWWWWWWWo|WgggggggggggWo|WgggWWggggggWo|WgggWWWWggggWo|WgggWWWWWWggWo|WgggWWWWggggWo|WgggWWggggggWo|WgggggggggggWo|WWWWWWWWWWWWWo|WgWgWgWgWgWgWo|WWWWWWWWWWWWWo|oooooooooooooo",
    "WWo........WWo|WWWo......WWWo|.WWWo....WWWo.|..WWWo..WWWo..|...WWWoWWWo...|....WWWWWo....|.....WWWo.....|....WWWWWo....|.oo.WWoWWWooo.|.oWWWo.oWWWoo.|..WWo...oWWo..|.WWWWo..WWWWo.|WWooWo..WooWWo|Wo...........o",
};
/* Those of MM_EXTRA. */
static const char *const extra_art[] = {
    "..............|WWWWWWWWWWWWWo|WdddddddddddWo|WdddddddWWddWo|WdddddddWWddWo|WdddWdddddddWo|WddWWWdddoddWo|WdWWWWWdooodWo|WdWWWWWWooodWo|WdWWWWWWWoodWo|WdddddddddddWo|WWWWWWWWWWWWWo|.ooooooooooooo|..............",
    "..............|....WWWWWWWWWo|....WWWWWWWWWo|....WWooooooWo|....Wo.....oWo|....Wo.....oWo|....Wo.....oWo|....Wo.....oWo|..WWWo...WWWWo|.WWWWo..WWWWWo|.WWWWo..WWWWWo|.WWWoo..WWWWoo|..ooo....oooo.|..............",
    "WWWWWWWWWWWWWo|.WoooooooooWoo|.W.ggggggg.Wo.|.W.ggggggg.Wo.|.WW.ggggg.WWo.|..WW.ggg.WWo..|...WW.g.WWo...|....WWgWWo....|...WW.g.WWo...|..WW..g..WWo..|.WW..WWW..WWo.|.W.WWWWWWW.Wo.|WWWWWWWWWWWWWo|oooooooooooooo",
    "..............|..WWWWWWWWWW..|.WWoWWWWWWoWWo|WWWoWWWWWWoWWo|WWWoWWWWWWoWWo|WWWoWWWWWWoWWo|oooooWWWWooooo|WWWoWWddWWoWWo|WWWoWWddWWoWWo|WWWoWWWWWWoWWo|WWWoWWWWWWoWWo|WWWoWWWWWWoWWo|WWWWWWWWWWWWWo|oooooooooooooo",
};
/* One of them, w wide, put at (x, y) with a black line so wide around it; step 2: every other pixel of it. */
static void stamp(Image *m, const char *s, int w, int x0, int y0, int line, int step) {
    int h = (int)(strlen(s) + 1) / (w + 1) / step, n = w / step;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < n * h; i++) {
            char c = s[i / n * step * (w + 1) + i % n * step];
            if (c == '.') continue;
            uint32_t *p = &m->px[(i / n + y0) * m->w + i % n + x0];
            if (pass) *p = pack(c == 'W' ? 0xffffff : c == 'o' ? 0x9ca4ac : c == 'g' ? 0x5c646c : c == 'p' ? 0xffaabe : 0x181c22, 1);
            else for (int y = -line; y <= line; y++) for (int x = -line; x <= line; x++) p[y * m->w + x] = 0xff000000u;
        }
}
static int small_image(Image *m, const char *s, int n, int line) { /* n x n, and the line */
    if (!s || !image(m, n + 2 * line, n + 2 * line)) return 0;
    stamp(m, s, n, line, line, line, 1);
    return 1;
}

/* ---- the SNES style's ---- */

static uint32_t dulled(uint32_t v) {
    uint32_t l = ((v >> 16) * 30 + (v >> 8 & 255) * 59 + (v & 255) * 11) / 100 * 3 / 4;
    return (l + 10) << 16 | (l + 8) << 8 | (l + 20);
}
static uint32_t snes_ink(char c, int dull) {
    static const uint32_t inks[128] = {
        ['k'] = 0x101018, ['K'] = 0x292931, ['d'] = 0x4a4a5a, ['g'] = 0x737384, ['G'] = 0x9c9cad, ['e'] = 0xc6c6ce,
        ['w'] = 0xf7f7f7, ['c'] = 0xfff7ce, ['C'] = 0xefdead, ['z'] = 0xbdb58c, ['Z'] = 0x847b5a, ['y'] = 0xffd663,
        ['o'] = 0xe7a531, ['O'] = 0xad7318, ['b'] = 0x5a3108, ['n'] = 0x211884, ['s'] = 0xffc694, ['S'] = 0xd6844a,
        ['r'] = 0xb53918, ['R'] = 0x6b1808, ['v'] = 0x427b18, ['V'] = 0x7bde08, ['t'] = 0x10c65a, ['p'] = 0x844af7,
        ['q'] = 0xf71839, ['a'] = 0xff7b00, ['m'] = 0xa5948c,
    };
    uint32_t v = inks[(uint8_t)c & 127];
    return dull ? dulled(v) : v;
}
/* The player's own picture for one of these, mods/graphics/snes/<name>.png: 16 high (a plate 48 x 16) or any times that. */
static int from_file; /* the last picture made was the player's */
static int snes_file(Image *m, int a, int dull, float *unit) {
    static const char *const menu[] = {"status", "item", "tech", "config", "exchange", "save", "bestiary"},
        *const set[] = {"battle-mode", "menu-cursor", "battle-cursor", "running", "movies", "battle-speed", "window-color", "controls", "system"},
        *const group[] = {"single", "dual", "triple"}, *const plate[] = {"fire", "water", "shadow", "lightning"};
    const char *name = a >= MM_PLATE ? plate[a - MM_PLATE] : a >= MM_SNES_GROUP ? group[a - MM_SNES_GROUP] : a >= MM_SNES_SET ? set[a - MM_SNES_SET] : menu[a - MM_SNES];
    char path[1024];
    if (!display_setting_get(SET_MODS)) return 0;
    SDL_snprintf(path, sizeof path, "%smods/graphics/snes/%s.png", rt_data_dir(), name);
    SDL_Surface *png = SDL_LoadPNG(path), *p = png ? SDL_ConvertSurface(png, SDL_PIXELFORMAT_RGBA32) : NULL;
    int wide = a >= MM_PLATE ? 3 : 1, ok = p && p->h >= 16 && p->h <= 256 && p->w == p->h * wide && image(m, p->w, p->h);
    for (int i = 0; ok && i < m->w * m->h; i++) {
        const uint8_t *c = (const uint8_t *)p->pixels + i / m->w * p->pitch + i % m->w * 4;
        uint32_t v = (uint32_t)(c[0] << 16 | c[1] << 8 | c[2]);
        m->px[i] = pack(dull ? dulled(v) : v, (float)c[3] / 255);
    }
    if (ok) *unit = 16.0f / (float)m->h, from_file = 1;
    SDL_DestroySurface(p), SDL_DestroySurface(png);
    return ok;
}
/* The book, the monitor and the arrows without the square each is on, the page written on without its margin, and the lines
 * left out that make them 16 x 16, the SNES's size. The arrows' colours are not the square's; of the first two what is kept
 * of each line: from, to. */
static int cut_out(Image *m, int cell) {
    static const uint8_t book[22][2] = {{1, 0}, {1, 5}, {1, 6}, {1, 7}, {1, 18}, {1, 18}, {1, 18}, {1, 18}, {1, 18}, {1, 18}, {1, 18}, {1, 18}, {1, 18}, {1, 18}, {1, 18}, {1, 18}, {5, 18}, {6, 19}, {6, 20}, {6, 21}, {7, 21}, {19, 21}},
        monitor[22][2] = {{1, 0}, {1, 0}, {1, 0}, {4, 17}, {4, 17}, {4, 17}, {4, 17}, {4, 17}, {4, 17}, {4, 17}, {4, 17}, {4, 17}, {4, 17}, {4, 17}, {6, 15}, {5, 16}, {5, 16}, {5, 16}, {1, 0}, {1, 0}, {1, 0}, {1, 0}};
    const uint8_t (*keep)[2] = cell == 4 ? book : cell == 5 ? monitor : NULL;
    if (m->w != 22 || m->h != 22) return 1; /* a mod's own */
    for (int i = 0; i < 22 * 22; i++) {
        int x = i % 22, y = i / 22, r = m->px[i] & 255, g = m->px[i] >> 8 & 255, b = m->px[i] >> 16 & 255;
        int gray = SDL_max(SDL_max(r, g), b) - SDL_min(SDL_min(r, g), b) < 20 && r > 0x30;
        if (keep ? x < keep[y][0] || x > keep[y][1] : cell == 7 ? x % 21 == 0 || y % 21 == 0 : gray) m->px[i] = 0;
    }
    trim(m);
    #define B(n) (1u << (n))
    static const uint32_t columns[4] = {B(1) | B(5) | B(9) | B(13) | B(15), 0, B(2) | B(15), B(4) | B(9) | B(13) | B(17)},
        lines[4] = {B(1) | B(6) | B(8) | B(12) | B(17), 0, B(5) | B(6) | B(13) | B(14), B(3) | B(6) | B(10) | B(16)};
    #undef B
    int n = 0, w = 0;
    for (int i = 0; i < m->w * m->h; i++) {
        int x = i % m->w, y = i / m->w, out = (columns[cell - 4] >> x | lines[cell - 4] >> y) & 1;
        if (!out) m->px[n++] = m->px[i];
        w += !y && !(columns[cell - 4] >> x & 1);
    }
    m->w = w, m->h = n / w;
    return 1;
}
/* One of the DS menu's own (menu/obj/micon: 22 x 22, dulled here as the SNES's are, not as its dark ones). */
static int ds_menu_picture(Image *m, int cell, int dull, int cut) {
    if (!cell_image(m, "menu/obj/micon", "menu/obj/micon.NCLR", cell, 0) || !trim(m)) return 0;
    if (cut && !cut_out(m, cell)) return 0;
    for (int i = 0; dull && i < m->w * m->h; i++) {
        uint32_t c = m->px[i];
        if (c >> 24) m->px[i] = pack(dulled((c & 255) << 16 | (c & 0xff00) | (c >> 16 & 255)), 1);
    }
    return 1;
}
/* One of mm_snes_art.inc's, in colour or not. */
static int snes_picture(Image *m, int a, int frame) {
    if (a == MM_SNES) { /* Crono's small face from the game, framed */
        Image f;
        if (!cell_image(&f, "menu/obj/chricon", "menu/obj/chara_00.NCLR", 0, 0)) return 0;
        int ok = image(m, 16, 16);
        for (int i = 0; ok && i < 256; i++) {
            int x = i % 16, y = i / 16, in = x && y && x < 15 && y < 15;
            uint32_t c = x < f.w && y < f.h ? f.px[y * f.w + x] : 0, v = !in ? 0xe79431 : c >> 24 ? (c & 255) << 16 | (c & 0xff00) | (c >> 16 & 255) : 0xf7ce94;
            m->px[i] = pack(frame ? dulled(v) : v, 1);
        }
        free(f.px);
        return ok;
    }
    int group = a >= MM_SNES_GROUP;
    const char *s = group ? snes_group_art[a - MM_SNES_GROUP] : a >= MM_SNES_SET ? snes_set_art[a - MM_SNES_SET] : snes_menu_art[a - MM_SNES];
    if (!image(m, 16, 16)) return 0;
    for (int i = 0; i < 256; i++) {
        char c = s[i / 16 * 17 + i % 16];
        if (c != '.') m->px[i] = pack(snes_ink(c, group ? !frame : frame), 1);
    }
    return 1;
}

/* The stone behind the windows: 64 x 64, its own neighbour on every side; rough, its bumps lit from above at the left. */
static float bump(int x, int y, int cell) {
    int n = 64 / cell;
    uint32_t v = (uint32_t)(x & (n - 1)) * 0x9e3779b1u ^ (uint32_t)(y & (n - 1)) * 0x85ebca77u ^ (uint32_t)cell * 0xc2b2ae3du;
    v ^= v >> 15, v *= 0x2c1b3c6du, v ^= v >> 12, v *= 0x297a2d39u, v ^= v >> 15;
    return (float)(v & 1023) / 1023;
}
static float height_at(int x, int y) {
    float sum = 0;
    for (int cell = 2; cell <= 8; cell *= 2) {
        int px = x & 63, py = y & 63, i = px / cell, k = py / cell;
        float fx = ((float)(px % cell) + 0.5f) / (float)cell, fy = ((float)(py % cell) + 0.5f) / (float)cell;
        float a = bump(i, k, cell) * (1 - fx) + bump(i + 1, k, cell) * fx, b = bump(i, k + 1, cell) * (1 - fx) + bump(i + 1, k + 1, cell) * fx;
        sum += (a * (1 - fy) + b * fy) * (cell == 2 ? 0.5f : cell == 4 ? 1.2f : 0.8f);
    }
    return sum;
}
static int stone_image(Image *m) {
    static const uint32_t tones[] = {0x8c847b, 0x9c948c, 0xada594, 0xb5ada0, 0xc6bdad, 0xd6cebd};
    if (!image(m, 66, 66)) return 0; /* two of the next one's, under it: no line between them */
    for (int i = 0; i < 66 * 66; i++) {
        int x = i % 66, y = i / 66;
        m->px[i] = pack(tones[SDL_clamp((int)(1.4f + (height_at(x, y) - 1.25f) * 2.6f + (height_at(x, y) - height_at(x, y - 2)) * 1.3f + bump(x, y, 1) * 1.7f), 0, 5)], 1);
    }
    return 1;
}

/* An element's plate: its colours in waves, 48 x 16; the name goes over it. */
static int plate_image(Image *m, int e) {
    static const uint32_t tones[4][4] = {{0x39100a, 0x6b1808, 0xa53110, 0x5a2110}, {0x0852c6, 0x187be7, 0x42adff, 0x9cdeff}, {0x18104a, 0x312984, 0x4a42ad, 0x211863}, {0x944a00, 0xde9418, 0xffce39, 0xfff7b5}};
    if (!image(m, 48, 16)) return 0;
    for (int i = 0; i < 48 * 16; i++) {
        float x = (float)(i % 48), y = (float)(i / 48);
        float t = sinf(x * 0.33f + 2.1f * sinf(y * 0.55f + (float)e)) + sinf(y * 0.8f + x * 0.21f * (e & 1 ? 1.0f : -1.0f) + (float)e * 2);
        m->px[i] = pack(tones[e][SDL_clamp((int)((t + 2) * 1.05f), 0, 3)], 1);
    }
    return 1;
}

/* A window of `w` x `h` tiles in the Window Design, from the game's own (menu/bg/bg_win_men_*: an 80 x 64 one at 8, 24 in
 * its 32 tiles across). Its colours fall from light to dark over a height of `of` tiles, this one `at` tiles down it, as
 * the SNES did by the line. */
static int window_image(Image *m, int w, int h, int at, int of) {
    enum { TW = 80, TH = 64 };
    char path[48], colors[32];
    SDL_snprintf(path, sizeof path, "menu/bg/bg_win_men_%d_ncg.bin", mmd.design + 1), SDL_snprintf(colors, sizeof colors, "menu/plt/win_%d.NCLR", mmd.design + 1);
    const GfxFile *gf = gfx_find(path), *pf = gfx_find(colors);
    GfxPalette pal;
    GfxTiles t;
    if (!gf || !pf || !gfx_read_palette(pf, &pal)) return 0;
    GfxBlob b = gfx_open(gf);
    int ok = b.data && gfx_read_tiles(&b, &t) && image(m, w * 8, h * 8);
    int c[TH][TW][3], fall[TH][3] = {{0}}, mean[3] = {0};
    for (int y = 0; ok && y < TH; y++)
        for (int x = 0; x < TW; x++) {
            int tile = ((y + 24) / 8) * 32 + (x + 8) / 8;
            SDL_Color k = pal.c[gfx_tile_px(&t, (uint32_t)tile * 32, 0, x & 7, y & 7) & 15];
            c[y][x][0] = k.r, c[y][x][1] = k.g, c[y][x][2] = k.b;
        }
    gfx_close(&b);
    if (!ok) return 0;
    for (int y = 8; y < TH - 8; y++) /* the DS's has some of the fall in it: out, colour by colour */
        for (int k = 0; k < 3; k++) {
            int from = SDL_max(y - 4, 8), to = SDL_min(y + 5, TH - 8);
            for (int yy = from; yy < to; yy++) for (int x = 8; x < TW - 8; x++) fall[y][k] += c[yy][x][k];
            fall[y][k] /= (to - from) * (TW - 16), mean[k] += fall[y][k];
        }
    for (int k = 0; k < 3; k++) mean[k] /= TH - 16;
    for (int y = 0; y < m->h; y++) {
        int sy = y < 8 ? y : y >= m->h - 8 ? y - m->h + TH : 8 + (y - 8) % (TH - 16);
        int fy = SDL_clamp(sy, 8, TH - 9);
        float p = ((float)y + (float)at * 8) / (float)(of * 8);
        int add = (int)(34 - 122 * p);
        for (int x = 0; x < m->w; x++) {
            int sx = x < 8 ? x : x >= m->w - 8 ? x - m->w + TW : 8 + (x - 8) % (TW - 16), rgb[3];
            for (int k = 0; k < 3; k++) rgb[k] = SDL_clamp(c[sy][sx][k] + mean[k] - fall[fy][k] + add, 0, 255);
            m->px[y * m->w + x] = pack((uint32_t)(rgb[0] << 16 | rgb[1] << 8 | rgb[2]), 1);
        }
    }
    return 1;
}

/* The clockwork, after the clock in the title's C: its dial, the wheel that turns in its middle, the two cogs it
 * drives behind the dial, the hands.
 * Its units: 100 to the dial's outer ring, CLOCK_K of the page's to one. */
#define CLOCK_K 0.48f
enum { CLOCK_DIAL, CLOCK_WHEEL, CLOCK_COG, CLOCK_COG2, CLOCK_HOUR, CLOCK_MINUTE, CLOCK_RING, CLOCK_SUN, CLOCK_PLANET };
enum { WHEEL_TEETH = 32, COG_TEETH = 20, COG2_TEETH = 12, RING_TEETH = 96, OUTER_TEETH = 120, SUN_TEETH = 48, PLANET_TEETH = 24 };
/* The great one at the left edge, half of it out of the page: a wide ring with teeth on both sides, four cogs that roll in it, and the wheel
 * they roll on. One quarter of the ring and of the wheel is made, and drawn four times. */
#define TRAIN_K 0.9f
enum { SEAM = 2 }; /* pixels of the quarter's neighbours, for no line between them */
#define DIAL_X -22 /* the middle of the dial's picture: only what the page shows of it is made */
#define DIAL_Y -40

/* How far a point is outside a bar of half width w from (ax, ay) to (bx, by). */
static float bar(float x, float y, float ax, float ay, float bx, float by, float w) {
    float dx = bx - ax, dy = by - ay, t = SDL_clamp(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
    return hypotf(x - ax - t * dx, y - ay - t * dy) - w;
}
/* The numeral cut out of its disc, in the disc's middle: X, and I at i[]. */
static float numeral(float x, float y, float at, const float *i, int n) {
    float d = SDL_min(bar(x, y, at - 3.4f, -7, at + 3.4f, 7, 1.3f), bar(x, y, at + 3.4f, -7, at - 3.4f, 7, 0.5f));
    for (int k = 0; k < n; k++) d = SDL_min(d, bar(x, y, i[k], -7, i[k], 7, 1.1f));
    float l = SDL_min(at - 5, i[0] - 2), r = SDL_max(at + 5, i[n - 1] + 2);
    return SDL_min(d, bar(x, fabsf(y), l, 7.2f, r, 7.2f, 0.45f));
}
/* A wheel's, open inside radius hole. All have teeth of one size, so they mesh: COG_R(teeth) is where they do. */
#define COG_R(teeth) ((float)(teeth) * 1.32f)
static float cog(float l, float g, int teeth, float hole) {
    float pitch = 2 * PI / (float)teeth, a = g - pitch * roundf(g / pitch), r = COG_R(teeth);
    float tooth = SDL_max(fabsf(l * sinf(a)) - 1.9f, l - r - 2.6f);
    return SDL_max(SDL_min(tooth, l - r + 2.8f), hole - l);
}
/* The dial's: three rings, a line at each quarter; between them plain marks, rings on stalks, knots, and rings with a thorn. */
static float dial(float x, float y, float l, float g) {
    static const float nine[] = {-5.6f}, twelve[] = {2.2f, 6.2f};
    const float w = 1.3f, step = PI / 16;
    float d = SDL_min(SDL_min(fabsf(l - 98.7f), fabsf(l - 87)), SDL_min(fabsf(l - 77.5f), fabsf(l - 48))) - w;
    if (l > 70 && l < 102) {
        int quarter = (int)floorf(g / (PI / 2)) & 3; /* from III on, as the hands go */
        float s = quarter == 1 ? 2 * step : step, n = roundf(g / s), a = g - n * s, along = l * cosf(a), off = fabsf(l * sinf(a));
        float m = 100;
        if (fabsf(g - roundf(g / (PI / 2)) * PI / 2) < step / 2) m = bar(along, off, 77.5f, 0, 98.7f, 0, w);
        else if (quarter == 0) m = SDL_min(fabsf(hypotf(along - 84, off) - 3.4f) - w, bar(along, off, 88, 0, 98.7f, 0, w));
        else if (quarter == 1) m = SDL_min(bar(along, off, 77.5f, 0, 90, 0, w), (fabsf(along - 87) + off - 5) * 0.7f);
        else if (quarter == 2) m = SDL_min(fabsf(hypotf(along - 82.3f, off) - 3.4f) - w, SDL_max(off - (94 - along) * 0.28f, 86 - along));
        else m = bar(along, off, 77.5f, 0, 87, 0, w);
        d = SDL_min(d, m);
    }
    if (x < -99) d = SDL_min(d, SDL_max(hypotf(x + 113.5f, y) - 13, -numeral(x + 113.5f, y, 2.6f, nine, 1)));
    if (y < -99) d = SDL_min(d, SDL_max(hypotf(x, y + 113.5f) - 13, -numeral(x, y + 113.5f, -4.2f, twelve, 2)));
    return d;
}
/* A hand's, pointing up: two bars, then an open head from `base` to `tip`. */
static float hand(float x, float y, float l, float base, float tip) {
    float ax = fabsf(x), up = -y, in = base + (tip - base) * 0.5f;
    float shaft = SDL_max(fabsf(ax - 2.9f) - 1.7f, SDL_max(-up, up - base));
    float head = SDL_max(SDL_max(ax - 9.7f * (tip - up) / (tip - base), 5 * (in - up) / (in - base) - ax), base - up);
    return SDL_min(SDL_min(shaft, head), l - 8.7f);
}

/* The ring's; *deep: how far a point is outside what its slots show. */
static float ring(float l, float g, float *deep) {
    const float r = COG_R(RING_TEETH), pitch = 2 * PI / RING_TEETH, step = PI / 12;
    float a = g - pitch * roundf(g / pitch), inner = SDL_max(fabsf(l * sinf(a)) - 1.9f, r - 2.6f - l);
    float d = SDL_max(cog(l, g, OUTER_TEETH, 0), SDL_min(inner, r + 2.8f - l));
    a = g - step * roundf(g / step);
    float b = SDL_max(fabsf(a) - step * 0.27f, 0) * l; /* from the slot's round end */
    float slot = hypotf(b, l - 142.5f) - 4.6f;
    a = g - step * (floorf(g / step) + 0.5f);
    slot = SDL_min(slot, hypotf(l * cosf(a) - 142.5f, l * sinf(a)) - 3.4f);
    *deep = SDL_max(fabsf(l - 142.5f) - 6, 0);
    return SDL_max(d, -slot);
}
/* The wheel's: the rim, a ring inside it, eight spokes with a knot each, the hub. */
static float sun(float l, float g) {
    const float step = PI / 4;
    float a = g - step * roundf(g / step), along = l * cosf(a), off = fabsf(l * sinf(a));
    float d = SDL_min(cog(l, g, SUN_TEETH, 53), SDL_min(fabsf(l - 47.5f) - 0.9f, fabsf(l - 13) - 3));
    d = SDL_min(d, SDL_min(bar(along, off, 14, 0, 28, 0, 1.6f), bar(along, off, 37, 0, 54, 0, 1.6f)));
    return SDL_min(d, fabsf(hypotf(along - 32.5f, off) - 4) - 1.3f);
}

/* Pixels a unit part `part` is made with. With Smooth the texture has the other pictures larger, and no room for these at 4K. */
static float part_scale(int part) { return part >= CLOCK_RING && display_smooth() ? SDL_min(A->scale, 3) : A->scale; }

static int quarter_image(Image *m, int part) {
    const float k = TRAIN_K * part_scale(part), reach = part == CLOCK_RING ? COG_R(OUTER_TEETH) + 4 : 100, from = part == CLOCK_RING ? COG_R(RING_TEETH) - 4 : 0;
    int size = (int)ceilf(reach * k) + SEAM;
    if (!image(m, size, size)) return 0;
    for (int i = 0; i < size * size; i++) {
        float x = ((float)(i % size - SEAM) + 0.5f) / k, y = ((float)(i / size - SEAM) + 0.5f) / k, l = hypotf(x, y), g = atan2f(y, x), back, d;
        if (l < from || l > reach) continue;
        if (part == CLOCK_RING) d = ring(l, g, &back);
        else d = sun(l, g), back = fabsf(fabsf(l - COG_R(SUN_TEETH + PLANET_TEETH)) - 3) - 0.9f; /* what holds the cogs: two lines */
        over(&m->px[i], mml.cog2, SDL_clamp(0.5f - back * k, 0.0f, 1.0f));
        over(&m->px[i], mml.cog3, SDL_clamp(0.5f - d * k, 0.0f, 1.0f));
    }
    return 1;
}

static int clock_image(Image *m, int part) {
    if (part == CLOCK_RING || part == CLOCK_SUN) return quarter_image(m, part);
    static const uint8_t half[][2] = {{106, 88}, {47, 47}, {31, 31}, {20, 20}, {11, 72}, {11, 101}, {0, 0}, {0, 0}, {36, 36}};
    float k = (part == CLOCK_PLANET ? TRAIN_K : CLOCK_K) * part_scale(part);
    if (!image(m, (int)ceilf((float)half[part][0] * 2 * k), (int)ceilf((float)half[part][1] * 2 * k))) return 0;
    uint32_t fill = part == CLOCK_HOUR || part == CLOCK_MINUTE ? mml.hand : part >= CLOCK_COG ? mml.cog2 : mml.cog3;
    float ox = part ? 0 : DIAL_X, oy = part ? 0 : DIAL_Y;
    for (int i = 0; i < m->w * m->h; i++) {
        float x = ((float)(i % m->w) + 0.5f - (float)m->w / 2) / k + ox, y = ((float)(i / m->w) + 0.5f - (float)m->h / 2) / k + oy;
        float l = hypotf(x, y), g = atan2f(y, x), d;
        if (part == CLOCK_DIAL) d = dial(x, y, l, g);
        else if (part == CLOCK_WHEEL) d = cog(l, g, WHEEL_TEETH, 34);
        else if (part == CLOCK_COG) d = SDL_min(cog(l, g, COG_TEETH, 17.5f), SDL_max(SDL_min(SDL_min(fabsf(x), fabsf(y)) - 2.4f, l - 6.5f), l - 18));
        else if (part == CLOCK_COG2) d = cog(l, g, COG2_TEETH, 5);
        else if (part == CLOCK_PLANET) d = SDL_min(cog(l, g, PLANET_TEETH, 21), SDL_max(SDL_min(SDL_min(fabsf(x), fabsf(y)) - 2.4f, fabsf(l - 7) - 2.6f), SDL_max(l - 22, 5 - l)));
        else d = part == CLOCK_HOUR ? hand(x, y, l, 34, 70) : hand(x, y, l, 49, 100);
        over(&m->px[i], fill, SDL_clamp(0.5f - d * k, 0.0f, 1.0f));
    }
    return 1;
}

static int stripes_image(Image *m) {
    if (!image(m, 4, 256)) return 0;
    for (int i = 0; i < 4 * 256; i++) m->px[i] = i / 4 & 1 ? 0 : pack(0, 0.2f);
    return 1;
}

static int art_image(Image *m, int art, int frame, float *unit) {
    static const char icons[] = "menu/obj/icon", elements[] = "menu/obj/atricon";
    int c = art & 15;
    *unit = 1;
    if (art >= MM_FACE && art < MM_FACE + 7) return cell_image(m, "menu/obj/face", "menu/obj/face.NCLR", c, c);
    if (art == MM_FACE + 7) return cell_image(m, "menu/obj/face_07", "menu/obj/face.NCLR", 0, c);
    if (art >= MM_SMALL && art < MM_SMALL + 7) return cell_image(m, "menu/obj/chricon", "menu/obj/chara_00.NCLR", c, c);
    if (art >= MM_BODY && art < MM_BODY + 7) return body_image(m, c);
    if (art >= MM_WALK && art < MM_WALK + 7) return walk_image(m, c, frame);
    if (art >= MM_NAMED && art < MM_NAMED + DOING + 7 * 4) return named_image(m, art - MM_NAMED, frame);
    if (art >= MM_ICON && art < MM_ELEMENT) return cell_image(m, icons, "menu/obj/icon.NCLR", art - MM_ICON, 0);
    if (art >= MM_ELEMENT && art < MM_ELEMENT + 4) return cell_image(m, elements, "menu/obj/atricon.NCLR", frame ? c : 4 + c, 0) && no_paper(m) && (c != 2 || no_shine(m)) && (frame ? stand_out(m) : c != 3 || no_rim(m));
    if (art >= MM_SNES && art < MM_SNES_GROUP + 3) return snes_file(m, art, art >= MM_SNES_GROUP ? !frame : frame, unit) || snes_picture(m, art, frame);
    if (art >= MM_MICON && art < MM_MICON + 8) return ds_menu_picture(m, art - MM_MICON, frame, 0);
    if (art >= MM_MICON_CUT && art < MM_MICON_CUT + 8) return ds_menu_picture(m, art - MM_MICON_CUT, frame, 1);
    if (art >= MM_KANJI && art < MM_KANJI + 4) return cell_image(m, elements, "menu/obj/atricon.NCLR", c, 0);
    if (art == MM_STONE) return stone_image(m);
    if (art >= MM_PLATE && art < MM_PLATE + 4) return (frame && snes_file(m, art, 0, unit)) || plate_image(m, art - MM_PLATE);
    if (art == MM_HAND) {
        int ok = cell_image(m, "Common/Common", "Common/Common.NCLR", 3, 0);
        for (int i = 0; ok && frame && i < m->w * m->h; i++) { /* pointing to the left */
            int j = i / m->w * m->w + m->w - 1 - i % m->w;
            if (j > i) { uint32_t was = m->px[i]; m->px[i] = m->px[j], m->px[j] = was; }
        }
        return ok;
    }
    if (art == MM_BOSS) return cell_image(m, "menu/obj/ex_boss", "menu/obj/ex_boss.NCLR", 0, 0);
    if (art == MM_STAT + MM_ATTACK || art == MM_STAT + MM_DEFENSE) return cell_image(m, icons, "menu/obj/icon.NCLR", MM_ICON_ATTACK + c, 0) && trim(m);
    if (art >= MM_STAT && art < MM_STAT + MM_STATS) return small_image(m, small_art[c], 9, 1);
    if (art == MM_PAW) return small_image(m, paw_art, 9, 1);
    if (art >= MM_MONSTER && art < MM_MONSTER + 64) return monster_image(m, frame);
    if (art >= MM_MARK && art < MM_MARK + MM_MARK_PLACE) return cell_image(m, "menu/obj/obj_icon_tres", "menu/obj/obj_icon_tres.NCLR", art - MM_MARK, 0);
    if (art == MM_MARK + MM_MARK_PLACE || art == MM_MARK + MM_MARK_CHOSEN) return cell_image(m, "menu/obj/minimap_mark", "menu/obj/minimap_mark.NCLR", art == MM_MARK + MM_MARK_CHOSEN ? 0 : 11, 0);
    if (art >= MM_EXTRA && art < MM_EXTRA + 4) return small_image(m, extra_art[art - MM_EXTRA], 14, 1);
    if (art == MM_STAR) return small_image(m, small_art[MM_STATS], 9, 1);
    if (art == MM_ENTRY + MM_SETTINGS) return *unit = 0.5f, small_image(m, cog_art, 28, 2);
    if (art >= MM_ENTRY && art < MM_ENTRY + 8) return small_image(m, entry_art[c], 14, 1);
    if (art >= MM_LOGO && art < MM_LOGO + 9 && steam_logo_image(m, c, unit)) return 1;
    if (art >= MM_LOGO && art < MM_LOGO + 9) return cell_image(m, "title/obj/TitleLogo", "title/obj/TitleLogo.NCLR", c, 0);
    if (art == MM_PENDULUM) return screen_image(m, "TitleClock");
    if (art == MM_COPYRIGHT) return copyright_image(m);
    if (art == MM_LICENSED) return licensed_image(m);
    if (art == MM_SQUARE_ENIX) return screen_image(m, "square_enix_tm");
    if (art == MM_CREDIT) return credit_image(m);
    if (art >= MM_START && art < MM_START + 5) return small_image(m, c == 1 ? entry_art[MM_SAVE] : start_art[c], 14, 1);
    return 0;
}

/* ---- the texture ---- */

static void empty(void) {
    memset(A->slots, 0, sizeof A->slots);
    A->used = 0, A->pen_x = A->pen_y = A->pen_h = 0, A->full = 0;
}

/* The picture with the Color setting and, where it is to have f times its pixels, Smooth. NULL: no memory. */
static uint32_t *finished(const Image *m, int f) {
    size_t size = (size_t)(m->w * f) * (size_t)(m->h * f) * 4;
    const uint8_t *curve = display_color_curve();
    uint32_t *a = malloc(size), *b = malloc(size);
    if (a && b) {
        for (int i = 0; i < m->w * m->h; i++) {
            uint32_t c = m->px[i], o = c >> 24, out = c & 0xff000000u;
            for (int k = 0; curve && o && k < 24; k += 8) out |= (curve[SDL_min((c >> k & 255) * 255 / o, 255u)] * o + 127) / 255 << k;
            a[i] = curve && o ? out : c;
        }
        for (int k = 1; k < f; k *= 2) {
            display_scale2x(a, m->w * k, m->h * k, b);
            uint32_t *was = a;
            a = b, b = was;
        }
    } else free(a), a = NULL;
    free(b);
    return a;
}
static void fill_place(const Sprite *s, const Image *m) {
    int f = s->fine, w = m->w * f, h = m->h * f;
    /* with the clear line around it: the texture may hold an older picture there */
    uint32_t *px = calloc((size_t)(w + 2) * (size_t)(h + 2), 4), *a = finished(m, f);
    if (px && a) {
        for (int y = 0; y < h; y++) memcpy(px + (y + 1) * (w + 2) + 1, a + y * w, (size_t)w * 4);
        SDL_Rect r = {s->x - 1, s->y - 1, w + 2, h + 2};
        SDL_UpdateTexture(A->tex, &r, px, (w + 2) * 4);
    }
    free(px), free(a);
}

/* fine: with Smooth its pixels are rounded, as the screens' are (the game's pictures and letters at their own size). */
static Sprite *place(uint32_t key, const Image *m, int fine) {
    uint32_t i = key * 2654435761u >> 20;
    while (A->slots[i].key) i = (i + 1) & (SLOTS - 1);
    int f = !fine || !m || !display_smooth() ? 1 : m->w * m->h > 8192 ? 2 : 4, w = m ? m->w * f : 0, h = m ? m->h * f : 0;
    if (A->pen_x + w + 2 > ATLAS) A->pen_x = 0, A->pen_y += A->pen_h, A->pen_h = 0;
    if (A->pen_y + h + 2 > A->tall || w + 2 > ATLAS || A->used > SLOTS * 3 / 4) {
        A->full = 1;
        return NULL;
    }
    A->slots[i] = (Sprite){key, (int16_t)(A->pen_x + 1), (int16_t)(A->pen_y + 1), (int16_t)(w / f), (int16_t)(h / f), 1, 0, (uint8_t)f, 0, 0}; /* m NULL: known to be nothing */
    A->used++;
    if (!w) return &A->slots[i];
    fill_place(&A->slots[i], m);
    A->pen_x += w + 2, A->pen_h = SDL_max(A->pen_h, h + 2);
    return &A->slots[i];
}

static Sprite *find(uint32_t key) {
    for (uint32_t i = key * 2654435761u >> 20; A->slots[i].key; i = (i + 1) & (SLOTS - 1)) if (A->slots[i].key == key) return &A->slots[i];
    return NULL;
}

enum { KEY_ART = 0x40000000, KEY_BADGE = 0x10000000, KEY_CLOCK = 0x20000000, KEY_WHITE = 0x20000100, KEY_STRIPES, KEY_BEAST, KEY_LETTER = (int)0x80000000u, KEY_FLAT = 0x40000000, KEY_BIG = 0x20000000,
       KEY_WIDE = 0x10000000 /* a letter, the SNES style's */, KEY_WINDOW = 0x28000000 /* | w, h, at, of: five bits each */ };

static Sprite *sprite(uint32_t key, int art, int frame) {
    Sprite *s = find(key);
    if (s || A->full) return s;
    Image m = {0};
    float unit = 1;
    int ok;
    from_file = 0;
    if (key == KEY_WHITE) {
        if ((ok = image(&m, 4, 4))) memset(m.px, 255, 64);
    } else if (key == KEY_STRIPES) ok = stripes_image(&m);
    else if ((key & 0xf8000000u) == KEY_WINDOW) ok = window_image(&m, key >> 15 & 31, key >> 10 & 31, key >> 5 & 31, key & 31);
    else if (key & KEY_ART) ok = art_image(&m, art, frame, &unit);
    else ok = clock_image(&m, art), unit = 1 / part_scale(art);
    int drawn = art >= MM_LOGO && art < MM_LOGO + 9 && unit != 1; /* Steam's: at the window's pixels already */
    s = place(key, ok ? &m : NULL, ((key & KEY_ART) || (key & 0xf8000000u) == KEY_WINDOW) && !drawn);
    if (s) s->unit = unit, s->own = (uint8_t)from_file;
    free(m.px);
    return s;
}

/* Letter c, k times as fine, in 16k x the font's height k: 3 its shadow. Returns how far on the next one is. */
static int letter_pixels(uint32_t c, int k, uint8_t *px) {
    const GfxFont *font = mm_font();
    int adv = 0, w = 16 * k, h = font->height * k;
    if (c >= MMT_CODE) {
    } else if (!gfxfont_menu_glyph(font, c < MMT_CHAR ? (int)c : -1, c < MMT_CHAR ? 0 : c - MMT_CHAR, k, px, &adv) && c >= MMT_CHAR && c < MMT_BREAK) {
        static uint32_t screen[256 * 192]; /* the System Settings' letters have it */
        char u[8] = "";
        *SDL_UCS4ToUTF8(c - MMT_CHAR, u) = 0;
        memset(screen, 0, 256 * 4 * (UI_FONT_H + 2));
        ui_draw_text_flat(screen, u, 0, 1, /* Japanese and the like start a row higher */  0xffffffffu);
        adv = SDL_min(ui_text_width(u) + 1, 15);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int sx = x / k, sy = y / k;
                #define AT(X, Y) ((X) >= 0 && (Y) >= 0 && (X) < adv && (Y) < UI_FONT_H + 2 && screen[(Y) * 256 + (X)])
                px[y * w + x] = AT(sx, sy) ? 1 : AT(sx - 1, sy) || AT(sx, sy - 1) || AT(sx - 1, sy - 1) ? 3 : 0;
                #undef AT
            }
    }
    return adv;
}

/* Letter c: white with its black shadow, or (flat) without. */
static Sprite *letter(uint32_t c, int flat, int big) {
    uint32_t key = (uint32_t)KEY_LETTER | (flat ? KEY_FLAT : 0) | c;
    int hd = gfxfont_menu_hd();
    if (big && hd) key |= KEY_BIG;
    Sprite *s = find(key);
    if (s || A->full) return s;
    const GfxFont *font = mm_font();
    int k = hd ? SDL_clamp((int)ceilf(A->scale * (big ? 2 : 1) - 0.05f), 1, 8) : 1, adv = 0, w = 16 * k, h = font->height * k;
    uint8_t *px = calloc((size_t)(w * h), 1);
    if (!px) return NULL;
    adv = letter_pixels(c, k, px);
    int used_w = 0;
    for (int i = 0; i < w * h; i++) if (px[i] && !(flat && px[i] == 3)) used_w = SDL_max(used_w, i % w + 1);
    Image m = {0};
    if (used_w && image(&m, used_w, h))
        for (int i = 0; i < used_w * h; i++) {
            int v = px[i / used_w * w + i % used_w];
            m.px[i] = v == 3 ? flat ? 0 : 0xff000000u : v ? 0xffffffffu : 0;
        }
    s = place(key, m.px ? &m : NULL, k == 1);
    if (s) s->unit = 1.0f / (float)k, s->adv = (int16_t)adv;
    free(m.px), free(px);
    return s;
}

enum { SMALL_ART = MMT_CODE }; /* + one of snes_small_art: no letter has these numbers */
/* An own letter, or the game's twice as wide of stroke, and its shadow below it at the right: near the SNES's letters. In the middle of its 8. */
static Sprite *wide_letter(uint32_t c) {
    uint32_t key = (uint32_t)KEY_LETTER | KEY_WIDE | c;
    Sprite *s = find(key);
    if (s || A->full) return s;
    int h = mm_font()->height, x0 = 16, x1 = 0;
    uint8_t *px = calloc((size_t)(16 * h), 1);
    if (!px) return NULL;
    const char *own = NULL;
    static uint32_t codes[SDL_arraysize(snes_letters)];
    static const void *of; /* the letters' numbers are the font's */
    if (of != mm_font()->data) { of = mm_font()->data; for (size_t i = 0; i < SDL_arraysize(codes); i++) codes[i] = mm_letter((uint8_t)snes_letters[i][0]); }
    if (c >= SMALL_ART) own = snes_small_art[c - SMALL_ART];
    else for (size_t i = 0; i < SDL_arraysize(codes) && !own; i++) if (codes[i] == c) own = snes_letters[i] + 1;
    int adv, more = 0;
    if (own) {
        adv = 8;
        for (int i = 0; i < 56 && h >= 8; i++) if (own[i / 7 * 8 + i % 7] == '#') px[i / 7 * 16 + i % 7] = 1;
    } else adv = letter_pixels(c, 1, px), more = adv < 9;
    for (int i = 0; i < 16 * h; i++) if (px[i] == 1 || px[i] == 2) x0 = SDL_min(x0, i % 16), x1 = SDL_max(x1, i % 16 + 1);
    Image m = {0};
    int w = x1 > x0 ? x1 - x0 + more : 0;
    if (w && image(&m, w + 1, h + 1)) {
        #define ON(X, Y) ((X) >= x0 && (X) < x1 && (Y) >= 0 && (Y) < h && (px[(Y) * 16 + (X)] == 1 || px[(Y) * 16 + (X)] == 2))
        #define THICK(X, Y) (ON(X, Y) || (more && ON((X) - 1, Y)))
        for (int y = 0; y <= h; y++)
            for (int x = 0; x <= w; x++) {
                int X = x + x0;
                m.px[y * (w + 1) + x] = THICK(X, y) ? 0xffffffffu : THICK(X - 1, y) || THICK(X, y - 1) || THICK(X - 1, y - 1) ? 0xff000000u : 0;
            }
        #undef THICK
        #undef ON
    }
    s = place(key, m.px ? &m : NULL, 1);
    if (s) s->unit = 1, s->adv = (int16_t)(w ? w + 1 : adv), s->at = (int8_t)(own ? x0 : -1);
    free(m.px), free(px);
    return s;
}

/* ---- the virtual gamepad's faces (mm_pad.c), as pictures of their own ---- */

static SDL_Surface *surface_of(const Image *m) {
    SDL_Surface *s = SDL_CreateSurface(m->w, m->h, SDL_PIXELFORMAT_ABGR8888);
    for (int y = 0; s && y < m->h; y++) memcpy((uint8_t *)s->pixels + y * s->pitch, m->px + y * m->w, (size_t)m->w * 4);
    return s;
}

SDL_Surface *mmd_word_image(const char *word, int k) {
    int h = mm_font()->height * k, at = 0, x1 = 0, y0 = h, y1 = 0;
    const uint32_t *t = mm_words(word);
    Image m = {0};
    uint8_t *px = malloc((size_t)(16 * k * h));
    if (px && image(&m, 16 * k * (int)strlen(word), h))
        for (; *t != MMT_END && at + 16 * k <= m.w; t++) {
            memset(px, 0, (size_t)(16 * k * h));
            int adv = letter_pixels(*t, k, px);
            for (int i = 0; i < 16 * k * h; i++) {
                int x = at + i % (16 * k), y = i / (16 * k);
                if (!px[i]) continue;
                m.px[y * m.w + x] = px[i] == 3 ? 0xff000000u : 0xffffffffu;
                if (px[i] != 3) x1 = SDL_max(x1, x + 1), y0 = SDL_min(y0, y), y1 = SDL_max(y1, y + 1);
            }
            at += adv * k;
        }
    SDL_Surface *all = x1 ? surface_of(&m) : NULL, *s = NULL;
    if (all) { /* cut to its letters: they are what is centred */
        SDL_Rect r = {0, y0, SDL_min(x1 + k, m.w), SDL_min(y1 + k, h) - y0};
        if ((s = SDL_CreateSurface(r.w, r.h, SDL_PIXELFORMAT_ABGR8888)) != NULL) SDL_SetSurfaceBlendMode(all, SDL_BLENDMODE_NONE), SDL_BlitSurface(all, &r, s, NULL);
        SDL_DestroySurface(all);
    }
    free(px), free(m.px);
    return s;
}

SDL_Surface *mmd_pad_icon(int i) {
    static const char down[] = "..WWW..|..WWW..|..WWW..|WWWWWWW|.WWWWW.|..WWW..|...W...", up[] = "...W...|..WWW..|.WWWWW.|WWWWWWW|..WWW..|..WWW..|..WWW..";
    static const char fast[] = "WW....WW....|WWWo..WWWo..|WWWWo.WWWWo.|WWWWWoWWWWWo|WWWWWWWWWWWW|WWWWWoWWWWWo|WWWWo.WWWWo.|WWWo..WWWo..|WW....WW....";
    enum { SAVE, LOAD, MENU, FAST };
    Image m = {0};
    if (!image(&m, i <= LOAD ? 25 : i == MENU ? 16 : 14, i == FAST ? 11 : 16)) return NULL;
    if (i <= LOAD) stamp(&m, entry_art[MM_SAVE], 14, 1, 1, 1, 1), stamp(&m, i == SAVE ? down : up, 7, 17, 5, 1, 1);
    else if (i == MENU) stamp(&m, cog_art, 28, 1, 1, 1, 2);
    else stamp(&m, fast, 12, 1, 1, 1, 1);
    SDL_Surface *s = surface_of(&m);
    free(m.px);
    return s;
}

/* ---- quads ---- */

static SDL_FColor color_of(uint32_t rgb, float dim, float a) {
    float k = a / 255;
    const uint8_t *curve = display_color_curve();
    float v[3];
    for (int i = 0; i < 3; i++) v[i] = (float)(rgb >> (16 - 8 * i) & 255) * dim, v[i] = k * (curve ? (float)curve[(int)SDL_clamp(v[i], 0.0f, 255.0f)] : v[i]);
    return (SDL_FColor){v[0], v[1], v[2], a};
}

/* Window pixels x0 to x1, y0 to y1; the texture's u0 to u1, v0 to v1 (pixels). Cut to the clip. */
static void quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, SDL_FColor left, SDL_FColor right) {
    if (quads == QUADS || x1 <= clip_x0 || y1 <= clip_y0 || x0 >= clip_x1 || y0 >= clip_y1 || x1 <= x0 || y1 <= y0) return;
    float ku = (u1 - u0) / (x1 - x0), kv = (v1 - v0) / (y1 - y0);
    if (x0 < clip_x0) u0 += (clip_x0 - x0) * ku, x0 = clip_x0;
    if (y0 < clip_y0) v0 += (clip_y0 - y0) * kv, y0 = clip_y0;
    if (x1 > clip_x1) u1 -= (x1 - clip_x1) * ku, x1 = clip_x1;
    if (y1 > clip_y1) v1 -= (y1 - clip_y1) * kv, y1 = clip_y1;
    SDL_Vertex *v = &vertices[quads++ * 4];
    u0 /= ATLAS, u1 /= ATLAS, v0 /= (float)A->tall, v1 /= (float)A->tall;
    v[0] = (SDL_Vertex){{x0, y0}, left, {u0, v0}}, v[1] = (SDL_Vertex){{x1, y0}, right, {u1, v0}};
    v[2] = (SDL_Vertex){{x1, y1}, right, {u1, v1}}, v[3] = (SDL_Vertex){{x0, y1}, left, {u0, v1}};
}

static float px_x(float x) { return roundf((base_x + x) * mmd.scale); }
static float px_y(float y) { return roundf((base_y + y) * mmd.scale); }

static void fill2(float x, float y, float w, float h, SDL_FColor left, SDL_FColor right) {
    const Sprite *s = sprite(KEY_WHITE, 0, 0);
    if (s) quad(px_x(x), px_y(y), px_x(x + w), px_y(y + h), (float)s->x + 2, (float)s->y + 2, (float)s->x + 2, (float)s->y + 2, left, right);
}

void mmd_fill(float x, float y, float w, float h, uint32_t color) {
    SDL_FColor c = color_of(color, 1, alpha);
    fill2(x, y, w, h, c, c);
}

/* Sprite s's part (sx, sy, sw, sh: its pixels) at (x, y), k times its own size across. */
static void draw(const Sprite *s, float x, float y, float sx, float sy, float sw, float sh, float kx, float ky, SDL_FColor c) {
    if (!s || !s->w) return;
    float x0 = px_x(x), y0 = px_y(y), w = sw * s->unit * kx * mmd.scale, h = sh * s->unit * ky * mmd.scale;
    float f = s->fine;
    quad(x0, y0, x0 + w, y0 + h, (float)s->x + sx * f, (float)s->y + sy * f, (float)s->x + (sx + sw) * f, (float)s->y + (sy + sh) * f, c, c);
}

/* ---- the frame ---- */

static uint32_t mix(uint32_t a, float p, uint32_t b) {
    uint32_t r = 0;
    for (int k = 0; k < 24; k += 8) r |= (uint32_t)((float)(a >> k & 255) * p + (float)(b >> k & 255) * (1 - p) + 0.5f) << k;
    return r;
}

/* the backdrop's middle and sides, a panel, a bar, a chosen panel, the edges: by Window Design */
static const uint32_t looks[8][6] = {
        {0x383838, 0x0a0a0a, 0x272a2f, 0x454c55, 0x59626c, 0x7b848c}, {0x3f3b2e, 0x1b1212, 0x2e2a22, 0x544d3c, 0x6d6649, 0xa59c6b},
        {0x2b2b59, 0x080a23, 0x0f0a3e, 0x1d146d, 0x353ea0, 0x8c9cc6}, {0x383038, 0x0a020a, 0x312e2e, 0x514d4b, 0x696866, 0x9c948c},
        {0x26330b, 0x0a0a00, 0x13290d, 0x27461d, 0x356430, 0xcead7b}, {0x5f4417, 0x2b1205, 0x46320f, 0x694f1d, 0x87652a, 0xcead52},
        {0x2e2b44, 0x000212, 0x16151f, 0x2d2938, 0x4c436a, 0xb5b5b5}, {0x762e24, 0x360808, 0x4a120b, 0x7d2b22, 0xa8322e, 0xe39a58}};
uint32_t mmd_design(int design, uint32_t *edge, uint32_t *lit) { return *edge = looks[design][5], *lit = looks[design][4], looks[design][2]; }
SDL_FColor mmd_color(uint32_t rgb, float a) {
    SDL_FColor c = color_of(rgb, 1, 1);
    return c.a = a, c;
}
static void set_look(int design) {
    const uint32_t *l = looks[design];
    mml = (MmLook){l[0], l[1], l[3], l[2], l[4], l[5], mix(l[5], 0.35f, 0xffffff), mix(l[5], 0.28f, l[1]), mix(l[5], 0.42f, l[1]), mix(l[5], 0.85f, l[1]),
                   0xb2 >> design & 1 ? 0x1f4fa8 : 0xa04c10}; /* held: blue where the design is warm */
}

void mmd_drop(void) { atlases[0].scale = atlases[1].scale = 0; }
void mmd_other(int on) { A = &atlases[on]; }

static float stage_w, stage_h; /* the window */
void mmd_stage(int touch) {
    float w = stage_w, h = stage_h;
    mmd.touch = touch, mmd.snes = 0, mmd.std = w / h < 1.49f; /* 3:2 is wide, a pixel less too (display.c draw_modern) */
    mmd.pw = mmd.std ? 480 : touch ? 618 : 640;
    mmd.scale = SDL_min(w / mmd.pw, h / (touch ? 288 : 360));
    mmd.w = w / mmd.scale, mmd.h = h / mmd.scale, mmd.ph = touch ? SDL_min(mmd.h, 360) : 360;
    mmd.ox = (mmd.w - mmd.pw) / 2, mmd.oy = (mmd.h - mmd.ph) / 2;
}
float mmd_unit(float w, float h, int pages) { return stage_w = w, stage_h = h, mmd_stage(pages && vpad_touching()), mmd.scale; }

int mmd_begin(SDL_Renderer *ren, const SDL_Rect *area, int design, int pages) {
    int w = area->w, h = area->h;
    if (w < 16 || h < 16) return 0;
    if (ren != renderer) { /* its textures went with the old one */
        for (int i = 0; i < 2; i++) atlases[i].tex = NULL, memset(atlases[i].picture, 0, sizeof atlases[i].picture);
        renderer = ren, mmd_drop();
    }
    if (A->tex && A->full && A->fresh && A->tall < 2 * ATLAS) SDL_DestroyTexture(A->tex), A->tex = NULL, A->tall = 2 * ATLAS; /* as wide a window as 4K's */
    A->fresh = 0;
    if (!A->tex) {
        if (!A->tall) A->tall = ATLAS;
        A->tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, ATLAS, A->tall);
        if (!A->tex) return 0;
        SDL_SetTextureBlendMode(A->tex, SDL_BLENDMODE_BLEND_PREMULTIPLIED);
        for (int i = 0; i < QUADS; i++) {
            static const int corner[] = {0, 1, 2, 0, 2, 3};
            for (int k = 0; k < 6; k++) indices[i * 6 + k] = i * 4 + corner[k];
        }
    }
    mmd_unit((float)w, (float)h, pages);
    mmd.now = (uint32_t)SDL_GetTicks(), mmd.design = design & 7;
    int fonts = display_setting_get(SET_FONT_BIG) << 1 | (display_setting_get(SET_MODS) != 0);
    int filter = display_setting_get(SET_COLOR) << 2 | se_has(STEAM_LOGO) << 1 | display_smooth(); /* a Steam copy may be connected meanwhile */
    if (A->filter != filter || A->design != mmd.design || A->scale != mmd.scale || A->font != fonts || A->full) {
        set_look(mmd.design);
        A->design = mmd.design, A->scale = mmd.scale, A->font = fonts, A->filter = filter;
        SDL_SetTextureScaleMode(A->tex, display_smooth() ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_PIXELART);
        empty(), A->fresh = 1;
        for (int i = 0; i < MM_PICTURES; i++) A->picture[i].is.w = 0;
    }
    SDL_SetRenderViewport(ren, area);
    opacity = display_ui_opacity();
    quads = drawn_quads = 0, alpha = 1, tint = MM_WHITE, tint_dim = 1;
    mmd_page(0), mmd_clip(0, 0, 0, 0);
    return 1;
}

static void flush(void) {
    if (quads) SDL_RenderGeometry(renderer, A->tex, vertices, quads * 4, indices, quads * 6);
    drawn_quads += quads, quads = 0;
}
void mmd_end(void) {
    flush();
    SDL_SetRenderViewport(renderer, NULL);
    last_quads = drawn_quads;
}
int mmd_quads(void) { return last_quads; }

void mmd_page(int in_page) { base_x = in_page ? mmd.ox : 0, base_y = in_page ? mmd.oy : 0; }
float mmd_alpha(float a) {
    float was = alpha;
    alpha = a;
    return was;
}
void mmd_clip(float x, float y, float w, float h) {
    if (w <= 0) clip_x0 = clip_y0 = 0, clip_x1 = clip_y1 = 1e9f;
    else clip_x0 = px_x(x), clip_y0 = px_y(y), clip_x1 = px_x(x + w), clip_y1 = px_y(y + h);
}

SDL_FRect mmd_pixels(float x, float y, float w, float h) {
    float x0 = SDL_max(px_x(x), clip_x0), y0 = SDL_max(px_y(y), clip_y0), x1 = SDL_min(px_x(x + w), clip_x1), y1 = SDL_min(px_y(y + h), clip_y1);
    return (SDL_FRect){x0, y0, SDL_max(x1 - x0, 0), SDL_max(y1 - y0, 0)};
}

/* ---- pieces ---- */

void mmd_backdrop(void) {
    SDL_FColor side = color_of(mml.side, 1, 1), mid = color_of(mml.mid, 1, 1);
    fill2(0, 0, mmd.w / 2, mmd.h, side, mid), fill2(mmd.w / 2, 0, mmd.w - mmd.w / 2, mmd.h, mid, side);
    const Sprite *s = sprite(KEY_STRIPES, 0, 0);
    for (float y = 0; s && y < mmd.h; y += 256) draw(s, 0, y, 1, 0, 2, 256, mmd.w / 2, 1, color_of(MM_WHITE, 1, 1));
}

static void edge(float x, float y, float w, float h, uint32_t c) {
    mmd_fill(x, y, w, 1, c), mmd_fill(x, y + h - 1, w, 1, c), mmd_fill(x, y + 1, 1, h - 2, c), mmd_fill(x + w - 1, y + 1, 1, h - 2, c);
}
void mmd_box(float x, float y, float w, float h, uint32_t fill, uint32_t line) {
    mmd_fill(x + 1, y + 1, w - 2, h - 2, fill), edge(x, y, w, h, line);
}
void mmd_pane(float x, float y, float w, float h, uint32_t color) {
    float a = mmd_alpha(alpha * opacity);
    mmd_fill(x, y, w, h, color);
    alpha = a;
}
void mmd_panel(float x, float y, float w, float h) { mmd_pane(x + 1, y + 1, w - 2, h - 2, mml.panel), edge(x, y, w, h, mml.edge); }
void mmd_lit(float x, float y, float w, float h) {
    float t = 0.5f - 0.5f * cosf((float)(mmd.now % 2200) * 2 * PI / 2200);
    mmd_pane(x + 1, y + 1, w - 2, h - 2, mml.lit), edge(x, y, w, h, mix(0x7dffe9, t, 0x0e8f7a));
}

void mmd_bar(float x, float y, float w, float h, int value, int max, int more, uint32_t color) {
    float a = mmd_alpha(alpha * 0.47f), m = (float)SDL_max(max, 1);
    mmd_fill(x, y, w, h, 0);
    alpha = a;
    if (more > value) mmd_fill(x, y, w * SDL_min((float)more / m, 1), h, mix(0xd8fff2, 0.72f + 0.28f * sinf((float)(mmd.now % 1200) * 2 * PI / 1200), mml.panel));
    mmd_fill(x, y, w * SDL_clamp((float)value / m, 0.0f, 1.0f), h, color);
}

void mmd_triangle(float x, float y, int up, uint32_t color) {
    for (int i = 0; i < 3; i++) mmd_fill(x + (float)i, up ? y + 3.4f - (float)i * 1.7f : y + (float)i * 1.7f, 6 - 2 * (float)i, 1.7f, color);
}
void mmd_arrow(float x, float y, int right, uint32_t color) {
    for (int i = 0; i < 4; i++) mmd_fill(right ? x + (float)i : x + 3 - (float)i, y + (float)i, 1, 8 - 2 * (float)i, color);
}

void mmd_key(float x, float y, float w, const char *label, int round) {
    if (round) mmd_fill(x + 3, y, w - 6, 13, MM_WHITE), mmd_fill(x + 1, y + 1, w - 2, 11, MM_WHITE), mmd_fill(x, y + 3, w, 7, MM_WHITE);
    else mmd_fill(x + 1, y, w - 2, 13, MM_WHITE), mmd_fill(x, y + 1, w, 11, MM_WHITE);
    const uint32_t *t = mm_words(label);
    mmd_text_flat(t, x + (w - mmd_text_width(t)) / 2 + 0.5f, y + 1.5f, MM_KEY_INK);
}

void mmd_tint(uint32_t color, float dim) { tint = color, tint_dim = dim; }

static Sprite *art(int a, int frame) {
    if (a >= MM_ELEMENT && a < MM_ELEMENT + 4) frame = display_setting_get(SET_UI_ELEMENTS);
    return sprite((uint32_t)(KEY_ART | a << 4 | frame), a, frame);
}
float mmd_art_scaled(int a, int frame, float x, float y, float k) {
    const Sprite *s = art(a, frame);
    if (!s) return 0;
    draw(s, x, y, 0, 0, s->w, s->h, k, k, color_of(tint, tint_dim, alpha));
    return (float)s->w * s->unit * k;
}
float mmd_art(int a, int frame, float x, float y) { return mmd_art_scaled(a, frame, x, y, 1); }
float mmd_art_width(int a) {
    const Sprite *s = art(a, 0);
    return s ? (float)s->w * s->unit : 0;
}
float mmd_art_height(int a) {
    const Sprite *s = art(a, 0);
    return s ? (float)s->h * s->unit : 0;
}
float mmd_art_at(int a, int frame, float cx, float cy) {
    const Sprite *s = art(a, frame);
    return s ? mmd_art(a, frame, floorf(cx - (float)s->w * s->unit / 2), floorf(cy - (float)s->h * s->unit / 2)) : 0;
}
/* A corner of a turned or cut picture: the window's pixels, the picture's. */
typedef struct Corner { float x, y, u, v; } Corner;
static void corners(const Sprite *s, const Corner *c, const int *of) {
    if (quads == QUADS) return;
    SDL_Vertex *v = &vertices[quads++ * 4];
    SDL_FColor color = color_of(tint, tint_dim, alpha);
    for (int i = 0; i < 4; i++) {
        const Corner *p = &c[of[i]];
        v[i] = (SDL_Vertex){{p->x, p->y}, color, {((float)s->x + p->u * (float)s->fine) / ATLAS, ((float)s->y + p->v * (float)s->fine) / (float)A->tall}};
    }
}
void mmd_art_turned(int a, float x, float y, float px, float py, float k, float turn) {
    const Sprite *s = art(a, 0);
    if (!s || !s->w) return;
    float c = cosf(turn), n = sinf(turn);
    Corner q[4];
    for (int i = 0; i < 4; i++) {
        float u = i == 1 || i == 2 ? s->w : 0, v = i > 1 ? s->h : 0, dx = (u - px) * k, dy = (v - py) * k;
        q[i] = (Corner){(base_x + x + dx * c - dy * n) * mmd.scale, (base_y + y + dx * n + dy * c) * mmd.scale, u, v};
    }
    corners(s, q, (const int[]){0, 1, 2, 3});
}
void mmd_art_beside(int a, float x, float y, float k, float px, float py, float turn, int left) {
    const Sprite *s = art(a, 0);
    if (!s || !s->w) return;
    float c = cosf(turn), n = sinf(turn), was = 0;
    Corner in[4], q[6];
    int count = 0;
    for (int i = 0; i < 4; i++) {
        float u = i == 1 || i == 2 ? s->w : 0, v = i > 1 ? s->h : 0;
        in[i] = (Corner){x + u * k, y + v * k, u, v};
    }
    for (int i = 0; i <= 4; i++) { /* its outline followed: the corners on the side kept, and where it crosses the line */
        Corner p = in[i & 3], o = in[(i + 3) & 3];
        float d = ((p.x - px) * c + (p.y - py) * n) * (left ? -1.0f : 1.0f);
        if (i && (d < 0) != (was < 0)) {
            float t = was / (was - d);
            q[count++] = (Corner){o.x + (p.x - o.x) * t, o.y + (p.y - o.y) * t, o.u + (p.u - o.u) * t, o.v + (p.v - o.v) * t};
        }
        if (i < 4 && d >= 0) q[count++] = p;
        was = d;
    }
    for (int i = 0; i < count; i++) q[i].x = (base_x + q[i].x) * mmd.scale, q[i].y = (base_y + q[i].y) * mmd.scale;
    if (count > 2) corners(s, q, (const int[]){0, 1, 2, SDL_min(3, count - 1)});
    if (count > 4) corners(s, q, (const int[]){0, 3, 4, 4});
}
void mmd_art_wave(int a, float x, float y, float k, float rise, float turn) {
    const Sprite *s = art(a, 0);
    if (!s || !s->w) return;
    SDL_FColor c = color_of(tint, tint_dim, alpha);
    k *= s->unit;
    for (int i = 0; i < s->w; i++) {
        float y0 = (base_y + y + rise * sinf((float)i * s->unit * 2 * PI / 101.5f + turn)) * mmd.scale;
        quad(px_x(x + (float)i * k), y0, px_x(x + (float)(i + 1) * k), y0 + (float)s->h * k * mmd.scale, (float)(s->x + i * s->fine), s->y, (float)(s->x + (i + 1) * s->fine), (float)(s->y + s->h * s->fine), c, c);
    }
}

/* About the face, each at a size that keeps the characters' own: Frog, drawn big, is the small one. In whole pixels of
 * the window where that is near enough. Or the whole figure, its feet at the bottom. */
void mmd_body(int c, float x, float y, float w, float h, int from_foot) {
    static const struct { float size; uint8_t x, y /* the illustration's point near the square's middle */, foot; } of[] = {
        {1.3f, 122, 50, 191}, {1.3f, 126, 66, 184}, {1.3f, 122, 46, 189}, {1.25f, 126, 56, 190}, {0.85f, 131, 56, 173}, {1.3f, 122, 50, 188}, {1.3f, 112, 54, 190}};
    const Sprite *s = art(MM_BODY + c, 0);
    if (!s || !s->w) return;
    float k = from_foot ? SDL_min(SDL_min(of[c].size, 1), h / (float)(of[c].foot - 3)) : of[c].size, whole = roundf(k * mmd.scale) / mmd.scale;
    if (!from_foot && fabsf(whole - k) < k * 0.12f) k = whole;
    float left = (from_foot ? BODY_X + BODY_W / 2 : of[c].x) - w / 2 / k - BODY_X, top = (from_foot ? of[c].foot - h / k : of[c].y - h * 0.45f / k) - BODY_Y;
    left = roundf(left * k * mmd.scale) / (k * mmd.scale), top = roundf(top * k * mmd.scale) / (k * mmd.scale);
    float sx = SDL_max(left, 0), sy = SDL_max(top, 0);
    draw(s, x + (sx - left) * k, y + (sy - top) * k, sx, sy, SDL_min(left + w / k, BODY_W) - sx, SDL_min(top + h / k, BODY_H) - sy, k, k, color_of(tint, tint_dim, alpha));
}

void mmd_badge(const uint32_t *px, int size, int grey, float x, float y) {
    uint32_t key = (uint32_t)KEY_BADGE | (uint32_t)((uintptr_t)px >> 2 & 0x7ffffff) << 1 | (uint32_t)grey;
    Sprite *s = find(key);
    if (!s) {
        Image m;
        if (A->full || !image(&m, size, size)) return;
        for (int i = 0; i < size * size; i++) {
            uint32_t c = px[i], rgb = (c & 255) << 16 | (c & 0xff00) | (c >> 16 & 255);
            if (grey) rgb = ((rgb >> 16) * 30 + (rgb >> 8 & 255) * 59 + (rgb & 255) * 11) * 6 / 1000 * 0x10101;
            m.px[i] = pack(rgb, (float)(c >> 24) / 255);
        }
        s = place(key, &m, 0);
        free(m.px);
    }
    if (s) draw(s, x, y, 0, 0, s->w, s->h, 1, 1, color_of(MM_WHITE, 1, alpha));
}

void mmd_beast(int k, float x, float y) {
    Sprite *s = find(KEY_BEAST);
    if (!s || A->beast != k) {
        Image m;
        if (A->full || !beast_image(&m, k)) return;
        if (!s) s = place(KEY_BEAST, &m, 1);
        else fill_place(s, &m);
        free(m.px);
        A->beast = k;
    }
    draw(s, x, y, 0, 0, BEAST_W, BEAST_H, 1, 1, color_of(MM_WHITE, 1, alpha));
}

void mmd_picture(int slot, const MmPicture *p, float x, float y, float k) {
    struct Kept *s = &A->picture[slot];
    int f = !display_smooth() ? 1 : p->w * p->h > 256 * 192 ? 2 : 4;
    if (memcmp(&s->is, p, sizeof *p)) {
        Image m = {0};
        uint32_t *px = picture_image(&m, p) ? finished(&m, f) : NULL;
        int w = p->w * f, h = p->h * f;
        if (px && (!s->tex || s->w != w || s->h != h)) {
            SDL_DestroyTexture(s->tex);
            s->tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w, h), s->w = w, s->h = h;
        }
        if (s->tex) SDL_SetTextureBlendMode(s->tex, SDL_BLENDMODE_BLEND_PREMULTIPLIED), SDL_SetTextureScaleMode(s->tex, f > 1 ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_PIXELART);
        if (s->tex && px) SDL_UpdateTexture(s->tex, NULL, px, w * 4);
        else SDL_DestroyTexture(s->tex), s->tex = NULL;
        free(px), free(m.px);
        s->is = *p;
    }
    SDL_FRect to = {px_x(x), px_y(y), px_x(x + (float)p->w * k) - px_x(x), px_y(y + (float)p->h * k) - px_y(y)}, r = mmd_pixels(x, y, (float)p->w * k, (float)p->h * k);
    if (!s->tex || r.w <= 0 || r.h <= 0) return;
    float ku = (float)s->w / to.w, kv = (float)s->h / to.h;
    flush(); /* what is under it */
    SDL_SetTextureAlphaModFloat(s->tex, alpha), SDL_SetTextureColorModFloat(s->tex, alpha, alpha, alpha);
    SDL_RenderTexture(renderer, s->tex, &(SDL_FRect){(r.x - to.x) * ku, (r.y - to.y) * kv, r.w * ku, r.h * kv}, &r);
}

int mmd_named_frame(int c, uint32_t ms) {
    named_read(c);
    uint64_t t = (uint64_t)ms * 60 / 1000;
    return t >= (uint64_t)named[c].total ? -1 : 1 + step_at(&named[c], (int)t);
}
int mmd_victory_frame(int c, uint32_t ms) {
    if (c == LUCCA) c = LUCCA_WINS;
    named_read(c);
    return named[c].total ? 1 + step_at(&named[c], (int)((uint64_t)ms * 60 / 1000 % (uint64_t)named[c].total)) : 0;
}
void mmd_victory(int c, uint32_t ms, float x, float y, float k) {
    mmd_art_scaled(MM_NAMED + (c == LUCCA ? LUCCA_WINS : c), mmd_victory_frame(c, ms), x - (float)NAMED_X * k, y - (float)NAMED_Y * k, k);
}
void mmd_does(int c, int what, uint32_t ms, float x, float y) {
    int i = DOING + 7 * SDL_max(what, 0) + c, frame = 0;
    uint64_t t = (uint64_t)ms * 60 / 1000;
    named_read(i);
    if (what >= 0 && named[i].total && (what != MM_CASTS || t < (uint64_t)named[i].total)) frame = 1 + step_at(&named[i], (int)(t % (uint64_t)named[i].total));
    mmd_art(MM_NAMED + i, frame, x - DOES_X, y - DOES_Y);
}
void mmd_named(int c, int frame, float x, float y, float k) {
    mmd_art_scaled(MM_NAMED + c, frame, x - (float)(c < 7 ? NAMED_X : SHIP_W / 2) * k, y - (float)(c < 7 ? NAMED_Y : SHIP_H / 2) * k, k);
}

void mmd_monster(const MmMonster *of, float cx, float y, float most) {
    if (monster.sprite != of->sprite || monster.palette != of->palette) monster_read(of->sprite, of->palette);
    int k = SDL_clamp((int)(most / (float)(MONSTER_FOOT - monster.top)), 1, 3);
    int i = step_at(&monster.steps, (int)((uint64_t)mmd.now * 60 / 1000 % (uint64_t)monster.steps.total));
    float half = (float)(monster.w * k) / 2 + 1, a = mmd_alpha(0.45f);
    for (int row = 0; row < 4 * k - 2; row++) { /* the shadow: an ellipse, a line at a time */
        float up = ((float)row + 0.5f) / (float)(2 * k - 1) - 1, w = roundf(half * sqrtf(1 - up * up));
        mmd_fill(cx - w, y - (float)(2 * k) + 1 + (float)row, 2 * w, 1, 0);
    }
    mmd_alpha(a);
    mmd_art_scaled(MM_MONSTER + of->kind, i, cx - (float)(MONSTER_W / 2 * k), y - (float)(MONSTER_FOOT * k), (float)k);
}

/* ---- text ---- */

static float text_width(const uint32_t *t, int big) {
    float w = 0;
    for (; *t != MMT_END && *t != MMT_BREAK; t++) {
        const Sprite *s = letter(*t, 0, big);
        if (s) w += s->adv;
    }
    return big ? w * 2 : w;
}
float mmd_text_width(const uint32_t *t) { return text_width(t, 0); }
float mmd_text_middle(void) {
    static const void *of;
    static float middle;
    const GfxFont *f = mm_font();
    if (!f->data) return 4.5f; /* the runtime's own letters */
    if (of == f->data) return middle;
    const uint8_t *glyph = gfx_font_glyph(f, (int)mm_letter('H'));
    int top = f->height, foot = 0;
    for (int i = 0; glyph && i < 16 * f->height; i++) if (gfx_font_px(f, glyph, i % 16, i / 16) == 1) top = SDL_min(top, i / 16), foot = i / 16 + 1;
    of = f->data;
    return middle = (float)(top + foot) / 2;
}

static float text(const uint32_t *t, float x, float y, float max_w, uint32_t color, int flat, int big) {
    float w = text_width(t, big), k = big ? 2 : 1, space = 0, squeeze = 1, x0 = x;
    if (max_w > 0 && w > max_w) { /* first the spaces, down to a unit; then all of it */
        uint32_t gap = *mm_words(" ");
        int spaces = 0;
        const Sprite *g = letter(gap, 0, big);
        for (const uint32_t *p = t; *p != MMT_END && *p != MMT_BREAK; p++) spaces += *p == gap;
        if (spaces && g) space = SDL_min((w - max_w) / (float)spaces, SDL_max((float)g->adv * k - 1, 0)), w -= space * (float)spaces;
        if (w > max_w) squeeze = max_w / w;
    }
    SDL_FColor c = color_of(color, 1, alpha);
    uint32_t gap = space > 0 ? *mm_words(" ") : MMT_END;
    for (; *t != MMT_END && *t != MMT_BREAK; t++) {
        const Sprite *s = letter(*t, flat, big);
        if (!s) continue;
        draw(s, x, y, 0, 0, s->w, s->h, squeeze * k, k, c);
        x += ((float)s->adv * k - (*t == gap ? space : 0)) * squeeze;
    }
    return x - x0;
}
float mmd_letter(uint32_t c, float x, float y, float k, uint32_t color) {
    const Sprite *s = letter(c, 0, k > 1);
    if (!s) return 0;
    draw(s, x, y, 0, 0, s->w, s->h, k, k, color_of(color, 1, alpha));
    return (float)s->adv * k;
}
float mmd_text(const uint32_t *t, float x, float y, float max_w, uint32_t color) { return text(t, x, y, max_w, color, 0, 0); }
float mmd_text_right(const uint32_t *t, float x, float y, float max_w, uint32_t color) {
    float w = mmd_text_width(t);
    if (max_w > 0) w = SDL_min(w, max_w);
    return text(t, x - w, y, max_w, color, 0, 0);
}
float mmd_text_flat(const uint32_t *t, float x, float y, uint32_t color) { return text(t, x, y, 0, color, 1, 0); }
float mmd_text_big(const uint32_t *t, float x, float y, uint32_t color) { return text(t, x, y, 0, color, 0, 1); }

float mmd_label(const char *s, float x, float y, float max_w, uint32_t color) { return mmd_text(mm_words(ui_text(s)), x, y, max_w, color); }
float mmd_label_right(const char *s, float x, float y, float max_w, uint32_t color) { return mmd_text_right(mm_words(ui_text(s)), x, y, max_w, color); }
float mmd_number(int v, float x, float y, uint32_t color) {
    char s[16];
    SDL_snprintf(s, sizeof s, "%d", v);
    return mmd_text(mm_words(s), x, y, 0, color);
}
float mmd_number_right(int v, float x, float y, uint32_t color) {
    char s[16];
    SDL_snprintf(s, sizeof s, "%d", v);
    return mmd_text_right(mm_words(s), x, y, 0, color);
}

/* ---- the SNES style ---- */

void mmd_snes_units(void) {
    mmd.pw = 256, mmd.ph = 224, mmd.std = 0, mmd.snes = 1;
    mmd.scale = SDL_min(stage_w / mmd.pw, stage_h / mmd.ph);
    mmd.w = stage_w / mmd.scale, mmd.h = stage_h / mmd.scale;
    mmd.ox = roundf((mmd.w - mmd.pw) / 2), mmd.oy = (mmd.h - mmd.ph) / 2;
    mmd_page(1);
}
void mmd_snes_stage(void) {
    mmd_snes_units(), mmd_page(0);
    for (float y = 0; y < mmd.h; y += 64) for (float x = mmd.ox - 64 * ceilf(mmd.ox / 64); x < mmd.w; x += 64) mmd_art(MM_STONE, 0, x, y);
    mmd_page(1);
}
void mmd_snes_window(int x, int y, int w, int h, int at, int of, int dim) {
    const Sprite *s = sprite(KEY_WINDOW | (uint32_t)(w / 8 << 15 | h / 8 << 10 | at / 8 << 5 | of / 8), 0, 0);
    if (s) draw(s, (float)x, (float)y, 0, 0, s->w, s->h, 1, 1, color_of(MM_WHITE, dim ? 0.5f : 1, alpha));
}
void mmd_snes_popup(float x, float y, float w, float h) {
    mmd_fill(x, y, w, h, 0x7384ad), mmd_fill(x + 1, y + 1, w - 2, h - 2, MM_WHITE);
    mmd_fill(x + 2, y + 2, w - 4, h - 4, 0x101018), mmd_fill(x + 2, y + 3, w - 4, h - 5, 0x18104a);
}
/* A letter each 8, or, too long for that, each its own width. */
float mmd_snes_text(const uint32_t *t, float x, float y, float max_w, uint32_t color) {
    float natural = 0, x0 = x, gap = 4;
    int n = 0, wide = 0;
    for (const uint32_t *p = t; *p != MMT_END && *p != MMT_BREAK; p++, n++) {
        const Sprite *s = wide_letter(*p);
        if (s) natural += s->w ? s->adv : gap, wide += s->w > 9;
    }
    int fixed = !wide && (max_w <= 0 || (float)n * 8 <= max_w);
    float squeeze = !fixed && max_w > 0 && natural > max_w ? max_w / natural : 1;
    for (; *t != MMT_END && *t != MMT_BREAK; t++) {
        const Sprite *s = wide_letter(*t);
        if (!s) continue;
        draw(s, fixed && s->w ? x + (float)(s->at >= 0 ? s->at : SDL_max(8 - (s->w - 1), 0) / 2) : x, y, 0, 0, s->w, s->h, squeeze, 1, color_of(color, 1, alpha));
        x += fixed ? 8 : (s->w ? s->adv : gap) * squeeze;
    }
    return x - x0;
}
void mmd_snes_right(const char *s, float x, float y, uint32_t color) { mmd_snes_text(mm_words(s), x - 8 * (float)strlen(s), y, 0, color); }
void mmd_snes_small(int a, float x, float y, uint32_t color) {
    const Sprite *s = wide_letter((uint32_t)(SMALL_ART + a));
    if (s) draw(s, x + (float)s->at, y, 0, 0, s->w, s->h, 1, 1, color_of(color, 1, alpha));
}
int mmd_snes_plate(int e, float x, float y) {
    const Sprite *s = sprite((uint32_t)(KEY_ART | (MM_PLATE + e) << 4 | 1), MM_PLATE + e, 1);
    int own = s && s->own;
    mmd_art(MM_PLATE + e, own, x, y);
    return own;
}
void mmd_snes_hand(float x, float y, int left) { mmd_art(MM_HAND, left, x, y - 4); }

/* ---- what moves ---- */

void mmd_cursor_jump(void) { hand_known = 0; }
static void cursor_at(float x, float y) { mmd_art(MM_HAND, 0, x - 1 + 2 * cosf((float)(mmd.now % 1200) * 2 * PI / 1200), y); }
void mmd_cursor_more(float x, float y) {
    enum { SHOWN_MS = 67 }; /* four of the DS's frames, and as many not */
    if (mmd.now / SHOWN_MS % 2) cursor_at(x, y);
}
void mmd_cursor(float x, float y) {
    float dt = (float)(mmd.now - hand_ms) / 1000;
    hand_ms = mmd.now;
    float k = 1 - expf(-SDL_min(dt, 0.1f) * 30);
    if (!hand_known) hand_x = x, hand_y = y, hand_known = 1;
    hand_x += (x - hand_x) * k, hand_y += (y - hand_y) * k;
    if (fabsf(hand_x - x) < 0.3f) hand_x = x;
    if (fabsf(hand_y - y) < 0.3f) hand_y = y;
    cursor_at(hand_x, hand_y);
}

/* Part `part` turned by `turn` degrees about its middle, there at (x, y). */
static void turned_part(int part, float x, float y, float turn) {
    const Sprite *s = sprite((uint32_t)(KEY_CLOCK | part | 0x10), part, 0);
    if (!s || !s->w || quads == QUADS) return;
    float cx = x * mmd.scale, cy = y * mmd.scale, a = turn * PI / 180, k = s->unit * mmd.scale, c = cosf(a) * k, n = sinf(a) * k;
    float hw = (float)s->w / 2, hh = (float)s->h / 2, mx = 0, my = 0; /* mx, my: the picture's middle from what it turns about */
    float u = (float)s->x + hw, w = (float)s->y + hh;
    if (part == CLOCK_RING || part == CLOCK_SUN) hw -= SEAM / 2.0f, hh = hw, mx = my = hw, u += SEAM / 2.0f, w += SEAM / 2.0f;
    SDL_Vertex *v = &vertices[quads++ * 4];
    for (int i = 0; i < 4; i++) {
        float dx = i == 1 || i == 2 ? hw : -hw, dy = i > 1 ? hh : -hh;
        v[i] = (SDL_Vertex){{cx + (mx + dx) * c - (my + dy) * n, cy + (mx + dx) * n + (my + dy) * c}, {1, 1, 1, 1}, {(u + dx) / ATLAS, (w + dy) / (float)A->tall}};
    }
}
/* The same for the clock's, (x, y) in its units from its middle. Its dial is cut where a page's foot begins, or at
 * the window's edge on a page without one. */
static float clock_y;
static void clock_part(int part, float x, float y, float turn) { turned_part(part, mmd.w - 40 + x * CLOCK_K, clock_y + y * CLOCK_K, turn); }

void mmd_clock(uint32_t seconds, int running, int foot) {
    clock_y = mmd.h - (foot ? 44 : 22);
    running &= display_setting_get(SET_UI_CLOCK);
    static uint32_t last, turned; /* ms the wheels have turned */
    static uint32_t ticks, tick_ms;
    if (running) turned += SDL_min(mmd.now - last, 100u);
    last = mmd.now;
    if (tick_ms + 1000 < turned || tick_ms > turned) tick_ms = turned, ticks++; /* the hands: a minute's step each second */
    float p = SDL_min((float)(turned - tick_ms) / 160, 1), step = p >= 1 ? 1 : p + 0.45f * sinf(p * PI) * p; /* a step a little too far, and back */
    float minutes = (float)(seconds / 60 % 720) + (float)(ticks % 720) + step - 1, turn = (float)(turned % 450000) / 250;
    static const struct { int teeth; float at; } cogs[] = {{COG_TEETH, 222}, {COG2_TEETH, 318}}; /* at: degrees about the wheel */
    for (int i = 0; i < 2; i++) { /* a tooth of the wheel's goes in a gap of the cog's */
        float n = (float)cogs[i].teeth, at = cogs[i].at, r = COG_R(WHEEL_TEETH) + COG_R(n);
        clock_part(CLOCK_COG + i, r * cosf(at * PI / 180), r * sinf(at * PI / 180), at + 180 + 180 / n - (turn - at) * WHEEL_TEETH / n);
    }
    clock_part(CLOCK_DIAL, DIAL_X, DIAL_Y, 0);
    clock_part(CLOCK_WHEEL, 0, 0, turn);
    clock_part(CLOCK_HOUR, 0, 0, minutes / 2);
    clock_part(CLOCK_MINUTE, 0, 0, minutes * 6);
    /* the ring one way, the cogs' places the other: the cogs and the wheel follow from the teeth */
    const float x = 0, y = (mmd.h + 3) / 2 /* between the bars */, out = turn * 0.4f, held = turn * -0.2f, r = COG_R(SUN_TEETH + PLANET_TEETH) * TRAIN_K;
    const float in = held - (out - held) * RING_TEETH / SUN_TEETH, spin = held + (out - held) * RING_TEETH / PLANET_TEETH + 180.0f / PLANET_TEETH;
    for (int i = 0; i < 4; i++) turned_part(CLOCK_SUN, x, y, in + 90 * (float)i);
    for (int i = 0; i < 4; i++) {
        float at = (held + 90 * (float)i) * PI / 180;
        turned_part(CLOCK_PLANET, x + r * cosf(at), y + r * sinf(at), spin);
    }
    for (int i = 0; i < 4; i++) turned_part(CLOCK_RING, x, y, out + 90 * (float)i);
}
