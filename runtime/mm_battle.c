/* The battles' windows in the modern style (mm_battle.h).
 *
 * In Classic mode the windows are an object of overlay 14, with two routines a frame:
 *   - 0x0219a780 follows the battle's menu: draws names, numbers and lists into tiles, places the sprites;
 *   - 0x0219ad38 sends all that to be shown.
 * Neither is run with modern windows, only the first one's few states of its own are kept (WINDOWS_*): when the
 * battle's start has the windows come up, and when its end takes them away. The menu itself, its keys and its choices,
 * is overlay 3's, untouched but for:
 *   - 0x0214433c, which says which techs can be used: of the three in view only; of them all here, as it does for the
 *     DS mode's menu;
 *   - the Japanese game's lists of two columns, which are of one here: the routines that build and walk them read the
 *     language, and are told another.
 * What is chosen, in which list, by whom and on whom is all in the battle's memory (BATTLE + ...): a copy of what is to be
 * drawn is taken each frame of the game's, and the host thread draws it.
 *
 * A battle of the DS mode is the same one: Game Mode is held at Classic from its start (mode_held) and put back after it.
 * Its menu is a page on the bottom screen (mm_battle_page_draw), and over the field are only the gauges under the
 * fighters. Overlay 15, the DS's own menu, is not loaded. */
#include "mm_battle.h"

#include <string.h>

#include "attract.h"
#include "auto_battle.h"
#include "battle_ui.h"
#include "dispatch.h"
#include "display.h"
#include "mm_data.h"
#include "mm_draw.h"
#include "mm_rules.h"
#include "mm_ui.h"
#include "modern_menu.h"
#include "single_screen.h"
#include "ui_text.h"

#define UPDATE 0x0219a780u /* overlays 3 and 14 are at the same addresses in both games */
#define SHOW 0x0219ad38u
#define DRAW_ALL 0x0219af9cu
#define TECHS_USABLE 0x0214433cu
#define MENU_FRAME 0x021621f0u
#define MENU_STATE 0x02144028u
#define LISTS_BUILD 0x02153eecu
#define TEXTS GAME_ADDR(0x02070908u, 0x02070928u)
#define LAYER_SHOW GAME_ADDR(0x0203d2d8u, 0x0203d308u)
#define SOUND_EFFECT GAME_ADDR(0x020445f0u, 0x02044620u)
#define TEXT_CLEAR GAME_ADDR(0x0203cdb4u, 0x0203cde4u)
#define SPRITE_SHOW GAME_ADDR(0x02034380u, 0x0203438cu)
#define SCENE_SPRITE_SHOW GAME_ADDR(0x0210ac20u, 0x0210ac40u)
#define SCENE GAME_ADDR(0x0210c2f8u, 0x0210c318u)
#define ROOM rt_r32(GAME_ADDR(0x0207b518u, 0x0207b538u))
#define KEYS rt_r32(GAME_ADDR(0x0207b520u, 0x0207b540u)) /* +0xec: the windows are at the bottom */
#define CONFIG rt_r32(GAME_ADDR(0x020708d0u, 0x020708f0u)) /* 0: bit 7 no help messages, +2: bit 7 Classic */
#define LANGUAGE GAME_ADDR(0x02073214u, 0x02073234u)
#define BATTLE rt_r32(GAME_ADDR(0x02118c0cu, 0x02118c2cu)) /* +0x80 a place: the character, HP, most HP, MP, most MP */
#define NO_HELP 0x167c /* of the battle: 0x80 when Help Messages is off: the lists' lines are not put in the message bar */
#define TECHS GAME_ADDR(0x02118c40u, 0x02118c60u) /* 0xa0 a place, 8 a tech: its number, 2: bit 7 no use, 3: MP by place (bit 7 not in it) */
#define ITEMS GAME_ADDR(0x02118e20u, 0x02118e40u) /* 6 each: the item, bit 7 of 3 no use, 4 how many */
#define ITEMS_LAST 0x1952 /* of the battle: how far down the items' list goes, of the three in view the first one */
#define BATTLE_START GAME_ADDR(0x02109a24u, 0x02109a44u)
#define GAUGES rt_r32(GAME_ADDR(0x02118c10u, 0x02118c30u)) /* +0x65a: those under the fighters are up, +0x65b a place: its */
#define FIGHTERS_AT GAME_ADDR(0x020745dcu, 0x020745fcu)        /* 0x58 each: +0x54 x, +0x56 y on the screen */
#define PLACES_AT rt_r32(GAME_ADDR(0x020708d4u, 0x020708f4u)) /* +0xb2 + 2 a place: twice its sprite's number */
#define DESIGN GAME_ADDR(0x02072909u, 0x02072929u)

/* The windows' object: which state, how far in it. */
enum { WINDOWS_STATE, WINDOWS_STEP = 4, COMING = 3, GOING = 4, GONE = 2 /* GOING's last step */, OURS = 0x4d4d /* a step of none of the game's: modern ones are up */ };
enum { PLACES = 3, FOES = 3, IN_BAG = 256, IN_VIEW = 3 /* of the game's */, LAST_THEIRS = 0xfa, LIST_MAX = 20, NOBODY = 0x80 };
enum { NO_LIST, TECH_LIST, ITEM_LIST };
enum { LIST_FIT = 6 /* rows of a list */, FIGHTERS = 11 /* the party, then the enemies */ };

typedef struct Member { int8_t there, c; uint8_t ready, combo; int hp, hp_max, mp, mp_max, wait /* 0 to 256, 0 ready */; } Member;
typedef struct Row { uint16_t id; uint8_t count, off, cost[PLACES]; } Row; /* cost: bit 7 not in it */
typedef struct Windows {
    uint64_t frame; /* when it was last set, 0: not to be seen */
    int design, bottom, acting, command, list, aiming, target;
    int foe[FOES]; /* -1 none */
    int kind[FIGHTERS - PLACES], can, aimed; /* the enemies' names; who can be aimed at, who is: a bit each */
    Member m[PLACES];
    int rows, first, chosen; /* of the list: how many there are, the first in view, the one under the hand (of them all) */
    Row row[IN_BAG], pick;      /* pick: the tech or item chosen */
    int gauge, gx[PLACES], gy[PLACES]; /* under the fighters: a bit each, and where, in the screen's pixels */
} Windows;
static Windows shown;
static SDL_SpinLock lock;
enum { LATE = 60 }; /* frames of the game's it stays up while the game's own are late (mm_dialog.c) */
static int up; /* game thread */

/* ---- game thread ---- */

static int modern_now(void) { return mm_modern() && !attract_running(); }
int mm_battle_modern(void) { return up && rt_overlay_resident(3) && rt_overlay_resident(14); }
static int mode_held; /* this battle is one of the DS mode's */
int mm_battle_paged(void) { return mode_held && rt_overlay_resident(3) && rt_overlay_resident(14); }
int *mm_battle_mode_held(void) { return &mode_held; }
RT_API void rt_ct_battle_start(CPU *cpu);
void rt_ct_battle_start(CPU *cpu) {
    uint32_t mode = rt_r8(CONFIG + 2);
    if (!cpu->resume_pc && modern_now() && !(mode & 0x80)) rt_w8(CONFIG + 2, mode | 0x80), mode_held = 1;
    rt_call_wrapped(cpu, "ov000", BATTLE_START);
}
void mm_battle_mode_back(void) {
    if (mode_held && !rt_overlay_resident(3) && CONFIG >> 24 == 0x02) rt_w8(CONFIG + 2, rt_r8(CONFIG + 2) & 0x7f), mode_held = 0;
}
static SDL_AtomicInt wanted;
static int taken; /* shown is of this battle, though its windows may be gone */
int mm_battle_page(int who[PLACES][5], int foe[FOES]) {
    if (!who) taken = 0;
    for (int i = 0; taken && i < PLACES; i++) {
        const Member *m = &shown.m[i];
        const int is[5] = {m->there ? m->c : -1, m->hp, m->hp_max, m->mp, m->mp_max};
        memcpy(who[i], is, sizeof is), foe[i] = shown.foe[i];
    }
    return taken;
}
void mm_battle_reset(void) { up = taken = 0, shown.frame = 0, SDL_SetAtomicInt(&wanted, 0); }

