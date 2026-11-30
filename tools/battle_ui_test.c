/* The one-screen DS battle UI (runtime/battle_ui.c) on bottom screens captured from the game. The captures are
 * the game's pixels: made locally (EGG_SHOTS of a DS-mode battle, tools/ds_mode_state.py), never committed. Built on
 * request:
 *   cmake --build build --target battle_ui_test && build/battle_ui_test.exe <fixture dir>
 * The directory holds 256 x 192 BMPs: idle, commands (Attack lit), commands_tech, commands_item, techs, items,
 * targets, field (a field's bottom screen) and black. */
#include <SDL3/SDL.h>
#include <stdio.h>

#include "../runtime/battle_ui.h"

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

int main(int argc, char **argv) {
    if (argc != 2) {
        printf("usage: battle_ui_test <fixture dir>\n");
        return 2;
    }
    dir = argv[1];
    expect_state("idle", BUI_IDLE, -1);
    expect_state("commands", BUI_COMMANDS, 0);
    expect_state("commands_tech", BUI_COMMANDS, 1);
    expect_state("commands_item", BUI_COMMANDS, 2);
    expect_state("techs", BUI_TECHS, 0);
    expect_state("items", BUI_ITEMS, 0);
    expect_state("targets", BUI_TARGETS, 0);
    expect_state("field", BUI_NONE, -1);
    expect_state("black", BUI_NONE, -1);
    printf(failed ? "battle_ui: FAILED\n" : "battle_ui: all passed\n");
    return failed;
}
