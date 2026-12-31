/* The Arena of the Ages' battles in the modern style (mm_arena_battle.h).
 *
 * Three scenes of overlay 13, one after the other: "Preparing arena for battle.", the battle, and its prize. They run as
 * ever, and so do their keys; but of what they show only the pictures are drawn (video.c): the pit, the top screen's first
 * 128 lines, and the prize's, the leader with the monster. The rest is drawn by the host thread, from a copy of the
 * battle's memory taken each frame. What the battle would draw for itself is not done:
 *   - the bottom screen's names, HP, items, description and gauges, each a routine of its own;
 *   - the messages under the pit: a text that the game writes letter by letter. The letters come here (mm_dialog.c does
 *     the same with the field's), and go when the game clears that text.
 * Only battles against the game's own monsters: the wireless ones are left as they are. */
#include "mm_arena_battle.h"

#include <string.h>

#include "attract.h"
#include "dispatch.h"
#include "display.h"
#include "mm_data.h"
#include "mm_dialog.h"
#include "mm_draw.h"
#include "mm_ui.h"
#include "modern_menu.h"

/* Overlay 13 is at the same addresses in both games. */
#define PREPARING_TABLE 0x02148838u
#define BATTLE_TABLE 0x02147f7cu
#define PRIZE_TABLE 0x021465c0u
#define ITEMS_DRAW 0x02139fb8u
#define QUEUED_DRAW 0x0213a2d4u
#define NAMES_DRAW 0x0213a4dcu
#define HP_DRAW 0x0213a67cu
#define LINE_DRAW 0x0213a884u
#define GAUGES_DRAW 0x021345d8u
#define MESSAGE_START 0x02134780u
#define FIGHTERS 0x0214c6e0u /* the player's and the rival's, FIGHTER_SIZE each: the kind, +2 the element, +6 HP, +8 most HP */

#define SCENE_NOW GAME_ADDR(0x0207088cu, 0x020708acu)
#define TEXTS GAME_ADDR(0x02070908u, 0x02070928u)
#define TEXT_LETTERS GAME_ADDR(0x0203ae34u, 0x0203ae5cu)
#define TEXT_CLEAR GAME_ADDR(0x0203b114u, 0x0203b144u)
#define BAG GAME_ADDR(0x02072bb4u, 0x02072bd4u) /* 4 an item: its number, how many */
#define DESIGN GAME_ADDR(0x02072909u, 0x02072929u)

/* Of the battle: its object is 8 before what the scenes' list has. */
enum { FIGHTER_SIZE = 0x34, SOLO = 0x8320 /* 2: against the game */, STATE = 0x8758, QUEUED = 0x875a, QUEUED_RIVAL = 0x8804, GAUGE = 0x875e, GAUGE_MOST = 0x8762,
       TOUCHES = 0x81e4 /* 0x28 an item: it can be touched */, ITEMS = 0x8bcc };
/* Of its items' object. */
enum { USABLE = 0xe, SIGN = 0xf /* free in the game's: OURS while nothing of it is drawn */, CHOSEN = 0x10, OURS = 0x4d };
enum { ENTRANCE = 1, CHOOSING = 2, ACTION = 3 }; /* the battle's states; then its end */
enum { PREPARING_SOLO = 0x3158, PRIZE_PAGE = 0x7440 - 8, PRIZE_SOLO = 0x12 };
enum { NONE, PREPARING, BATTLE, PRIZE };
enum { NO_ITEM = 8, LETTERS = 128, PIT_W = 256, PIT_H = 128, SPOT_X = 28, SPOT_Y = 66, SPOT_W = 200, SPOT_H = 76 };

typedef struct Message { int32_t count; MmLetter letter[LETTERS]; } Message;
static Message message; /* game thread */
static int reading;     /* the game is writing it */

typedef struct Fighter { int name, element, hp, hp_max, wait /* 0 to 256, its turn */, item; } Fighter;
typedef struct Shown {
    int kind, frames; /* frames: how long it has been on */
    int design, usable, chosen, prize, count[MM_TRAININGS];
    Fighter f[2];
    Message m;
} Shown;
static Shown now, shown; /* the game thread's, the host's */
static SDL_SpinLock lock;
static SDL_AtomicInt up; /* 1 a scene of these, to 1 + AFTER after it: until a whole DS picture is there */
enum { AFTER = 2 };

/* ---- game thread ---- */

