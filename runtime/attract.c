/* The SNES version's attract mode (attract.h). Room 0x1B1 is its hub: the script there goes by a step in event flag byte
 * 0x62 to each group of scenes, whose scripts come back to it; bit 2 of flag byte 0x57 tells all of them that it is the demo.
 * The front end leaves for it as for a New Game, and the hub is then put in place of the new game's room. It ends with the
 * console powered on again, straight to the title, so nothing of it stays behind. */
#include "attract.h"

#include <SDL3/SDL.h>

#include "dispatch.h"
#include "gfx_rom.h"
#include "mm_data.h"
#include "mm_draw.h"
#include "rt.h"
#include "widescreen.h"

#define LOCATION GAME_ADDR(0x020720a0u, 0x020720c0u)
#define FLAGS rt_r32(GAME_ADDR(0x0207b50cu, 0x0207b52cu)) /* the event flags, the SNES's $7F0000 */
#define STATS GAME_ADDR(0x0207291cu, 0x0207293cu)         /* the characters', 0x60 bytes each */
#define SCROLL GAME_ADDR(0x020708e0u, 0x02070900u)        /* a pointer: the room's scroll, its camera at +4 and +8 */
#define SCREEN_STATE GAME_ADDR(0x020708d4u, 0x020708f4u)  /* a pointer: the field's fades at +0x3c on,
                                                          * and a pointer to the party's three members at +0x874 */
#define SCENE_KIND GAME_ADDR(0x020708ecu, 0x0207090cu)   /* what runs next: 1 the field */
#define EVENT_NUMBER GAME_ADDR(0x0207b450u, 0x0207b470u)  /* the special event a script asks for */
#define SCENE_NEXT GAME_ADDR(0x0202fc30u, 0x0202fc3cu)
#define MAP_MEMORY GAME_ADDR(0x0207b520u, 0x0207b540u)   /* a pointer: the world map's, the SNES's direct page */
#define MAP_IF_BYTE GAME_ADDR(0x02105370u, 0x02105390u)  /* the world maps' script command 0x23 */
#define BATTLE_FLAGS GAME_ADDR(0x020731fau, 0x0207321au) /* a battle command's: 0x20 a demo battle */
#define ROOM_MEMORY GAME_ADDR(0x0207b518u, 0x0207b538u)  /* a pointer: the SNES's $7E0000 */
#define BATTLE GAME_ADDR(0x02118c0cu, 0x02118c2cu)       /* pointers: the battle's memory, two blocks of it */
#define BATTLE2 GAME_ADDR(0x02118c10u, 0x02118c30u)
#define FADE GAME_ADDR(0x02075ce8u, 0x02075d08u)         /* two fades of 0x14 bytes, running, their steps at +4 */
#define EVENT_ROUTINE 0x02133624u
#define RACE_SCENE 0x0213ec90u
#define RACE_DRAW 0x0213ff80u
#define COMMAND_OPEN 0x02164b80u
#define COMMAND_CHOSEN 0x02163988u
#define WAIT_VBLANK 0x02008fa4u /* OS_WaitVBlankIntr */
#define SPECIAL_EVENT GAME_ADDR(0x0202eda4u, 0x0202edb0u)
enum { HUB = 0x1B1, ZEAL = 0x1F5, STEP = 0x62, DEMO = 0x57 };
enum { RACE = 0x60, CARD = 0x61, OMEN = 0x63 };

enum { OFF, ASKED, RUNNING, OVER };
static SDL_AtomicInt state, by_button, omen, zeal;
static int left, was; /* the step the hub left behind; the last room */
static int entering; /* frames left to wait for its camera, set as it is loaded (some stand at 0, 0) */
static int card; /* the next credit card */
static AttractLine lines[ATTRACT_LINES];
static SDL_AtomicInt line_count, card_frame; /* card_frame: 1 on, 0 with no card up */

void attract_ask(void) { SDL_CompareAndSwapAtomicInt(&state, OFF, ASKED); }
void attract_drop(void) { SDL_CompareAndSwapAtomicInt(&state, ASKED, OFF); }
int attract_over(void) { return SDL_GetAtomicInt(&state) == OVER; }
int attract_entering(void) { return attract_running() && entering; }
int attract_zeal(void) { return attract_running() && SDL_GetAtomicInt(&zeal); }
int attract_omen(void) { return SDL_GetAtomicInt(&omen); }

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
    if (!SDL_CompareAndSwapAtomicInt(&state, OVER, OFF)) return 0;
    SDL_SetAtomicInt(&card_frame, 0), SDL_SetAtomicInt(&omen, 0); /* a button leaves from inside their scenes */
    return 1;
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
    left = 0, was = -1, card = 0;
    rt_log("attract: start");
}

