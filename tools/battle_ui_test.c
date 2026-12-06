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
#include "../runtime/display.h"
#include "../runtime/ui_buttons.h"
#include "../runtime/ui_panel.h"
#include "../runtime/ui_text.h"

/* The AUTO button's letters (ui_font.c) without the runtime: English, no button faces. */
int display_ui_language(void) { return LANGUAGE_ID_ENGLISH; }
const UiButtonFace *ui_button_token(const char *s, int *len) { (void)s, (void)len; return NULL; }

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
    int n = battle_ui_compose(layer, w, h, px, NULL, hits, 64, NULL);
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
    battle_ui_compose(layer, 341, 192, px, NULL, hits, 64, &got);
    if (got != want) printf("battle_ui FAIL: %s: composed state %d, want %d\n", name, (int)got, (int)want), failed = 1;
}

/* A tech list's scroll arrows answer as such (+1: the list's next rows, below them; -1 above). */
static void expect_arrows(const char *name, int want_up) {
    if (!load(name)) return;
    int n = battle_ui_compose(layer, 341, 192, px, NULL, hits, 64, NULL), down = 0, up = 0;
    for (int i = 0; i < n; i++) down += hits[i].arrow == 1 && hits[i].by > 140, up += hits[i].arrow == -1 && hits[i].by < 70;
    if (down != 1 || up != want_up) printf("battle_ui FAIL: %s: arrows down %d up %d, want 1 and %d\n", name, down, up, want_up), failed = 1;
    BuiButton b[48];
    int nb = battle_ui_buttons(px, b, 48), h[2] = {0, 0}, k = 0;
    for (int i = 0; i < nb && k < 2; i++)
        if (b[i].arrow) h[k++] = b[i].h;
    if (k == 2 && SDL_abs(h[0] - h[1]) > 1) printf("battle_ui FAIL: %s: arrows %d and %d rows tall\n", name, h[0], h[1]), failed = 1;
}

/* Three members, one ready (Crono, the middle column): his three commands only, Attack chosen; the others' dark
 * columns not touchable. */
static void expect_commands3(void) {
    if (!load("commands3")) return;
    if (battle_ui_state(px) != BUI_COMMANDS) printf("battle_ui FAIL: commands3: state %d\n", (int)battle_ui_state(px)), failed = 1;
    int n = battle_ui_compose(layer, 341, 192, px, NULL, hits, 64, NULL), touches = 0, middle = 0, lit = 0;
    for (int i = 0; i < n; i++) {
        if (hits[i].action != BUI_HIT_TOUCH) continue;
        touches++, middle += hits[i].bx >= 90 && hits[i].bx < 166, lit += hits[i].lit;
        if (hits[i].x0 < 341 / 2 || hits[i].y0 < 192 / 2) printf("battle_ui FAIL: commands3: a command outside the corner\n"), failed = 1;
    }
    if (touches != 3 || middle != 3 || lit != 1)
        printf("battle_ui FAIL: commands3: %d touches, %d of the ready column, %d chosen; want 3, 3, 1\n", touches, middle, lit), failed = 1;
}

/* Combo's tech list: its three tabs (Single, Dual, Triple Tech) all touchable, in the game's order, above the rows. */
/* Each button found by its rim reaches its right border: the column after it is the backdrop's (nearly black). */
static void expect_right_edges(const char *name) {
    if (!load(name)) return;
    BuiButton b[64];
    int n = battle_ui_buttons(px, b, 64);
    for (int i = 0; i < n; i++) {
        if (b[i].lit || b[i].arrow || b[i].x + b[i].w >= 256) continue;
        int y = SDL_max(b[i].y + 4, 0);
        uint32_t in = px[y * 256 + b[i].x + b[i].w - 1], out = px[y * 256 + b[i].x + b[i].w];
        int in_dark = (in & 0xFF) <= 20 && (in >> 8 & 0xFF) <= 20, out_dark = (out & 0xFF) <= 20 && (out >> 8 & 0xFF) <= 20;
        if (in_dark || !out_dark)
            printf("battle_ui FAIL: %s: the button at %d,%d (%d wide) ends off its right border\n", name, b[i].x, b[i].y, b[i].w), failed = 1;
    }
}

