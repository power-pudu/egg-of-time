/* The Android layouts' geometry: see screen_fit.h. */
#include "screen_fit.h"

#include <SDL3/SDL_stdinc.h>

static float whole(float s, int integer) { return integer && s >= 1 ? SDL_floorf(s) : s; }

SDL_FRect fit_portrait(float ww, float wh, int integer) {
    float s = whole(SDL_min(ww / 256, wh / 384), integer);
    return (SDL_FRect){SDL_floorf((ww - 256 * s) / 2), 0, 256 * s, 384 * s};
}

SDL_FRect fit_aspect(float ww, float wh, float cw, float ch, int integer) {
    float s = whole(SDL_min(ww / cw, wh / ch), integer);
    return (SDL_FRect){SDL_floorf((ww - cw * s) / 2), SDL_floorf((wh - ch * s) / 2), cw * s, ch * s};
}

int fit_point(SDL_FRect r, float cw, float ch, float x, float y, int *px, int *py) {
    if (r.w <= 0 || r.h <= 0 || x < r.x || y < r.y || x >= r.x + r.w || y >= r.y + r.h) return 0;
    *px = SDL_min((int)((x - r.x) * cw / r.w), (int)cw - 1);
    *py = SDL_min((int)((y - r.y) * ch / r.h), (int)ch - 1);
    return 1;
}
