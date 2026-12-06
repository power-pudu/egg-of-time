/* Auto Battle, as the Steam release has it (found in its executable): its battle menu's Auto button (the menu
 * button, X here) is a switch kept from battle to battle. While it is on, every frame the menu runs, the commanding
 * member's cursor is put on Attack and A is pressed (in the target choice, A alone: the game's own first target),
 * and the battle steps two frames for one. The Steam menu decides nothing else: the game's own menu does the rest.
 *
 * Here the same is done on the game's menu, in both Game Modes (Classic's and the DS's menus keep the same bytes),
 * with the game's own bytes of ov000 (Japan: 0x20 on), read at VBlank:
 *   - the member being commanded (0-2; 0xff while none is: the menu is closed);
 *   - that member's command cursor (+ member: 0 Attack, 1 Tech or Combo, 2 Item);
 *   - the list open (0 none, 1 techs, 2 items);
 *   - the target choice open (1; the Classic item list too).
 * A list, or the targets of a tech or item (one chosen before Auto Battle was turned on), is left with B: only Attack
 * is ever chosen. The key is held 4 game frames and let go 4 (the game takes a press as it begins). Double speed is
 * the runtime's fast forward, for as long as a battle lasts with Auto Battle on.
 *
 * The one-screen DS battle UI (battle_ui.c, phones) has an AUTO button for it, above the party's panels, framed in teal while it is
 * on; a press on it turns it on or off (main.c).
 *
 * X does nothing in the game's battles: there it is kept from the game. Auto Battle stays on until it is turned off,
 * for the session (the Steam release keeps it in its battle data, not in the save). */
#include "auto_battle.h"

#include <SDL3/SDL.h>

#include "display.h"
#include "dispatch.h"
#include "rt.h"
#include "ui_text.h"

#define ACTING GAME_ADDR(0x0211af6bu, 0x0211af8bu)  /* the member being commanded (0-2), 0xff: none */
#define LIST GAME_ADDR(0x0211af71u, 0x0211af91u)    /* the list open: 0 none, 1 techs, 2 items */
#define COMMAND GAME_ADDR(0x0211af72u, 0x0211af92u) /* + member: the command under the cursor (0 Attack) */
#define TARGETS GAME_ADDR(0x0211af89u, 0x0211afa9u) /* 1: the target choice is open */

enum { PRESS_FRAMES = 4, PERIOD_FRAMES = 8 };

static SDL_AtomicInt on, in_battle, turns; /* turns: X presses that turned it on or off */
static uint32_t press, x_prev;            /* game thread */
static int beat;

static int battle(void) { return rt_overlay_resident(0) && rt_overlay_resident(3); }

void auto_battle_vblank(void) {
    int b = battle();
    SDL_SetAtomicInt(&in_battle, b);
    uint32_t x = rt_keys & KEY_X;
    if (b && (x & ~x_prev)) auto_battle_toggle();
    x_prev = x;
    press = 0;
    int member = b && SDL_GetAtomicInt(&on) ? (int)rt_r8(ACTING) : 0xff;
    if (member > 2) {
        beat = 0;
        return;
    }
    uint32_t key = KEY_A;
    if (rt_r8(LIST)) {
        key = KEY_B;
    } else if (rt_r8(TARGETS)) {
        if (rt_r8(COMMAND + (uint32_t)member)) key = KEY_B;
    } else if (rt_r8(COMMAND + (uint32_t)member)) {
        rt_w8(COMMAND + (uint32_t)member, 0);
    }
    press = beat++ % PERIOD_FRAMES < PRESS_FRAMES ? key : 0;
}

void auto_battle_toggle(void) {
    int was;
    do was = SDL_GetAtomicInt(&on);
    while (!SDL_CompareAndSwapAtomicInt(&on, was, !was));
    SDL_AddAtomicInt(&turns, 1);
}

int auto_battle_on(void) { return SDL_GetAtomicInt(&on); }

uint32_t auto_battle_keys(uint32_t keys) {
    if (!SDL_GetAtomicInt(&in_battle)) return keys;
    return (keys & ~(uint32_t)KEY_X) | press;
}

int auto_battle_frame(void) {
    static int shown;
    int t = SDL_GetAtomicInt(&turns), now_on = SDL_GetAtomicInt(&on);
    if (t != shown) {
        shown = t;
        display_hint(ui_text(now_on ? "Auto Battle: On" : "Auto Battle: Off"), 1500);
    }
    return now_on && SDL_GetAtomicInt(&in_battle);
}
