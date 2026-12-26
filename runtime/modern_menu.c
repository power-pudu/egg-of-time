/* The modern menus' game side: the way in, the wait, and what the pages ask of the game (modern_menu.h). */
#include "modern_menu.h"

#include "display.h"
#include "dispatch.h"
#include "rt.h"
#include "video.h"

#define DOOR GAME_ADDR(0x0202edf8u, 0x0202ee04u)
#define WAIT_VBLANK 0x02008fa4u /* OS_WaitVBlankIntr */
#define SOUND_EFFECT GAME_ADDR(0x020445f0u, 0x02044620u)
#define MENU_NUMBER GAME_ADDR(0x0207321cu, 0x0207323cu) /* the menu the game asks for; from 0xb: name entry, shops, ages */

static SDL_AtomicInt is_open;
static SDL_Mutex *lock; /* the request and its result */
static MmReq asked;
static int answered, answer;
static uint32_t held; /* keys down since before the menu opened or closed: not presses for whoever has them now */
static uint32_t prev_keys;
static int seen_open;

int mm_is_open(void) { return SDL_GetAtomicInt(&is_open); }
uint32_t rt_menu_door(void) { return DOOR; }
void mm_reset(void) {
    SDL_SetAtomicInt(&is_open, 0);
    asked = (MmReq){0};
    answered = 0;
}

/* ---- game thread ---- */

static int modern_on(void) {
    static int forced = -1;
    if (forced < 0) forced = SDL_getenv("EGG_MODERN_UI") ? SDL_atoi(SDL_getenv("EGG_MODERN_UI")) + 1 : 0;
    return forced ? forced - 1 : display_setting_get(SET_MODERN_UI);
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
    if (cpu->resume_pc || !modern_on() || number >= MM_PAGES) { /* resume_pc: loaded from a state saved in the DS menu */
        rt_call_wrapped(cpu, "main", DOOR);
        return;
    }
    if (!lock) lock = SDL_CreateMutex();
    Entry entry = {{R[0], R[1], R[2], R[3]}, R[12], R[14]};
    mm_reset();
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
        switch (r.kind) {
        case MM_REQ_NONE: break;
        case MM_REQ_CLOSE: open = 0, done(1); break;
        case MM_REQ_OLD_PAGE:
            SDL_SetAtomicInt(&is_open, 0);
            old_menu(cpu, &entry, r.a);
            rt_w8(MENU_NUMBER, (uint8_t)number);
            SDL_SetAtomicInt(&is_open, 1);
            done(1);
            break;
        case MM_REQ_SOUND: rt_call_game(cpu, SOUND_EFFECT, (uint32_t)r.a, 0, 0), done(1); break;
        }
        if (open) rt_call_game(cpu, WAIT_VBLANK, 0, 0, 0);
    }
    rt_log("menu: closed, %d DS lines drawn meanwhile", video_lines_drawn() - lines);
    SDL_SetAtomicInt(&is_open, 0);
    put_back(cpu, &entry);
    RT_RETURN(R[14]); /* loaded from a state, the caller has to be gone into again */
}

/* ---- host thread ---- */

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

uint32_t mm_input(uint32_t keys) {
    int open = mm_is_open();
    if (open != seen_open) seen_open = open, held = keys;
    held &= keys;
    keys &= ~held;
    uint32_t pressed = keys & ~prev_keys;
    prev_keys = keys;
    if (!open) return keys;
    if (pressed & KEY_B) mm_request((MmReq){MM_REQ_CLOSE, 0, 0, 0});
    return 0;
}

void mm_draw(SDL_Renderer *ren) {
    SDL_SetRenderDrawColor(ren, 60, 60, 66, 255);
    SDL_RenderClear(ren);
}
