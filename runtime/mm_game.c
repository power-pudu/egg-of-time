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
#define SPEND GAME_ADDR(0x0202c898u, 0x0202c894u)
#define EARN GAME_ADDR(0x0202c874u, 0x0202c870u)
#define TRAIN GAME_ADDR(0x0204c750u, 0x0204c780u)
#define RELEASE GAME_ADDR(0x0204c71cu, 0x0204c74cu)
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
#define WAIT_VBLANK 0x02008fa4u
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

/* Overlay 12's 0x0212ad80 and 0x0212ae00. */
static int trade(CPU *cpu, const MmData *d, int item, int n, int sell) {
    int there = sell && mmr_sellable(item);
    for (int i = 0; !sell && i < MM_STOCK && d->stock[i]; i++) there |= d->stock[i] == item;
    if ((d->number != MM_SHOP && d->number != MM_ARENA_SHOP) || !there || n < 1 || n > mmr_most(d, item, sell)) return 0;
    rt_call_game(cpu, sell ? EARN : SPEND, STATE, (uint32_t)(n * mmr_cost(d, item, sell)), 0);
    call4(cpu, sell ? TAKE_ITEM : ADD_ITEM, STATE, (uint32_t)item, (uint32_t)n, 0);
    return 1;
}

void mm_give_item(CPU *cpu, int item) { call4(cpu, ADD_ITEM, STATE, (uint32_t)item, 1, 0); }

/* As overlay 13's training page does: the item goes with the monster, which is away from then on. */
static int train(CPU *cpu, const MmData *d, int item, int era) {
    if (d->number != MM_ARENA || d->monster.state == MM_AWAY || d->monster.fresh || item < MM_TRAINING || item >= MM_TRAINING + MM_TRAININGS ||
        !count_of(item) || era < 0 || era >= MM_ERAS || !(d->monster.eras >> era & 1)) return 0;
    rt_w16(MM_MONSTER_AT + 0x58, (uint16_t)item);
    call4(cpu, TAKE_ITEM, STATE, (uint32_t)item, 1, 0);
    rt_call_game(cpu, TRAIN, MM_MONSTER_AT, (uint32_t)era, 0);
    return 1;
}

/* ---- the game card's files ---- */

#define ALLOC 0x02023cf4u
#define FREE 0x02023d9cu
#define CARD_NEW GAME_ADDR(0x020455ccu, 0x020455fcu)
#define CARD_END GAME_ADDR(0x02045608u, 0x02045638u)
#define CARD_READ GAME_ADDR(0x02045354u, 0x02045384u)  /* part i to a buffer: 0 good, 2 empty, 3 no card, 4 damaged */
#define CARD_WRITE GAME_ADDR(0x020451acu, 0x020451dcu) /* starts it: 0 */
#define CARD_STEP GAME_ADDR(0x020451f4u, 0x02045224u)  /* 1 written and compared, 3 or 5 failed */
#define COUNT_SAVE GAME_ADDR(0x0202c8d8u, 0x0202c8d4u)
#define PLAY_TIME GAME_ADDR(0x0202c95cu, 0x0202c958u)
#define FILL_FILE GAME_ADDR(0x0202cca0u, 0x0202cc9cu)
#define FILL_COMMON GAME_ADDR(0x0202d76cu, 0x0202d768u)
#define FILL_ENDED GAME_ADDR(0x0202da74u, 0x0202da80u)
#define LOAD_FILE GAME_ADDR(0x0202d7a0u, 0x0202d79cu)
#define LOAD_PLACE GAME_ADDR(0x0202db28u, 0x0202db34u)
#define FRONT GAME_ADDR(0x02073088u, 0x020730a8u)
#define CARD_CHECK GAME_ADDR(0x02044fbcu, 0x02044fecu) /* 3: no card */
#define BAG_FROM GAME_ADDR(0x02040164u, 0x02040194u) /* the bag's places for a kind of item (0 weapons): the first, how many */
#define BAG_ROOM GAME_ADDR(0x02040178u, 0x020401a8u)
#define ITEM_STRING GAME_ADDR(0x02040204u, 0x02040234u)
#define ITEM_FOUND GAME_ADDR(0x0202dec8u, 0x0202ded4u)
#define ADD_FOUND GAME_ADDR(0x0202cf40u, 0x0202cf3cu) /* what the Extras show, to that of a file */
#define CLEAR_ANSWER 0x021233f4u /* overlay 6's, the same in both games */
#define CLEAR_SWORD 0x021247acu  /* the Dreamseeker is to be told of */
#define LAST_FILE (rt_r32(GAME_ADDR(0x020708dcu, 0x020708fcu)) + 0x1f)
enum { FILE_SIZE = 0x2800, COMMON_SIZE = 0x7d8, CARD_SIZE = 0x18, COMMON = 4 };