/* A staff credit card, timed as the SNES shows it. */
enum { CARD_FADE = 15, CARD_FRAMES = 102 };
static void show_card(CPU *cpu) {
    const GfxFile *f = gfx_list_files() ? gfx_find("PS_BIN/SpecialEvent.bin") : NULL;
    int n = f ? attract_card(rt_rom.data + f->offset, f->size, card++, lines) : 0;
    if (!n) return;
    mm_refresh(); /* the letters, with the DS's menus on too */
    SDL_SetAtomicInt(&line_count, n);
    for (int i = 1; i <= CARD_FRAMES && attract_running(); i++) {
        SDL_SetAtomicInt(&card_frame, i);
        rt_call_game(cpu, WAIT_VBLANK, 0, 0, 0);
    }
    SDL_SetAtomicInt(&card_frame, 0);
}

int attract_shown(void) { return SDL_GetAtomicInt(&state) == RUNNING && SDL_GetAtomicInt(&card_frame); }

/* The SNES's places, two and a half times as far apart from the middle: its 8-pixel names are 20 units tall there. */
void attract_draw(void) {
    int at = SDL_GetAtomicInt(&card_frame), n = SDL_GetAtomicInt(&line_count);
    float fade = (float)SDL_min(at, CARD_FRAMES - at) / CARD_FADE;
    mmd_fill(0, 0, mmd.w, mmd.h, 0);
    mmd_page(1), mmd_alpha(SDL_clamp(fade, 0, 1));
    for (int i = 0; i < n; i++) {
        const AttractLine *l = &lines[i];
        float x = (mmd.std ? 240.f : 320.f) + (float)(l->x - 128) * 2.5f, y = 180 + (float)(l->y - 112) * 2.5f;
        if (l->small) mmd_text(mm_words(l->text), x, y + 10, 0, MM_WHITE);
        else mmd_text_big(mm_words(l->text), x, y, MM_WHITE);
    }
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
    if (event == CARD) show_card(cpu);
    if (event == RACE || event == OMEN) {
        if (event == OMEN) ws_omen_rows();
        SDL_SetAtomicInt(&omen, event == OMEN);
        rt_call_wrapped(cpu, "main", SPECIAL_EVENT);
        SDL_SetAtomicInt(&omen, 0);
        return;
    }
    rt_w32(SCENE_KIND, 1);
    RT_RETURN(R[14]);
}

/* The demo's race is still on the card, its camera's moves included, but for one of its routines, which held the scene
 * while the bikes run: the DS looked it up in a table without it and crashed. It has nothing to do. */
RT_API void rt_ct_event_routine(CPU *cpu);
void rt_ct_event_routine(CPU *cpu) {
    int n = (int)(R[0] & 0xFFFF), due = !rt_r8(FADE);
    if (attract_running() && (n == 0x424D || n == 0x67D4)) {
        RT_RETURN(R[14]);
        return;
    }
    rt_call_wrapped(cpu, "ov011", EVENT_ROUTINE);
    if (!attract_running() || !due) return;
    int speed = n == 0x69E1 ? 6 : n == 0x6A04 || n == 0x6A27 ? 8 : 0;
    if (speed) rt_w8(FADE + 4, (uint8_t)speed), rt_w8(FADE + 0x18, (uint8_t)speed);
}

/* The race's scene (its object, its kind): the demo's shows no laps nor meters, which kind 1 leaves out. */
RT_API void rt_ct_race(CPU *cpu);
void rt_ct_race(CPU *cpu) {
    if (attract_running()) R[1] = 1;
    rt_call_wrapped(cpu, "ov011", RACE_SCENE);
}

/* The race draws its sprites (this in R0): the laps, points and distance left out in the demo, as on the SNES. */
RT_API void rt_ct_race_draw(CPU *cpu);
void rt_ct_race_draw(CPU *cpu) {
    static const struct { uint16_t at; uint8_t n; } hud[] = {{0x4074, 2}, {0x44B8, 2}, {0x45F0, 5}, {0x48FC, 5}};
    for (size_t i = 0; i < SDL_arraysize(hud) && attract_running(); i++)
        for (uint32_t k = 0; k < hud[i].n; k++) {
            uint32_t flags = R[0] + hud[i].at + k * 0x9C + 0x22;
            rt_w16(flags, rt_r16(flags) & ~1u); /* bit 0: shown */
        }
    rt_call_wrapped(cpu, "ov011", RACE_DRAW);
}

/* The world maps' scenes leave when bytes 0xF0 and 0xF1 of their memory, the SNES's held buttons, are not 0. The DS keeps
 * something else there: Zeal's islands and the volcano left at once. The buttons that end the demo are read by the port. */
