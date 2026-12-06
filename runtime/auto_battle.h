/* Auto Battle (auto_battle.c), as the Steam release has it: X in a battle, or the one-screen DS battle UI's AUTO
 * button, turns it on or off; while on, every member whose turn comes attacks, at the game's own first target, and the
 * battle runs at double speed. */
#pragma once

#include <stdint.h>

/* Each game frame, on the game thread at VBlank (sched.c): X's press read, and the key the battle menu is given. */
void auto_battle_vblank(void);
/* The keys the game reads (hw.c, sched.c; game thread): X kept from the game in a battle, Auto Battle's key added. */
uint32_t auto_battle_keys(uint32_t keys);
/* Turns it on or off (X, or the AUTO button: any thread); whether it is on. */
void auto_battle_toggle(void);
int auto_battle_on(void);
/* Each window frame, on the main thread: shows a turn on or off; 1 while the battle is to run at double speed. */
int auto_battle_frame(void);
