/* layout_test: the Android layouts' geometry (runtime/screen_fit.c): where Portrait puts the two screens, how a screen
 * fits a second display, and which screen pixel a point of it is. */
#include <SDL3/SDL.h>
#include <stdio.h>

#include "../runtime/display.h"
#include "../runtime/screen_fit.h"
#include "../runtime/second_display.h"
#include "../runtime/vpad.h"

static int fails;
#define CHECK(c, ...)                                                                                                  \
    do {                                                                                                               \
        if (!(c)) {                                                                                                    \
            fails++;                                                                                                   \
            printf("FAIL %s:%d: ", __func__, __LINE__);                                                                \
            printf(__VA_ARGS__);                                                                                       \
            printf("\n");                                                                                              \
        }                                                                                                              \
    } while (0)

static int same(SDL_FRect a, float x, float y, float w, float h) {
    return SDL_fabsf(a.x - x) < 0.01f && SDL_fabsf(a.y - y) < 0.01f && SDL_fabsf(a.w - w) < 0.01f && SDL_fabsf(a.h - h) < 0.01f;
}
#define RECT(r) (r).x, (r).y, (r).w, (r).h

static void expect_portrait_tall(void) {
    SDL_FRect r = fit_portrait(1080, 2340, 0);
    CHECK(same(r, 0, 0, 1080, 1620), "got %.1f %.1f %.1f %.1f", RECT(r));
}

static void expect_portrait_short(void) {
    SDL_FRect r = fit_portrait(1600, 2000, 0);
    float w = 2000.0f * 256 / 384;
    CHECK(same(r, SDL_floorf((1600 - w) / 2), 0, w, 2000), "got %.1f %.1f %.1f %.1f", RECT(r));
}

static void expect_portrait_integer(void) {
    SDL_FRect r = fit_portrait(1080, 2340, 1);
    CHECK(same(r, 28, 0, 1024, 1536), "got %.1f %.1f %.1f %.1f", RECT(r));
}

static void expect_aspect(void) {
    SDL_FRect r = fit_aspect(1920, 1080, 256, 192, 0);
    CHECK(same(r, 240, 0, 1440, 1080), "got %.1f %.1f %.1f %.1f", RECT(r));
}

static void expect_point(void) {
    SDL_FRect r = {240, 0, 1440, 1080};
    int x = -1, y = -1;
    CHECK(fit_point(r, 256, 192, 240, 0, &x, &y) && x == 0 && y == 0, "corner: %d, %d", x, y);
    CHECK(fit_point(r, 256, 192, 1679.9f, 1079.9f, &x, &y) && x == 255 && y == 191, "far corner: %d, %d", x, y);
    CHECK(!fit_point(r, 256, 192, 239, 500, &x, &y), "a point left of the picture is in it");
}


/* ---- what vpad.c uses, stubbed: extra buttons on or off ---- */
static int extras_on;
static int modern; /* Pad: Layout's: its extra buttons have other sizes */
int display_setting_get(int id) { return id == SET_PAD_LAYOUT ? modern ? PAD_MODERN : PAD_CLASSIC : extras_on; }
void display_save_settings(void) {}
int display_portrait(void) { return 0; }
float display_pad_strip(void) { return -1; }
float display_pad_size(void) { return 1; }
float display_pad_opacity(void) { return 1; }
int display_second_display(void) { return 0; }
int ss_pad_wanted(void) { return 1; }
int ss_battle_ui_wanted(void) { return 0; }
int sysmenu_is_open(void) { return 0; }
int mm_is_open(void) { return 0; }
void mm_want_letters(void) {}
int mm_ages_shown(void) { return 0; }
int mm_arena_battle_shown(void) { return 0; }
int ss_battle_touch(void) { return 0; }
int attract_running(void) { return 0; }
void mm_pad_begin(SDL_Renderer *ren, float scale, float opacity) { (void)ren, (void)scale, (void)opacity; }
void mm_pad_shape(SDL_FRect r, int shape, int lit) { (void)r, (void)shape, (void)lit; }
void mm_pad_face(int b, SDL_FRect r, int k) { (void)b, (void)r, (void)k; }
void mm_pad_drop(void) {}
int ui_text_width(const char *s) { return 6 * (int)SDL_strlen(s); }
void ui_draw_text_flat(uint32_t *screen, const char *s, int x, int y, uint32_t color) { (void)screen, (void)s, (void)x, (void)y, (void)color; }

static int boxes(SDL_FRect *r, int *ids) {
    int n = 0;
    for (int b = 0; b < 12; b++)
        if (vpad_shape(b, &r[n])) ids[n++] = b;
    return n;
}

static int inside(SDL_FRect r, float x0, float y0, float x1, float y1) {
    return r.x >= x0 - 0.01f && r.y >= y0 - 0.01f && r.x + r.w <= x1 + 0.01f && r.y + r.h <= y1 + 0.01f;
}

