/* The SNES version's attract mode (attract.h). Room 0x1B1 is its hub: the script there goes by a step in event flag byte
 * 0x62 to each group of scenes, whose scripts come back to it; bit 2 of flag byte 0x57 tells all of them that it is the demo.
 * The front end leaves for it as for a New Game, and the hub is then put in place of the new game's room. It ends with the
 * console powered on again, straight to the title, so nothing of it stays behind. */
#include "attract.h"

#include <SDL3/SDL.h>

#include "dispatch.h"
#include "rt.h"

#define LOCATION GAME_ADDR(0x020720a0u, 0x020720c0u)
#define FLAGS rt_r32(GAME_ADDR(0x0207b50cu, 0x0207b52cu)) /* the event flags, the SNES's $7F0000 */
#define STATS GAME_ADDR(0x0207291cu, 0x0207293cu)         /* the characters', 0x60 bytes each */
#define SCREEN_STATE GAME_ADDR(0x020708d4u, 0x020708f4u)  /* a pointer: the field's fades at +0x3c on */
#define SCENE_KIND GAME_ADDR(0x020708ecu, 0x0207090cu)   /* what runs next: 1 the field */
#define EVENT_NUMBER GAME_ADDR(0x0207b450u, 0x0207b470u)  /* the special event a script asks for */
#define SCENE_NEXT GAME_ADDR(0x0202fc30u, 0x0202fc3cu)
#define SPECIAL_EVENT GAME_ADDR(0x0202eda4u, 0x0202edb0u)
enum { HUB = 0x1B1, STEP = 0x62, DEMO = 0x57 };
enum { RACE = 0x60, CARD = 0x61 };

enum { OFF, ASKED, RUNNING, OVER };
static SDL_AtomicInt state, by_button;
static int left, was; /* the step the hub left behind; the last room */

void attract_ask(void) { SDL_CompareAndSwapAtomicInt(&state, OFF, ASKED); }
int attract_running(void) { return SDL_GetAtomicInt(&state) >= RUNNING; }

int attract_asked(void) {
    static int looked;
    const char *from = looked ? NULL : SDL_getenv("EGG_ATTRACT"); /* tests: the demo at once, from that step */
    looked = 1;
    if (from) attract_ask();
    return SDL_GetAtomicInt(&state) == ASKED;
}

static void end(int button) {
    if (!SDL_CompareAndSwapAtomicInt(&state, RUNNING, OVER)) return;
    SDL_SetAtomicInt(&by_button, button);
    rt_log("attract: over");
    rt_state_request = RT_STATE_REBOOT;
}
void attract_leave(void) { end(1); }

int attract_back(int *menu) {
    *menu = SDL_GetAtomicInt(&by_button);
    return SDL_CompareAndSwapAtomicInt(&state, OVER, OFF);
}

/* After the front end, r0 what was chosen: 0 a New Game, which sets up the game's memory. */
RT_API void rt_ct_scene_next(CPU *cpu);
void rt_ct_scene_next(CPU *cpu) {
    rt_call_wrapped(cpu, "main", SCENE_NEXT);
    if (!SDL_CompareAndSwapAtomicInt(&state, ASKED, RUNNING)) return;
    const char *from = SDL_getenv("EGG_ATTRACT");
    rt_w16(LOCATION, HUB);
    rt_w8(FLAGS + STEP, from ? (uint8_t)SDL_strtol(from, NULL, 16) : 1);
    rt_w8(FLAGS + DEMO, rt_r8(FLAGS + DEMO) | 4);
    for (uint32_t c = 0; c < 7; c++) { /* the SNES demo's 800 HP and 80 MP: most, now */
        uint32_t s = STATS + 0x60u * c;
        rt_w16(s, 800), rt_w16(s + 2, 800), rt_w16(s + 4, 80), rt_w16(s + 6, 80);
    }
    left = 0, was = -1;
    rt_log("attract: start");
}

/* A script's special event, run between two rooms. */
RT_API void rt_ct_special_event(CPU *cpu);
void rt_ct_special_event(CPU *cpu) {
    if (!attract_running()) {
        rt_call_wrapped(cpu, "main", SPECIAL_EVENT);
        return;
    }
    int event = rt_r16(EVENT_NUMBER), step = rt_r8(FLAGS + STEP);
    rt_log("attract: event %02x at step %02x", (unsigned)event, (unsigned)step);
    if (step == 0x48) rt_w8(FLAGS + STEP, 0x4A); /* past the Black Omen */
    rt_w32(SCENE_KIND, 1);
    RT_RETURN(R[14]);
}

void attract_frame(void) {
    if (SDL_GetAtomicInt(&state) != RUNNING) return;
    int now = rt_r16(LOCATION);
    if (now == was) return;
    if (was == HUB) {
        left = rt_r8(FLAGS + STEP);
        /* Commands 0xDE and 0xDF (to rooms 0xA5, 0xE6 and 0x87) ask the next room to light itself, which none of these
         * does here: they stayed black. Without that flag the game lights them, as after 0xE0. */
        rt_w8(rt_r32(SCREEN_STATE) + 0x42, 0);
    }
    was = now;
    int step = now == HUB ? attract_step(left, rt_r8(FLAGS + STEP)) : now ? 0 : -1;
    rt_log("attract: room %03x, step %02x", (unsigned)now, rt_r8(FLAGS + STEP));
    if (step < 0) end(0);
    else if (step) rt_w8(FLAGS + STEP, (uint8_t)step);
}
