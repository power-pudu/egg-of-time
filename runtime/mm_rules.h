/* The game's rules the modern menus show before anything is done: who can wear what and what it would change, what items
 * and techs do from the menu. Any thread: they read a copy of the state (mm_data.h) and the game's constant tables. */
#pragma once

#include "mm_data.h"

int mmr_can_wear(int c, int item);
int mmr_power(int item);                        /* a weapon's attack, a helm's or armor's defense; -1 the others */
int mmr_bonus(int item, int stat[MM_STATS]);    /* the stats it raises, how many */
/* The shop's: a price, for one; how many at most can be bought (for the gold there is, 99 with those worn) or sold. */
int mmr_sellable(int item);
int mmr_cost(const MmData *d, int item, int sell);
int mmr_worn(const MmData *d, int item); /* by how many members */
int mmr_most(const MmData *d, int item, int sell);
int mmr_wearable(const MmData *d, int c, int kind, uint16_t *items, int max); /* in the bag, in the game's order; how many */
void mmr_preview(const MmData *d, int c, int item, int stat[MM_STATS]);       /* the stats with it worn (as they are: -1) */

/* What an item does to a member: hp and mp to add (999: all), a stat to raise (-1 none). */
typedef struct MmUse { int hp, mp, stat, all; } MmUse;
int mmr_item_use(const MmData *d, int item, MmUse *u); /* 0: not from the menu */
int mmr_helps(const MmChar *m, const MmUse *u);        /* it would change something */

enum { MM_TECHS_COUNT = 116 }; /* 1 to 56 single (8 a character), to 101 dual, to 116 triple */
typedef struct MmTech {
    int id, users[3], n, cost[3], part[3]; /* part: the tech each does in it */
    int element; /* fire, water, dark, light; -1 */
    int kind;    /* else the MmStat whose icon it has */
    int known, heal, all;
} MmTech;
MmTech mmr_tech(const MmData *d, int id);
int mmr_techs(const MmData *d, int c, int group, uint8_t *ids, int max); /* group 0 to 2: those known and, single, the next */
int mmr_tech_use(const MmData *d, int c, int id, MmUse *u);              /* healing from the menu, the least of it; 0: no */