static int scene_kind(void) {
    uint32_t s = rt_r32(SCENE_NOW);
    if (!mm_modern() || attract_running() || s >> 24 != 2 || !rt_overlay_resident(13)) return NONE;
    switch (rt_r32(s)) {
    case PREPARING_TABLE: return rt_r16(s + PREPARING_SOLO) ? PREPARING : NONE;
    case BATTLE_TABLE: return rt_r8(s - 8 + SOLO) == 2 ? BATTLE : NONE;
    case PRIZE_TABLE: return rt_r16(s + PRIZE_PAGE) == PRIZE_SOLO ? PRIZE : NONE;
    default: return NONE;
    }
}
static int modern_battle(void) { return scene_kind() == BATTLE; }

int mm_arena_battle_rows(int *rows) {
    *rows = now.kind == BATTLE ? PIT_H : now.kind == PRIZE ? SPOT_Y + SPOT_H : 0;
    return now.kind != NONE;
}
int mm_arena_battle_choosing(void) { return SDL_GetAtomicInt(&up) == 1 && shown.kind == BATTLE; }

static void take(void) {
    now.design = rt_r8(DESIGN) & 7, now.prize = (int)rt_r16(MM_MONSTER_AT + 0x60);
    if (now.kind == PREPARING) now.f[0].name = mm_monster_name(rt_r8(MM_MONSTER_AT));
    if (now.kind != BATTLE) return;
    uint32_t b = rt_r32(SCENE_NOW) - 8, state = rt_r16(b + STATE);
    for (uint32_t i = 0; i < 2; i++) {
        uint32_t r = FIGHTERS + FIGHTER_SIZE * i, wait = rt_r16(b + GAUGE + 2 * i), all = rt_r16(b + GAUGE_MOST + 2 * i);
        now.f[i] = (Fighter){.name = mm_monster_name((int)rt_r16(r)), .element = rt_r8(r + 2), .hp = SDL_max((int16_t)rt_r16(r + 6), 0), .hp_max = (int16_t)rt_r16(r + 8),
                             .wait = all ? (int)SDL_min(wait * 256 / all, 256) : 0, .item = state ? (int)rt_r16(b + (i ? QUEUED_RIVAL : QUEUED)) : NO_ITEM /* not set up yet */};
    }
    now.usable = state == CHOOSING || state == ACTION;
    now.chosen = (int)rt_r16(b + ITEMS + CHOSEN) & (MM_TRAININGS - 1);
    memset(now.count, 0, sizeof now.count);
    for (uint32_t i = 0; i < MM_BAG; i++) {
        uint32_t item = rt_r16(BAG + 4 * i) - MM_TRAINING;
        if (item < MM_TRAININGS) now.count[item] = rt_r8(BAG + 4 * i + 2);
    }
    now.m = message;
}

void mm_arena_battle_vblank(void) {
    int kind = scene_kind(), was = SDL_GetAtomicInt(&up);
    if (kind != now.kind) {
        now.frames = 0;
        if (kind) mm_refresh();
    } else now.frames++;
    now.kind = kind;
    if (!kind) {
        if (was) SDL_SetAtomicInt(&up, was > AFTER ? 0 : was + 1);
        return;
    }
    take();
    SDL_LockSpinlock(&lock);
    shown = now;
    SDL_UnlockSpinlock(&lock);
    SDL_SetAtomicInt(&up, 1);
}

void mm_arena_battle_state(RtStateIO *s) {
    if (rt_state_loading(s)) message.count = 0;
    rt_state_optional(s, "mm_arena", &message, sizeof message);
    if (rt_state_loading(s)) message.count = SDL_clamp(message.count, 0, LETTERS), now.kind = NONE;
}

int mm_arena_battle_letter(uint32_t glyph, int x, int y) {
    if (!reading) return 0;
    if (message.count < LETTERS) message.letter[message.count++] = (MmLetter){(uint16_t)glyph, (int16_t)x, (int16_t)y, 0};
    return 1;
}

