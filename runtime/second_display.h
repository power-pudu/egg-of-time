/* The second display (second_display.c): on an Android device with a second screen (a presentation display), the DS
 * bottom screen drawn there by a GPU context of its own, on a thread of its own. Nothing of it runs or is allocated
 * without such a display; off Android it is never on. */
#ifndef EGG_SECOND_DISPLAY_H
#define EGG_SECOND_DISPLAY_H

#include <stdint.h>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_rect.h>

/* Any thread: a second display's surface is held and the bottom screen goes there (not in TV mode: the TV shows the
 * Layout setting's screens, the phone only the pad). */
int second_display_on(void);
/* Display thread: the picture to show next, w x h ABGR pixels (the bottom screen, or a larger copy of it); enlarge:
 * 0 hard pixels at a whole scale; else enlarged so many times with hard pixels, then smoothed to the size shown
 * (SD_AUTO: at least up to that size; 1: smoothed alone); hd (or NULL): HD art and letters at k times over hd_rect of the 256 x 192
 * screen, premultiplied, drawn over it; lcd: the DS pixel grid over the whole. Copied; never waits for the second
 * display's drawing (the latest wins). */
#define SD_AUTO (-1)
void second_display_submit(const uint32_t *px, int w, int h, int enlarge, const uint32_t *hd, int k, SDL_Rect hd_rect, int lcd);
/* Any thread: 1 while a finger is down on the second display's picture, with the bottom screen's point under it. */
int second_display_touch(int *x, int *y);
/* The bottom screen's point (256 x 192) at (x, y) of a display whose picture is at pic; 0 off the picture. */
int sd_map_touch(SDL_FRect pic, float x, float y, int *px, int *py);

/* TV mode (Android: System Settings > Second display, EggActivity): the game on a TV as the PC shows it, and the
 * second display's picture on the phone's own screen, the virtual pad over it. Any thread. */
int second_display_tv(void);
/* SDL's window on the other display: TV mode, or Second display: Top screen (no TV: the bottom screen and its touch
 * on the device, as a DS). Any thread. */
int second_display_moved(void);
/* TV mode: the bottom screen shown on the device under the pad (Second display: Top screen), not black. */
void second_display_tv_bottom(int show);
/* The phone's fingers come as SDL finger events of this touch device (x, y over the phone's screen, 0 to 1). */
#define SD_PHONE_TOUCH ((SDL_TouchID)0x45474754)
/* Main thread, each such event: a finger the pad has not taken (pad_owned 0) touches the bottom screen. */
void second_display_finger(const SDL_Event *e, int pad_owned);
/* The phone's screen size (pixels), 0 before it is drawn on, and where the picture is on it (pixels). */
void second_display_size(int *w, int *h);
SDL_FRect second_display_picture(void);
/* Display thread: what goes over the picture on the whole of the phone's screen (w x h ABGR, premultiplied, as SDL's
 * software renderer blends onto a clear canvas; scaled to it); copied; NULL: nothing. */
void second_display_overlay(const uint32_t *px, int w, int h);

/* The frame hand-off between the display thread and the drawer (every platform, for tests): a frame and its HD layer
 * (hd: hd_rect.w * k by hd_rect.h * k pixels, k 0 for none). */
typedef struct SdFrame {
    uint32_t *pic, *hd;
    size_t pic_have, hd_have;
    int w, h, enlarge, k, lcd;
    int has_pic; /* a picture came: else only the overlay changed (the last picture drawn again) */
    SDL_Rect hd_rect;
} SdFrame;
/* Opens it (1), ready for frames. */
int sd_open(void);
/* Wakes the drawer to draw again without a new picture (the overlay changed). */
void sd_poke(void);
/* Copies a frame in, for the drawer to take; ignored while closed. Never waits for the drawer's drawing. */
void sd_put(const uint32_t *px, int w, int h, int enlarge, const uint32_t *hd, int k, SDL_Rect hd_rect, int lcd);
/* The drawer: waits for a frame newer than the last taken and returns it (its own until the next take); NULL once
 * closed. */
const SdFrame *sd_take(void);
/* Closes it: a waiting sd_take returns NULL, later puts are ignored. */
void sd_close(void);
/* Frees its buffers (after the drawer has stopped taking). */
void sd_free(void);

#endif