static Row tech_of(uint32_t r) {
    Row row = {.id = rt_r8(r), .off = rt_r8(r + 2) >> 7};
    for (uint32_t i = 0; i < PLACES; i++) row.cost[i] = rt_r8(r + 3 + i);
    return row;
}
static Row tech_row(uint32_t b, uint32_t place, uint32_t at) {
    return tech_of(TECHS + 0xa0 * place + 8 * (uint32_t)rt_r8(b + 0x1471 + 0x28 * place + 2 * at));
}
static Row item_row(uint32_t at) {
    uint32_t r = ITEMS + 6 * at;
    return (Row){.id = rt_r16(r), .count = rt_r8(r + 4), .off = rt_r8(r + 3) >> 7};
}

static int item_there(uint32_t at) { return rt_r16(ITEMS + 6 * at) && rt_r8(ITEMS + 6 * at + 4); }

/* The bag's empty places, and what was used up in the battle, go behind the items, and the hand stays among these. Those
 * used up are kept: the battle gives one back by its number, and clears its place in the bag by it when it ends. */
static void items_in_a_row(uint32_t b) {
    enum { SIZE = 6 };
    uint8_t rest[IN_BAG][SIZE];
    uint32_t n = 0, rests = 0, row = rt_r8(b + 0x14fb) >> 1, cur = rt_r16(b + 0x14fc) + row, at = cur;
    for (uint32_t i = 0; i < IN_BAG; i++) {
        uint32_t from = ITEMS + SIZE * i, to = ITEMS + SIZE * n;
        if (!item_there(i)) {
            for (uint32_t k = 0; k < SIZE; k++) rest[rests][k] = rt_r8(from + k);
            rests++, at -= i < cur;
            continue;
        }
        if (n++ != i)
            for (uint32_t k = 0; k < SIZE; k++) rt_w8(to + k, rt_r8(from + k));
    }
    for (uint32_t i = 0; i < rests; i++)
        for (uint32_t k = 0; k < SIZE; k++) rt_w8(ITEMS + SIZE * (n + i) + k, rest[i][k]);
    uint32_t last = n > IN_VIEW ? n - IN_VIEW : 0;
    at = n ? SDL_min(at, n - 1) : 0;
    uint32_t top = SDL_min(at - SDL_min(row, at), last);
    rt_w16(b + ITEMS_LAST, (uint16_t)last), rt_w16(b + 0x14fc, (uint16_t)top);
    rt_w8(b + 0x14fb, (uint8_t)((at - top) << 1));
}

static uint8_t tech_at[LIST_MAX]; /* the techs' places among the headings */

/* The list's rows, and which is the first of LIST_FIT about the chosen one, moved only as far as it takes. */
static void read_list(Windows *w, uint32_t b, uint32_t place, int kind) {
    static int first, last_kind;
    static uint64_t last_frame;
    int cur;
    if (kind != last_kind || rt_frame_count - last_frame > LATE) first = 0; /* just opened */
    last_kind = kind, last_frame = rt_frame_count;
    w->rows = w->chosen = 0;
    if (kind == TECH_LIST) {
        cur = rt_r8(b + 0x14fe + place) + rt_r8(b + 0x14f5 + place);
        for (int i = 0; i < LIST_MAX; i++) {
            uint32_t id = rt_r8(b + 0x1470 + 0x28 * place + 2 * (uint32_t)i);
            if (id >= 0xf0) continue; /* a heading, or none */
            if (i <= cur) w->chosen = w->rows;
            tech_at[w->rows++] = (uint8_t)i;
        }
        if (!w->rows) return;
        w->pick = tech_row(b, place, tech_at[w->chosen]);
    } else {
        cur = rt_r16(b + 0x14fc) + (rt_r8(b + 0x14fb) >> 1);
        while (w->rows < IN_BAG && item_there((uint32_t)w->rows)) w->rows++;
        if (!w->rows) return;
        w->chosen = SDL_min(cur, w->rows - 1), w->pick = item_row((uint32_t)w->chosen);
    }
    first = SDL_clamp(first, SDL_max(w->chosen - LIST_FIT + 1, 0), w->chosen);
    first = SDL_max(SDL_min(first, w->rows - LIST_FIT), 0);
    w->first = first;
    for (int i = 0; i < w->rows; i++) w->row[i] = kind == TECH_LIST ? tech_row(b, place, tech_at[i]) : item_row((uint32_t)i);
}

/* By touch: what was tapped, done with the menu's own bytes and keys. The keys are pressed again if nothing comes of them:
 * the game takes none while a monster acts. */
enum { TOUCH_NONE, TOUCH_CARD, TOUCH_COMMAND, TOUCH_ROW, TOUCH_TARGET, TOUCH_BACK, TOUCH_RUN, TOUCH_AUTO, TOUCH_KIND /* of techs: what is its first row */, TOUCH_BAR };
/* wanted (by the host thread): TOUCH_* | what << 8 */
static uint32_t press; /* the game thread's, as the next one */
static int moved;      /* the hand went to another target: its sound is to be played */

/* The key that takes the tap one step further, 0: it is done. */
static uint32_t tap_key(int kind, int what, int *depth) {
    uint32_t b = BATTLE, place = rt_r8(b + 0x14eb);
    int aiming = rt_r8(b + 0x1509) != 0, list = aiming ? 0 : rt_r8(b + 0x14f1), deep = aiming ? 2 : list ? 1 : 0;
    if (place >= PLACES || rt_r8(b + 0x1925) & NOBODY) return 0;
    if (*depth < 0) *depth = deep;
    switch (kind) {
    case TOUCH_BACK: return deep && deep >= *depth ? KEY_B : 0;
    case TOUCH_CARD: {
        int ready = 0;
        for (uint32_t i = 0; i < PLACES; i++) ready |= rt_r8(b + 0x1921 + i) == (uint32_t)what;
        return !ready || place == (uint32_t)what ? 0 : deep ? KEY_B : KEY_RIGHT;
    }
    case TOUCH_COMMAND:
        if (deep) return 0;
        rt_w8(b + 0x14f2 + place, (uint8_t)what);
        return KEY_A;
    case TOUCH_ROW:
    case TOUCH_KIND: {
        if (deep != 1) return 0;
        uint32_t at = list == TECH_LIST ? tech_at[SDL_min(what, LIST_MAX - 1)] : (uint32_t)what;
        uint32_t last = list == TECH_LIST ? (uint32_t)SDL_max(rt_r8(b + 0x1622 + place) - IN_VIEW, 0) : rt_r16(b + ITEMS_LAST), top = SDL_min(at, last);
        if (list == TECH_LIST) rt_w8(b + 0x14fe + place, (uint8_t)top), rt_w8(b + 0x14f5 + place, (uint8_t)(at - top));
        else rt_w16(b + 0x14fc, (uint16_t)top), rt_w8(b + 0x14fb, (uint8_t)((at - top) << 1));
        if (kind == TOUCH_KIND) return moved = 1, 0;
        return (list == TECH_LIST ? tech_row(b, place, at) : item_row(at)).off ? 0 : KEY_A;
    }
    case TOUCH_TARGET: {
        int sure = what >> 4;
        if (!aiming) return 0;
        for (uint32_t i = 0; i < FIGHTERS; i++) {
            if (rt_r8(b + 0x15bd + i) != ((uint32_t)what & 15)) continue;
            if (sure) return KEY_A;
            rt_w8(b + 0x1513, (uint8_t)i), moved = 1;
            if (rt_r8(b + 0x1910) & NOBODY) rt_w8(b + 0x190f, (uint8_t)(what & 15));
        }
        return 0;
    }
    default: return 0;
    }
}

void mm_battle_vblank(void) {
    enum { TRIES = 6, WAIT = 3 /* the game reads what the cursor is on first */, HOLD = 5, PERIOD = 16 };
    static int kind, what, depth, tries, beat;
    int w = SDL_SetAtomicInt(&wanted, 0);
    if (w) kind = w & 255, what = w >> 8, depth = -1, tries = beat = 0;
    if (!mm_battle_modern()) kind = TOUCH_NONE;
    press = 0;
    if (!kind) return;
    uint32_t key = tap_key(kind, what, &depth);
    if (!key || (beat == 0 && tries++ == TRIES)) {
        kind = TOUCH_NONE;
        return;
    }
    if (beat >= WAIT && beat < WAIT + HOLD) press = key;
    beat = (beat + 1) % PERIOD;
}