static void expect_strip_inside(void) {
    for (extras_on = 0; extras_on < 2; extras_on++) {
        vpad_lay_out(1080, 2340, 144, 1620);
        SDL_FRect r[12];
        int id[12], n = boxes(r, id);
        CHECK(n >= 8, "%d buttons", n);
        for (int i = 0; i < n; i++)
            CHECK(inside(r[i], 0, 1620, 1080, 2340), "extras %d: button %d at %.0f %.0f %.0f %.0f", extras_on, id[i], RECT(r[i]));
    }
    extras_on = 0;
}

/* Buttons size at its biggest (vpad_draw's limits: w / 6.5 upright, h / 4.8 across): every button inside the window,
 * none overlapping, the extra buttons never taller than wide. */
static void expect_biggest_pad_fits(void) {
    const float sizes[2][4] = {{1080, 2340, 1080 / 6.5f, 1620}, {2340, 1080, 1080 / 4.8f, -1}};
    for (int k = 0; k < 2; k++)
        for (extras_on = 0; extras_on < 2; extras_on++) {
            float w = sizes[k][0], h = sizes[k][1];
            vpad_lay_out(w, h, sizes[k][2], sizes[k][3]);
            SDL_FRect r[12];
            int id[12], n = boxes(r, id);
            for (int i = 0; i < n; i++) {
                CHECK(inside(r[i], 0, 0, w, h), "%s, extras %d: button %d outside", k ? "across" : "upright", extras_on, id[i]);
                CHECK(id[i] < 8 || r[i].h <= r[i].w + 0.01f, "%s: extra button %d is %.0f x %.0f", k ? "across" : "upright", id[i], r[i].w, r[i].h);
                for (int j = i + 1; j < n; j++)
                    CHECK(!SDL_HasRectIntersectionFloat(&r[i], &r[j]), "%s, extras %d: buttons %d and %d overlap", k ? "across" : "upright", extras_on, id[i], id[j]);
            }
        }
    extras_on = 0;
}

/* A DS-mode battle on one screen: only Quick save, Quick load and Fast forward, in a column in the top-right corner
 * (the battle UI has Run and the messages top left, the party bottom left, the commands bottom right). */
static void expect_battle_extras(void) {
    float w = 2340, h = 1080, u = 180;
    extras_on = 1;
    vpad_lay_out_battle(w, h, u);
    SDL_FRect r[12];
    int id[12], n = boxes(r, id);
    CHECK(n == 3 && id[0] == 8 && id[1] == 9 && id[2] == 11, "%d buttons shown (want save, load, fast forward)", n);
    for (int i = 0; i < n; i++) {
        CHECK(inside(r[i], w * 0.8f, 0, w, h / 2), "button %d at %.0f %.0f %.0f %.0f", id[i], RECT(r[i]));
        for (int j = i + 1; j < n; j++) CHECK(!SDL_HasRectIntersectionFloat(&r[i], &r[j]), "buttons %d and %d overlap", id[i], id[j]);
    }
    extras_on = 0;
    vpad_lay_out_battle(w, h, u);
    CHECK(boxes(r, id) == 0, "buttons shown with the extras off");
}

static void expect_strip_no_overlap(void) {
    for (extras_on = 0; extras_on < 2; extras_on++) {
        vpad_lay_out(1080, 2340, 144, 1620);
        SDL_FRect r[12];
        int id[12], n = boxes(r, id);
        for (int i = 0; i < n; i++)
            for (int j = i + 1; j < n; j++)
                CHECK(!SDL_HasRectIntersectionFloat(&r[i], &r[j]), "extras %d: buttons %d and %d overlap", extras_on, id[i], id[j]);
    }
    extras_on = 0;
}

static void expect_strip_short(void) {
    vpad_lay_out(1080, 1700, 144, 1620);
    SDL_FRect r[12];
    int id[12], n = boxes(r, id);
    for (int i = 0; i < n; i++) CHECK(inside(r[i], 0, 0, 1080, 1700), "button %d at %.0f %.0f %.0f %.0f", id[i], RECT(r[i]));
}

static void expect_landscape_unchanged(void) {
    float w = 2340, h = 1080, u = 152;
    vpad_lay_out(w, h, u, -1);
    SDL_FRect a;
    CHECK(vpad_shape(0, &a) && SDL_fabsf(a.x + a.w / 2 - (w - 2 * u + 1.05f * u)) < 0.01f && SDL_fabsf(a.y + a.h / 2 - (h - 2 * u)) < 0.01f,
          "A at %.1f %.1f", a.x + a.w / 2, a.y + a.h / 2);
}

/* The minimap (each size) clear of the pad (small to big), in the picture's left half. */
static void expect_minimap_clear(void) {
    static const float sizes[] = {0.5f, 0.375f, 0.25f};
    for (float w = 1440; w <= 2600; w += 290) {
        for (float u = 50; u <= 225; u += 25) {
            vpad_lay_out(w, 1080, u, -1);
            SDL_FRect r[12];
            int id[12], n = boxes(r, id);
            for (int k = 0; k < 3; k++) {
                float px = 1080 / 192.0f;
                SDL_FRect m = {4 * px, 4 * px, 204 * sizes[k] * px, 140 * sizes[k] * px};
                vpad_clear(&m, 4 * px, w / 2, 1080);
                CHECK(inside(m, 0, 0, w / 2, 1080), "minimap at %.0f %.0f %.0f %.0f", RECT(m));
                for (int i = 0; i < n; i++) CHECK(!SDL_HasRectIntersectionFloat(&m, &r[i]), "w %.0f u %.0f size %d: minimap under button %d", w, u, k, id[i]);
            }
        }
    }
}

