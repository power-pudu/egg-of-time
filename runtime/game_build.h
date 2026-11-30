/* The game library (the recompiled code) and the ROM, ready before the game starts (game_build.c). */
#pragma once

/* Loads the ROM (rom_arg, else rom/CT.nds) and the game library from game/, both in the data folder. In a release
 * (kit/ next to the executable) it asks for the ROM when there is none, checks it, and builds the game library from it
 * on the first start, with its own screens in the window. 0 if the player quit or it failed (after telling them). */
int game_build_prepare(const char *rom_arg);

/* Before the game starts: text (the first line amber, each wrapped to the screen), then choices picked with Up/Down
 * and A; B picks cancel (if >= 0). extra_keys (or NULL) adds keys (tests: EGG_AUTOKEYS). Returns the choice, or -2 if
 * the player closed the window. */
#include <SDL3/SDL.h>
/* Tests: a touch source for the choice screens (main.c's EGG_AUTOKEYS TOUCH entries), 1 while touching at DS
 * pixels *x,*y of the screen they are drawn on. */
void game_build_test_touch(int (*fn)(Uint64 now, int *x, int *y));
int game_build_choose(const char *const *text, int count, const char *const *choices, int n, int cancel,
                      uint32_t (*extra_keys)(Uint64 now));
