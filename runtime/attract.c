/* The SNES version's attract mode (attract.h). Room 0x1B1 is its hub: the script there goes by a step in event flag byte
 * 0x62 to each group of scenes, whose scripts come back to it; bit 2 of flag byte 0x57 tells all of them that it is the demo.
 * The front end leaves for it as for a New Game, and the hub is then put in place of the new game's room. It ends with the
 * console powered on again, straight to the title, so nothing of it stays behind. */
#include "attract.h"

#include <SDL3/SDL.h>

#include "dispatch.h"
#include "display.h"
#include "gfx_rom.h"
#include "mm_data.h"
#include "mm_draw.h"
#include "rt.h"
#include "steam_music.h"
#include "widescreen.h"

#define LOCATION GAME_ADDR(0x020720a0u, 0x020720c0u)
#define FLAGS rt_r32(GAME_ADDR(0x0207b50cu, 0x0207b52cu)) /* the event flags, the SNES's $7F0000 */
#define STATS GAME_ADDR(0x0207291cu, 0x0207293cu)         /* the characters', 0x60 bytes each: most HP, HP, most MP, MP */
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
#define HIT 0x021294ccu
#define WAIT_VBLANK 0x02008fa4u /* OS_WaitVBlankIntr */
#define SPECIAL_EVENT GAME_ADDR(0x0202eda4u, 0x0202edb0u)
#define OBJECTS GAME_ADDR(0x020745dcu, 0x020745fcu)     /* the field's, 0x58 bytes each, their shown flag at +0x31 */
enum { HUB = 0x1B1, MAPS = 0x1F0, SNOWY = 0x1F2, LAVOS_DAY = 0x1F7, CASTLE_HALL = 0x7D, STEP = 0x62, DEMO = 0x57 };
enum { RACE = 0x60, CARD = 0x61, OMEN = 0x63 };

enum { OFF, ASKED, RUNNING, OVER };
static SDL_AtomicInt state, by_button, omen, map, lavos;
static int left, was; /* the step the hub left behind; the last room */
/* A script names the next room while the last is still on screen, fading out: that one is left as it is till black. The
 * next is loading from there until its camera, put at 0, 0 as that starts, is set, and FILLED frames more for its maps to
 * reach VRAM (or until it is lit: some stand at 0, 0). A credit card may come in between. */
enum { FILLED = 4, PLACED, LOADING, LEAVING };
static int entering;
static SDL_AtomicInt settling; /* the first frames of its light, the view not in its place yet: black */
/* When each scene comes into view on the SNES, in seconds of its music (hundredths): the DS loads faster and got ahead of
 * it. By the hub's step, then a room, or an event's number. The last one is the music's end. */
enum { EVENT = 0x1000, TRACK_END = 0x2000, TRACK_END_AT = 14950 };
static const struct { uint8_t step; uint16_t what, at; } SCENES[] = {
    {0x01, 0x1F5, 120}, {0x01, 0x16E, 550}, {0x01, EVENT | CARD, 1030}, {0x01, 0x01C, 1250}, {0x01, 0x01B, 1880}, {0x01, 0x0AD, 2460},
    {0x01, EVENT | CARD, 3910}, {0x01, 0x112, 4140}, {0x01, 0x0DB, 4650}, {0x01, 0x1F7, 4970}, {0x2C, EVENT | CARD, 5650},
    {0x2C, 0x0A5, 5860}, {0x2C, 0x07D, 7220}, {0x38, EVENT | CARD, 8930}, {0x38, 0x0E6, 9190}, {0x38, 0x1F2, 9780},
    {0x39, EVENT | RACE, 10380}, {0x40, EVENT | CARD, 11080}, {0x48, EVENT | OMEN, 11360}, {0x4A, 0x087, 11940},
    {0x4C, 0x1F3, 13470}, {0x50, 0x1B0, 13940}, {0x50, 0x1F0, 14490}, {0x50, TRACK_END, TRACK_END_AT}};
enum { LAST_SCENE = SDL_arraysize(SCENES) - 1 };
static int scene;        /* the next one */
static int late;         /* how late the last one came, on a computer too slow for them */
static uint64_t began;   /* the frame its music began at */
static SDL_AtomicInt held; /* the game waits for the next scene's time */
static int now_at(void) { return (int)((double)(rt_frame_count - began) * (100 / 59.83)); }
/* Its next scene is this one, and it is too early for it: a scene is seen LEAD after the game goes on. */
static int too_early(int what) {
    enum { LEAD = 20 };
    if (SCENES[scene].what != what) return 0;
    if (now_at() + LEAD < SCENES[scene].at) return 1;
    late = SDL_max(now_at() - SCENES[scene].at, 0);
    if (scene < LAST_SCENE) scene++;
    return 0;
}
static AttractLine lines[ATTRACT_LINES];
static SDL_AtomicInt line_count, card_frame; /* card_frame: 1 on, 0 with no card up */