static int members(const Row *r) { /* who do it together */
    int n = 0;
    for (int i = 0; i < PLACES; i++) n += !(r->cost[i] & 0x80);
    return n;
}
/* The first row of the kind of techs by so many members, -1 none; and the one after its last. */
static int kind_rows(const Windows *w, int n, int *end) {
    int from = -1;
    for (int i = 0; i < w->rows; i++) if (members(&w->row[i]) == n) from = from < 0 ? i : from, *end = i + 1;
    return from;
}

/* The page's lists go as they are drawn there: the items in two columns, left and right to another kind of techs. The
 * game's one column takes none of these keys while they are held. */
static uint32_t page_keys(uint32_t keys) {
    enum { FIRST = 18, NEXT = 5 /* frames until it goes on, held */ };
    static uint64_t frame;
    static int held;
    uint32_t arrows = keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT);
    if (!shown.frame || shown.acting < 0 || shown.aiming || !shown.list || !shown.rows) return keys;
    int items = shown.list == ITEM_LIST, across = (arrows & KEY_RIGHT) ? 1 : (arrows & KEY_LEFT) ? -1 : 0, down = (arrows & KEY_DOWN) ? 1 : (arrows & KEY_UP) ? -1 : 0;
    if (!items && !across) return keys;
    if (frame != rt_frame_count) {
        held = !arrows ? 0 : rt_frame_count - frame > 1 ? 1 : held + 1, frame = rt_frame_count;
        if (held == 1 || (held > FIRST && !((held - FIRST) % NEXT))) {
            int to = shown.chosen + (across ? across : 2 * down), end, depth = -1;
            for (int n = members(&shown.row[shown.chosen]) + across; !items && n; n += across)
                if (n > PLACES || (to = kind_rows(&shown, n, &end)) >= 0) break;
            if (to >= 0 && to < shown.rows && to != shown.chosen) tap_key(TOUCH_KIND, to, &depth);
        }
    }
    return keys & ~arrows;
}
uint32_t mm_battle_keys(uint32_t keys) { return (mm_battle_paged() && mm_battle_modern() ? page_keys(keys) : keys) | press; }

static int combo(uint32_t b, uint32_t place) { /* overlay 0's 0x021102fc: its techs are with another one too */
    if (!rt_r8(b + 0x1501) || !(rt_r8(b + 0x15e3 + place) | rt_r8(b + 0x15e6 + place))) return 0;
    if (!rt_r8(b + 0x1694) || rt_r8(b + 0x1926) == 3) return 1;
    uint32_t out = rt_r16(b + 0x1692);
    return out != place && (rt_r8(b + 0x1921 + out) & NOBODY);
}

static void take(void) {
    static Windows w;
    uint32_t b = BATTLE;
    rt_w8(b + NO_HELP, 0x80); /* they have a box of their own */
    w.frame = rt_frame_count, w.design = rt_r8(DESIGN) & 7, w.bottom = rt_r8(KEYS + 0xec) != 0;
    for (uint32_t i = 0; i < FOES; i++) w.foe[i] = rt_r8(b + 0x158f + i) ? rt_r16(b + 0x1592 + 2 * i) : -1;
    for (uint32_t i = 0; i < PLACES; i++) {
        uint32_t s = b + 0x80 * i, wait = rt_r8(b + 0x15d2 + i), all = rt_r8(b + 0x15e0 + i);
        Member *m = &w.m[i];
        *m = (Member){.there = rt_r8(b + 0x1545 + i) && rt_r8(s) < MM_CHARACTERS, .c = (int8_t)rt_r8(s), .hp_max = rt_r8(s + 5) | rt_r8(s + 6) << 8,
                      .hp = rt_r8(s + 3) | rt_r8(s + 4) << 8, .mp = rt_r8(s + 7), .mp_max = rt_r8(s + 9), .combo = (uint8_t)combo(b, i)};
        m->wait = all ? (int)SDL_min(wait * 256 / all, 256) : wait ? 256 : 0;
        if (!m->hp) m->wait = 256;
    }
    for (uint32_t i = 0; i < PLACES; i++) { /* those with a turn, in the order it came to them */
        uint32_t p = rt_r8(b + 0x1921 + i);
        if (p < PLACES) w.m[p].ready = 1;
    }
    uint32_t place = rt_r8(b + 0x14eb), at = rt_r8(b + 0x1925);
    w.acting = place < PLACES && !(at & NOBODY) ? (int)place : -1;
    w.list = w.command = w.aiming = w.can = w.aimed = 0, w.target = -1;
    for (uint32_t i = 0; i < FIGHTERS - PLACES; i++) w.kind[i] = rt_r16(b + 0x1566 + 2 * i);
    if (w.acting >= 0) {
        w.command = SDL_min(rt_r8(b + 0x14f2 + place), 2);
        w.aiming = rt_r8(b + 0x1509) != 0;
        w.list = w.aiming ? w.command : SDL_min(rt_r8(b + 0x14f1), ITEM_LIST); /* the commands are in the order of the lists */
        if (w.aiming) {
            w.target = rt_r8(b + 0x190f);
            for (uint32_t i = 0; i < FIGHTERS; i++) {
                uint32_t can = rt_r8(b + 0x15bd + i), aimed = rt_r8(b + 0x190f + i);
                if (can < FIGHTERS) w.can |= 1 << can;
                if (aimed < FIGHTERS) w.aimed |= 1 << aimed;
            }
            w.pick = w.list == TECH_LIST ? tech_of(b + 0x15d8) : (Row){.id = rt_r16(b + 0x15f2)};
        } else if (w.list) read_list(&w, b, place, w.list);
    }
    w.gauge = 0;
    for (uint32_t i = 0, g = GAUGES; mode_held && !(rt_r8(CONFIG + 2) & 4) && g >> 24 == 0x02 && rt_r8(g + 0x65a) && i < PLACES; i++) {
        uint32_t s = FIGHTERS_AT + 0x58 * (uint32_t)(rt_r16(PLACES_AT + 0xb2 + 2 * i) >> 1);
        int y = rt_r8(s + 0x56) + 6;
        w.gauge |= (w.m[i].there && rt_r8(g + 0x65b + i)) << i;
        w.gx[i] = rt_r8(s + 0x54), w.gy[i] = y > 0xb8 && y < 0xe0 ? 0xb8 : y;
    }
    SDL_LockSpinlock(&lock);
    shown = w, taken = 1;
    SDL_UnlockSpinlock(&lock);
}

/* The game marks all the enemies' places as gone, the empty ones too, right before it says so. */
static int escaped(void) {
    for (uint32_t i = PLACES; i < FIGHTERS; i++)
        if (!(rt_r8(BATTLE + 0x80 * i + 0x1d) & 0x80)) return 0;
    return 1;
}

static uint32_t scene(CPU *cpu) { return rt_call_game(cpu, SCENE, 0, 0, 0); }

/* The style was changed in the middle of a battle, or a state saved with the other one loaded. */
static void hide_theirs(CPU *cpu) {
    enum { SPRITES = 0x17 };
    uint32_t s = scene(cpu);
    for (uint32_t i = 0; i < SPRITES; i++) rt_call_game(cpu, SCENE_SPRITE_SHOW, s, i, 0);
    rt_call_game(cpu, LAYER_SHOW, TEXTS, 0x40, 0);
}
static void show_theirs(CPU *cpu, uint32_t o) {
    rt_w8(o + WINDOWS_STATE, 0), rt_w32(o + WINDOWS_STEP, 0);
    rt_w8(BATTLE + NO_HELP, rt_r8(CONFIG) & 0x80), rt_w16(BATTLE + ITEMS_LAST, LAST_THEIRS);
    rt_call_game(cpu, SPRITE_SHOW, o + 0x294, 1, 0);
    rt_call_game(cpu, TEXT_CLEAR, TEXTS, 0, 0);
    rt_call_game(cpu, LAYER_SHOW, TEXTS, 0x40, 1);
    rt_call_game(cpu, DRAW_ALL, o, 0, 0);
}