static uint32_t alloc(CPU *cpu, uint32_t n) { return rt_call_game(cpu, ALLOC, n, 0, 0); }
static void give_back(CPU *cpu, uint32_t p) { if (p) rt_call_game(cpu, FREE, p, 0, 0); }
static uint32_t card_open(CPU *cpu) {
    uint32_t card = alloc(cpu, CARD_SIZE);
    if (card) rt_call_game(cpu, CARD_NEW, card, 0, 0);
    return card;
}
static void card_close(CPU *cpu, uint32_t card) {
    if (card) rt_call_game(cpu, CARD_END, card, 0, 0), give_back(cpu, card);
}

static int read_files(CPU *cpu) {
    uint32_t card = card_open(cpu), to = alloc(cpu, FILE_SIZE);
    for (int i = 0; i < 3; i++) {
        uint32_t got = card && to ? rt_call_game(cpu, CARD_READ, card, (uint32_t)i + 1, to) & 0xff : 3;
        mm_file_read(i, got == 0 ? MM_FILE_GOOD : got == 2 ? MM_FILE_EMPTY : got == 4 ? MM_FILE_BAD : MM_FILE_NO_CARD, to);
    }
    give_back(cpu, to), card_close(cpu, card);
    return 1;
}

/* Part i of the card from a buffer: 0, or start.msg's string that tells the failure (as 0x02147a30). */
static int write_part(CPU *cpu, uint32_t card, int i, uint32_t from) {
    if (rt_call_game(cpu, CARD_WRITE, card, (uint32_t)i, from)) return 43;
    for (;;) {
        uint32_t r = rt_call_game(cpu, CARD_STEP, card, 1, 0);
        if (r == 1) return 0;
        if (r == 3 || r == 5) return r == 3 ? 44 : 45;
        rt_call_game(cpu, WAIT_VBLANK, 0, 0, 0);
    }
}

/* Overlay 12's 0x02147544 to 0x02147fac without its screens: the file, then the part all files share. What it reads
 * back after is for loading one. No state is saved meanwhile: only between the menu's waits (state.c). */
static int save(CPU *cpu, int file) {
    int first = !rt_r8(STATE + 0x4058); /* filling a file sets it */
    uint32_t card = card_open(cpu), a = alloc(cpu, FILE_SIZE), b = alloc(cpu, COMMON_SIZE);
    int failed = 43;
    if (card && a && b) {
        rt_w8(LAST_FILE, (uint8_t)file);
        rt_call_game(cpu, PLAY_TIME, STATE, 0, 0);
        rt_call_game(cpu, COUNT_SAVE, STATE, 0, 0);
        rt_call_game(cpu, FILL_FILE, STATE, a, 0);
        rt_call_game(cpu, FILL_COMMON, STATE, b, 0);
        if (rt_r8(STATE + 0x2511) & 2) rt_call_game(cpu, FILL_ENDED, STATE, a, 0);
        rt_w8(STATE + 0x4059, (uint8_t)file), rt_w16(STATE + 0x4074, (uint16_t)file);
        failed = write_part(cpu, card, file + 1, a);
        if (!failed) failed = write_part(cpu, card, COMMON, b);
    }
    give_back(cpu, b), give_back(cpu, a), card_close(cpu, card);
    read_files(cpu);
    return failed ? -failed : 1 + first;
}

