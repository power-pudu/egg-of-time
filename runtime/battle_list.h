/* The battle menu's lists as phone lists (battle_list.c): in a DS-mode battle shown on one screen, the tech and item
 * lists scroll whole on the battle UI's layer, from copies of every entry as the game drew it. */
#ifndef EGG_BATTLE_LIST_H
#define EGG_BATTLE_LIST_H

#include <stdint.h>

#include "battle_ui.h"

/* Each presented frame of the battle UI (display.c): the bottom screen. The list to compose with, or NULL (no list
 * open, or it cannot be read: the game's own rows and arrows then). */
const BuiList *battle_list_frame(const uint32_t *bottom);
/* The finger, each frame (main.c, the same thread): down at layer row ly; on_list: its press began on an entry. A
 * fling goes on between presses. Returns 1 while the finger drags the list (a drag picks nothing). */
int battle_list_finger(int down, int on_list, float ly, uint64_t ms);
/* A tapped entry (its number among those shown: BuiHit bx): the game is made to choose it (a shaded one: nothing);
 * battle_list_touch then gives, once, where the bottom screen is to be touched to pick it (the chosen button: one
 * touch picks it). */
void battle_list_pick(int shown);
int battle_list_touch(int *bx, int *by);
/* Each game frame, on the game thread at VBlank (sched.c): the list's place the frames above asked for, and the battle's
 * messages moved to the top screen's top while the one-screen battle UI is on. */
void battle_list_vblank(void);
/* The member being commanded (0-2, their place in the party, as the game keeps it in a battle), else -1. */
int battle_list_acting(void);
/* A command of the member being commanded (0 Attack, 1 Combo or Tech, 2 Item) put under the game's cursor, at the next
 * VBlank; battle_list_command_written then says once that it is (for A to pick it). */
void battle_list_command(int row);
int battle_list_command_written(void);

#endif