RT_API void rt_ct_battle_windows(CPU *cpu);
void rt_ct_battle_windows(CPU *cpu) {
    uint32_t o = R[0], lr = R[14], state = rt_r8(o + WINDOWS_STATE), step = rt_r32(o + WINDOWS_STEP);
    int modern = modern_now();
    if (!modern) {
        up = 0, shown.frame = 0;
        if (step == OURS) show_theirs(cpu, o);
        R[0] = o, R[14] = lr;
        rt_call_wrapped(cpu, "ov014", UPDATE);
        return;
    }
    uint32_t sign = rt_r16(ROOM + 0xaa1e); /* 1: come up, 0x80: go; the high byte while the room changes for it */
    if (step != OURS && (state < COMING || (state == COMING && step == 2))) hide_theirs(cpu), state = 0, step = OURS;
    if (state == COMING && (sign & 0xff) == 1) state = 0, step = OURS;
    if (state < COMING && (sign & 0xff) == 0x80) state = GOING, step = 0;
    if (state == GOING && step != GONE && !(sign & 0xff00)) step = GONE;
    rt_w8(o + WINDOWS_STATE, (uint8_t)state), rt_w32(o + WINDOWS_STEP, step);
    int was = up;
    up = (state < COMING || (state == GOING && step != GONE)) && !escaped();
    if (up && !was) mm_refresh();
    if (up) take();
    else shown.frame = 0;
    RT_RETURN(lr);
}

RT_API void rt_ct_battle_windows_show(CPU *cpu);
void rt_ct_battle_windows_show(CPU *cpu) {
    if (modern_now()) RT_RETURN(R[14]);
    else rt_call_wrapped(cpu, "ov014", SHOW);
}

RT_API void rt_ct_battle_techs(CPU *cpu);
void rt_ct_battle_techs(CPU *cpu) {
    uint32_t at = CONFIG + 2, config = rt_r8(at);
    if (modern_now()) rt_w8(at, config & 0x7f);
    rt_call_wrapped(cpu, "ov003", TECHS_USABLE);
    rt_w8(at, (uint8_t)config);
}

static void in_one_column(CPU *cpu, uint32_t addr) {
    uint32_t language = rt_r32(LANGUAGE);
    int other = !language && modern_now();
    if (other) rt_w32(LANGUAGE, 1);
    rt_call_wrapped(cpu, "ov003", addr);
    if (other) rt_w32(LANGUAGE, language);
}
RT_API void rt_ct_battle_menu_frame(CPU *cpu);
void rt_ct_battle_menu_frame(CPU *cpu) {
    in_one_column(cpu, MENU_FRAME);
    if (moved) moved = 0, rt_call_game(cpu, SOUND_EFFECT, MM_SOUND_CURSOR, 0, 0);
    if (mm_battle_modern() && !rt_r8(BATTLE + 0x1509)) items_in_a_row(BATTLE); /* not while aiming: the item is known by its place */
}
RT_API void rt_ct_battle_menu_state(CPU *cpu);
void rt_ct_battle_menu_state(CPU *cpu) { in_one_column(cpu, MENU_STATE); }
RT_API void rt_ct_battle_lists(CPU *cpu);
void rt_ct_battle_lists(CPU *cpu) { in_one_column(cpu, LISTS_BUILD); }

/* ---- host thread ---- */

static int seen(void) { return shown.frame && rt_frame_count - shown.frame <= LATE && rt_overlay_resident(3) && rt_overlay_resident(14); }
int mm_battle_shown(void) { return seen() && mm_ready(); }

enum { PANELS_W = 392, LEFT_W = 160, GAP = 4, RIGHT_W = PANELS_W - LEFT_W - GAP, ROW = 20, PANELS_H = 3 * ROW + 8, EDGE = 10 };
#define LOW_COLOR 0xf8f878
#define READY_COLOR 0xf0b429
#define WAIT_COLOR 0xa8925c

float mm_battle_edge(int box, int is_up) {
    static int place[MM_EDGE_BOXES]; /* 1 the edge, 2 beside it */
    if (!is_up) place[box] = 0;
    else if (!place[box]) place[box] = place[!box] == 1 ? 2 : 1;
    return place[box] == 2 ? EDGE + MM_EDGE_H + GAP : EDGE;
}

/* A label, value/most and the bar under them; then: what the value would be. */
static void gauge(int label, float x, float y, float w, int v, int then, int most, uint32_t color, uint32_t ink) {
    char s[16];
    SDL_snprintf(s, sizeof s, "/%d", most);
    mmd_text(T(label), x, y, 0, mml.dim);
    float r = x + w - mmd_text_right(mm_words(s), x + w, y, 0, mml.dim);
    mmd_number_right(then, r, y, then > v ? MM_UP : then < v ? MM_DOWN : ink);
    mmd_bar(x, y + 11, w, 3, SDL_min(v, then), most, SDL_max(v, then), color);
}

static void party(const Windows *w, float x, float y) {
    const Row *pick = w->list ? &w->pick : NULL;
    MmUse use = {0, 0, -1, 0};
    int ally = w->aiming && w->target >= 0 && w->target < PLACES; /* chosen among the party */
    if (ally && w->list == ITEM_LIST) mmr_item_use(mm_data(), pick->id, &use);
    mmd_panel(x, y, RIGHT_W, PANELS_H);
    for (int i = 0; i < PLACES; i++) {
        const Member *m = &w->m[i];
        if (!m->there) continue;
        float ry = y + 4 + (float)i * ROW, right = x + RIGHT_W - 10, ax = right - 40, mx = ax - 14 - 44, hx = mx - 12 - 56;
        int aimed = ally && (use.all || i == w->target), hp = m->hp, mp = m->mp;
        if (aimed) mmd_lit(x + 3, ry, RIGHT_W - 6, ROW);
        else if (!w->aiming && i == w->acting) mmd_pane(x + 3, ry, RIGHT_W - 6, ROW, mml.lit);
        if (w->list == TECH_LIST && !(pick->cost[i] & 0x80)) mp = SDL_max(mp - pick->cost[i], 0);
        if (aimed && hp) hp = SDL_min(hp + use.hp, m->hp_max), mp = SDL_min(mp + use.mp, m->mp_max);
        mmd_text(mm_char_name(m->c), x + 10, ry + 5, hx - x - 14, m->hp ? MM_WHITE : mml.dim);
        gauge(T_HP, hx, ry + 3, 56, m->hp, hp, m->hp_max, HP_COLOR, !m->hp ? MM_DOWN : m->hp <= m->hp_max / 8 ? LOW_COLOR : MM_WHITE); /* low: as the game has it */
        gauge(T_MP, mx, ry + 3, 44, m->mp, mp, m->mp_max, MP_COLOR, MM_WHITE);
        mmd_box(ax, ry + 7, 40, 7, 0x141414, m->wait ? mml.edge : MM_WHITE);
        mmd_fill(ax + 2, ry + 9, 36 * (float)(256 - m->wait) / 256, 3, m->wait ? WAIT_COLOR : READY_COLOR);
    }
}

static void commands(const Windows *w, float x, float y) {
    enum { ATTACK, TECH, COMBO, ITEM }; /* battle.msg's */
    const Member *m = &w->m[w->acting];
    int words[] = {ATTACK, m->combo ? COMBO : TECH, ITEM}, others = 0;
    for (int i = 0; i < 3; i++) {
        float ry = y + 4 + (float)i * ROW;
        int on = i == w->command;
        if (on && w->aiming) mmd_pane(x + 3, ry, 104, ROW, mml.lit);
        else if (on) mmd_lit(x + 3, ry, 104, ROW);
        mmd_text(mm_text(MMT_BATTLE, words[i]), x + 18, ry + 5, 86, w->aiming && !on ? mml.dim : MM_WHITE);
    }
    float fx = x + LEFT_W - 49;
    mmd_art(MM_FACE + m->c, 0, fx, y + PANELS_H - 44);
    for (int i = 0; i < PLACES; i++) others += w->m[i].ready && i != w->acting;
    if (w->aiming) return;
    if (others) { /* left and right go to them */
        mmd_arrow(fx + 2, y + 8, 0, MM_WHITE), mmd_arrow(fx + 41, y + 8, 1, MM_WHITE);
        float dx = fx + 24 - (float)(others * 8 + 4) / 2;
        for (int i = 0; i < PLACES; i++) {
            if (!w->m[i].ready && i != w->acting) continue;
            mmd_fill(dx, y + 10, 4, 4, i == w->acting ? MARK_COLOR : mml.edge), dx += 8;
        }
    }
    mmd_cursor(x + 3, y + 8 + (float)w->command * ROW);
}