static void expect_combo_tabs(void) {
    if (!load("combo")) return;
    int n = battle_ui_compose(layer, 341, 192, px, NULL, hits, 64, NULL), tabs = 0, last_x = -1, ordered = 1, top_row = 999;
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
    int n = battle_ui_compose(layer, 341, 192, px, NULL, hits, 64, &st), cards = 0, lit = -1, last_bx = -1, last_x = -1, ordered = 1;
    for (int i = 0; i < n; i++) {
        if (hits[i].action != BUI_HIT_TOUCH || hits[i].by < 60) continue;
        if (hits[i].lit) lit = cards;
        ordered &= hits[i].bx > last_bx && hits[i].x0 > last_x, last_bx = hits[i].bx, last_x = hits[i].x0;
        cards++;
    }
    if (st != BUI_TARGETS || cards != 3 || lit != 1 || !ordered)
        printf("battle_ui FAIL: allies: state %d, %d cards (lit %d, in order %d), want 5, 3 (1, 1)\n", st, cards, lit, ordered), failed = 1;
}

/* The list's entries as the bottom screen shows them: techs three rows (more below; scrolled: above too), items
 * eight cells; none outside a list. */
static void expect_entries(const char *name, int want_n, int want_down, int want_up) {
    if (!load(name)) return;
    BuiButton e[16];
    BuiState s;
    int down, up, n = battle_ui_entries(px, &s, e, 16, &down, &up);
    if (n != want_n || down != want_down || up != want_up)
        printf("battle_ui FAIL: %s: %d entries (down %d, up %d), want %d (%d, %d)\n", name, n, down, up, want_n, want_down,
               want_up), failed = 1;
}

/* A finger scrolling a list: a tap moves nothing, a drag moves it with the finger (within its ends), a flick flings
 * on after the release and stops, a press stops a fling. One update per 16 ms frame. */
static void expect_scroll(void) {
    BuiScroll sc = {0};
    float off = 50, max = 200;
    uint64_t t = 1000;
    for (int f = 0; f < 5; f++, t += 16) battle_ui_scroll(&sc, &off, max, 1, 100 + (f & 1) * 3, t); /* a tap: jitter */
    battle_ui_scroll(&sc, &off, max, 0, 0, t), t += 16;
    if (off != 50) printf("battle_ui FAIL: scroll: a tap moved the list to %.1f\n", off), failed = 1;
    int dragging = 0;
    for (int f = 0; f <= 40; f++, t += 16) dragging |= battle_ui_scroll(&sc, &off, max, 1, 100 - f, t); /* up 40 */
    if (!dragging || SDL_fabsf(off - (50 + 40 - BUI_DRAG_START)) > 0.5f)
        printf("battle_ui FAIL: scroll: a drag up 40 rows moved it to %.1f (dragging %d)\n", off, dragging), failed = 1;
    for (int f = 0; f < 30; f++, t += 16) battle_ui_scroll(&sc, &off, max, 1, 60, t); /* still: then let go */
    battle_ui_scroll(&sc, &off, max, 0, 0, t), t += 16;
    float held = off;
    for (int f = 0; f < 30; f++, t += 16) battle_ui_scroll(&sc, &off, max, 0, 0, t);
    if (off != held) printf("battle_ui FAIL: scroll: let go still, it moved on (%.1f to %.1f)\n", held, off), failed = 1;
    for (int f = 0; f < 4; f++, t += 16) battle_ui_scroll(&sc, &off, max, 1, 150 - f * 12.0f, t); /* a flick up */
    battle_ui_scroll(&sc, &off, max, 0, 0, t), t += 16;
    float let_go = off, prev = off, last_step = 1e9f;
    int slowed = 1;
    for (int f = 0; f < 40; f++, t += 16) {
        battle_ui_scroll(&sc, &off, max, 0, 0, t);
        if (off - prev > last_step + 0.01f) slowed = 0;
        last_step = off - prev, prev = off;
    }
    if (off - let_go < 20 || !slowed) printf("battle_ui FAIL: scroll: a flick went on %.1f rows (slowing %d)\n", off - let_go, slowed), failed = 1;
    for (int f = 0; f < 400; f++, t += 16) battle_ui_scroll(&sc, &off, max, 0, 0, t);
    if (sc.vel != 0 || off > max) printf("battle_ui FAIL: scroll: a fling never stopped (%.3f) or passed the end\n", sc.vel), failed = 1;
    for (int f = 0; f < 4; f++, t += 16) battle_ui_scroll(&sc, &off, max, 1, 150 - f * 12.0f, t); /* flicked again */
    battle_ui_scroll(&sc, &off, max, 0, 0, t), t += 16;
    battle_ui_scroll(&sc, &off, max, 1, 100, t), t += 16; /* a press stops it */
    held = off;
    for (int f = 0; f < 10; f++, t += 16) battle_ui_scroll(&sc, &off, max, 1, 100, t);
    if (off != held) printf("battle_ui FAIL: scroll: a press did not stop a fling\n"), failed = 1;
    sc = (BuiScroll){0}, off = 0;
    for (int f = 0; f <= 40; f++, t += 16) battle_ui_scroll(&sc, &off, max, 1, 100 + f, t); /* down at the top */
    if (off != 0) printf("battle_ui FAIL: scroll: dragged past the list's top (%.1f)\n", off), failed = 1;
}

