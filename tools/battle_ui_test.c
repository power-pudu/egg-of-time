/* The one-screen DS battle UI (runtime/battle_ui.c) on bottom screens captured from the game. The captures are
 * the game's pixels: made locally (EGG_SHOTS of a DS-mode battle, tools/ds_mode_state.py), never committed. Built on
 * request:
 *   cmake --build build --target battle_ui_test && build/battle_ui_test.exe <fixture dir> [layer dump dir]
 * The directory holds 256 x 192 BMPs: idle, commands (Attack lit), commands_tech, commands_item, techs, items,
 * targets, field (a field's bottom screen) and black. */
#include <SDL3/SDL.h>
#include <stdio.h>

#include "../runtime/battle_ui.h"

static int failed;
static const char *dir;
static uint32_t px[256 * 192];

static int load(const char *name) {
    char path[600];
    snprintf(path, sizeof path, "%s/%s.bmp", dir, name);
    SDL_Surface *s = SDL_LoadBMP(path), *c = s ? SDL_ConvertSurface(s, SDL_PIXELFORMAT_ABGR8888) : NULL;
    SDL_DestroySurface(s);
    if (!c || c->w != 256 || c->h != 192) {
        printf("cannot load %s\n", path);
        failed = 1;
        SDL_DestroySurface(c);
        return 0;
    }
    for (int y = 0; y < 192; y++) SDL_memcpy(&px[y * 256], (const uint8_t *)c->pixels + y * c->pitch, 256 * 4);
    SDL_DestroySurface(c);
    return 1;
}

static void expect_state(const char *name, BuiState want, int want_lit) {
    if (!load(name)) return;
    BuiState got = battle_ui_state(px);
    int lit = battle_ui_lit(px, got);
    if (got != want || lit != want_lit) {
        printf("battle_ui FAIL: %s: state %d lit %d, want %d lit %d\n", name, (int)got, lit, (int)want, want_lit);
        failed = 1;
    }
}

static uint32_t layer[512 * 256];
static BuiHit hits[64];

static void fail(const char *name, int w, int h, const char *what) {
    printf("battle_ui FAIL: %s (%d x %d): %s\n", name, w, h, what);
    failed = 1;
}

/* The DS pixels at (sx, sy) .. +sw, +sh found unchanged somewhere in the layer's rectangle (x0, y0) .. (x1, y1). */
static int found(int w, int x0, int y0, int x1, int y1, int sx, int sy, int sw, int sh) {
    for (int y = y0; y + sh <= y1; y++) {
        for (int x = x0; x + sw <= x1; x++) {
            int same = 1;
            for (int j = 0; j < sh && same; j++)
                for (int i = 0; i < sw && same; i++) same = layer[(y + j) * w + x + i] == px[(sy + j) * 256 + sx + i];
            if (same) return 1;
        }
    }
    return 0;
}

static int hit_of(int n, int action, int x0, int y0, int x1, int y1) { /* a hit of that action touching inside the DS rect */
    for (int i = 0; i < n; i++) {
        if (hits[i].action != action) continue;
        if (action != BUI_HIT_TOUCH) return i;
        if (hits[i].bx >= x0 && hits[i].bx < x1 && hits[i].by >= y0 && hits[i].by < y1) return i;
    }
    return -1;
}

static int teal_in(int w, const BuiHit *h) {
    for (int y = h->y0; y < h->y1; y++)
        for (int x = h->x0; x < h->x1; x++)
            if (layer[y * w + x] == 0xFFADC618u) return 1; /* UI_TEAL, ABGR */
    return 0;
}

static const char *dump; /* argv[2]: each layer written there as <name>_<w>.bmp, for a look */