static void list(const Windows *w, float x, float y) {
    int n = SDL_clamp(w->rows, 3, LIST_FIT), bar = w->rows > LIST_FIT ? 6 : 0;
    float h = (float)(n * ROW + 8);
    if (w->bottom) y += PANELS_H - h;
    mmd_panel(x, y, LEFT_W, h);
    for (int i = 0; i < LIST_FIT && w->first + i < w->rows; i++) {
        const Row *r = &w->row[w->first + i];
        float ry = y + 4 + (float)i * ROW, right = x + LEFT_W - 8 - (float)bar;
        uint32_t color = r->off ? mml.dim : MM_WHITE;
        if (w->first + i == w->chosen) mmd_lit(x + 3, ry, LEFT_W - 6 - (float)bar, ROW);
        if (!r->id) continue;
        if (w->list == ITEM_LIST) {
            float c = mmd_number_right(r->count, right, ry + 5, color);
            mmd_text(mm_item_name(r->id), x + 10, ry + 5, right - c - x - 14, color);
            continue;
        }
        mmd_number_right(r->cost[w->acting] & 0x7f, right, ry + 5, color);
        right -= 15;
        int others = 0;
        for (int p = PLACES - 1; p >= 0; p--)
            if (p != w->acting && !(r->cost[p] & 0x80) && w->m[p].there) right -= 16, others = 1, mmd_art(MM_SMALL + w->m[p].c, 0, right, ry + 2);
        if (others) right -= 16, mmd_art(MM_SMALL + w->m[w->acting].c, 0, right, ry + 2);
        mmd_text(mm_tech_plain(r->id), x + 10, ry + 5, right - x - 12, color);
    }
    if (bar) {
        float t = h - 8;
        mmd_fill(x + LEFT_W - 6, y + 4, 3, t, 0x141414);
        mmd_fill(x + LEFT_W - 6, y + 4 + t * (float)w->first / (float)w->rows, 3, t * LIST_FIT / (float)w->rows, mml.edge);
    }
    if (w->rows) mmd_cursor(x - 7, y + 8 + (float)(w->chosen - w->first) * ROW);
}

/* ---- by touch: the party at the left, what to do at the right, each a button (the stage for fingers) ---- */

enum { HITS = 64, VIEW = 5 /* rows of a list */, VIEW_ROW = 31, LIST_W = 226, BUTTON = 38, FOOT = 32, BACK_W = 77, SIDE = 14, CARD_W = 180, CARD = 42 };
static struct { struct { float x, y, w, h; int kind, what; } hit[HITS]; int n; float w, h; } laid;
static struct { int down, kind, what, on_list; float offset, most; BuiScroll scroll; } finger;

static int hit(int kind, int what, float x, float y, float w, float h) { /* returns whether the finger is on it */
    if (laid.n < HITS) laid.hit[laid.n].x = x, laid.hit[laid.n].y = y, laid.hit[laid.n].w = w, laid.hit[laid.n].h = h, laid.hit[laid.n].kind = kind, laid.hit[laid.n++].what = what;
    return finger.down && finger.kind == kind && finger.what == what;
}
static void button(int kind, int what, const uint32_t *t, float x, float y, float w, float h, int on) {
    if (hit(kind, what, x, y, w, h) || on) mmd_lit(x, y, w, h);
    else mmd_panel(x, y, w, h);
    mmd_text(t, x + SDL_max((w - mmd_text_width(t)) / 2, 5), y + h / 2 - mmd_text_middle(), w - 10, MM_WHITE);
}

/* The page is the bottom screen's: its hits and finger are in its units. */
enum { PAGE_W = 480, PAGE_H = 360, PAGE_EDGE = 8, PAGE_GAP = 6, CARD_TALL = 56, PAGE_TOP = PAGE_EDGE + CARD_TALL + 8, FOOT_TALL = 40, FOOT_Y = PAGE_H - PAGE_EDGE - FOOT_TALL,
       PAGE_LOW = FOOT_Y - 8, KINDS_H = 32, TECH_ROW = 40, ITEM_ROW = 44, BAR_W = 24, KEYS_W = 72, BACK_WIDE = 90 };
static const float COLUMN = (PAGE_W - 2 * PAGE_EDGE - 2 * PAGE_GAP) / 3.0f;
static struct { float y, h, all; } track; /* of the list's bar */

/* What the member would have once what is aimed at them is done. */
static void outcome(const Windows *w, int i, const MmUse *use, int *hp, int *mp) {
    const Member *m = &w->m[i];
    *hp = m->hp, *mp = m->mp;
    if (w->list == TECH_LIST && !(w->pick.cost[i] & 0x80)) *mp = SDL_max(m->mp - w->pick.cost[i], 0);
    if (w->aiming && w->aimed >> i & 1 && m->hp) *hp = SDL_min(m->hp + use->hp, m->hp_max), *mp = SDL_min(*mp + use->mp, m->mp_max);
}
static uint32_t hp_ink(const Member *m) { return !m->hp ? MM_DOWN : m->hp <= m->hp_max / 8 ? LOW_COLOR : MM_WHITE; }

static void big_button(int kind, int what, const uint32_t *t, float x, float y, float w, float h, int on, int dim) {
    if (hit(kind, what, x, y, w, h) || on) mmd_lit(x, y, w, h);
    else mmd_panel(x, y, w, h);
    float was = mmd_alpha(dim ? 0.45f : 1), tw = mmd_text_width(t);
    if (2 * tw <= w - 12) mmd_text_big(t, x + w / 2 - tw, y + h / 2 - 2 * mmd_text_middle(), MM_WHITE);
    else mmd_text(t, x + SDL_max((w - tw) / 2, 5), y + h / 2 - mmd_text_middle(), w - 10, MM_WHITE);
    mmd_alpha(was);
}

static void page_cards(const Windows *w, int up_now) {
    MmUse use = {0, 0, -1, 0};
    if (w->aiming && w->list == ITEM_LIST) mmr_item_use(mm_data(), w->pick.id, &use);
    for (int i = 0; i < PLACES; i++) {
        const Member *m = &w->m[i];
        if (!m->there) continue;
        float x = PAGE_EDGE + (float)i * (COLUMN + PAGE_GAP), y = PAGE_EDGE, gx = x + 48 + 6, gw = COLUMN - 48 - 12;
        int aimed = up_now && w->aiming && w->aimed >> i & 1, hp, mp, can = up_now && (w->aiming ? w->can >> i & 1 : m->ready && i != w->acting);
        int held = can && hit(w->aiming ? TOUCH_TARGET : TOUCH_CARD, w->aiming ? i | aimed << 4 : i, x, y, COLUMN, CARD_TALL);
        if (aimed || held || (up_now && i == w->acting && !(w->aiming && w->aimed & 7))) mmd_lit(x, y, COLUMN, CARD_TALL);
        else mmd_panel(x, y, COLUMN, CARD_TALL);
        outcome(w, i, &use, &hp, &mp);
        mmd_tint(MM_WHITE, m->hp ? 1 : 0.5f);
        mmd_art(MM_FACE + m->c, 0, x + 1, y + 1);
        mmd_tint(MM_WHITE, 1);
        gauge(T_HP, gx, y + 4, gw, m->hp, hp, m->hp_max, HP_COLOR, hp_ink(m));
        gauge(T_MP, gx, y + 22, gw, m->mp, mp, m->mp_max, MP_COLOR, MM_WHITE);
        mmd_box(x + 4, y + 46, COLUMN - 8, 7, 0x141414, m->wait ? mml.edge : MM_WHITE);
        mmd_fill(x + 6, y + 48, (COLUMN - 12) * (float)(256 - m->wait) / 256, 3, m->wait ? WAIT_COLOR : READY_COLOR);
    }
}

