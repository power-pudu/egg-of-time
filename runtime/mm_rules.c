/* The game's menu rules (mm_rules.h), after overlay 12 and arm9: what can be worn 0x020403ec, its order 0x0213e5d0, the
 * stats 0x0202b5e8, the items' effects 0x021339ac, the techs' 0x02133c40 and their cost 0x02044cb0. Read from the game's
 * tables, which the Japanese game has 0x20 further. */
#include "mm_rules.h"

#include <string.h>

#include <SDL3/SDL.h>

#include "rt.h"

static int t8(uint32_t a) { return (int)rt_r8(GAME_ADDR(a, a + 0x20)); }

/* An item's two records, by kind: its value; who wears it (and its bonus). */
static uint32_t value_of(int item) {
    static const uint32_t at[] = {0x0206087c, 0x0205fd74, 0x0205fcfc};
    return at[MM_KIND(item)] + (uint32_t)(item & 0xfff) * (MM_KIND(item) ? 3 : 5);
}
static uint32_t wear_of(int item) {
    static const uint32_t at[] = {0x02060aa8, 0x020606ec, 0x02060450, 0x02060588};
    return at[MM_KIND(item)] + (uint32_t)(item & 0xfff) * (MM_KIND(item) == MM_ACCESSORY ? 6 : 8);
}

int mmr_can_wear(int c, int item) { return MM_KIND(item) <= MM_ACCESSORY && t8(wear_of(item) + 4) & 0x80 >> c; }
int mmr_power(int item) { return MM_KIND(item) < MM_ACCESSORY ? t8(value_of(item)) : -1; }

/* The bonus record: which stats, how much. */
static int bonus_of(int item, int *flags) {
    int b = 0;
    if (MM_KIND(item) < MM_ACCESSORY) b = t8(wear_of(item) + 5);
    else {
        uint32_t r = 0x02060024 + 4 * (uint32_t)(item & 0xfff);
        if (t8(r + 1) & 0x40) b = t8(r + 2);
    }
    *flags = t8(0x0205fb94 + 2 * (uint32_t)b);
    return t8(0x0205fb95 + 2 * (uint32_t)b);
}
static const struct { uint8_t flag, stat; } BONUS[] = {{0x80, MM_STRENGTH}, {0x40, MM_SPEED}, {0x20, MM_STAMINA}, {0x10, MM_ACCURACY},
                                                       {0x08, MM_EVASION}, {0x04, MM_MAGIC}, {0x02, MM_MDEFENSE}};
int mmr_bonus(int item, int stat[MM_STATS]) {
    int flags, v = bonus_of(item, &flags), n = 0;
    memset(stat, 0, MM_STATS * sizeof *stat);
    for (size_t i = 0; i < SDL_arraysize(BONUS); i++) if (flags & BONUS[i].flag) stat[BONUS[i].stat] = v, n++;
    return n;
}

/* After overlay 12's 0x0212c1e0 (prices), 0x0212c27c (how many) and 0x0212c49c (what is not sold). */
static uint32_t trade_of(int item) { return MM_KIND(item) == MM_CONSUMABLE ? 0x02060110 + 6 * (uint32_t)(item & 0xfff) : wear_of(item); }
int mmr_sellable(int item) { return MM_KIND(item) != MM_ACCESSORY && MM_KIND(item) <= MM_CONSUMABLE && !(t8(trade_of(item)) & 4); }
int mmr_cost(const MmData *d, int item, int sell) {
    int price = t8(trade_of(item) + 2) | t8(trade_of(item) + 3) << 8;
    if (sell) return price / 2;
    int64_t v = (int64_t)price * d->rate;
    return v >> 24 ? 65000 : (int)((v + 255) / 256);
}
int mmr_worn(const MmData *d, int item) {
    int n = 0;
    for (int i = 0; i < 9 && MM_KIND(item) <= MM_ACCESSORY; i++) n += d->place[i] >= 0 && d->ch[d->place[i]].gear[MM_KIND(item)] == item;
    return n;
}
int mmr_most(const MmData *d, int item, int sell) {
    int count = 0, cost = mmr_cost(d, item, sell);
    for (int i = 0; i < MM_BAG; i++) if (d->bag[i].item == item) count = d->bag[i].count;
    int n = sell ? count : 99 - count - mmr_worn(d, item);
    if (cost) n = SDL_min(n, (sell ? MM_MOST_GOLD - d->gold : d->gold) / cost);
    return SDL_max(n, 0);
}

