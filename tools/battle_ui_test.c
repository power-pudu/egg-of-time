/* The one-screen DS battle UI (runtime/battle_ui.c) on bottom screens captured from the game. The captures are
 * the game's pixels: made locally (EGG_SHOTS of a DS-mode battle, tools/ds_mode_state.py), never committed. Built on
 * request:
 *   cmake --build build --target battle_ui_test && build/battle_ui_test.exe <fixture dir> [layer dump dir]
 * The directory holds 256 x 192 BMPs: idle, commands (Attack lit), commands_tech, commands_item, techs, techs_up
 * (scrolled down: both arrows), techs_mid (its second row chosen), techs_glow_a and _b (one row chosen, its frame's
 * glow at two times), techs_last (its third row chosen, not scrolled), commands3 (three members, the middle one
 * ready), combo (its tech list: three tabs), allies (an item's party: three cards, the middle one chosen), items3
 * (three members' items), items, targets, field (a field's bottom screen) and black. */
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
    if (s == BUI_IDLE || s == BUI_COMMANDS) { /* the first portrait in the left half, below the top third */
        if (!found(w, 0, h / 3, w / 2, h, 11, 3, 16, 16)) fail(name, w, h, "no party portrait bottom left");
    } else { /* one member's portrait (each panel's, 3 in from its left edge) in the top-left quarter */
        BuiButton pb[48];
        int npb = battle_ui_buttons(px, pb, 48), any = 0;
        for (int i = 0; i < npb && !any; i++)
            if (pb[i].y < 4 && pb[i].w >= 70) any = found(w, 0, 0, w / 2, h / 2, pb[i].x + 3, 3, 16, 16);
        if (!any) fail(name, w, h, "no acting member's portrait top left");
    }
    if (s == BUI_COMMANDS) { /* every ready member's command (white letters) touchable, teal when chosen */
        BuiButton b[48];
        int nb = battle_ui_buttons(px, b, 48);
        for (int i = 0; i < nb; i++) {
            if (b[i].arrow || b[i].w < 60 || b[i].w > 90 || b[i].h < 30 || b[i].y < 28 || b[i].y >= 160) continue;
            int letters = 0;
            for (int y = b[i].y + 4; y < b[i].y + b[i].h - 4; y++)
                for (int x = b[i].x + 4; x < b[i].x + b[i].w - 4; x++) letters += (px[y * 256 + x] & 0xF0F0F0u) == 0xF0F0F0u;
            int k = hit_of(n, BUI_HIT_TOUCH, b[i].x, b[i].y, b[i].x + b[i].w, b[i].y + b[i].h);
            if ((letters >= 8) != (k >= 0)) {
                fail(name, w, h, letters >= 8 ? "a ready command without its touch" : "a waiting command touchable");
                continue;
            }
            if (k < 0) continue;
            if (hits[k].x0 < w / 2 || hits[k].y0 < h / 2) fail(name, w, h, "a command outside the bottom-right quarter");
            if (b[i].lit != teal_in(w, &hits[k])) fail(name, w, h, "the lit command's teal frame");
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

/* A tech list's scroll arrows answer as such (+1: the list's next rows, below them; -1 above). */
static void expect_arrows(const char *name, int want_up) {
    if (!load(name)) return;
    int n = battle_ui_compose(layer, 341, 192, px, hits, 64, NULL), down = 0, up = 0;
    for (int i = 0; i < n; i++) down += hits[i].arrow == 1 && hits[i].by > 140, up += hits[i].arrow == -1 && hits[i].by < 70;
    if (down != 1 || up != want_up) printf("battle_ui FAIL: %s: arrows down %d up %d, want 1 and %d\n", name, down, up, want_up), failed = 1;
    BuiButton b[48];
    int nb = battle_ui_buttons(px, b, 48), h[2] = {0, 0}, k = 0;
    for (int i = 0; i < nb && k < 2; i++)
        if (b[i].arrow) h[k++] = b[i].h;
    if (k == 2 && SDL_abs(h[0] - h[1]) > 1) printf("battle_ui FAIL: %s: arrows %d and %d rows tall\n", name, h[0], h[1]), failed = 1;
}

/* Up and Down move the chosen row while a row or an arrow is that way. */
static void expect_moves(const char *name, int up, int down) {
    if (!load(name)) return;
    int n = battle_ui_compose(layer, 341, 192, px, hits, 64, NULL);
    int got_up = battle_ui_can_move(hits, n, -1), got_down = battle_ui_can_move(hits, n, 1);
    if (got_up != up || got_down != down)
        printf("battle_ui FAIL: %s: moves up %d down %d, want %d and %d\n", name, got_up, got_down, up, down), failed = 1;
}

/* Three members, one ready (Crono, the middle column): his three commands only, Attack chosen; the others' dark
 * columns not touchable. */
static void expect_commands3(void) {
    if (!load("commands3")) return;
    if (battle_ui_state(px) != BUI_COMMANDS) printf("battle_ui FAIL: commands3: state %d\n", (int)battle_ui_state(px)), failed = 1;
    int n = battle_ui_compose(layer, 341, 192, px, hits, 64, NULL), touches = 0, middle = 0, lit = 0;
    for (int i = 0; i < n; i++) {
        if (hits[i].action != BUI_HIT_TOUCH) continue;
        touches++, middle += hits[i].bx >= 90 && hits[i].bx < 166, lit += hits[i].lit;
        if (hits[i].x0 < 341 / 2 || hits[i].y0 < 192 / 2) printf("battle_ui FAIL: commands3: a command outside the corner\n"), failed = 1;
    }
    if (touches != 3 || middle != 3 || lit != 1)
        printf("battle_ui FAIL: commands3: %d touches, %d of the ready column, %d chosen; want 3, 3, 1\n", touches, middle, lit), failed = 1;
}

/* Combo's tech list: its three tabs (Single, Dual, Triple Tech) all touchable, in the game's order, above the rows. */
static void expect_combo_tabs(void) {
    if (!load("combo")) return;
    int n = battle_ui_compose(layer, 341, 192, px, hits, 64, NULL), tabs = 0, last_x = -1, ordered = 1, top_row = 999;
    for (int i = 0; i < n; i++)
        if (hits[i].action == BUI_HIT_TOUCH && !hits[i].arrow && hits[i].by >= 60) top_row = SDL_min(top_row, hits[i].y0);
    for (int i = 0; i < n; i++) {
        if (hits[i].action != BUI_HIT_TOUCH || hits[i].by >= 60) continue;
        tabs++, ordered &= hits[i].bx > last_x, last_x = hits[i].bx;
        if (hits[i].y1 > top_row) printf("battle_ui FAIL: combo: a tab below the rows\n"), failed = 1;
    }
    if (tabs != 3 || !ordered) printf("battle_ui FAIL: combo: %d tabs (in order %d), want 3\n", tabs, ordered), failed = 1;
}

/* An item on the party: a card per member (portrait, name), each touchable, side by side in the game's order, the
 * chosen one lit. */
static void expect_ally_cards(void) {
    if (!load("allies")) return;
    BuiState st;
    int n = battle_ui_compose(layer, 341, 192, px, hits, 64, &st), cards = 0, lit = -1, last_bx = -1, last_x = -1, ordered = 1;
    for (int i = 0; i < n; i++) {
        if (hits[i].action != BUI_HIT_TOUCH || hits[i].by < 60) continue;
        if (hits[i].lit) lit = cards;
        ordered &= hits[i].bx > last_bx && hits[i].x0 > last_x, last_bx = hits[i].bx, last_x = hits[i].x0;
        cards++;
    }
    if (st != BUI_TARGETS || cards != 3 || lit != 1 || !ordered)
        printf("battle_ui FAIL: allies: state %d, %d cards (lit %d, in order %d), want 5, 3 (1, 1)\n", st, cards, lit, ordered), failed = 1;
}

/* The chosen row's sum: the same through its frame's glow, another for another row. */
static uint32_t lit_sum_of(const char *name) {
    if (!load(name)) return 0;
    int n = battle_ui_compose(layer, 341, 192, px, hits, 64, NULL);
    return battle_ui_lit_sum(px, hits, n);
}

static void expect_lit_sums(void) {
    uint32_t a = lit_sum_of("techs_glow_a"), b = lit_sum_of("techs_glow_b");
    uint32_t t = lit_sum_of("techs"), m = lit_sum_of("techs_mid"), u = lit_sum_of("techs_up"), l = lit_sum_of("techs_last");
    if (!a || a != b) printf("battle_ui FAIL: lit sum: %08x and %08x through the glow\n", a, b), failed = 1;
    if (!t || t == m || m == u || t == u) printf("battle_ui FAIL: lit sum: rows %08x %08x %08x not told apart\n", t, m, u), failed = 1;
    if (!l || l == u) printf("battle_ui FAIL: lit sum: the last row %08x and the list scrolled under it %08x\n", l, u), failed = 1;
}

/* Drags and flings: a finger's rows of the layer, one update per 16 ms frame; the rows moved. */
static int drag_run(BuiDrag *d, const float *ys, int frames, int down_frames, uint64_t *t, int *gaps_ok, int *last_gap) {
    int steps = 0;
    uint64_t prev = 0;
    for (int f = 0; f < frames; f++, *t += 16) {
        int down = f < down_frames;
        battle_ui_drag(d, down, down ? ys[f] : 0, *t);
        int s = battle_ui_drag_next(d, *t);
        if (!s) continue;
        steps += s;
        if (prev && *t - prev < 146) *gaps_ok = 0; /* a row at most every DRAG_STEP_MS */
        if (prev) *last_gap = (int)(*t - prev);
        prev = *t;
    }
    return steps;
}

static void expect_drag(void) {
    float ys[64];
    BuiDrag d = {0};
    uint64_t t = 1000;
    int ok = 1, gap = 0;
    for (int f = 0; f < 64; f++) ys[f] = 120; /* a tap: no move */
    int s = drag_run(&d, ys, 20, 4, &t, &ok, &gap);
    if (s || d.dragging) printf("battle_ui FAIL: drag: a tap scrolled (%d) or dragged\n", s), failed = 1;
    for (int f = 0; f < 64; f++) ys[f] = 120 - (f < 30 ? f * 2.2f : 66); /* up 3 rows (22 each), slowly, then still */
    d = (BuiDrag){0};
    s = drag_run(&d, ys, 64, 50, &t, &ok, &gap);
    if (s != 3 || !d.dragging) printf("battle_ui FAIL: drag: up 3 rows gave %d (dragging %d)\n", s, d.dragging), failed = 1;
    for (int f = 0; f < 64; f++) ys[f] = 60 + (f < 30 ? f * 1.5f : 45); /* down 2 rows */
    d = (BuiDrag){0};
    s = drag_run(&d, ys, 64, 50, &t, &ok, &gap);
    if (s != -2) printf("battle_ui FAIL: drag: down 2 rows gave %d\n", s), failed = 1;
    for (int f = 0; f < 64; f++) ys[f] = 150 - f * 15.0f; /* a flick: 1 row in 2 frames, released at once */
    d = (BuiDrag){0};
    s = drag_run(&d, ys, 120, 3, &t, &ok, &gap);
    if (s <= 2) printf("battle_ui FAIL: drag: a flick went on %d rows\n", s), failed = 1;
    if (gap <= 160) printf("battle_ui FAIL: drag: a flick did not slow down (last gap %d ms)\n", gap), failed = 1;
    if (!ok) printf("battle_ui FAIL: drag: arrow touches closer than STEP_MS\n"), failed = 1;
    d = (BuiDrag){0};
    for (int f = 0; f < 64; f++) ys[f] = 150 - f * 15.0f;
    t += 1000;
    drag_run(&d, ys, 6, 3, &t, &ok, &gap); /* flung: then the list's end */
    battle_ui_drag_stop(&d);
    s = drag_run(&d, ys, 60, 0, &t, &ok, &gap);
    if (s) printf("battle_ui FAIL: drag: %d rows after a stop\n", s), failed = 1;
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
    expect_arrows("techs", 0);
    expect_arrows("techs_up", 1); /* scrolled: an arrow above the rows too */
    expect_moves("techs", 0, 1);    /* the first row chosen, the list at its top */
    expect_moves("techs_up", 1, 1); /* the last row shown chosen, more above and below */
    expect_moves("techs_mid", 1, 1); /* the second row chosen, the list at its top: no arrow above */
    expect_lit_sums();
    expect_commands3();
    expect_combo_tabs();
    expect_ally_cards();
    expect_drag();
    expect_size(330, 248, 1, 192); /* 4:3, zoomed out the most: 330 * 192 / 248 = 255.5 */
    expect_size(330, 248, 0, 248);
    expect_size(426, 240, 1, 192);
    expect_composed_state("commands", BUI_COMMANDS);
    expect_composed_state("targets", BUI_TARGETS);
    expect_composed_state("field", BUI_NONE);
    static const char *const layers[] = {"idle", "commands", "commands_tech", "commands3", "combo", "allies", "items3", "techs", "techs_up", "items", "targets", "field", "black"};
    for (size_t i = 0; i < SDL_arraysize(layers); i++) {
        expect_layer(layers[i], 341, 192);
        expect_layer(layers[i], 441, 248);
        expect_layer(layers[i], 426, 240); /* a 16:9 window zoomed out to 77% */
    }
    printf(failed ? "battle_ui: FAILED\n" : "battle_ui: all passed\n");
    return failed;
}