void attract_ask(void) { SDL_CompareAndSwapAtomicInt(&state, OFF, ASKED); }
void attract_drop(void) { SDL_CompareAndSwapAtomicInt(&state, ASKED, OFF); }
int attract_over(void) { return SDL_GetAtomicInt(&state) == OVER; }
int attract_entering(void) { return attract_running() && entering && entering != LEAVING; }
/* its scene set the next location, the last one still on screen */
int attract_leaving(void) { return attract_running() && (entering == LEAVING || (int)rt_r16(LOCATION) != was); }
int attract_lavos(void) { return attract_running() && SDL_GetAtomicInt(&lavos); }
int attract_map(void) { return attract_running() && SDL_GetAtomicInt(&map); }

/* The SNES's way between most scenes: black with a ragged edge comes across the picture, or goes off it. The DS lost the
 * rooms' and has the world maps' with its table's bytes the wrong way round. In order, by the same clock as SCENES; the
 * others fade, as the DS has them. After a black that comes in, the window stays black until the next goes off. */
enum { OFF_IT = 1, FROM_RIGHT = 2, WIPE_TICKS = 45 };
static const struct { uint16_t at; uint8_t how; } WIPES[] = {
    {127, OFF_IT | FROM_RIGHT}, {909, 0}, {1251, OFF_IT | FROM_RIGHT}, {3775, 0}, {4134, OFF_IT}, {5474, 0},
    {5859, OFF_IT}, {8760, 0}, {9186, OFF_IT | FROM_RIGHT}, {10195, 0}, {10384, OFF_IT}, {10933, FROM_RIGHT},
    {11358, OFF_IT | FROM_RIGHT}, {11757, 0}, {11935, OFF_IT}, {14790, 0}};
static int next_wipe, was_dark; /* was_dark: the scene of the last black is over */
static SDL_AtomicInt wipe, wipe_from;   /* 1 + the one shown, 0 none, -1 all black; the ticks it began at */
static SDL_AtomicInt frozen, lit;       /* a wipe in a room: the game stands still; its own fades are not shown */
static int opening;                     /* it stands still for black going off, from the scene's first light */

int attract_held(void) { return SDL_GetAtomicInt(&state) == RUNNING && (SDL_GetAtomicInt(&held) || SDL_GetAtomicInt(&frozen)); }
int attract_bright(int bright) {
    if (SDL_GetAtomicInt(&state) != RUNNING) return bright;
    if (SDL_GetAtomicInt(&held) || SDL_GetAtomicInt(&settling)) return 0x8010; /* black while it waits */
    return SDL_GetAtomicInt(&lit) && bright >> 14 == 2 ? 0 : bright;
}

/* Each frame the game is not held: the wipe due, and the game with it. True while the game stands still. */
static int wipes(int bright) {
    static int dark_was;
    int now = now_at(), dark = bright >> 14 == 2 ? SDL_min(bright & 31, 16) : 0, darker = dark > dark_was;
    dark_was = dark;
    int on = SDL_GetAtomicInt(&wipe), done = (uint32_t)SDL_GetTicks() - (uint32_t)SDL_GetAtomicInt(&wipe_from) >= WIPE_TICKS * 10;
    if (opening && on > 0 && done && WIPES[on - 1].how & OFF_IT) opening = 0, SDL_SetAtomicInt(&frozen, 0);
    if (SDL_GetAtomicInt(&frozen) && !opening) {
        if (!done) return 1;
        SDL_SetAtomicInt(&frozen, 0), SDL_SetAtomicInt(&lit, 0);
        return 0;
    }
    if (on > 0 && done && WIPES[on - 1].how & OFF_IT) {
        SDL_SetAtomicInt(&wipe, 0);
        if (!dark) SDL_SetAtomicInt(&lit, 0);
    } else if (!on && !dark) SDL_SetAtomicInt(&lit, 0);
    if (next_wipe >= (int)SDL_arraysize(WIPES)) return 0;
    was_dark |= dark == 16;
    int off = WIPES[next_wipe].how & OFF_IT, at = WIPES[next_wipe].at + (WIPES[next_wipe].how & OFF_IT ? 0 : late);
    if (!off && !dark && rt_overlay_resident(3)) return 0; /* a battle ends first */
    if (off && entering == LEAVING && was != HUB && was < MAPS) return 0; /* the last room's own fade out */
    /* On the SNES a room's scene starts once it is all in view: Crono stands before the Dragon Tank, then draws */
    if (off && dark < 16 && was_dark && scene && SCENES[scene - 1].what == was && was < MAPS) {
        /* The game draws the last of a room's map a frame after its first light; Crono has drawn by then */
        if (entering > 1 && was != 0x1C) return 0;
        opening = 1, SDL_SetAtomicInt(&frozen, 1);
        if (entering) return 0; /* the view is not in place yet */
    }
    /* Off a scene once the game shows it; over one early if the game's own fade out is */
    if (off ? now < at || dark == 16 || !was_dark : now < at && !(now > at - 300 && darker)) return 0;
    SDL_SetAtomicInt(&wipe_from, (int)(uint32_t)SDL_GetTicks());
    SDL_SetAtomicInt(&lit, 1), SDL_SetAtomicInt(&frozen, !off || opening);
    was_dark = 0;
    SDL_SetAtomicInt(&wipe, ++next_wipe);
    return !off;
}