static void page_kinds(const Windows *w, int now, float y) {
    for (int n = 1; n <= PLACES; n++) {
        int end, first = kind_rows(w, n, &end);
        float x = PAGE_EDGE + (float)(n - 1) * (COLUMN + PAGE_GAP);
        if (first < 0) {
            float was = mmd_alpha(0.45f);
            mmd_panel(x, y, COLUMN, KINDS_H), mmd_alpha(was);
        }
        const uint32_t *t = T(T_TECH_KINDS + n - 1);
        if (first >= 0) button(TOUCH_KIND, first, t, x, y, COLUMN, KINDS_H, n == now);
    }
}

/* The items in two columns; of the techs those of the chosen one's kind. */
static void page_list(const Windows *w) {
    static int list, acting, kind, chosen;
    int items = w->list == ITEM_LIST, now = items || !w->rows ? 0 : members(&w->row[w->chosen]), from = 0, end = w->rows, across = items ? 2 : 1;
    float y = PAGE_TOP, rh = items ? ITEM_ROW : TECH_ROW;
    if (!items && w->rows) page_kinds(w, now, y), y += KINDS_H + PAGE_GAP, from = kind_rows(w, now, &end);
    float h = PAGE_LOW - y, in = h - 4, wide = PAGE_W - 2 * PAGE_EDGE, cw, line = (float)((w->chosen - from) / across) * rh;
    float all = (float)((end - from + across - 1) / across) * rh;
    int fresh = !finger.on_list || list != w->list || acting != w->acting || kind != now, bar = all > in ? BAR_W : 0;
    finger.most = SDL_max(all - in, 0);
    if (fresh) finger.offset = line - (in - rh) / 2, finger.scroll = (BuiScroll){0};
    else if (chosen != w->chosen && !finger.down) finger.offset = SDL_clamp(finger.offset, line + rh - in, line);
    list = w->list, acting = w->acting, kind = now, chosen = w->chosen, finger.on_list = 1;
    finger.offset = SDL_clamp(finger.offset, 0, finger.most);
    mmd_panel(PAGE_EDGE, y, wide, h);
    mmd_clip(PAGE_EDGE, y + 2, wide, in);
    cw = (wide - 4 - (float)bar) / (float)across;
    for (int i = from + (int)(finger.offset / rh) * across; i < end; i++) {
        const Row *r = &w->row[i];
        float x = PAGE_EDGE + 2 + (float)((i - from) % across) * cw, ry = y + 2 + (float)((i - from) / across) * rh - finger.offset, mid = ry + rh / 2, right = x + cw - 12;
        if (ry >= y + 2 + in) break;
        float top = SDL_max(ry, y + 2), low = SDL_min(ry + rh, y + 2 + in);
        int held = hit(TOUCH_ROW, i, x, top, cw, low - top);
        uint32_t color = r->off ? mml.dim : MM_WHITE;
        if (held || (i == w->chosen && !(finger.down && finger.kind == TOUCH_ROW))) mmd_lit(x, ry, cw, rh);
        else if (i - from >= across) mmd_fill(x + 10, ry, cw - 20, 1, mml.lit);
        if (items) {
            float c = mmd_number_right(r->count, right, mid - mmd_text_middle(), color);
            mmd_text(mm_item_name(r->id), x + 14, mid - mmd_text_middle(), right - c - x - 18, color);
            continue;
        }
        char n[8];
        SDL_snprintf(n, sizeof n, "%d", r->cost[w->acting] & 0x7f);
        const uint32_t *cost = mm_words(n);
        mmd_text_big(cost, right - 2 * mmd_text_width(cost), mid - 2 * mmd_text_middle(), color);
        right -= 34;
        if (now > 1) {
            for (int p = PLACES - 1; p >= 0; p--)
                if (p != w->acting && !(r->cost[p] & 0x80) && w->m[p].there) right -= 34, mmd_art_scaled(MM_SMALL + w->m[p].c, 0, right, mid - 16, 2);
            right -= 34, mmd_art_scaled(MM_SMALL + w->m[w->acting].c, 0, right, mid - 16, 2);
        }
        ui_name(mm_tech_plain(r->id), x + 14, ry, rh, right - x - 20, 1, color);
    }
    mmd_clip(0, 0, 0, 0);
    if (!bar) return;
    float bx = PAGE_W - PAGE_EDGE - BAR_W;
    track.y = y + 4, track.h = h - 8, track.all = all;
    int held = hit(TOUCH_BAR, 0, bx - 2, y, BAR_W + 2, h);
    mmd_fill(bx + 4, track.y, BAR_W - 8, track.h, 0x141414);
    mmd_fill(bx + 4, track.y + track.h * finger.offset / all, BAR_W - 8, track.h * in / all, held ? MM_WHITE : mml.edge);
}

static void page_foot(const Windows *w, int back) {
    const char *run = ui_text("Run away");
    float x = PAGE_EDGE + 2 * (KEYS_W + PAGE_GAP), end = PAGE_W - PAGE_EDGE;
    button(TOUCH_RUN, 0, mm_words(SDL_strcmp(run, "Run away") ? run : "Run"), PAGE_EDGE, FOOT_Y, KEYS_W, FOOT_TALL, 0);
    button(TOUCH_AUTO, 0, mm_words(ui_text("Auto")), PAGE_EDGE + KEYS_W + PAGE_GAP, FOOT_Y, KEYS_W, FOOT_TALL, auto_battle_on());
    if (!back) return;
    end -= BACK_WIDE, button(TOUCH_BACK, 0, T(T_BACK), end, FOOT_Y, BACK_WIDE, FOOT_TALL, 0), end -= PAGE_GAP;
    const uint32_t *line = NULL;
    if (w->list && w->pick.id && (w->rows || w->aiming)) line = mm_letters(w->list == TECH_LIST ? mm_text(MMT_TECH_MES, w->pick.id) : mm_item_line(w->pick.id));
    if (w->aiming) line = !w->list ? mm_text(MMT_BATTLE, 0) : w->list == TECH_LIST ? mm_tech_plain(w->pick.id) : mm_item_name(w->pick.id);
    if (!line) return;
    static uint32_t kept[MMT_CAP + 1]; /* on two lines where one is too short for it */
    float room = end - x - 16, mid = FOOT_Y + FOOT_TALL / 2.0f - mmd_text_middle();
    mmd_panel(x, FOOT_Y, end - x, FOOT_TALL);
    ui_kept(kept, line);
    int cut = -1;
    for (int i = 0; mmd_text_width(line) > room && kept[i] != MMT_END; i++) {
        if (kept[i] != mm_letter(' ')) continue;
        kept[i] = MMT_END;
        int fits = mmd_text_width(kept) <= room;
        kept[i] = mm_letter(' ');
        if (!fits) break;
        cut = i;
    }
    if (cut >= 0) kept[cut] = MMT_END, mmd_text(kept, x + 8, mid - 7, room, MM_WHITE), mmd_text(kept + cut + 1, x + 8, mid + 7, room, MM_WHITE);
    else mmd_text(kept, x + 8, mid, room, MM_WHITE);
}

static void page_targets(const Windows *w) {
    int n = 0, k = 0;
    for (int i = PLACES; i < FIGHTERS; i++) n += w->can >> i & 1;
    float bw = (PAGE_W - 2 * PAGE_EDGE - PAGE_GAP) / 2.0f, lines = (float)((n + 1) / 2), bh = SDL_min(58, (PAGE_LOW - PAGE_TOP + PAGE_GAP) / SDL_max(lines, 1) - PAGE_GAP);
    for (int i = PLACES; i < FIGHTERS; i++) {
        if (!(w->can >> i & 1)) continue;
        int on = w->aimed >> i & 1, sure = i == w->target || (on && w->aimed == w->can);
        big_button(TOUCH_TARGET, i | sure << 4, mm_text(MMT_FOE, w->kind[i - PLACES]), PAGE_EDGE + (float)(k % 2) * (bw + PAGE_GAP), PAGE_TOP + (float)(k / 2) * (bh + PAGE_GAP), bw, bh, on, 0);
        k++;
    }
}