/* A scrolling list over the techs screen: ten entries (the screen's three, again), the view the same height at any
 * offset, only entries in it touchable, each once, the chosen one framed in teal; no arrows. */
static uint32_t entries_px[16 * 244 * 30];
static unsigned char entries_have[16];

static int list_view(BuiList *l, float offset, int *top, int *bottom, int *lit_framed, int *arrows) {
    l->offset = offset;
    int n = battle_ui_compose(layer, 426, 240, px, l, hits, 64, NULL), k = 0;
    *top = 999, *bottom = -1, *lit_framed = 0, *arrows = 0;
    for (int i = 0; i < n; i++) {
        *arrows += hits[i].arrow != 0;
        if (hits[i].action != BUI_HIT_ENTRY) continue;
        k++, *top = SDL_min(*top, hits[i].y0), *bottom = SDL_max(*bottom, hits[i].y1);
        if (hits[i].lit) *lit_framed = layer[hits[i].y0 * 426 + hits[i].x0 + 1] == UI_TEAL ||
                                       layer[(hits[i].y1 - 1) * 426 + hits[i].x0 + 1] == UI_TEAL;
    }
    return k;
}

static void expect_list_view(void) {
    if (!load("techs")) return;
    BuiButton e[16];
    BuiState s;
    int down, up, n = battle_ui_entries(px, &s, e, 16, &down, &up);
    if (n < 3) return;
    BuiList l = {entries_px, entries_have, 10, 1, e[1].w, e[1].h, 8, -1, 0, 0}; /* the ninth chosen */
    for (int i = 0; i < 10; i++) { /* the unchosen second row, again and again */
        for (int y = 0; y < l.eh; y++)
            for (int x = 0; x < l.ew; x++) entries_px[(i * l.eh + y) * l.ew + x] = px[(e[1].y + y) * 256 + e[1].x + x];
        entries_have[i] = 1;
    }
    float max = battle_ui_list_max(&l);
    int t0, b0, t1, b1, lit0, lit1, a0, a1;
    int k0 = list_view(&l, 0, &t0, &b0, &lit0, &a0), k1 = list_view(&l, max / 2 + 5, &t1, &b1, &lit1, &a1);
    if (max <= 0 || k0 != BUI_LIST_ROWS || k1 != BUI_LIST_ROWS + 1 || t0 != t1 || b0 != b1 || a0 || a1)
        printf("battle_ui FAIL: list view: %d and %d entries shown, rows %d-%d and %d-%d, arrows %d %d (max %.0f)\n", k0, k1,
               t0, b0, t1, b1, a0, a1, max), failed = 1;
    list_view(&l, max, &t1, &b1, &lit1, &a1);
    if (!lit1) printf("battle_ui FAIL: list view: the chosen entry not framed\n"), failed = 1;
    static const int some[] = {1, 3, 5}; /* a tab's few: the view keeps its height, those only touchable */
    BuiList f = l;
    f.map = some, f.count = 3, f.lit = 1;
    int k2 = list_view(&f, 0, &t1, &b1, &lit1, &a1);
    if (k2 != 3 || t1 != t0 || battle_ui_list_max(&f) != 0 || !lit1)
        printf("battle_ui FAIL: list view: a tab's 3 entries: %d shown from row %d (want %d), max %.0f\n", k2, t1, t0,
               battle_ui_list_max(&f)), failed = 1;
    if (battle_ui_list_reveal(&l, 9, 0) != max || battle_ui_list_reveal(&l, 0, max) != 0 || battle_ui_list_reveal(&l, 7, max) != max)
        printf("battle_ui FAIL: list view: revealing entries\n"), failed = 1;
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
    expect_entries("techs", 3, 1, 0);
    expect_entries("techs_up", 3, 1, 1);
    expect_entries("items", 8, 1, 0);
    expect_entries("commands", 0, 0, 0);
    expect_list_view();
    expect_commands3();
    static const char *const edged[] = {"idle", "commands", "commands3", "combo", "allies", "items3", "items", "techs", "targets"};
    for (size_t i = 0; i < SDL_arraysize(edged); i++) expect_right_edges(edged[i]);
    expect_combo_tabs();
    expect_ally_cards();
    expect_scroll();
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