void attract_wipe(SDL_Renderer *ren, const SDL_Rect *area) {
    enum { ROWS = 224, RAGGED = 24 };
    int on = attract_running() ? SDL_GetAtomicInt(&wipe) : 0;
    if (!on || attract_shown()) return;
    int how = on > 0 ? WIPES[on - 1].how : 0, row = 0;
    float unit = (float)area->h / ROWS, w = (float)area->w;
    float gone = SDL_min((float)((uint32_t)SDL_GetTicks() - (uint32_t)SDL_GetAtomicInt(&wipe_from)) / (WIPE_TICKS * 10), 1);
    if (on < 0) gone = 1;
    float at = gone * (w + RAGGED * unit), ragged = unit * (0.12f + 0.88f * gone); /* the edge comes apart as it goes */
    SDL_FRect r[ROWS];
    int n = 0, back = 12;
    for (uint32_t rnd = 0x1995; row < ROWS;) { /* steps of up to 4 pixels each 1 to 3 rows, the same each time */
        rnd = rnd * 1103515245u + 12345u;
        int rows = SDL_min(1 + (int)(rnd >> 16 & 0xFF) % 3, ROWS - row), step = (int)(rnd >> 24) % 9 - 4;
        back = back + step < 0 || back + step > RAGGED ? back - step : back + step;
        float past = SDL_clamp(at - (float)back * ragged, 0, w), black = how & OFF_IT ? w - past : past;
        int left = (how & OFF_IT) ? how & FROM_RIGHT : !(how & FROM_RIGHT); /* the black on the left */
        float y0 = SDL_floorf((float)row * unit), y1 = SDL_ceilf((float)(row + rows) * unit);
        if (black > 0) r[n++] = (SDL_FRect){(float)area->x + (left ? 0 : w - black), (float)area->y + y0, black, y1 - y0};
        row += rows;
    }
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderFillRects(ren, r, n);
}
int attract_steam_music(void) { return attract_running() && display_setting_get(SET_STEAM_MUSIC) && steam_music_has(ATTRACT_TRACK); }
float attract_music(void) {
    return attract_running() && !attract_steam_music() ? SDL_clamp((TRACK_END_AT - now_at()) / 300.f, 0, 1) : 1;
}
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
    SDL_SetAtomicInt(&card_frame, 0), SDL_SetAtomicInt(&omen, 0), SDL_SetAtomicInt(&wipe, 0), SDL_SetAtomicInt(&settling, 0); /* a button leaves from inside their scenes */
    return 1;
}

/* The SNES demo's HP and MP, whole again in each room: 800 and 80, Frog hurt in Magus's castle. */
static void heal(int room) {
    enum { FROG = 4 };
    for (uint32_t c = 0; c < 7; c++) {
        uint32_t s = STATS + 0x60u * c;
        rt_w16(s, 800), rt_w16(s + 2, room == CASTLE_HALL && c == FROG ? 50 : 800), rt_w16(s + 4, 80), rt_w16(s + 6, 80);
    }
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
    heal(HUB);
    SDL_SetAtomicInt(&held, 0);
    left = 0, was = -1, scene = 0, late = 0, began = rt_frame_count;
    int step = rt_r8(FLAGS + STEP);
    while (scene < LAST_SCENE && SCENES[scene].step < step) scene++;
    if (scene) began -= (uint64_t)((SCENES[scene].at - 60) * 0.5983); /* a test's */
    for (next_wipe = 0; WIPES[next_wipe].at < now_at();) next_wipe++;
    opening = 0, SDL_SetAtomicInt(&frozen, 0), SDL_SetAtomicInt(&lit, 0);
    SDL_SetAtomicInt(&wipe, WIPES[next_wipe].how & OFF_IT ? -1 : 0);
    rt_log("attract: start");
}

