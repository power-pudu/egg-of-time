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
int display_setting_get(int id) { (void)id; return extras_on; }
int display_portrait(void) { return 0; }
float display_pad_strip(void) { return -1; }
int display_second_display(void) { return 0; }
int ss_pad_wanted(void) { return 1; }
int sysmenu_is_open(void) { return 0; }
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

int main(void) {
    expect_portrait_tall();
    expect_portrait_short();
    expect_portrait_integer();
    expect_aspect();
    expect_point();
    expect_strip_inside();
    expect_strip_no_overlap();
    expect_strip_short();
    expect_landscape_unchanged();
    expect_second_display_off();
    expect_second_touch_maps();
    printf(fails ? "layout: %d failed\n" : "layout: all passed\n", fails);
    return fails != 0;
}
