/* The modern menus' game side: the way in, the wait, and what the pages ask of the game (modern_menu.h). */
#include "modern_menu.h"

#include "display.h"
#include "dispatch.h"
#include "mm_data.h"
#include "mm_draw.h"
#include "mm_game.h"
#include "mm_pages.h"
#include "mm_ui.h"
#include "rt.h"
#include "system_menu.h"
#include "video.h"

#define DOOR GAME_ADDR(0x0202edf8u, 0x0202ee04u)
#define WAIT_VBLANK 0x02008fa4u /* OS_WaitVBlankIntr */
#define SOUND_EFFECT GAME_ADDR(0x020445f0u, 0x02044620u)
#define SOUND_FRAME GAME_ADDR(0x02043770u, 0x020437a0u) /* what the game's loops call each frame: it sends the sounds asked for */
#define MENU_NUMBER GAME_ADDR(0x0207321cu, 0x0207323cu) /* the menu the game asks for; from 0xb: name entry, shops, ages */

static SDL_AtomicInt is_open, sound_asked; /* sound_asked: 1 + a sound */
static SDL_AtomicInt config_asked, state_asked; /* config_asked: 1 + (setting << 8 | value) */
static SDL_Mutex *lock; /* the request and its result */
static MmReq asked;
static int answered, answer;
static uint32_t held; /* keys down since before the menu opened or closed: not presses for whoever has them now */
static uint32_t prev_keys;
static int seen_open; /* 1 the menu, 2 Settings alone */

int mm_is_open(void) { return SDL_GetAtomicInt(&is_open); }
uint32_t rt_menu_door(void) { return DOOR; }
void mm_reset(void) {
    SDL_SetAtomicInt(&is_open, 0);
    asked = (MmReq){0};
    answered = 0;
}

/* ---- game thread ---- */

int mm_modern(void) {
    static int forced = -1;
    if (forced < 0) forced = SDL_getenv("EGG_MODERN_UI") ? SDL_atoi(SDL_getenv("EGG_MODERN_UI")) + 1 : 0;
    return forced ? forced - 1 : display_setting_get(SET_UI_STYLE) == UI_MODERN;
}

/* The registers a function may change: put back, the game is as it was when it called the menu. */
typedef struct Entry { uint32_t r[4], r12, lr; } Entry;
static void put_back(CPU *cpu, const Entry *e) {
    for (int i = 0; i < 4; i++) R[i] = e->r[i];
    R[12] = e->r12, R[14] = e->lr;
}

/* The DS menu itself, on page `number`. */
static void old_menu(CPU *cpu, const Entry *e, int number) {
    put_back(cpu, e);
    rt_w8(MENU_NUMBER, (uint8_t)number);
    rt_ret_push(cpu, e->lr); /* it returns here, even in a thread loaded from a state, whose callers are not on the stack */
    rt_call_wrapped(cpu, "main", DOOR);
    rt_ret_pop(cpu);
}

static MmReq take_request(void) {
    SDL_LockMutex(lock);
    MmReq r = asked;
    SDL_UnlockMutex(lock);
    return r;
}
static void done(int value) {
    SDL_LockMutex(lock);
    asked = (MmReq){0};
    answered = 1, answer = value;
    SDL_UnlockMutex(lock);
}

RT_API void rt_ct_menu_door(CPU *cpu);
void rt_ct_menu_door(CPU *cpu) {
    int number = (int)rt_r8(MENU_NUMBER);
    if (cpu->resume_pc || !mm_modern() || number >= MM_SAVE_AFTER) { /* resume_pc: loaded from a state saved in the DS menu */
        rt_call_wrapped(cpu, "main", DOOR);
        return;
    }
    if (!lock) lock = SDL_CreateMutex();
    Entry entry = {{R[0], R[1], R[2], R[3]}, R[12], R[14]};
    mm_reset(), mm_pages_new();
    mm_snapshot(cpu);
    if (SDL_getenv("EGG_MENU_CHECK")) mm_check(cpu);
    int lines = video_lines_drawn();
    rt_log("menu: page %d, overlays 12 and 18 resident %d %d", number, rt_overlay_resident(12), rt_overlay_resident(18));
    SDL_SetAtomicInt(&is_open, 1);
    for (int open = 1; open;) {
        /* A state saved here is one saved as the game goes into its menu, which loading it does again. */
        put_back(cpu, &entry);
        if (rt_state_request) {
            cpu->poll_pc = DOOR;
            rt_state_poll(cpu);
            cpu->poll_pc = 0;
        }
        MmReq r = take_request();
        int sound = SDL_SetAtomicInt(&sound_asked, 0);
        if (sound) rt_call_game(cpu, SOUND_EFFECT, (uint32_t)sound - 1, 0, 0);
        rt_call_game(cpu, SOUND_FRAME, 0, 0, 0); /* before the request: a save takes a while */
        switch (r.kind) {
        case MM_REQ_NONE: break;
        case MM_REQ_CLOSE: open = 0, done(1); break;
        case MM_REQ_OLD_PAGE:
            SDL_SetAtomicInt(&is_open, 0);
            old_menu(cpu, &entry, r.a);
            rt_w8(MENU_NUMBER, (uint8_t)number);
            mm_snapshot(cpu);
            done(1);
            if (mm_modern()) SDL_SetAtomicInt(&is_open, 1);
            else open = 0; /* turned off there */
            break;
        default: {
            int ok = mm_act(cpu, &r);
            if (ok) mm_snapshot(cpu);
            done(ok);
        }
        }
        if (open) rt_call_game(cpu, WAIT_VBLANK, 0, 0, 0);
    }
    rt_log("menu: closed, %d DS lines drawn meanwhile", video_lines_drawn() - lines);
    SDL_SetAtomicInt(&is_open, 0);
    put_back(cpu, &entry);
    RT_RETURN(R[14]); /* loaded from a state, the caller has to be gone into again */
}