/* A staff credit card, timed as the SNES shows it. */
enum { CARD_FADE = 15, CARD_FRAMES = 102 };
static void show_card(CPU *cpu) {
    int card = 0;
    for (int i = 0; i < scene - 1; i++) card += SCENES[i].what == (EVENT | CARD);
    const GfxFile *f = gfx_list_files() ? gfx_find("PS_BIN/SpecialEvent.bin") : NULL;
    int n = f ? attract_card(rt_rom.data + f->offset, f->size, card, lines) : 0;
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
    while (SDL_GetAtomicInt(&state) == RUNNING && too_early(EVENT | event)) rt_call_game(cpu, WAIT_VBLANK, 0, 0, 0);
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
    if (demo == 1) for (uint32_t i = target; i < 11; i++) if (rt_r8(b + 0x545 + i)) target = i; /* Zombor's upper half, the last */
    rt_w8(b + 0x4EB, (uint8_t)who);          /* the member choosing */
    rt_w8(b + 0x931, 0), rt_w8(b + 0x4F1, 1); /* a tech */
    rt_w8(b + 0x5D8, TECHS[demo].tech);
    rt_w8(b + 0x5DE, with == 0xF ? 0xFF : (uint8_t)(0xF0 | with)); /* the others taking part, one in each half */
    rt_w8(b + 0x514, 1), rt_w8(b + 0x90F, (uint8_t)target);
    rt_w8(b + 0x690, 1); /* the cursors are left where they are */
    rt_w8(rt_r32(BATTLE2) + 0x416 + (uint32_t)who, 0x80); /* had its window open */
    rt_log("attract: %d.%02d s: battle %d, place %d with %d, target %u", now_at() / 100, now_at() % 100, demo, who, with, target);
    uint32_t back = cpu->r[14];
    rt_call_game(cpu, COMMAND_CHOSEN, 0, 0, 0);
    cpu->r[14] = back;
    RT_RETURN(R[14]);
}

/* A hit, its damage taken and kept for the number over its target (4 bytes a target: the damage, what it is): the SNES
 * demo's numbers on Flea and in Magus's castle, with none the weaker for it. A tech of two leaves two lots, shown as one. */
RT_API void rt_ct_hit(CPU *cpu);
void rt_ct_hit(CPU *cpu) {
    static const uint16_t DAMAGE[3] = {271, 0, 3455};
    enum { ENEMY = 3, TARGETS = 11, HURT = 3 };
    rt_call_wrapped(cpu, "ov003", HIT);
    int demo = attract_running() && (rt_r8(BATTLE_FLAGS) & 0x20) ? rt_r8(rt_r32(ROOM_MEMORY) + 0x9AC) : 3;
    if (demo >= 3 || !DAMAGE[demo]) return;
    for (uint32_t t = rt_r32(BATTLE2) + 0x13, i = ENEMY; i < 2 * TARGETS; i++) {
        int damage = i < TARGETS ? DAMAGE[demo] : 0;
        if (rt_r8(t + 4 * i + 2) == HURT) rt_w8(t + 4 * i, damage & 0xFF), rt_w8(t + 4 * i + 1, damage >> 8);
    }
}

/* The enemies of the battle in Magus's castle stay in view after it on the SNES: the DS hides them as it ends. */
enum { ENEMIES = 64 };
static uint8_t shown[ENEMIES];
static int fought;

static void keep_enemies(int now, int battle) {
    if (now != CASTLE_HALL) fought = 0;
    if (now != CASTLE_HALL || (!battle && !fought)) return;
    fought = 1;
    if (battle) for (uint32_t i = 0; i < ENEMIES; i++) shown[i] = rt_r8(OBJECTS + i * 0x58 + 0x31);
}

/* As each is drawn: put back at the frame's end, they were gone for the one it hides them in. */
void attract_object(uint32_t object) {
    uint32_t i = (object - OBJECTS) / 0x58;
    if (attract_running() && fought && !rt_overlay_resident(3) && i < ENEMIES && shown[i]) rt_w8(object + 0x31, shown[i]);
}