RT_API void rt_ct_map_if_byte(CPU *cpu);
void rt_ct_map_if_byte(CPU *cpu) {
    if (attract_running()) rt_w16(rt_r32(MAP_MEMORY) + 0xF0, 0);
    rt_call_wrapped(cpu, "ov002", MAP_IF_BYTE);
}

static int party_place(int who) {
    uint32_t party = rt_r32(rt_r32(SCREEN_STATE) + 0x874);
    for (int i = 0; i < 3; i++)
        if ((int)rt_r8(party + (uint32_t)i) == who) return i;
    return -1;
}

/* A member's turn: the command window opens. In the SNES demo's battles, which end after this turn, the game chooses a
 * tech by the number the script left at 0x9AC instead; the DS lost that and ended them at once. The choice is made here
 * as its window makes it, with the game's own function. */
RT_API void rt_ct_command_open(CPU *cpu);
void rt_ct_command_open(CPU *cpu) {
    /* who, with whom (-1 alone), the tech: X Strike on Flea, Ice Sword on Zombor, Frog Squash in Magus's castle */
    static const struct { int8_t who, with; uint8_t tech; } TECHS[3] = {{0, 4, 0x42}, {0, 1, 0x3A}, {4, -1, 0x28}};
    int demo = attract_running() && (rt_r8(BATTLE_FLAGS) & 0x20) ? rt_r8(rt_r32(ROOM_MEMORY) + 0x9AC) : 3;
    int who = demo < 3 ? party_place(TECHS[demo].who) : -1;
    int with = demo < 3 && TECHS[demo].with >= 0 ? party_place(TECHS[demo].with) : 0xF;
    if (who < 0 || with < 0) {
        rt_call_wrapped(cpu, "ov003", COMMAND_OPEN);
        return;
    }
    uint32_t b = rt_r32(BATTLE) + 0x1000, target = 3; /* 0-2 the party, then the enemies */
    while (target < 10 && !rt_r8(b + 0x545 + target)) target++;
    rt_w8(b + 0x4EB, (uint8_t)who);          /* the member choosing */
    rt_w8(b + 0x931, 0), rt_w8(b + 0x4F1, 1); /* a tech */
    rt_w8(b + 0x5D8, TECHS[demo].tech);
    rt_w8(b + 0x5DE, with == 0xF ? 0xFF : (uint8_t)(0xF0 | with)); /* the others taking part, one in each half */
    rt_w8(b + 0x514, 1), rt_w8(b + 0x90F, (uint8_t)target);
    rt_w8(b + 0x690, 1); /* the cursors are left where they are */
    rt_w8(rt_r32(BATTLE2) + 0x416 + (uint32_t)who, 0x80); /* had its window open */
    rt_log("attract: battle %d, place %d with %d, target %u", demo, who, with, target);
    uint32_t back = cpu->r[14];
    rt_call_game(cpu, COMMAND_CHOSEN, 0, 0, 0);
    cpu->r[14] = back;
    RT_RETURN(R[14]);
}

void attract_frame(void) {
    if (SDL_GetAtomicInt(&state) != RUNNING) return;
    if (rt_overlay_resident(3)) {
        /* A demo battle goes round its loop once, and gives turns only as this count, one up there, is odd: Flea's came
         * on an even one, and ended with no turn. */
        uint32_t count = rt_r32(MAP_MEMORY) + 0x27;
        if (!(rt_r8(BATTLE_FLAGS) & 0x20)) rt_w8(count, rt_r8(count) & ~1);
        return;
    }
    int now = rt_r16(LOCATION);
    SDL_SetAtomicInt(&zeal, now == ZEAL);
    uint32_t scroll = rt_r32(SCROLL);
    if (entering) entering--;
    if (entering > 4 && scroll >> 24 == 2 && (rt_r32(scroll + 4) || rt_r32(scroll + 8))) entering = 4; /* its maps reach VRAM after it */
    if (now == was) return;
    ws_reset(); /* the wide view's copy of the room, kept for a while after a battle: here another room comes at once */
    if (was == HUB) {
        left = rt_r8(FLAGS + STEP);
        /* Commands 0xDE and 0xDF (to rooms 0xA5, 0xE6 and 0x87) ask the next room to light itself, which none of these
         * does here: they stayed black. Without that flag the game lights them, as after 0xE0. */
        rt_w8(rt_r32(SCREEN_STATE) + 0x42, 0);
    }
    was = now, entering = 30;
    int step = now == HUB ? attract_step(left, rt_r8(FLAGS + STEP)) : now ? 0 : -1;
    rt_log("attract: room %03x, step %02x", (unsigned)now, rt_r8(FLAGS + STEP));
    if (step < 0) end(0);
    else if (step) rt_w8(FLAGS + STEP, (uint8_t)step);
}