int mmr_wearable(const MmData *d, int c, int kind, uint16_t *items, int max) {
    int n = 0;
    if (kind == MM_WEAPON && c == 5) return 0; /* Ayla: her fists */
    for (int i = 0; i < MM_BAG && n < max; i++) {
        int item = d->bag[i].item;
        if (MM_KIND(item) != kind || !d->bag[i].count || !mmr_can_wear(c, item) || item == d->ch[c].gear[kind]) continue;
        int at = 0; /* the strongest first, then the later number; accessories by number */
        for (; at < n; at++) {
            int p = mmr_power(items[at]), q = mmr_power(item);
            if (kind == MM_ACCESSORY ? items[at] > item : p < q || (p == q && items[at] < item)) break;
        }
        memmove(items + at + 1, items + at, (size_t)(n - at) * sizeof *items);
        items[at] = (uint16_t)item, n++;
    }
    return n;
}

void mmr_preview(const MmData *d, int c, int item, int stat[MM_STATS]) {
    const MmChar *m = &d->ch[c];
    int gear[4];
    for (int k = 0; k < 4; k++) gear[k] = m->gear[k];
    if (item >= 0) gear[MM_KIND(item)] = item;
    memcpy(stat, m->base, MM_STATS * sizeof *stat);
    for (int k = 0; k < 4; k++) {
        int add[MM_STATS];
        mmr_bonus(gear[k], add);
        for (int s = MM_MDEFENSE; s < MM_STATS; s++) stat[s] = SDL_min(stat[s] + add[s], s == MM_SPEED ? 16 : 99);
    }
    if (gear[MM_ACCESSORY] == 0x3014) stat[MM_EVASION] = SDL_min(stat[MM_EVASION] * 2, 99); /* Third Eye */
    int w = t8(value_of(gear[MM_WEAPON])), a;
    if (c == 1 || c == 2) a = (w + stat[MM_ACCURACY]) * 2 / 3;
    else if (c == 5) a = ((int)rt_r16(GAME_ADDR(0x0205ff5cu, 0x0205ff7cu) + 2 * (uint32_t)m->level) + stat[MM_STRENGTH] * 16) / 9;
    else a = (stat[MM_STRENGTH] * 12 + w * 5) / 9;
    stat[MM_ATTACK] = SDL_min(a, 255);
    stat[MM_DEFENSE] = SDL_min(stat[MM_STAMINA] + t8(value_of(gear[MM_ARMOR])) + t8(value_of(gear[MM_HELM])), 255);
}

int mmr_item_use(const MmData *d, int item, MmUse *u) {
    *u = (MmUse){0, 0, -1, 0};
    if (MM_KIND(item) != MM_CONSUMABLE) return 0;
    uint32_t i = (uint32_t)(item & 0xfff), r = 0x02060110 + 6 * i, e = 0x0205feb0 + 4 * i;
    if (!(t8(r) & 2) || (item == 0x400c && !d->can_save)) return 0; /* a Shelter: where the game can be saved */
    u->all = (t8(r + 4) & 0x7f) == 1;
    int flags = t8(e), what = t8(e + 1), v = (t8(e + 2) & 0xf) * (t8(e + 3) & 0x3f);
    if ((t8(e + 2) & 0xf) == 0xf) v = 999;
    if (flags & 0x80) u->hp = what & 0x80 ? v : 0, u->mp = what & 0x40 ? v : 0;
    if (flags & 0x08) u->hp = u->mp = 999;
    if (flags & 0x02) u->stat = item == 0x4011 ? MM_STRENGTH : item == 0x4012 ? MM_MAGIC : MM_SPEED;
    if (flags & 0x10) u->hp = 1, u->mp = 1; /* an Ambrosia: chance says what */
    return 1;
}
int mmr_helps(const MmChar *m, const MmUse *u) {
    return (u->hp && m->hp < m->hp_max) || (u->mp && m->mp < m->mp_max) || (u->stat >= 0 && m->stat[u->stat] < (u->stat == MM_SPEED ? 16 : 99));
}

