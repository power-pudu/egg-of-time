/* What the modern menus change in the game: done on the game thread by its own routines where it has them (mm_game.c). */
#pragma once

#include "modern_menu.h"
#include "recomp.h"

void mm_give_item(CPU *cpu, int item); /* one, into the bag */
int mm_act(CPU *cpu, const MmReq *r); /* 1 done, 0 refused; a save: mm_save.c's save_done */
void mm_config_write(int setting, int value); /* mm_config's */
void mm_check(CPU *cpu);              /* EGG_MENU_CHECK: our rules against the game's, to the log */
