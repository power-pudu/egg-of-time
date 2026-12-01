/* layout_test: the Android layouts' geometry (runtime/screen_fit.c): where Portrait puts the two screens, how a screen
 * fits a second display, and which screen pixel a point of it is. */
#include <SDL3/SDL.h>
#include <stdio.h>

#include "../runtime/screen_fit.h"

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

int main(void) {
    expect_portrait_tall();
    expect_portrait_short();
    expect_portrait_integer();
    expect_aspect();
    expect_point();
    printf(fails ? "layout: %d failed\n" : "layout: all passed\n", fails);
    return fails != 0;
}