MmTech mmr_tech(const MmData *d, int id) {
    MmTech t = {.id = id, .element = -1};
    uint32_t r = 0x02061420 + 15 * (uint32_t)id;
    int i = id - 1, bits = t8(r + 3), flags = t8(0x02060fd4 + 2 * (uint32_t)id);
    if (id <= 56) t.users[t.n++] = i / 8, t.known = d->techs[i / 8] >> (7 - i % 8) & 1;
    else {
        for (uint32_t k = 0; k < 3; k++) {
            int c = t8(0x02060f3c + 3 * (uint32_t)(t8(r) & 0x7f) + k);
            if (c < MM_CHARACTERS) t.users[t.n++] = c;
        }
        t.known = id <= 101 ? d->techs[7 + (id - 57) / 3] >> (7 - (id - 57) % 3) & 1 : d->techs[0x16 + id - 102] >> 7;
    }
    for (int k = 0; k < t.n; k++) t.part[k] = t8(r + 5 + (uint32_t)k) & 0x7f, t.cost[k] = t8(0x02060ef4 + (uint32_t)t.part[k]);
    for (int a = 0; a < t.n; a++) /* by character, their costs with them */
        for (int b = a + 1; b < t.n; b++)
            if (t.users[a] > t.users[b]) {
                int u = t.users[a], c = t.cost[a], p = t.part[a];
                t.users[a] = t.users[b], t.cost[a] = t.cost[b], t.part[a] = t.part[b], t.users[b] = u, t.cost[b] = c, t.part[b] = p;
            }
    for (int k = 0; k < t.n; k++) { /* the Studs and the Champion's Badge */
        int a = d->ch[t.users[k]].gear[MM_ACCESSORY];
        if (a == 0x300e || a == 0x3029) t.cost[k] = (t.cost[k] + 1) / 2;
        if (a == 0x300f) t.cost[k] = (t.cost[k] + 3) / 4;
    }
    static const uint8_t bit[] = {0x10, 0x20, 0x40, 0x80};
    for (int e = 3; e >= 0; e--) if (bits & bit[e]) t.element = e;
    if (bits & 0x80) t.element = 3;
    /* Cure's like, and Raise, Life Line: a heart */
    t.kind = bits & 4 ? MM_ATTACK : flags & 0x80 || id == 6 || id == 16 || id == 103 ? MM_STAMINA : MM_MAGIC;
    t.heal = t8(r + 14) & 1 ? t8(0x020610c1 + 12 * (uint32_t)(t8(r + 5) & 0x7f)) & 0x1f : 0;
    t.all = flags == 0x81;
    return t;
}

int mmr_techs(const MmData *d, int c, int group, uint8_t *ids, int max) {
    int n = 0, next = 0;
    for (int id = group ? group == 1 ? 57 : 102 : 8 * c + 1; id <= (group ? group == 1 ? 101 : 116 : 8 * c + 8) && n < max; id++) {
        MmTech t = mmr_tech(d, id);
        int in = 0;
        for (int k = 0; k < t.n; k++) in |= t.users[k] == c;
        if (in && (t.known || (!group && !next++))) ids[n++] = (uint8_t)id;
    }
    return n;
}

int mmr_tech_use(const MmData *d, int c, int id, MmUse *u) {
    MmTech t = mmr_tech(d, id);
    int in = 0;
    for (int i = 0; i < 3; i++) in |= d->place[i] == c;
    *u = (MmUse){t.heal * d->ch[c].stat[MM_MAGIC], 0, -1, t.all};
    return in && id <= 56 && t.known && t.heal && d->ch[c].mp >= t.cost[0];
}
