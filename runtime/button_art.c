/* The game's button icons drawn as the gamepad's (button_art.h). menu/obj/icon.NCGR holds them as 1D sprites of
 * 4 tiles: A, B, X, Y, L and R 16x16 (each plain, then lit), then START and SELECT 32x8 (plain, lit). Other sheets
 * (exicon, fldicon, icon_fra...) copy the same tiles, so the tiles' bytes find them in every view. An icon shows the
 * gamepad button its DS button is mapped to (controls.h), in the family shown (ui_buttons.h's faces), drawn at
 * the native size: a round face button, a shoulder button, or a pill for START and SELECT, filling the tiles the
 * game's icon has pixels in. Every family's art is drawn at load, so the render threads only ever read it. */
#include "button_art.h"

#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "controls.h"
#include "gfx_rom.h"
#include "ui_buttons.h"
#include "ui_font.h"

enum { SPRITES = 16, TILES = SPRITES * 4, PADS = CTL_PAD_RT + 1, KINDS = 2 /* 16x16, 32x8 */ };

static uint8_t native[TILES][32];
static uint64_t native_hash[TILES];
static int loaded, used_tiles[2] = {4, 4}; /* the 32x8 icons' tiles with pixels: their pill's width */
static uint32_t (*art)[KINDS][2][PADS][4][64]; /* [family][kind][lit][pad][tile][pixel] */
static GfxHdTile (*hd)[KINDS][2][PADS][4];

static uint64_t hash(const uint8_t *t) {
    uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < 32; i++) h = (h ^ t[i]) * 1099511628211ull;
    return h;
}

/* The DS button of icon sprite s (controls.h's CTL_A to CTL_SELECT) and whether it is the lit one. */
static int sprite_action(int s) { return s < 12 ? s / 2 : CTL_START + (s - 12) / 2; }

static uint32_t lighter(uint32_t c) {
    uint32_t out = c & 0xFF000000u;
    for (int sh = 0; sh < 24; sh += 8) {
        uint32_t v = c >> sh & 255;
        out |= (v + (255 - v) * 2 / 5) << sh;
    }
    return out;
}

/* Face f drawn into a w x h canvas (ABGR8888, 0 transparent). */
static void draw_face(uint32_t *px, int w, int h, const UiButtonFace *f, int lit) {
    static uint32_t scratch[256 * 192]; /* ui_draw_text_flat's screen */
    enum { EDGE = 0xFF101010u };
    uint32_t fill = lit ? lighter(f->fill) : f->fill;
    memset(px, 0, (size_t)w * h * sizeof *px);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int in, edge;
            if (h == 8) { /* START, SELECT: a pill as wide as the game's */
                in = x < w - 1 && !((x == 0 || x == w - 2) && (y == 0 || y == 7)); /* odd wide, as the glyphs */
                edge = 0;
            } else if (f->shape == UI_BTN_ROUND) {
                int dx = 2 * x - 14, dy = 2 * y - 14, d = dx * dx + dy * dy; /* centred on pixel 7, as the glyphs */
                in = d <= 15 * 15, edge = d > 13 * 13;
            } else { /* a shoulder button, or a pill on a face button's place */
                int top = f->shape == UI_BTN_SHOULDER ? 2 : 3, bottom = 13;
                in = x < 15 && y >= top && y <= bottom && !((x == 0 || x == 14) && (y == top || y == bottom));
                edge = in && (x == 0 || x == 14 || y == top || y == bottom);
            }
            if (in) px[y * w + x] = edge ? EDGE : fill;
        }
    }
    if (f->symbol) { /* 7 x 7, in the middle */
        static const char *const sym[][7] = {
            [UI_SYM_CROSS] = {"#.....#", ".#...#.", "..#.#..", "...#...", "..#.#..", ".#...#.", "#.....#"},
            [UI_SYM_CIRCLE] = {"..###..", ".#...#.", "#.....#", "#.....#", "#.....#", ".#...#.", "..###.."},
            [UI_SYM_SQUARE] = {"#######", "#.....#", "#.....#", "#.....#", "#.....#", "#.....#", "#######"},
            [UI_SYM_TRIANGLE] = {"...#...", "..#.#..", "..#.#..", ".#...#.", ".#...#.", "#.....#", "#######"},
        };
        for (int r = 0; r < 7; r++)
            for (int c = 0; c < 7; c++)
                if (sym[f->symbol][r][c] == '#') px[(4 + r) * w + 4 + c] = f->ink;
        return;
    }
    /* The label in the runtime's font, without its shadow, centred on the shapes' middle column (they are an odd
     * number of pixels wide, w - 1, as the font's capitals are), drawn on a screen-sized scratch and copied. */
    char label[16]; /* too wide for the icon (OPTIONS on START's 3 tiles): its first letters that fit */
    SDL_strlcpy(label, f->label, sizeof label);
    for (size_t n = strlen(label); n > 1 && ui_text_width(label) > w - 3; n--) label[n - 1] = 0;
    int tw = ui_text_width(label), tx = (w - 1 - tw) / 2, ty = h == 8 ? 1 : 4;
    memset(scratch, 0, sizeof scratch);
    ui_draw_text_flat(scratch, label, 8 + tx, 8 + ty, f->ink);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint32_t v = scratch[(8 + y) * 256 + 8 + x];
            if (v && px[y * w + x]) px[y * w + x] = v;
        }
}