/* Customize's places: read, laid out (a button grown stays in the window) and written back as they were. */
static void expect_places(void) {
    const char *all = "A 5000 2500 200, R -1 -1 150";
    char out[256];
    SDL_FRect a, r, l;
    vpad_places_read(0, all);
    vpad_lay_out(2340, 1080, 180, -1);
    vpad_shape(0, &a), vpad_shape(5, &r), vpad_shape(4, &l);
    CHECK(SDL_fabsf(a.x + a.w / 2 - 1170) < 1 && SDL_fabsf(a.y + a.h / 2 - 270) < 1 && SDL_fabsf(a.w - 360) < 1, "A at %.0f %.0f %.0f %.0f", RECT(a));
    CHECK(SDL_fabsf(r.w - 486) < 1 && inside(r, 0, 0, 2340, 1080), "R at %.0f %.0f %.0f %.0f", RECT(r));
    CHECK(SDL_fabsf(l.w - 324) < 1, "L changed: %.0f wide", l.w);
    CHECK(vpad_places_write(0, out, sizeof out) && !SDL_strcmp(out, all), "written: %s", out);
    CHECK(!vpad_places_write(1, out, sizeof out), "upright changed too: %s", out);
    vpad_places_read(0, "");
    CHECK(!vpad_places_write(0, out, sizeof out), "places left: %s", out);
}

static void expect_second_display_off(void) {
    static uint32_t px[256 * 192];
    second_display_submit(px, 256, 192, 0, NULL, 0, (SDL_Rect){0, 0, 0, 0}, 0);
    CHECK(!second_display_on(), "a second display without one");
}

static void expect_second_touch_maps(void) {
    SDL_FRect pic = {240, 0, 1440, 1080};
    int x = -1, y = -1;
    CHECK(sd_map_touch(pic, 960, 540, &x, &y) && x == 128 && y == 96, "middle: %d, %d", x, y);
    CHECK(!sd_map_touch(pic, 100, 540, &x, &y), "a touch on the bar is a touch");
}

/* The second display's frame hand-off (second_display.c, every platform): the drawer keeps the frame it took while the
 * next one is written, and closing frees nothing a writer is in. */
static void expect_handoff_double_buffered(void) {
    static uint32_t a[4] = {1, 1, 1, 1}, b[4] = {2, 2, 2, 2};
    SDL_Rect none = {0, 0, 0, 0};
    CHECK(sd_open(), "the hand-off did not open");
    sd_put(a, 2, 2, 0, NULL, 0, none, 0);
    const SdFrame *f = sd_take();
    CHECK(f && f->pic[0] == 1, "took %d", f ? (int)f->pic[0] : -1);
    sd_put(b, 2, 2, 0, NULL, 0, none, 0);
    CHECK(f && f->pic[0] == 1, "a put wrote into the frame being drawn: %d", f ? (int)f->pic[0] : -1);
    f = sd_take();
    CHECK(f && f->pic[0] == 2, "took %d after the second put", f ? (int)f->pic[0] : -1);
    sd_close();
    CHECK(!sd_take(), "a frame taken after closing");
    sd_put(a, 2, 2, 0, NULL, 0, none, 0); /* ignored */
    sd_free();
}

static SDL_AtomicInt writing;
static int writer(void *unused) {
    (void)unused;
    static uint32_t big[1024 * 768];
    while (SDL_GetAtomicInt(&writing)) sd_put(big, 1024, 768, 1, big, 2, (SDL_Rect){0, 0, 256, 192}, 0);
    return 0;
}

static void expect_close_under_load(void) {
    SDL_SetAtomicInt(&writing, 1);
    SDL_Thread *t = SDL_CreateThread(writer, "writer", NULL);
    for (int i = 0; i < 300; i++) {
        sd_open();
        if (i & 1) sd_take();
        sd_close();
        sd_free();
    }
    SDL_SetAtomicInt(&writing, 0);
    SDL_WaitThread(t, NULL);
    CHECK(1, "");
}

int main(void) {
    expect_portrait_tall();
    expect_portrait_short();
    expect_portrait_integer();
    expect_aspect();
    expect_point();
    for (modern = 0; modern < 2; modern++) {
        expect_strip_inside();
        expect_strip_no_overlap();
        expect_biggest_pad_fits();
        expect_battle_extras();
        expect_strip_short();
    }
    modern = 0;
    expect_landscape_unchanged();
    expect_minimap_clear();
    expect_places();
    expect_second_display_off();
    expect_second_touch_maps();
    expect_handoff_double_buffered();
    expect_close_under_load();
    printf(fails ? "layout: %d failed\n" : "layout: all passed\n", fails);
    return fails != 0;
}