static void expect_layer(const char *name, int w, int h) {
    if (!load(name)) return;
    BuiState s = battle_ui_state(px);
    int n = battle_ui_compose(layer, w, h, px, hits, 64, NULL);
    if (dump) {
        char path[600];
        snprintf(path, sizeof path, "%s/%s_%d.bmp", dump, name, w);
        SDL_Surface *out = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_ABGR8888, layer, w * 4);
        if (out) SDL_SaveBMP(out, path), SDL_DestroySurface(out);
        for (int i = 0; i < n; i++) /* where to tap (EGG_TOUCH_POS "b<x>,<y>") */
            printf("%s %dx%d hit %d: %d,%d-%d,%d -> %d,%d\n", name, w, h, hits[i].action, hits[i].x0, hits[i].y0, hits[i].x1,
                   hits[i].y1, hits[i].bx, hits[i].by);
    }
    if (s == BUI_NONE) {
        int clear = n == 0;
        for (int i = 0; i < w * h; i++) clear &= layer[i] == 0;
        if (!clear) fail(name, w, h, "not clear outside a battle menu");
        return;
    }
    for (int i = 0; i < n; i++) {
        if (hits[i].x0 < 0 || hits[i].y0 < 0 || hits[i].x1 > w || hits[i].y1 > h || hits[i].x0 >= hits[i].x1)
            fail(name, w, h, "a hit outside the layer");
    }
    int run = hit_of(n, BUI_HIT_RUN, 0, 0, 0, 0);
    if (run < 0 || hits[run].x0 >= w / 8 || hits[run].y0 >= h / 8) fail(name, w, h, "no Run at the top left");
    if (s == BUI_IDLE || s == BUI_COMMANDS) { /* the portrait in the bottom-left quarter */
        if (!found(w, 0, h / 2, w / 2, h, 11, 3, 16, 16)) fail(name, w, h, "no party portrait bottom left");
    } else if (!found(w, 0, 0, w / 2, h / 2, 11, 3, 16, 16)) {
        fail(name, w, h, "no acting member's portrait top left");
    }
    if (s == BUI_COMMANDS) {
        static const short ys[3] = {36, 76, 116};
        int lit = battle_ui_lit(px, s);
        for (int c = 0; c < 3; c++) {
            int k = hit_of(n, BUI_HIT_TOUCH, 10, ys[c], 86, ys[c] + 36);
            if (k < 0) {
                fail(name, w, h, "a command without its touch");
                continue;
            }
            if (hits[k].x0 < w / 2 || hits[k].y0 < h / 2) fail(name, w, h, "a command outside the bottom-right quarter");
            if ((c == lit) != teal_in(w, &hits[k])) fail(name, w, h, "the lit command's teal frame");
        }
    }
    if (s == BUI_TECHS || s == BUI_ITEMS || s == BUI_TARGETS) {
        BuiButton b[48];
        int nb = battle_ui_buttons(px, b, 48);
        for (int i = 0; i < nb; i++) {
            int choice = !b[i].empty && !b[i].arrow && b[i].y >= 44 && b[i].y < 160 && b[i].w >= 90;
            if (choice && hit_of(n, BUI_HIT_TOUCH, b[i].x, b[i].y, b[i].x + b[i].w, b[i].y + b[i].h) < 0)
                fail(name, w, h, "a list entry without its touch");
        }
        if (hit_of(n, BUI_HIT_BACK, 0, 0, 0, 0) < 0) fail(name, w, h, "no Back");
    }
    /* The help text (rows 170-188 of the bar), when there is some, in the layer's top sixth. */
    int text = 0;
    for (int y = 172; y < 186; y++)
        for (int x = 40; x < 210; x++) text |= (px[y * 256 + x] & 0xFF) >= 200;
    if (text && !found(w, 0, 0, w, h / 6 + 8, 40, 172, 8, 12)) fail(name, w, h, "no help text at the top");
}

/* A rim at the screen's foot with no black row under it: its button ends at the screen's last row. */
static void expect_edge_button(void) {
    for (int i = 0; i < 256 * 192; i++) px[i] = 0xFF808080u;
    for (int x = 40; x < 120; x++) px[185 * 256 + x] = 0xFFD6CECEu; /* the bright rim (206, 206, 214) */
    BuiButton b[48];
    int n = battle_ui_buttons(px, b, 48);
    if (n < 1) printf("battle_ui FAIL: edge: no button\n"), failed = 1;
    for (int i = 0; i < n; i++)
        if (b[i].y + b[i].h > 192) printf("battle_ui FAIL: edge: button %d past the screen (y %d h %d)\n", i, b[i].y, b[i].h), failed = 1;
}

/* The layer's size for the picture's shown columns and rows: at least the DS screen's, whatever their ratio. */
static void expect_size(int cw, int ch, int zoom_ui, int want_h) {
    int w, h;
    battle_ui_size(cw, ch, zoom_ui, &w, &h);
    if (w < 256 || h != want_h) printf("battle_ui FAIL: size %d x %d zoom %d: %d x %d\n", cw, ch, zoom_ui, w, h), failed = 1;
}

static void expect_composed_state(const char *name, BuiState want) {
    if (!load(name)) return;
    BuiState got = BUI_NONE;
    battle_ui_compose(layer, 341, 192, px, hits, 64, &got);
    if (got != want) printf("battle_ui FAIL: %s: composed state %d, want %d\n", name, (int)got, (int)want), failed = 1;
}

int main(int argc, char **argv) {
    if (argc != 2 && argc != 3) {
        printf("usage: battle_ui_test <fixture dir> [layer dump dir]\n");
        return 2;
    }
    dir = argv[1];
    dump = argc == 3 ? argv[2] : NULL;
    expect_state("idle", BUI_IDLE, -1);
    expect_state("commands", BUI_COMMANDS, 0);
    expect_state("commands_tech", BUI_COMMANDS, 1);
    expect_state("commands_item", BUI_COMMANDS, 2);
    expect_state("techs", BUI_TECHS, 0);
    expect_state("items", BUI_ITEMS, 0);
    expect_state("targets", BUI_TARGETS, 0);
    expect_state("field", BUI_NONE, -1);
    expect_state("black", BUI_NONE, -1);
    expect_edge_button();
    expect_size(330, 248, 1, 192); /* 4:3, zoomed out the most: 330 * 192 / 248 = 255.5 */
    expect_size(330, 248, 0, 248);
    expect_size(426, 240, 1, 192);
    expect_composed_state("commands", BUI_COMMANDS);
    expect_composed_state("targets", BUI_TARGETS);
    expect_composed_state("field", BUI_NONE);
    static const char *const layers[] = {"idle", "commands", "commands_tech", "techs", "items", "targets", "field", "black"};
    for (size_t i = 0; i < SDL_arraysize(layers); i++) {
        expect_layer(layers[i], 341, 192);
        expect_layer(layers[i], 441, 248);
        expect_layer(layers[i], 426, 240); /* a 16:9 window zoomed out to 77% */
    }
    printf(failed ? "battle_ui: FAILED\n" : "battle_ui: all passed\n");
    return failed;
}