RT_API void rt_ct_arena_message(CPU *cpu);
void rt_ct_arena_message(CPU *cpu) {
    reading = modern_battle();
    rt_call_wrapped(cpu, "ov013", MESSAGE_START); /* it clears the one before */
    reading = 0;
}
/* Each frame of the battle's own: the style may have changed since its panels were drawn, or a state been loaded. */
static void panels(CPU *cpu) {
    uint32_t s = rt_r32(SCENE_NOW);
    if (s >> 24 != 2 || rt_r32(s) != BATTLE_TABLE || !rt_overlay_resident(13)) return;
    uint32_t b = s - 8, o = b + ITEMS;
    int ours = modern_battle();
    if (!ours && rt_r8(o + SIGN) == OURS) {
        uint32_t r0 = R[0], r1 = R[1], lr = R[14];
        rt_call_game(cpu, NAMES_DRAW, o, b, 0), rt_call_game(cpu, ITEMS_DRAW, o, b, 0), rt_call_game(cpu, QUEUED_DRAW, o, b, 0);
        R[0] = r0, R[1] = r1, R[14] = lr;
    }
    rt_w8(o + SIGN, ours ? OURS : 0);
}
RT_API void rt_ct_text_letters(CPU *cpu);
void rt_ct_text_letters(CPU *cpu) {
    if (R[0] == TEXTS) panels(cpu);
    reading = R[0] == TEXTS && now.kind == BATTLE;
    rt_call_wrapped(cpu, "main", TEXT_LETTERS);
    reading = 0;
}
RT_API void rt_ct_text_clear(CPU *cpu);
void rt_ct_text_clear(CPU *cpu) {
    if (R[0] == TEXTS && !R[1]) message.count = 0;
    rt_call_wrapped(cpu, "main", TEXT_CLEAR);
}

RT_API void rt_ct_arena_items_draw(CPU *cpu);
void rt_ct_arena_items_draw(CPU *cpu) {
    if (!modern_battle()) {
        rt_call_wrapped(cpu, "ov013", ITEMS_DRAW);
        return;
    }
    uint32_t state = rt_r16(R[1] + STATE); /* what it does besides: whether they can be used */
    if (state >= ENTRANCE && state <= ACTION) rt_w8(R[0] + USABLE, state != ENTRANCE);
    for (uint32_t i = 0; i < MM_TRAININGS; i++) rt_w32(R[1] + TOUCHES + 0x28 * i, rt_r8(R[0] + USABLE) != 0);
    RT_RETURN(R[14]);
}
RT_API void rt_ct_arena_hp_draw(CPU *cpu);
void rt_ct_arena_hp_draw(CPU *cpu) {
    if (!modern_battle()) {
        rt_call_wrapped(cpu, "ov013", HP_DRAW);
        return;
    }
    rt_w16(R[0] + 0xa, (uint16_t)rt_r16(FIGHTERS + 6)), rt_w16(R[0] + 0xc, (uint16_t)rt_r16(FIGHTERS + FIGHTER_SIZE + 6)); /* drawn when it changes */
    RT_RETURN(R[14]);
}
static void not_drawn(CPU *cpu, uint32_t addr) {
    if (modern_battle()) RT_RETURN(R[14]);
    else rt_call_wrapped(cpu, "ov013", addr);
}
RT_API void rt_ct_arena_queued_draw(CPU *cpu);
void rt_ct_arena_queued_draw(CPU *cpu) { not_drawn(cpu, QUEUED_DRAW); }
RT_API void rt_ct_arena_names_draw(CPU *cpu);
void rt_ct_arena_names_draw(CPU *cpu) { not_drawn(cpu, NAMES_DRAW); }
RT_API void rt_ct_arena_line_draw(CPU *cpu);
void rt_ct_arena_line_draw(CPU *cpu) { not_drawn(cpu, LINE_DRAW); }
RT_API void rt_ct_arena_gauges_draw(CPU *cpu);
void rt_ct_arena_gauges_draw(CPU *cpu) { not_drawn(cpu, GAUGES_DRAW); }

/* ---- host thread ---- */

int mm_arena_battle_shown(void) { return SDL_GetAtomicInt(&up) && mm_ready(); }

/* wireless1.msg's strings */
enum { A_WON = 0x0c, A_RETURN = 0x0e, A_PRIZE = 0x13, A_TITLE = 0x15, A_ITEM = 0x3d, A_PREPARING = 0x55 };
#define TURN_COLOR 0xf0b429
#define TRACK_COLOR 0x141414
enum { EDGE = 12, TOP_Y = 8, WHO_H = 54, SAY_Y = 70, SAY_LINE = 12, COLUMNS = 4, LINE_H = 20, GAP = 4 };
#define ITEM_H (mmd.touch ? 29 : 19)
#define BAG_H (2 * ITEM_H + 6)

static const uint32_t *A(int s) { return mm_text(MMT_ARENA, s); }
static const uint32_t *monster(const Fighter *f) { return mm_text(MMT_ARENA_MON, f->name); }