static void page_commands(const Windows *w) {
    enum { ATTACK, TECH, COMBO, ITEM };
    float bh = (PAGE_LOW - PAGE_TOP - 2 * PAGE_GAP) / 3.0f;
    for (int p = 0; p < PLACES; p++) {
        if (!w->m[p].there || (p != w->acting && !w->m[p].ready)) continue;
        int words[] = {ATTACK, w->m[p].combo ? COMBO : TECH, ITEM}, on = p == w->acting;
        for (int i = 0; i < 3; i++) /* those of another: to them first */
            big_button(on ? TOUCH_COMMAND : TOUCH_CARD, on ? i : p, mm_text(MMT_BATTLE, words[i]), PAGE_EDGE + (float)p * (COLUMN + PAGE_GAP), PAGE_TOP + (float)i * (bh + PAGE_GAP),
                       COLUMN, bh, on && i == w->command, !on);
    }
}

/* Whether it is to be drawn again. */
int mm_battle_page_changed(void) {
    static Windows was, w;
    static int touched = -1;
    static float offset;
    SDL_LockSpinlock(&lock);
    w = shown;
    SDL_UnlockSpinlock(&lock);
    w.frame = (uint64_t)seen();
    w.gauge = 0, memset(w.gx, 0, sizeof w.gx), memset(w.gy, 0, sizeof w.gy); /* not there */
    int on = finger.down | finger.kind << 1 | auto_battle_on() << 5 | finger.what << 6;
    if (on == touched && offset == finger.offset && !memcmp(&w, &was, sizeof w)) return 0;
    was = w, touched = on, offset = finger.offset;
    return 1;
}

void mm_battle_page_draw(void) {
    static Windows w;
    SDL_LockSpinlock(&lock);
    w = shown;
    SDL_UnlockSpinlock(&lock);
    int is_up = seen(), choosing = is_up && w.acting >= 0;
    laid.n = 0, laid.w = PAGE_W, laid.h = PAGE_H;
    if (!choosing || !w.list || w.aiming) finger.on_list = 0;
    if (!taken) return;
    page_cards(&w, is_up);
    if (is_up) page_foot(&w, choosing && (w.list || w.aiming));
    if (!choosing) return;
    if (w.aiming) page_targets(&w);
    else if (w.list) page_list(&w);
    else page_commands(&w);
}

int mm_battle_names(const MmLetter *l, int n) {
    if (!mm_battle_paged() || !display_touch_page()) return 0;
    for (int f = 0; f < FOES; f++) {
        const uint32_t *t = mm_text(MMT_FOE, shown.kind[f]), space = mm_letter(' ');
        int i = 0;
        for (;; i++, t++) {
            while (i < n && mm_letter_code(&l[i]) == space) i++;
            while (*t == space) t++;
            if (i >= n || *t != mm_letter_code(&l[i])) break;
        }
        if (n && i >= n && *t == MMT_END) return 1;
    }
    return 0;
}

/* Under the fighters, where the DS has them: their HP and how long until their turn. */
static void field_gauges(SDL_Renderer *ren, const SDL_Rect *area, const Windows *w) {
    enum { WIDE = 28, TALL = 8 };
    if (!w->gauge || !mmd_begin(ren, area, w->design, 0)) return;
    float k = mmd.h / display_main_rows(), kx = mmd.w / display_main_columns(); /* Pixel shape: not the same */
    for (int i = 0; i < PLACES; i++) {
        if (!(w->gauge >> i & 1)) continue;
        const Member *m = &w->m[i];
        float x = mmd.w / 2 + (float)(w->gx[i] - SCREEN_W / 2 - WIDE / 2) * kx, y = mmd.h / 2 + (float)(w->gy[i] - SCREEN_H / 2) * k, in = WIDE * kx - 4;
        mmd_box(x, y, WIDE * kx, TALL * k, 0x141414, m->wait ? mml.edge : MM_WHITE);
        mmd_fill(x + 2, y + 2, in * (float)m->hp / (float)SDL_max(m->hp_max, 1), (TALL * k - 6) / 2, HP_COLOR);
        mmd_fill(x + 2, y + 4 + (TALL * k - 6) / 2, in * (float)(256 - m->wait) / 256, (TALL * k - 6) / 2, m->wait ? WAIT_COLOR : READY_COLOR);
    }
    mmd_end();
}

static void cards(const Windows *w, float bottom) {
    MmUse use = {0, 0, -1, 0};
    if (w->aiming && w->list == ITEM_LIST) mmr_item_use(mm_data(), w->pick.id, &use);
    int n = 0;
    for (int i = 0; i < PLACES; i++) n += w->m[i].there;
    float y = bottom - (float)n * (CARD + 4) + 4;
    for (int i = 0; i < PLACES; i++) {
        const Member *m = &w->m[i];
        if (!m->there) continue;
        int aimed = w->aiming && w->aimed >> i & 1, hp, mp, can = w->aiming ? w->can >> i & 1 : m->ready && i != w->acting;
        float gx = SIDE + 53, gw = CARD_W - 61;
        int held = can && hit(w->aiming ? TOUCH_TARGET : TOUCH_CARD, w->aiming ? i | aimed << 4 : i, SIDE, y, CARD_W, CARD);
        outcome(w, i, &use, &hp, &mp);
        if (aimed || held || (i == w->acting && !(w->aiming && w->aimed & 7))) mmd_lit(SIDE, y, CARD_W, CARD);
        else mmd_panel(SIDE, y, CARD_W, CARD);
        mmd_tint(MM_WHITE, m->hp ? 1 : 0.5f);
        mmd_art(MM_FACE + m->c, 0, SIDE + 1, y + 1);
        mmd_tint(MM_WHITE, 1);
        gauge(T_HP, gx, y + 4, 62, m->hp, hp, m->hp_max, HP_COLOR, hp_ink(m));
        gauge(T_MP, gx + 70, y + 4, gw - 70, m->mp, mp, m->mp_max, MP_COLOR, MM_WHITE);
        mmd_box(gx, y + 28, gw, 8, 0x141414, m->wait ? mml.edge : MM_WHITE);
        mmd_fill(gx + 2, y + 30, (gw - 4) * (float)(256 - m->wait) / 256, 4, m->wait ? WAIT_COLOR : READY_COLOR);
        y += CARD + 4;
    }
}

static void touch_list(const Windows *w, float x, float bottom, float wide) {
    static int kind, acting;
    int n = SDL_clamp(w->rows, 1, VIEW), bar = w->rows > VIEW ? 8 : 0;
    float h = (float)(n * VIEW_ROW + 4), y = bottom - h, in = h - 4;
    finger.most = (float)SDL_max(w->rows - VIEW, 0) * VIEW_ROW;
    if (!finger.on_list || kind != w->list || acting != w->acting) finger.offset = (float)(w->chosen - VIEW / 2) * VIEW_ROW, finger.scroll = (BuiScroll){0};
    kind = w->list, acting = w->acting, finger.on_list = 1;
    finger.offset = SDL_clamp(finger.offset, 0, finger.most);
    mmd_panel(x, y, wide, h);
    mmd_clip(x, y + 2, wide, in);
    for (int i = (int)finger.offset / VIEW_ROW; i < w->rows; i++) {
        const Row *r = &w->row[i];
        float ry = y + 2 + (float)i * VIEW_ROW - finger.offset, ty = ry + VIEW_ROW / 2.0f - mmd_text_middle(), rw = wide - 4 - (float)bar, right = x + rw - 8;
        if (ry >= y + 2 + in) break;
        uint32_t color = r->off ? mml.dim : MM_WHITE;
        float top = SDL_max(ry, y + 2), low = SDL_min(ry + VIEW_ROW, y + 2 + in);
        int held = hit(TOUCH_ROW, i, x + 2, top, rw, low - top);
        if (held || (i == w->chosen && !(finger.down && finger.kind == TOUCH_ROW))) mmd_lit(x + 2, ry, rw, VIEW_ROW);
        else if (i) mmd_fill(x + 10, ry, rw - 16, 1, mml.lit);
        if (w->list == ITEM_LIST) {
            float c = mmd_number_right(r->count, right, ty, color);
            mmd_text(mm_item_name(r->id), x + 14, ty, right - c - x - 18, color);
            continue;
        }
        mmd_number_right(r->cost[w->acting] & 0x7f, right, ty, color);
        right -= 18;
        int others = 0;
        for (int p = PLACES - 1; p >= 0; p--)
            if (p != w->acting && !(r->cost[p] & 0x80) && w->m[p].there) right -= 19, others = 1, mmd_art(MM_SMALL + w->m[p].c, 0, right, ry + 7);
        if (others) right -= 19, mmd_art(MM_SMALL + w->m[w->acting].c, 0, right, ry + 7);
        mmd_text(mm_tech_plain(r->id), x + 14, ty, right - x - 18, color);
    }
    mmd_clip(0, 0, 0, 0);
    if (bar) {
        float all = (float)w->rows * VIEW_ROW;
        mmd_fill(x + wide - 7, y + 4, 3, h - 8, 0x141414);
        mmd_fill(x + wide - 7, y + 4 + (h - 8) * finger.offset / all, 3, (h - 8) * in / all, mml.edge);
    }
}

