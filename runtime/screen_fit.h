/* The Android layouts' geometry (screen_fit.c): where Portrait puts the two DS screens in a window, how a screen fits a
 * second display, and which screen pixel a point of a fitted picture is. Window units in, window units out. */
#ifndef EGG_SCREEN_FIT_H
#define EGG_SCREEN_FIT_H

#include <SDL3/SDL_rect.h>

/* The 256 x 384 picture (top screen over bottom) in a ww x wh window: the window's full width at its top when it is
 * tall enough (wh >= ww * 1.5), else as tall as the window, centred across. integer (the Pixel filter): the scale
 * floored to a whole number when it is at least 1, centred across, still at the top. */
SDL_FRect fit_portrait(float ww, float wh, int integer);
/* A cw x ch picture as large as fits a ww x wh window, centred both ways (integer: as above). */
SDL_FRect fit_aspect(float ww, float wh, float cw, float ch, int integer);
/* 1 when (x, y) is inside r (a cw x ch picture fitted there), with the picture's pixel at that point. */
int fit_point(SDL_FRect r, float cw, float ch, float x, float y, int *px, int *py);

#endif