static void in_middle(const uint32_t *t, float x, float y, float w, uint32_t color) {
    float tw = SDL_min(mmd_text_width(t), w - 16);
    mmd_text(t, x + (w - tw) / 2, y, w - 16, color);
}

/* A part of the top screen, between what is drawn before and after it. */
static void picture(SDL_Renderer *ren, const SDL_Rect *area, SDL_FRect from, float x, float y, float w, float h, int design, int lit) {
    SDL_FRect to = mmd_pixels(x, y, w, h);
    mmd_end();
    to.x += (float)area->x, to.y += (float)area->y;
    display_top_part(ren, &from, &to, lit);
    mmd_begin(ren, area, design, 1);
}

static void element(int e, float cx, float cy) { mmd_art_scaled(MM_ELEMENT + e, 0, cx - 6, cy - 6, 0.75f); } /* 12 of its 16 */

static void fighter(const Fighter *f, int rival) {
    float w = mmd.w < 560 ? 170 : 200, x = rival ? mmd.w - EDGE - w : EDGE, y = TOP_Y, r = x + w - 10, bar = w - 82;
    char s[16];
    mmd_panel(x, y, w, WHO_H);
    float n = mmd_text(monster(f), x + 10, y + 7, w - 60, MM_WHITE);
    if (f->element < 4) element(f->element, x + 10 + n + 11, y + 12);
    mmd_text_right(mm_words(rival ? "P2" : "P1"), r, y + 7, 0, mml.dim);
    SDL_snprintf(s, sizeof s, "%d/%d", f->hp, f->hp_max);
    mmd_text(T(T_HP), x + 10, y + 21, 0, mml.dim), mmd_text_right(mm_words(s), x + 10 + bar, y + 21, 0, MM_WHITE);
    mmd_bar(x + 10, y + 32, bar, 3, f->hp, SDL_max(f->hp_max, 1), f->hp, HP_COLOR);
    mmd_box(r - 52, y + 24, 52, 7, TRACK_COLOR, MM_WHITE);
    mmd_fill(r - 51, y + 25, 50 * (float)f->wait / 256, 5, TURN_COLOR);
    float label = mmd_text(A(A_ITEM), x + 10, y + 41, 0, mml.dim);
    int none = f->item >= NO_ITEM;
    mmd_text_right(none ? mm_words("---") : rival ? mm_words("???") : mm_item_name(MM_TRAINING + f->item), r, y + 41, w - 26 - label, none ? mml.dim : MM_WHITE);
}

static float item_x(int i) { return EDGE + 3 + (mmd.w - 2 * EDGE - 6) / COLUMNS * (float)(i / 2); }
static float item_y(int i) { return mmd.h - TOP_Y - BAG_H + 3 + (float)(i % 2 * ITEM_H); }
static float item_w(void) { return (mmd.w - 2 * EDGE - 6) / COLUMNS; }

static void items(const Shown *s) {
    static int was_usable;
    float y = mmd.h - TOP_Y - BAG_H, w = mmd.w - 2 * EDGE, iw = item_w();
    mmd_panel(EDGE, y, w, BAG_H);
    for (int i = 0; i < MM_TRAININGS; i++) {
        float x = item_x(i), iy = item_y(i), r = x + iw - 16; /* clear of the hand on the next column */
        int on = s->usable && s->count[i];
        uint32_t color = on ? MM_WHITE : mml.dim;
        if (s->usable && i == s->chosen) mmd_lit(x, iy, iw, ITEM_H);
        mmd_number_right(s->count[i], r, iy + ITEM_H / 2 - 4, color);
        float a = mmd_alpha(on ? 1 : 0.45f);
        if (mm_training_element[i] >= 0) element(mm_training_element[i], r - 20, iy + ITEM_H / 2.0f);
        mmd_alpha(a);
        mmd_text(mm_item_name(MM_TRAINING + i), x + 8, iy + ITEM_H / 2 - 4, iw - (mm_training_element[i] >= 0 ? 55 : 39), color);
    }
    if (s->usable) {
        mmd_panel(EDGE, y - GAP - LINE_H, w, LINE_H);
        in_middle(mm_letters(mm_item_line(MM_TRAINING + s->chosen)), EDGE, y - GAP - LINE_H / 2.0f - mmd_text_middle(), w, MM_WHITE);
        if (!was_usable) mmd_cursor_jump();
        mmd_cursor(item_x(s->chosen) - 11, item_y(s->chosen) + ITEM_H / 2 - 6);
    }
    was_usable = s->usable;
}

