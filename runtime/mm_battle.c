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
 * drawn is taken each frame of the game's, and the host thread draws it. */
#include "mm_battle.h"

#include <string.h>

#include "attract.h"
#include "dispatch.h"
#include "mm_data.h"
#include "mm_draw.h"
#include "mm_rules.h"
#include "mm_ui.h"
#include "modern_menu.h"

#define UPDATE 0x0219a780u /* overlays 3 and 14 are at the same addresses in both games */
#define SHOW 0x0219ad38u
#define DRAW_ALL 0x0219af9cu
#define TECHS_USABLE 0x0214433cu
#define MENU_FRAME 0x021621f0u
#define MENU_STATE 0x02144028u
#define LISTS_BUILD 0x02153eecu
#define TEXTS GAME_ADDR(0x02070908u, 0x02070928u)
#define LAYER_SHOW GAME_ADDR(0x0203d2d8u, 0x0203d308u)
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
#define DESIGN GAME_ADDR(0x02072909u, 0x02072929u)

/* The windows' object: which state, how far in it. */
enum { WINDOWS_STATE, WINDOWS_STEP = 4, COMING = 3, GOING = 4, GONE = 2 /* GOING's last step */, OURS = 0x4d4d /* a step of none of the game's: modern ones are up */ };
enum { PLACES = 3, FOES = 3, IN_BAG = 256, IN_VIEW = 3 /* of the game's */, LAST_THEIRS = 0xfa, LIST_MAX = 20, NOBODY = 0x80 };
enum { NO_LIST, TECH_LIST, ITEM_LIST };
enum { LIST_FIT = 6 /* rows of a list */ };

typedef struct Member { int8_t there, c; uint8_t ready, combo; int hp, hp_max, mp, mp_max, wait /* 0 to 256, 0 ready */; } Member;
typedef struct Row { uint16_t id; uint8_t count, off, cost[PLACES]; } Row; /* cost: bit 7 not in it */
typedef struct Windows {
    uint64_t frame; /* when it was last set, 0: not to be seen */
    int design, bottom, acting, command, list, aiming, target;
    int foe[FOES]; /* -1 none */
    Member m[PLACES];
    int rows, first, chosen; /* of the list: how many there are, the first of those in row, the one under the hand (of them all) */
    Row row[LIST_FIT], pick;      /* pick: the tech or item chosen */
} Windows;
static Windows shown;
static SDL_SpinLock lock;
enum { LATE = 60 }; /* frames of the game's it stays up while the game's own are late (mm_dialog.c) */
static int up; /* game thread */

/* ---- game thread ---- */

static int modern_now(void) { return mm_modern() && !attract_running(); }
int mm_battle_modern(void) { return up && rt_overlay_resident(3) && rt_overlay_resident(14); }
void mm_battle_reset(void) { up = 0, shown.frame = 0; }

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

/* The list's rows about the chosen one: LIST_FIT of them, moved only as far as it takes. */
static void read_list(Windows *w, uint32_t b, uint32_t place, int kind) {
    static int first, last_kind;
    static uint64_t last_frame;
    uint8_t at[LIST_MAX];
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
            at[w->rows++] = (uint8_t)i;
        }
        if (!w->rows) return;
        w->pick = tech_row(b, place, at[w->chosen]);
    } else {
        cur = rt_r16(b + 0x14fc) + (rt_r8(b + 0x14fb) >> 1);
        while (w->rows < IN_BAG && item_there((uint32_t)w->rows)) w->rows++;
        if (!w->rows) return;
        w->chosen = SDL_min(cur, w->rows - 1), w->pick = item_row((uint32_t)w->chosen);
    }
    first = SDL_clamp(first, SDL_max(w->chosen - LIST_FIT + 1, 0), w->chosen);
    first = SDL_max(SDL_min(first, w->rows - LIST_FIT), 0);
    w->first = first;
    for (int i = 0; i < LIST_FIT && first + i < w->rows; i++) w->row[i] = kind == TECH_LIST ? tech_row(b, place, at[first + i]) : item_row((uint32_t)(first + i));
}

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
    w.list = w.command = w.aiming = 0, w.target = -1;
    if (w.acting >= 0) {
        w.command = SDL_min(rt_r8(b + 0x14f2 + place), 2);
        w.aiming = rt_r8(b + 0x1509) != 0;
        w.list = w.aiming ? w.command : SDL_min(rt_r8(b + 0x14f1), ITEM_LIST); /* the commands are in the order of the lists */
        if (w.aiming) {
            w.target = rt_r8(b + 0x190f);
            w.pick = w.list == TECH_LIST ? tech_of(b + 0x15d8) : (Row){.id = rt_r16(b + 0x15f2)};
        } else if (w.list) read_list(&w, b, place, w.list);
    }
    SDL_LockSpinlock(&lock);
    shown = w;
    SDL_UnlockSpinlock(&lock);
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
    up = state < COMING || (state == GOING && step != GONE);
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
    if (mm_battle_modern() && !rt_r8(BATTLE + 0x1509)) items_in_a_row(BATTLE); /* not while aiming: the item is known by its place */
}
RT_API void rt_ct_battle_menu_state(CPU *cpu);
void rt_ct_battle_menu_state(CPU *cpu) { in_one_column(cpu, MENU_STATE); }
RT_API void rt_ct_battle_lists(CPU *cpu);
void rt_ct_battle_lists(CPU *cpu) { in_one_column(cpu, LISTS_BUILD); }

/* ---- host thread ---- */

static int seen(void) { return shown.frame && rt_frame_count - shown.frame <= LATE && rt_overlay_resident(3) && rt_overlay_resident(14); }
int mm_battle_shown(void) { return seen() && mm_ready(); }

enum { PANELS_W = 392, LEFT_W = 160, GAP = 4, RIGHT_W = PANELS_W - LEFT_W - GAP, ROW = 20, PANELS_H = 3 * ROW + 8, EDGE = 10, LINE_H = 24, MESSAGE_H = 36 };
#define LOW_COLOR 0xf8f878
#define READY_COLOR 0xf0b429
#define WAIT_COLOR 0xa8925c

float mm_battle_edge(int box, int is_up) {
    static int place[MM_EDGE_BOXES]; /* 1 the edge, 2 beside it */
    if (!is_up) place[box] = 0;
    else if (!place[box]) place[box] = place[!box] == 1 ? 2 : 1;
    return place[box] == 2 ? EDGE + (float)(box == MM_EDGE_LINE ? MESSAGE_H : LINE_H) + GAP : EDGE;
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
        const Row *r = &w->row[i];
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

void mm_battle_draw(SDL_Renderer *ren, const SDL_Rect *area) {
    static Windows w;
    static int acting = -1;
    int is_up = seen();
    SDL_LockSpinlock(&lock);
    w = shown;
    SDL_UnlockSpinlock(&lock);
    int choosing = is_up && w.acting >= 0 && w.list && !w.aiming, line = choosing && w.rows && w.pick.id;
    float edge = mm_battle_edge(MM_EDGE_LINE, line);
    if (!is_up) acting = -1;
    if (!is_up || !mmd_begin(ren, area, w.design)) return;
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
        float ly = w.bottom ? edge : mmd.h - edge - LINE_H, tw = SDL_min(mmd_text_width(t), PANELS_W - 16);
        mmd_panel(x, ly, PANELS_W, LINE_H);
        mmd_text(t, x + (PANELS_W - tw) / 2, ly + LINE_H / 2.0f - mmd_text_middle(), PANELS_W - 16, MM_WHITE);
    }
    mmd_end();
}