void button_art_load(void) {
    if (!gfx_list_files()) return;
    const GfxFile *f = gfx_find("menu/obj/icon.NCGR");
    if (!f) return;
    GfxBlob b = gfx_open(f);
    GfxTiles t;
    if (!gfx_read_tiles(&b, &t) || t.bpp8 || t.size < TILES * 32) {
        gfx_close(&b);
        return;
    }
    for (int i = 0; i < TILES; i++) {
        memcpy(native[i], t.data + i * 32, 32);
        native_hash[i] = hash(native[i]);
    }
    gfx_close(&b);
    for (int k = 0; k < 2; k++) { /* the pill reaches as far as START's or SELECT's tiles with pixels */
        int s = 12 + 2 * k, n = 0;
        for (int j = 0; j < 4; j++) {
            static const uint8_t zero[32];
            if (memcmp(native[s * 4 + j], zero, 32)) n = j + 1;
        }
        used_tiles[k] = n ? n : 4;
    }
    art = calloc(CTL_ICONS_COUNT, sizeof *art);
    hd = calloc(CTL_ICONS_COUNT, sizeof *hd);
    if (!art || !hd) return;
    for (int fam = CTL_ICONS_NINTENDO; fam < CTL_ICONS_COUNT; fam++) {
        for (int pad = 0; pad < PADS; pad++) {
            UiButtonFace face = ui_pad_face(fam, pad, 1);
            for (int lit = 0; lit < 2; lit++) {
                for (int kind = 0; kind < KINDS; kind++) {
                    uint32_t canvas[32 * 16];
                    int w = kind ? used_tiles[0] * 8 : 16, h = kind ? 8 : 16; /* START's width for both */
                    if (kind && used_tiles[1] < used_tiles[0]) w = used_tiles[1] * 8;
                    draw_face(canvas, w, h, &face, lit);
                    for (int j = 0; j < 4; j++) {
                        int ox = kind ? j * 8 : j % 2 * 8, oy = kind ? 0 : j / 2 * 8;
                        uint32_t *tile = art[fam][kind][lit][pad][j];
                        for (int y = 0; y < 8; y++)
                            for (int x = 0; x < 8; x++) tile[y * 8 + x] = ox + x < w ? canvas[(oy + y) * w + ox + x] : 0;
                        hd[fam][kind][lit][pad][j] = (GfxHdTile){1, 0, 0, tile};
                    }
                }
            }
        }
    }
    loaded = 1;
}

int button_art_on(void) {
    if (!loaded) return 0;
    if (controls_icons_shown() != CTL_ICONS_NINTENDO) return 1;
    for (int a = CTL_A; a <= CTL_SELECT; a++)
        if (controls_pad_input(a) != controls_pad_default(a)) return 1;
    return 0;
}

uint32_t button_art_find(const uint8_t *tile) {
    if (!button_art_on()) return 0;
    uint64_t h = hash(tile);
    for (int i = 0; i < TILES; i++) {
        if (native_hash[i] != h || memcmp(native[i], tile, 32)) continue;
        int s = i / 4, pad = controls_pad_input(sprite_action(s));
        if (pad < 0 || pad >= PADS) return 0;
        int kind = s >= 12, lit = s % 2;
        return BUTTON_ART_TILES + ((((uint32_t)controls_icons_shown() * KINDS + kind) * 2 + lit) * PADS + pad) * 4 + i % 4;
    }
    return 0;
}

const GfxHdTile *button_art_tile(uint32_t n) {
    if (!loaded || n < BUTTON_ART_TILES) return NULL;
    n -= BUTTON_ART_TILES;
    if (n >= CTL_ICONS_COUNT * KINDS * 2 * PADS * 4) return NULL;
    return &(&hd[0][0][0][0][0])[n];
}