/* Overlay 12's 0x0214814c without its screen. 1, or less start.msg's string that tells the failure. */
static int load(CPU *cpu, int file) {
    uint32_t card = card_open(cpu), a = alloc(cpu, FILE_SIZE);
    int good = card && a && (rt_call_game(cpu, CARD_READ, card, (uint32_t)file + 1, a) & 0xff) == 0;
    if (good) {
        if (rt_r8(a + 0xd7e) & 0x20) rt_w8(a + 0xd70, 0);
        rt_call_game(cpu, LOAD_FILE, STATE, a, 0);
        rt_call_game(cpu, LOAD_PLACE, STATE, a, 0);
        rt_w8(LAST_FILE, (uint8_t)file), rt_w8(STATE + 0x4059, (uint8_t)file);
        rt_w8(LAST_FILE - 0x1f + 0x12, 1); /* the front end looks here for whether a file was loaded */
        rt_w8(rt_r32(rt_r32(GAME_ADDR(0x020708d4u, 0x020708f4u))) + 0x61, 1);
        rt_w32(GAME_ADDR(0x02070948u, 0x02070968u), rt_r32(STATE + 0x118c));
    }
    give_back(cpu, a), card_close(cpu, card);
    return good ? 1 : -28;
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

/* ---- the settings: as overlay 12's 0x02138450, which writes each at once ---- */

void mm_config_write(int setting, int v) {
    uint32_t c = rt_r32(GAME_ADDR(0x020708d0u, 0x020708f0u));
    if (c >> 24 != 0x02) return; /* not made yet */
    #define BITS(AT, SHIFT, N) rt_w8(c + (AT), (uint8_t)((rt_r8(c + (AT)) & ~(((1u << (N)) - 1) << (SHIFT))) | (uint32_t)v << (SHIFT)))
    switch (setting) {
    case MM_CFG_MODE: {
        uint32_t used = rt_r32(GAME_ADDR(0x020708e4u, 0x02070904u));
        BITS(2, 7, 1);
        for (uint32_t i = 0; used >> 24 == 0x02 && i < 0x1e; i++) rt_w8(used + 0x273 + i, 0);
        break;
    }
    case MM_CFG_BATTLE: BITS(0, 6, 1); break;
    case MM_CFG_SPEED: BITS(0, 0, 3); break;
    case MM_CFG_MESSAGES: BITS(1, 3, 3); break;
    case MM_CFG_MEMORY:
        BITS(2, 0, 2);
        v = v == 0 ? 3 : v == 1 ? 2 : v == 2 ? 1 : 0;
        BITS(1, 6, 2);
        break;
    case MM_CFG_BARS: BITS(2, 2, 1); break;
    case MM_CFG_MOVEMENT: BITS(2, 5, 2); break;
    case MM_CFG_MENU_MEMORY: BITS(0, 5, 1); break;
    case MM_CFG_MOVIES: BITS(2, 3, 2), rt_w8(GAME_ADDR(0x02073218u, 0x02073238u), (uint8_t)v); break;
    case MM_CFG_DESIGN: BITS(1, 0, 3); break;
    case MM_CFG_BUTTONS: {
        static const uint8_t at[] = {4, 6, 5, 8}, code[] = {0x80, 0x08, 0x40, 0x04};
        for (int a = 0; a < 4; a++) rt_w8(c + at[a], code[v >> 2 * a & 3]);
        break;
    }
    }
    #undef BITS
}

/* The name entry's Accept (overlay 12's 0x02125ec4, 0x021260f8 and 0x02125f14): refused when empty or another one's, given or
 * default. Crono's and Marle's have a second one made of theirs: his short, and what she is called at the castle. */
#define NAMES (STATE + 0x10c8) /* 16 bytes each */
#define NAMED (STATE + 0x118a) /* a bit each: those the player has seen */
static int name_is(const uint8_t *s, const uint8_t *other) { return !SDL_strncmp((const char *)s, (const char *)other, 16); }
static const uint8_t *names_now(int c) {
    static uint8_t s[16];
    for (uint32_t i = 0; i < 16; i++) s[i] = (uint8_t)rt_r8(NAMES + 16 * (uint32_t)c + i);
    return s;
}
static int give_name(const MmData *d, const MmReq *r) {
    enum { SPACE = 0x8140, SHORT = 8, CASTLE = 9 };
    const uint32_t in[3] = {(uint32_t)r->a, (uint32_t)r->b, (uint32_t)r->c};
    uint8_t s[24] = {0};
    int from = 0, to = 6, c = d->mode;
    #define LETTER(i) (in[(i) / 2] >> 16 * ((i) & 1) & 0xffff)
    if (d->number != MM_NAME) return 0;
    while (to > 0 && (!LETTER(to - 1) || LETTER(to - 1) == SPACE)) to--;
    while (from < to && LETTER(from) == SPACE) from++;
    int n = to - from;
    if (!n) return 0;
    for (int i = 0; i < n; i++) s[2 * i] = (uint8_t)(LETTER(from + i) >> 8), s[2 * i + 1] = (uint8_t)LETTER(from + i);
    #undef LETTER
    uint32_t named = rt_r16(NAMED);
    for (int o = 0; o < 8; o++) {
        if (o == c) continue;
        if (named >> o & 1) {
            if (name_is(s, names_now(o))) return 0;
        } else for (int l = 0; l < (d->level ? 3 : 2); l++) if (name_is(s, mm_name_default(l, o))) return 0;
    }
    for (uint32_t i = 0; i < 16; i++) rt_w8(NAMES + 16 * (uint32_t)c + i, s[i]);
    named |= 1u << c;
    if (c == 0) {
        for (uint32_t i = 0; i < 16; i++) rt_w8(NAMES + 16 * SHORT + i, i < (d->level ? 12 : 4) ? s[i] : 0);
        named |= 1u << SHORT;
    }
    if (c == 1) {
        static const uint8_t nadia[] = {0x82, 0x6d, 0x82, 0x81, 0x82, 0x84, 0x82, 0x89, 0x82, 0x81}, dia[] = {0x83, 0x66, 0x83, 0x42, 0x83, 0x41},
                             marledia[] = {0x82, 0x6c, 0x82, 0x81, 0x82, 0x92, 0x82, 0x8c, 0x82, 0x85, 0x82, 0x84, 0x82, 0x89, 0x82, 0x81};
        uint8_t castle[20] = {0}; /* the longest goes past its sixteen, as the game writes it */
        if (d->level == 1) memcpy(castle, nadia, sizeof nadia);
        else if (d->level) memcpy(castle, marledia, sizeof marledia);
        else n = SDL_min(n, 3), memcpy(castle, s, 2 * (size_t)n), memcpy(castle + 2 * n, dia, sizeof dia);
        for (uint32_t i = 0; i < sizeof castle; i++) rt_w8(NAMES + 16 * CASTLE + i, castle[i]);
        named |= 1u << CASTLE;
    }
    rt_w16(NAMED, (uint16_t)named);
    return 1;
}

/* What is saved of a completed game in the file it was played from, as overlay 6's 0x02122eac: 0, or start.msg's string that
 * tells the failure. */
static int save_ending(CPU *cpu, int ending) {
    enum { SWORD = 0x60, NO_FILE = 0x68, FAILED, NOT_WRITTEN = 0x6b };
    int slot = (int)rt_r8(STATE + 0x4059), failed = NO_FILE;
    uint32_t card = card_open(cpu), a = alloc(cpu, FILE_SIZE), b = alloc(cpu, COMMON_SIZE);
    if (card && a && b && slot < 3 && (rt_call_game(cpu, CARD_READ, card, (uint32_t)slot + 1, a) & 0xff) == 0) {
        rt_w8(FRONT + 0x191, 1);
        if (ending == 13) { /* the Dreamseeker, unless they have it */
            uint32_t from = rt_call_game(cpu, BAG_FROM, 0, 0, 0), to = from + rt_call_game(cpu, BAG_ROOM, 0, 0, 0);
            int have = rt_r16(a + 0x48e) == SWORD;
            for (uint32_t i = from; i < to && !have; i++) have = rt_r16(a + 0x6fc + 4 * i) == SWORD;
            for (uint32_t i = from; i < to && !have; i++) {
                if (rt_r8(a + 0x6fe + 4 * i)) continue;
                rt_w16(a + 0x6fc + 4 * i, SWORD), rt_w8(a + 0x6fe + 4 * i, 1), have = 1;
                rt_call_game(cpu, ITEM_FOUND, STATE, rt_call_game(cpu, ITEM_STRING, SWORD, 0, 0), 0);
            }
        }
        rt_call_game(cpu, ADD_FOUND, a + 0x20ac, STATE + 0x2486, 0);
        rt_w16(a + 0xd54, rt_r16(STATE + 0x1184)), rt_w8(a + 0x423, rt_r8(a + 0x423) | 0x45);
        rt_call_game(cpu, COUNT_SAVE, STATE, 0, 0);
        rt_w16(a + 0xd48, rt_r16(STATE + 0x1178));
        failed = write_part(cpu, card, slot + 1, a) ? NOT_WRITTEN : 0;
        if (!failed) {
            rt_call_game(cpu, FILL_COMMON, STATE, b, 0);
            if (write_part(cpu, card, COMMON, b)) failed = FAILED;
        }
    }
    give_back(cpu, b), give_back(cpu, a), card_close(cpu, card);
    return failed;
}

/* The page after the credits, on from where it is (overlay 6's 0x02122cd4 and 0x02122df0). 2: it is over. */
static int clear(CPU *cpu, int no) {
    uint32_t o = (uint32_t)mm_front.level, at = o + MM_CLEAR_AT;
    int s = (int)rt_r8(at + 2), next = s;
    switch (s) {
    case MM_CLEAR_VORTEX: case MM_CLEAR_ENDING: case MM_CLEAR_EXTRAS: case MM_CLEAR_SWORD:
        if (rt_call_game(cpu, CLEAR_SWORD, o, 0, 0) && s != MM_CLEAR_VORTEX && s != MM_CLEAR_EXTRAS) next = s == MM_CLEAR_ENDING ? MM_CLEAR_SWORD : MM_CLEAR_SAVE;
        else next = rt_r8(at + 1) && s != MM_CLEAR_SWORD ? s + 1 : MM_CLEAR_SAVE;
        break;
    case MM_CLEAR_SAVE: case MM_CLEAR_OVERWRITE: case MM_CLEAR_TITLE:
        rt_w8(at + 6, (uint8_t)no);
        if (s == MM_CLEAR_SAVE && !no && rt_call_game(cpu, CARD_CHECK, o + 0x3844, 1, 0) == 3) next = MM_CLEAR_FAILED, mm_front.mode = 0x68;
        else rt_call_game(cpu, CLEAR_ANSWER, o, 0, 0), next = (int)rt_r8(at + 3); /* no file: it makes the next game's here */
        break;
    case MM_CLEAR_SAVING:
        next = MM_CLEAR_SAVED;
        if (rt_r8(at + 9)) break;
        mm_front.mode = save_ending(cpu, (int)rt_r8(at));
        if (mm_front.mode) next = MM_CLEAR_FAILED;
        else rt_w8(at + 9, 1);
        break;
    case MM_CLEAR_SAVED: next = MM_CLEAR_TITLE, rt_w8(at + 6, 1); break;
    }
    rt_w8(at + 2, (uint8_t)next), rt_w8(at + 3, (uint8_t)next);
    return next == MM_CLEAR_OVER ? 2 : 1;
}

int mm_act(CPU *cpu, const MmReq *r) {
    const MmData *d = mm_snapshot(cpu);
    MmUse u;
    switch ((int)r->kind) {
    case MM_REQ_EQUIP: return equip(cpu, r->a, r->b, r->c);
    case MM_REQ_SORT:
        for (int k = SDL_max(r->a, 0); k <= (r->a < 0 ? MM_KINDS - 1 : r->a); k++) rt_call_game(cpu, SORT_ITEMS, STATE, (uint32_t)k, 0);
        return 1;
    case MM_REQ_MOVE: { /* each kind has its places in the bag */
        uint32_t a = STATE + 0xb2c + 4 * (uint32_t)r->a, b = STATE + 0xb2c + 4 * (uint32_t)r->b, was;
        if (r->a < 0 || r->b < 0 || r->a >= MM_BAG || r->b >= MM_BAG || !d->bag[r->a].count || !d->bag[r->b].count || MM_KIND(d->bag[r->a].item) != MM_KIND(d->bag[r->b].item)) return 0;
        was = rt_r32(a), rt_w32(a, rt_r32(b)), rt_w32(b, was);
        return 1;
    }
    case MM_REQ_ITEM:
        if (!count_of(r->a) || !mmr_item_use(d, r->a, &u)) return 0;
        if (r->a == 0x400d) ambrosia(cpu, &u);
        return apply(cpu, d, u, r->b, r->a, -1, 0);
    case MM_REQ_TECH: return mmr_tech_use(d, r->a, r->b, &u) && apply(cpu, d, u, r->c, 0, r->a, mmr_tech(d, r->b).cost[0]);
    case MM_REQ_FILES: return read_files(cpu);
    case MM_REQ_SAVE: return r->a >= 0 && r->a < 3 && (d->can_save || d->number == MM_SAVE) ? save(cpu, r->a) : -43;
    case MM_REQ_LOAD: return d->number == MM_LOAD && r->a >= 0 && r->a < 3 ? load(cpu, r->a) : -28;
    case MM_REQ_BUY: case MM_REQ_SELL: return trade(cpu, d, r->a, r->b, r->kind == MM_REQ_SELL);
    case MM_REQ_NAME: return give_name(d, r);
    case MM_REQ_CLEAR: return d->number == MM_CLEAR ? clear(cpu, r->a) : 0;
    case MM_REQ_TRAIN: return train(cpu, d, r->a, r->b);
    case MM_REQ_RELEASE:
        if (d->number != MM_ARENA || d->monster.state == MM_AWAY || d->monster.fresh) return 0;
        rt_call_game(cpu, RELEASE, MM_MONSTER_AT, 0, 0);
        return 1;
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