/* As a frame starts to be drawn: the one after the enemies are hidden has the party alone, the field's objects not
 * drawn yet. It shows the last one's sprites. */
void attract_sprites(void) {
    static uint8_t last[sizeof rt_oam];
    static int hidden_was;
    if (!attract_running() || !fought) return;
    int hidden = 0;
    for (uint32_t i = 0; i < ENEMIES; i++) hidden |= shown[i] && !rt_r8(OBJECTS + i * 0x58 + 0x31);
    if ((hidden || hidden_was) && !rt_overlay_resident(3)) memcpy(rt_oam, last, sizeof last);
    else memcpy(last, rt_oam, sizeof last);
    hidden_was = hidden;
}

/* The screen's brightness, a fade out that turned back a step or two short of black taken for black: the day of Lavos's
 * is black for less than a frame, and as no frame showed it that scene and all after it came early. */
static int turned(int bright) {
    static int last, most;
    int dark = bright >> 14 == 2 ? bright & 31 : 0, back = dark >= 14 && dark <= last && most < 16;
    most = dark < 14 ? 0 : SDL_max(most, dark), last = dark;
    return back ? 0x8010 : bright;
}

void attract_frame(void) {
    if (SDL_GetAtomicInt(&state) != RUNNING) return;
    int now = rt_r16(LOCATION), bright = turned(io_get16(0x6C));
    if (!SDL_GetAtomicInt(&held) && wipes(bright)) return;
    /* 2300 AD's snow looks at a bit of the world maps' own wipe's table for whether to stop; that map's load fills it too */
    uint32_t snow = rt_r32(MAP_MEMORY) + 0x294;
    if (now == SNOWY && snow >> 24 == 2) rt_w8(snow, rt_r8(snow) & ~0x10);
    int step = now == was ? 0 : now == HUB ? attract_step(left, rt_r8(FLAGS + STEP)) : now ? 0 : -1;
    int early = step < 0 ? too_early(TRACK_END) : (SDL_GetAtomicInt(&held) || (bright >> 14 == 2 && (bright & 31) >= 16)) && too_early(now);
    if (SDL_GetAtomicInt(&card_frame)) early = 0; /* a card, up in the room before its scene */
    SDL_SetAtomicInt(&held, early);
    uint32_t scroll = rt_r32(SCROLL);
    int dark = bright >> 14 == 2 && (bright & 31) >= 16, placed = scroll >> 24 == 2 && (rt_r32(scroll + 4) || rt_r32(scroll + 8));
    if (entering == LEAVING && dark) entering = LOADING, ws_reset(); /* the wide view's copy of the last one */
    else if (entering == LOADING && !placed) entering = PLACED;
    else if (entering == PLACED && placed) entering = FILLED;
    if (early) return;
    SDL_SetAtomicInt(&settling, attract_entering()); /* a frame past it: the view found is the next one's */
    if (entering && entering <= FILLED) entering--;
    else if (entering != LEAVING && !dark) entering = 0;
    keep_enemies(now, rt_overlay_resident(3));
    if (rt_overlay_resident(3)) {
        /* A demo battle goes round its loop once, and gives turns only as this count, one up there, is odd: Flea's came
         * on an even one, and ended with no turn. */
        uint32_t count = rt_r32(MAP_MEMORY) + 0x27;
        if (!(rt_r8(BATTLE_FLAGS) & 0x20)) rt_w8(count, rt_r8(count) & ~1);
        return;
    }
    SDL_SetAtomicInt(&map, now >= MAPS && now <= LAVOS_DAY), SDL_SetAtomicInt(&lavos, now == LAVOS_DAY);
    if (now == was) return;
    if (was == HUB) {
        left = rt_r8(FLAGS + STEP);
        /* Commands 0xDE and 0xDF (to rooms 0xA5, 0xE6 and 0x87) ask the next room to light itself, which none of these
         * does here: they stayed black. Without that flag the game lights them, as after 0xE0. */
        rt_w8(rt_r32(SCREEN_STATE) + 0x42, 0);
    }
    was = now, entering = LEAVING;
    heal(now);
    rt_log("attract: %d.%02d s: room %03x, step %02x", now_at() / 100, now_at() % 100, (unsigned)now, rt_r8(FLAGS + STEP));
    if (step < 0) end(0);
    else if (step) rt_w8(FLAGS + STEP, (uint8_t)step);
}
