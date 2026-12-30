/* The Extras' Theater movies, with or without movie mods (movie.c or media_stubs.c play them): B, START or a touch
 * (the second tap of "Tap again to skip", main.c) skips. */
#include "dispatch.h"
#include "modern_menu.h"
#include "movie.h"
#include "rt.h"
#include "single_screen.h"

#define SKIPPED_FLAG GAME_ADDR(0x0207b3d0u, 0x0207b3f0u) /* set by the game's per-frame callbacks when the player skips */

/* The keys held, and the touch, as a movie starts (a skip is a press after it). */
static uint32_t scene_keys_prev;
static int scene_touch_prev;

void movie_theater_start(void) { scene_keys_prev = rt_keys, scene_touch_prev = rt_touch_down; }

/* ov017 0x0219a8a8, each frame of a movie the Extras' Theater plays with the game's own player (its callback: 1
 * ends it, setting SKIPPED_FLAG). The game gives these no skip; on one screen, and from the modern Theater, B, START or a
 * touch end it as it ends. */
RT_API void rt_movie_theater_frame(CPU *cpu);
void rt_movie_theater_frame(CPU *cpu) {
    rt_call_wrapped(cpu, "ov017", 0x0219a8a8u);
    uint32_t skip = mm_modern() ? KEY_B : ss_movie_skip_keys(), keys = rt_keys, pressed = keys & ~scene_keys_prev;
    int touched = rt_touch_down && !scene_touch_prev;
    scene_keys_prev = keys, scene_touch_prev = rt_touch_down;
    if (R[0] || !skip || !(touched || (pressed & (skip | KEY_START)))) return;
    rt_w8(SKIPPED_FLAG, 1);
    R[0] = 1;
}
