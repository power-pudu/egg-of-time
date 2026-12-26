/* The modern menus' changes to the game (mm_game.h). Its own menu does these in overlay 12, which is never loaded here: the
 * steps are the same, and what lies in arm9 is called. */
#include "mm_game.h"

#include <SDL3/SDL.h>

#include "mm_data.h"
#include "mm_rules.h"
#include "rt.h"

#define STATE GAME_ADDR(0x02072088u, 0x020720a8u)
#define ADD_ITEM GAME_ADDR(0x0202c278u, 0x0202c274u)
#define TAKE_ITEM GAME_ADDR(0x0202c3bcu, 0x0202c3b8u)
#define SORT_ITEMS GAME_ADDR(0x0202c454u, 0x0202c450u)
#define PREVIEW GAME_ADDR(0x0202b5e8u, 0x0202b5e4u)
#define ADD_HP GAME_ADDR(0x0202b384u, 0x0202b380u)
#define ADD_MP GAME_ADDR(0x0202b3acu, 0x0202b3a8u)
#define SET_MP GAME_ADDR(0x0202b304u, 0x0202b300u)
#define ADD_STRENGTH GAME_ADDR(0x0202b3d4u, 0x0202b3d0u)
#define ADD_MAGIC GAME_ADDR(0x0202b440u, 0x0202b43cu)
#define ADD_SPEED GAME_ADDR(0x0202b40cu, 0x0202b408u)
#define RANDOM GAME_ADDR(0x0202e778u, 0x0202e784u) /* number i of its 256 */
#define SET_PLACE GAME_ADDR(0x0202a700u, 0x0202a6fcu)
#define FLAG GAME_ADDR(0x0202cb6cu, 0x0202cb68u)
#define SOUND GAME_ADDR(0x020445f0u, 0x02044620u)
#define FRAMES 0x027ffc3cu

static uint32_t call4(CPU *cpu, uint32_t f, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    cpu->r[3] = d;
    return rt_call_game(cpu, f, a, b, c);
}
static uint32_t record(int c) { return STATE + 0x88c + 0x60u * (uint32_t)c; }
static int count_of(int item) {
    for (uint32_t i = 0; i < MM_BAG; i++) if ((int)rt_r16(STATE + 0xb2c + 4 * i) == item) return rt_r8(STATE + 0xb2e + 4 * i);
    return 0;
}

/* Overlay 12's 0x0213e9bc. */
static int equip(CPU *cpu, int c, int kind, int item) {
    static const uint32_t set[2][4] = {{0x0202b478, 0x0202b4c0, 0x0202b508, 0x0202b550}, {0x0202b474, 0x0202b4bc, 0x0202b504, 0x0202b54c}};
    if (kind < 0 || kind > 3 || MM_KIND(item) != kind || !mmr_can_wear(c, item) || !count_of(item)) return 0;
    uint32_t old = rt_r16(record(c) + 0x32 + 2 * (uint32_t)kind);
    rt_call_game(cpu, set[RT_JAPAN ? 1 : 0][kind], STATE, (uint32_t)c, (uint32_t)item);
    call4(cpu, TAKE_ITEM, STATE, (uint32_t)item, 1, 0);
    if (old & 0xfff) call4(cpu, ADD_ITEM, STATE, old, 1, 0);
    return 1;
}

static uint32_t random_byte(CPU *cpu, uint32_t i) { return rt_call_game(cpu, RANDOM, i & 0xff, 0, 0) & 0xff; }

/* What an Ambrosia is this time: all of both in 5 of 100, all HP in 15, 30 MP in 30, else 50 HP. */
static void ambrosia(CPU *cpu, MmUse *u) {
    uint32_t v = random_byte(cpu, rt_r32(FRAMES)) * 100 >> 8;
    u->hp = v < 20 ? 999 : v < 50 ? 0 : 50, u->mp = v < 5 ? 999 : v < 20 ? 0 : v < 50 ? 30 : 0;
}

/* On the member at `place`, or the three: 0x02146780 with 0x02146968, and 0x0214efe4 for a tech (caster, its cost; hp then
 * is the least it heals, to which chance adds). */