/* What the game wrote, each of its lines in the middle. */
static void say(const Message *m) {
    int lines = 0;
    if (!m->count) return;
    for (int i = 0; i < m->count; i++) lines += !i || m->letter[i].y != m->letter[i - 1].y;
    float w = SDL_min(392, mmd.w - 40), x = (mmd.w - w) / 2, y = SAY_Y;
    mmd_panel(x, y, w, (float)(10 + SAY_LINE * lines));
    y += 5 + SAY_LINE / 2.0f - mmd_text_middle();
    for (int i = 0, n; i < m->count; i = n, y += SAY_LINE) {
        for (n = i + 1; n < m->count && m->letter[n].y == m->letter[i].y;) n++;
        const MmLetter *first = &m->letter[i], *last = &m->letter[n - 1];
        float at = (mmd.w - (float)(last->x - first->x) - mmd_text_width((uint32_t[]){mm_letter_code(last), MMT_END})) / 2;
        for (int k = i; k < n; k++) mmd_letter(mm_letter_code(&m->letter[k]), at + (float)(m->letter[k].x - first->x), y, 1, MM_WHITE);
    }
}

void mm_arena_battle_draw(SDL_Renderer *ren, const SDL_Rect *area) {
    static Shown s;
    D = mm_data();
    SDL_LockSpinlock(&lock);
    s = shown;
    SDL_UnlockSpinlock(&lock);
    if (!mmd_begin(ren, area, s.design, 1)) return;
    mmd_backdrop();
    int drawn = s.frames >= AFTER; /* the top screen is this scene's */
    if (s.kind == BATTLE) {
        float w = SDL_min(mmd.w, mmd.h * PIT_W / PIT_H), h = w * PIT_H / PIT_W;
        if (drawn) picture(ren, area, (SDL_FRect){0, 0, PIT_W, PIT_H}, (mmd.w - w) / 2, (mmd.h - h) / 2, w, h, s.design, 0);
        else mmd_fill((mmd.w - w) / 2, (mmd.h - h) / 2, w, h, 0);
        fighter(&s.f[0], 0), fighter(&s.f[1], 1);
        items(&s), say(&s.m);
        mmd_end();
        return;
    }
    mmd_clock((uint32_t)D->seconds, 1, 1);
    float bar = ui_separator(ui_top(A(A_TITLE))), foot = ui_foot();
    mmd_text(monster(&s.f[0]), bar, BAR_Y, 0, MM_WHITE);
    float x = (mmd.w - 280) / 2, y = mmd.h / 2;
    if (s.kind == PREPARING) {
        mmd_panel(x, y - 24, 280, 48);
        in_middle(A(A_PREPARING), x, y - mmd_text_middle(), 280, MM_WHITE);
    } else {
        float w = SPOT_W * 1.5f, h = SPOT_H * 1.5f;
        mmd_panel(x, y + 14, 280, 52);
        in_middle(A(RT_JAPAN ? A_WON : A_PRIZE), x, y + (RT_JAPAN ? 43 : 24), 280, mml.dim); /* Japanese: after the item */
        if (s.prize) in_middle(mm_item_name(s.prize), x, y + (RT_JAPAN ? 24 : 43), 280, MM_WHITE);
        ui_foot_key("A", A(A_RETURN), foot, 0);
        mmd_page(0);
        if (drawn) picture(ren, area, (SDL_FRect){SPOT_X, SPOT_Y, SPOT_W, SPOT_H}, (mmd.w - w) / 2, y - 10 - h, w, h, s.design, 1);
    }
    mmd_end();
}

int mm_arena_battle_touch(float x, float y, int *tx, int *ty) {
    int kind = SDL_GetAtomicInt(&up) == 1 ? shown.kind : NONE;
    if (kind == PRIZE) return *tx = 128, *ty = 132, 1; /* its button: a tap anywhere */
    if (kind != BATTLE) return 0;
    for (int i = 0; i < MM_TRAININGS; i++) {
        float ix = item_x(i), iy = item_y(i);
        if (x >= ix && x < ix + item_w() && y >= iy && y < iy + ITEM_H) return *tx = 8 + 124 * (i % 2) + 58, *ty = 56 + 28 * (i / 2) + 12, 1;
    }
    return 0;
}