void mm_vblank(void) {
    int c = SDL_SetAtomicInt(&config_asked, 0);
    if (c) mm_config_write((c - 1) >> 8, (c - 1) & 0xff);
    if (SDL_SetAtomicInt(&state_asked, 0) || c || mm_texts_old()) mm_refresh();
}

/* ---- host thread ---- */

int mm_covers(void) { return sysmenu_is_open() && (mm_is_open() || mm_modern()); }
int mm_shown(void) { return mm_is_open() || (mm_covers() && !sysmenu_asking_load() && mm_ready()); }
int mm_config(int setting, int value) { return SDL_CompareAndSwapAtomicInt(&config_asked, 0, 1 + (setting << 8 | value)); }

int mm_request(MmReq r) {
    if (!mm_is_open()) return 0;
    SDL_LockMutex(lock);
    int free = asked.kind == MM_REQ_NONE;
    if (free) asked = r, answered = 0;
    SDL_UnlockMutex(lock);
    return free;
}

int mm_result(int *value) {
    if (!lock) return 0;
    SDL_LockMutex(lock);
    int got = answered;
    if (got && value) *value = answer;
    answered = 0;
    SDL_UnlockMutex(lock);
    return got;
}

void mm_sound(int sound) { SDL_SetAtomicInt(&sound_asked, 1 + sound); }

static int has_input(void) { return mm_is_open() ? 1 : mm_covers() ? 2 : 0; }
void mm_finger(int down, float x, float y) { mm_pages_finger(down, x, y, has_input() != seen_open || !seen_open); }
int mm_back(void) { return has_input() ? mm_pages_back(), 1 : 0; }
uint32_t mm_input(uint32_t keys) {
    static uint32_t repeat_key, repeat_at;
    int open = has_input();
    if (open != seen_open) {
        seen_open = open, held = keys;
        if (open == 1) mm_pages_open();
        if (open == 2) SDL_SetAtomicInt(&state_asked, 1), mm_pages_settings();
    }
    if (open && mm_settings_grabs()) held = keys; /* nor when let go of */
    held &= keys;
    keys &= ~held;
    uint32_t pressed = keys & ~prev_keys, now = (uint32_t)SDL_GetTicks();
    prev_keys = keys;
    if (!open) return keys;
    /* a direction held: again after a third of a second, then every 70 ms */
    const uint32_t ways = KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT;
    if (pressed & ways) repeat_key = pressed & ways, repeat_at = now + 330;
    uint32_t again = keys & repeat_key;
    if (!again) repeat_key = 0;
    else if ((int32_t)(now - repeat_at) >= 0) pressed |= again, repeat_at = now + 70;
    mm_pages_frame(pressed);
    return 0;
}

void mm_draw(SDL_Renderer *ren, const SDL_Rect *area) {
    static uint64_t total;
    static int frames;
    uint64_t t = SDL_GetPerformanceCounter();
    const MmData *d = mm_data();
    if (!mm_ready() || !mmd_begin(ren, area, d->design)) return;
    if (mm_shown()) mm_pages_draw(d);
    else mm_settings_question(); /* Quick load's, over the game */
    mmd_end();
    total += SDL_GetPerformanceCounter() - t;
    if (++frames == 240) {
        if (SDL_getenv("EGG_LOG_FPS")) rt_log("menu: %d quads, %.3f ms a frame", mmd_quads(), (double)total * 1000 / (double)SDL_GetPerformanceFrequency() / frames);
        total = 0, frames = 0;
    }
}