static int apply(CPU *cpu, const MmData *d, MmUse u, int place, int item, int caster, int cost) {
    int helps = 0, magic = caster >= 0 ? d->ch[caster].stat[MM_MAGIC] : 0;
    for (int i = 0; i < 3; i++) if (d->place[i] >= 0 && (u.all || i == place)) helps |= mmr_helps(&d->ch[d->place[i]], &u);
    if (!helps) return 0;
    if (item) call4(cpu, TAKE_ITEM, STATE, (uint32_t)item, 1, 0);
    else rt_call_game(cpu, SET_MP, STATE, (uint32_t)caster, (uint32_t)(d->ch[caster].mp - cost));
    rt_call_game(cpu, SOUND, u.mp && !u.hp ? 7 : 6, 0, 0);
    uint32_t chance = rt_r32(FRAMES);
    for (int i = 0; i < 3; i++) {
        int c = d->place[i];
        if (c < 0 || (!u.all && i != place)) continue;
        int hp = u.hp;
        if (caster >= 0) hp = SDL_min(hp + ((magic + 1) * (int)random_byte(cpu, chance + (uint32_t)i) >> 8), 999);
        if (hp) rt_call_game(cpu, ADD_HP, STATE, (uint32_t)c, (uint32_t)hp);
        if (u.mp) rt_call_game(cpu, ADD_MP, STATE, (uint32_t)c, (uint32_t)u.mp);
        if (u.stat >= 0) rt_call_game(cpu, u.stat == MM_STRENGTH ? ADD_STRENGTH : u.stat == MM_MAGIC ? ADD_MAGIC : ADD_SPEED, STATE, (uint32_t)c, 1);
    }
    return 1;
}

int mm_act(CPU *cpu, const MmReq *r) {
    const MmData *d = mm_snapshot(cpu);
    MmUse u;
    switch ((int)r->kind) {
    case MM_REQ_EQUIP: return equip(cpu, r->a, r->b, r->c);
    case MM_REQ_SORT: rt_call_game(cpu, SORT_ITEMS, STATE, (uint32_t)r->a, 0); return 1;
    case MM_REQ_ITEM:
        if (!count_of(r->a) || !mmr_item_use(d, r->a, &u)) return 0;
        if (r->a == 0x400d) ambrosia(cpu, &u);
        return apply(cpu, d, u, r->b, r->a, -1, 0);
    case MM_REQ_TECH: return mmr_tech_use(d, r->a, r->b, &u) && apply(cpu, d, u, r->c, 0, r->a, mmr_tech(d, r->b).cost[0]);
    case MM_REQ_SWAP:
        if (d->place[r->a] < 0 || d->place[r->b] < 0 || d->fixed[r->a] || d->fixed[r->b]) return 0;
        rt_call_game(cpu, SET_PLACE, STATE, (uint32_t)r->a, (uint32_t)d->place[r->b]);
        rt_call_game(cpu, SET_PLACE, STATE, (uint32_t)r->b, (uint32_t)d->place[r->a]);
        return 1;
    }
    return 0;
}

void mm_check(CPU *cpu) {
    static const uint8_t at[MM_STATS] = {9, 10, 8, 2, 5, 3, 4, 6, 7};
    const MmData *d = mm_snapshot(cpu);
    int tried = 0, wrong = 0, stale = 0;
    uint32_t sp = cpu->r[13];
    cpu->r[13] = sp - 0x40;
    for (int c = 0; c < MM_CHARACTERS; c++) {
        int now[MM_STATS];
        mmr_preview(d, c, -1, now);
        for (int s = 0; s < MM_STATS; s++) if (now[s] != d->ch[c].stat[s]) rt_log("menu check: character %d stat %d is stored as %d, their gear makes %d", c, s, d->ch[c].stat[s], now[s]), stale++;
        for (int kind = 0; kind < 4; kind++) {
            static const int last[] = {100, 39, 28, 48};
            for (int i = 0; i <= last[kind]; i++) {
                int item = kind << 12 | i, ours[MM_STATS];
                if (kind == MM_WEAPON && c == 5) continue;
                mmr_preview(d, c, item, ours);
                rt_w32(cpu->r[13], 1); /* the fifth: only a look */
                call4(cpu, PREVIEW, STATE, (uint32_t)c, (uint32_t)item, sp - 0x20);
                tried++;
                for (int s = 0; s < MM_STATS; s++) {
                    if ((int)rt_r8(sp - 0x20 + at[s]) == ours[s]) continue;
                    if (wrong++ < 20) rt_log("menu check: character %d with 0x%04x: stat %d is %d, ours %d", c, item, s, rt_r8(sp - 0x20 + at[s]), ours[s]);
                }
            }
        }
    }
    cpu->r[13] = sp;
    rt_log("menu check: %d pieces tried, %d stats wrong; %d stored stats not from the gear worn", tried, wrong, stale);
}
