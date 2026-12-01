/* The second display (second_display.c): on an Android device with a second screen (a presentation display), the DS
 * bottom screen drawn there by a GPU context of its own, on a thread of its own. Nothing of it runs or is allocated
 * without such a display; off Android it is never on. */
#ifndef EGG_SECOND_DISPLAY_H
#define EGG_SECOND_DISPLAY_H

#include <stdint.h>

#include <SDL3/SDL_rect.h>

/* Any thread: a second display's surface is held (the bottom screen goes there). */
int second_display_on(void);
/* Display thread: the picture to show next, w x h ABGR pixels (the bottom screen, or a larger copy of it); linear:
 * smoothed when scaled up, else nearest; hd (or NULL): HD art and letters at k times over hd_rect of the 256 x 192
 * screen, premultiplied, drawn over it; lcd: the DS pixel grid over the whole. Copied; never waits for the second
 * display's drawing (the latest wins). */
void second_display_submit(const uint32_t *px, int w, int h, int linear, const uint32_t *hd, int k, SDL_Rect hd_rect, int lcd);
/* Any thread: 1 while a finger is down on the second display's picture, with the bottom screen's point under it. */
int second_display_touch(int *x, int *y);
/* The bottom screen's point (256 x 192) at (x, y) of a display whose picture is at pic; 0 off the picture. */
int sd_map_touch(SDL_FRect pic, float x, float y, int *px, int *py);

/* The frame hand-off between the display thread and the drawer (every platform, for tests): a frame and its HD layer
 * (hd: hd_rect.w * k by hd_rect.h * k pixels, k 0 for none). */
typedef struct SdFrame {
    uint32_t *pic, *hd;
    size_t pic_have, hd_have;
    int w, h, linear, k, lcd;
    SDL_Rect hd_rect;
} SdFrame;
/* Opens it (1), ready for frames. */
int sd_open(void);
/* Copies a frame in, for the drawer to take; ignored while closed. Never waits for the drawer's drawing. */
void sd_put(const uint32_t *px, int w, int h, int linear, const uint32_t *hd, int k, SDL_Rect hd_rect, int lcd);
/* The drawer: waits for a frame newer than the last taken and returns it (its own until the next take); NULL once
 * closed. */
const SdFrame *sd_take(void);
/* Closes it: a waiting sd_take returns NULL, later puts are ignored. */
void sd_close(void);
/* Frees its buffers (after the drawer has stopped taking). */
void sd_free(void);

#endif