static void touch_draw(const Windows *w) {
    enum { ATTACK, TECH, COMBO, ITEM };
    const char *run = ui_text("Run away");
    float right = mmd.w - SIDE, bottom = mmd.h - 10, foot = bottom - FOOT - 5, wide = SDL_min(LIST_W, right - SIDE - CARD_W - 6); /* beside the cards */
    laid.n = 0, laid.w = mmd.w, laid.h = mmd.h;
    button(TOUCH_RUN, 0, mm_words(SDL_strcmp(run, "Run away") ? run : "Run"), SIDE, 10, 62, 30, 0);
    button(TOUCH_AUTO, 0, mm_words(ui_text("Auto")), SIDE + 67, 10, 62, 30, auto_battle_on());
    cards(w, bottom);
    int listing = w->acting >= 0 && w->list && !w->aiming;
    if (!listing) finger.on_list = 0;
    if (w->acting < 0) return;
    if (!w->list && !w->aiming) {
        int words[] = {ATTACK, w->m[w->acting].combo ? COMBO : TECH, ITEM};
        for (int i = 0; i < 3; i++) button(TOUCH_COMMAND, i, mm_text(MMT_BATTLE, words[i]), right - 124, bottom - (float)(3 - i) * (BUTTON + 5) + 5, 124, BUTTON, i == w->command);
        return;
    }
    button(TOUCH_BACK, 0, T(T_BACK), right - BACK_W, bottom - FOOT, BACK_W, FOOT, 0);
    if (w->list && w->rows + w->aiming && w->pick.id) { /* what it does */
        const Row *r = listing && finger.down && finger.kind == TOUCH_ROW && finger.what >= 0 && finger.what < w->rows ? &w->row[finger.what] : &w->pick;
        const uint32_t *line = mm_letters(w->list == TECH_LIST ? mm_text(MMT_TECH_MES, r->id) : mm_item_line(r->id));
        float end = right - BACK_W - 5, least = wide - BACK_W - 5, lw = SDL_clamp(mmd_text_width(line) + 16, least, SDL_max(end - SIDE - CARD_W - 6, least));
        mmd_panel(end - lw, bottom - FOOT, lw, FOOT);
        mmd_text(line, end - lw + 8, bottom - FOOT / 2.0f - mmd_text_middle(), lw - 16, MM_WHITE);
    }
    if (listing) {
        touch_list(w, right - wide, foot, wide);
        return;
    }
    int n = 0, k = 0;
    for (int i = PLACES; i < FIGHTERS; i++) n += w->can >> i & 1;
    int two = n > 4, lines = two ? (n + 1) / 2 : n;
    float bw = two ? SDL_min(130, (wide - 4) / 2) : SDL_min(160, wide);
    for (int i = PLACES; i < FIGHTERS; i++) {
        if (!(w->can >> i & 1)) continue;
        int on = w->aimed >> i & 1, sure = i == w->target || (on && w->aimed == w->can);
        button(TOUCH_TARGET, i | sure << 4, mm_text(MMT_FOE, w->kind[i - PLACES]), right - (float)(two && !(k & 1) ? 2 : 1) * (bw + 4) + 4,
               foot - (float)(lines - (two ? k / 2 : k)) * (BUTTON + 4) + 4, bw, BUTTON, on);
        k++;
    }
}

/* A finger at (x, y), of the picture's width and height 1. A tap is done as it is lifted; Run is held. */
uint32_t mm_battle_finger(int down, float x, float y, uint64_t ms) {
    static int moved;
    if (x < 0 && y < 0) x = -x, y = -y; /* in units (tests) */
    else x *= laid.w, y *= laid.h;
    int kind = TOUCH_NONE, what = 0;
    for (int i = 0; i < laid.n; i++)
        if (x >= laid.hit[i].x && x < laid.hit[i].x + laid.hit[i].w && y >= laid.hit[i].y && y < laid.hit[i].y + laid.hit[i].h) kind = laid.hit[i].kind, what = laid.hit[i].what;
    if (down && !finger.down) {
        finger.kind = kind, finger.what = what, moved = 0;
        if (kind == TOUCH_AUTO) auto_battle_toggle();
    }
    int drags = finger.on_list && battle_ui_scroll(&finger.scroll, &finger.offset, finger.most, down && finger.kind == TOUCH_ROW, y, ms);
    if (down && finger.kind == TOUCH_BAR && finger.on_list) finger.offset = SDL_clamp((y - track.y) / track.h * track.all - (track.all - finger.most) / 2, 0, finger.most);
    if (drags || (down && finger.kind != TOUCH_ROW && finger.kind != TOUCH_BAR && (kind != finger.kind || what != finger.what))) moved = 1;
    if (!down && finger.down && !moved && ((finger.kind > TOUCH_NONE && finger.kind < TOUCH_RUN) || finger.kind == TOUCH_KIND)) SDL_SetAtomicInt(&wanted, finger.kind | finger.what << 8);
    if (moved && finger.kind == TOUCH_ROW) finger.what = -1; /* still scrolls */
    else if (moved) finger.kind = TOUCH_NONE;
    finger.down = down;
    return down && finger.kind == TOUCH_RUN ? KEY_L | KEY_R : 0;
}

void mm_battle_draw(SDL_Renderer *ren, const SDL_Rect *area) {
    static Windows w;
    static int acting = -1;
    int is_up = seen();
    SDL_LockSpinlock(&lock);
    w = shown;
    SDL_UnlockSpinlock(&lock);
    if (mm_battle_paged() && display_touch_page()) { /* its windows are the page */
        mm_battle_edge(MM_EDGE_LINE, 0), acting = -1;
        if (is_up) field_gauges(ren, area, &w);
        return;
    }
    if (is_up && ss_battle_touch()) {
        mm_battle_edge(MM_EDGE_LINE, 0), acting = -1;
        if (mmd_begin(ren, area, w.design, 1)) touch_draw(&w), mmd_end();
        return;
    }
    int choosing = is_up && w.acting >= 0 && w.list && !w.aiming, line = choosing && w.rows && w.pick.id;
    float edge = mm_battle_edge(MM_EDGE_LINE, line);
    if (!is_up) acting = -1;
    if (!is_up || !mmd_begin(ren, area, w.design, 0)) return;
    float x = (mmd.w - PANELS_W) / 2, y = w.bottom ? mmd.h - PANELS_H - EDGE : EDGE;
    if (w.acting < 0 || acting < 0) mmd_cursor_jump();
    acting = w.acting;
    party(&w, x + LEFT_W + GAP, y);
    if (choosing) list(&w, x, y);
    else {
        mmd_panel(x, y, LEFT_W, PANELS_H);
        if (w.acting >= 0) commands(&w, x, y);
        else for (int i = 0, n = 0; i < FOES; i++)
            if (w.foe[i] >= 0) mmd_text(mm_text(MMT_FOE, w.foe[i]), x + 12, y + 9 + (float)n++ * ROW, LEFT_W - 20, MM_WHITE);
    }
    if (line) {
        const uint32_t *t = mm_letters(w.list == TECH_LIST ? mm_text(MMT_TECH_MES, w.pick.id) : mm_item_line(w.pick.id));
        float ly = w.bottom ? edge : mmd.h - edge - MM_EDGE_H, tw = SDL_min(mmd_text_width(t), PANELS_W - 16);
        mmd_panel(x, ly, PANELS_W, MM_EDGE_H);
        mmd_text(t, x + (PANELS_W - tw) / 2, ly + MM_EDGE_H / 2.0f - mmd_text_middle(), PANELS_W - 16, MM_WHITE);
    }
    mmd_end();
}
