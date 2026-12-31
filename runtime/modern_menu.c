/* The modern menus' game side: the way in, the wait, and what the pages ask of the game (modern_menu.h). */
#include "modern_menu.h"

#include "attract.h"
#include "display.h"
#include "dispatch.h"
#include "mm_arena_battle.h"
#include "mm_data.h"
#include "mm_draw.h"
#include "mm_game.h"
#include "mm_pages.h"
#include "mm_start.h"
#include "mm_ui.h"
#include "mm_ages.h"
#include "movie.h"
#include "rt.h"
#include "single_screen.h"
#include "system_menu.h"
#include "ui_text.h"
#include "video.h"

#define DOOR GAME_ADDR(0x0202edf8u, 0x0202ee04u)
#define SCENE_RUN 0x0202514cu /* r0: the scene + 8, whose first word is its table: the front end's scenes run in it */
#define SCENE_NOW GAME_ADDR(0x0207088cu, 0x020708acu) /* the scene the VBlank handler calls */
#define SCENE_RESULT (0x19c4 - 8) /* from there, the front end's scenes: its next state, and the title's entry */
#define WAIT_VBLANK 0x02008fa4u /* OS_WaitVBlankIntr */
#define SOUND_EFFECT GAME_ADDR(0x020445f0u, 0x02044620u)
#define SOUND_FRAME GAME_ADDR(0x02043770u, 0x020437a0u) /* what the game's loops call each frame: it sends the sounds asked for */
#define MENU_KEEPS GAME_ADDR(0x020708dcu, 0x020708fcu)
enum { NAME_ENTRY = 0xb };
#define MENU_NUMBER GAME_ADDR(0x0207321cu, 0x0207323cu) /* the menu the game asks for; 0xb: name entry, MM_SHOP, 0xd: ages */

#define FRONT GAME_ADDR(0x02073088u, 0x020730a8u)
#define FIELD GAME_ADDR(0x020708d4u, 0x020708f4u) /* its first word: the save flags' start; +0x18: the room */

#define ARENA GAME_ADDR(0x0202f114u, 0x0202f120u) /* the monster's page */
#define ARENA_SHOP GAME_ADDR(0x0202f154u, 0x0202f160u)
#define OVERLAY_IN GAME_ADDR(0x0202ecc8u, 0x0202ecd4u)   /* loads overlay r1 in the place of another, kept at r0 */
#define OVERLAY_BACK GAME_ADDR(0x0202ecf4u, 0x0202ed00u) /* that one again */
#define EXTRAS GAME_ADDR(0x0204baa8u, 0x0204bad8u)
#define THEATER_PLAY 0x0219a8d8u /* overlay 17's */
#define MUSIC_NOW GAME_ADDR(0x02044578u, 0x020445a8u)
#define SOUND_COMMAND GAME_ADDR(0x02044528u, 0x02044558u)
#define STATE GAME_ADDR(0x02072088u, 0x020720a8u)
#define FOUND (STATE + 0x2486) /* MmData.found, then the monsters met */
#define MONSTER_COMES GAME_ADDR(0x0204ce5cu, 0x0204ce8cu) /* makes the first one (1), or ends its training */
#define MONSTER_KNOWN GAME_ADDR(0x0204debcu, 0x0204deecu) /* at home, what changed forgotten */
#define MONSTER_ERAS GAME_ADDR(0x0204def0u, 0x0204df20u)

static SDL_AtomicInt is_open, sound_asked; /* is_open: how many were opened, 0 while none is; sound_asked: 1 + a sound */
static int opened;
static SDL_AtomicInt music; /* mm_music's */
static SDL_AtomicInt holding; /* between two scenes, neither the DS's: HOLD_* */
enum { HOLD_NO, HOLD_PAGE /* the last page's picture */, HOLD_BLACK };
static uint32_t door; /* where the open one was gone into */
static SDL_AtomicInt config_asked, state_asked; /* config_asked: 1 + (setting << 8 | value) */
static SDL_Mutex *lock; /* the request and its result */
static MmReq asked;
static int answered, answer;
static uint32_t held; /* keys down since before the menu opened or closed: not presses for whoever has them now */
static uint32_t prev_keys;
static int seen_open; /* 2 Settings alone, from 3 on a menu */

int mm_music(void) { return SDL_GetAtomicInt(&music); }
int mm_is_open(void) { return SDL_GetAtomicInt(&is_open); }
uint32_t rt_menu_door(void) { return door; }
void mm_reset(void) {
    SDL_SetAtomicInt(&is_open, 0), SDL_SetAtomicInt(&holding, HOLD_NO);
    asked = (MmReq){0};
    answered = 0;
}

/* ---- game thread ---- */

int mm_modern(void) {
    static int forced = -1;
    if (forced < 0) forced = SDL_getenv("EGG_MODERN_UI") ? SDL_atoi(SDL_getenv("EGG_MODERN_UI")) + 1 : 0;
    return forced ? forced - 1 : display_setting_get(SET_UI_STYLE) == UI_MODERN;
}
int mm_snes(void) { return !mm_modern() && display_setting_get(SET_UI_STYLE) == UI_SNES; }
int mm_ours(void) { return mm_modern() || mm_snes(); }
static int ours(int number) { return mm_modern() || (mm_snes() && mm_pages_snes_has(number)); }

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

#define MUSIC_NEW GAME_ADDR(0x02044494u, 0x020444c4u)
#define MUSIC_PLAY GAME_ADDR(0x020445acu, 0x020445dcu)
#define MUSIC_STOP GAME_ADDR(0x020445dcu, 0x0204460cu)

/* ---- the Extras ---- */

/* The game notes the music and the movies it plays as heard and seen: not those the Extras play by themselves. */
enum { NOTED = 0x7d };
static void keep_noted(uint8_t *noted) { for (uint32_t i = 0; i < NOTED; i++) noted[i] = (uint8_t)rt_r8(FOUND + i); }
static void put_noted(const uint8_t *noted) { for (uint32_t i = 0; i < NOTED; i++) rt_w8(FOUND + i, noted[i]); }

/* As the DS menu does (main 0x0204bbbc). */
static void play_movie(CPU *cpu, int row) {
    uint8_t noted[NOTED];
    keep_noted(noted);
    uint32_t was = rt_call_game(cpu, MUSIC_NOW, 0, 0, 0);
    rt_call_game(cpu, SOUND_COMMAND, 0x1400ff00u, 0, 0), rt_call_game(cpu, SOUND_COMMAND, 0xf0000000u, 0, 0);
    R[13] -= 16;
    rt_call_game(cpu, OVERLAY_IN, R[13] + 4, 8, 0), rt_call_game(cpu, OVERLAY_IN, R[13], 17, 0);
    rt_call_game(cpu, THEATER_PLAY, (uint32_t)row, 0, 0);
    rt_call_game(cpu, OVERLAY_BACK, R[13], 0, 0), rt_call_game(cpu, OVERLAY_BACK, R[13] + 4, 0, 0);
    R[13] += 16;
    rt_call_game(cpu, SOUND_COMMAND, (was << 16) + 0x1100ff00u, 0, 0);
    put_noted(noted);
}

static void play_music(CPU *cpu, int number) {
    enum { FIRST = 0x5d, SOME = 3 }; /* the Extras' own */
    uint8_t noted[NOTED];
    keep_noted(noted);
    if (number <= 0) rt_call_game(cpu, MUSIC_STOP, 0, 0, 0);
    if (number < 0) rt_call_game(cpu, MUSIC_NEW, 0, 0, 0), number = FIRST + SDL_rand(SOME);
    if (number) rt_call_game(cpu, MUSIC_PLAY, (uint32_t)number, 0, 0);
    put_noted(noted);
}

static int item_found(int item) { int i = mm_item_string(item); return rt_r8(FOUND + MM_FOUND_ITEMS + (uint32_t)i / 8) >> (i & 7) & 1; }
static int found(int from, int i) { return rt_r8(FOUND + (uint32_t)(from + i / 8)) >> (i & 7) & 1; }
static void find(int from, int i) { uint32_t at = FOUND + (uint32_t)(from + i / 8); rt_w8(at, (uint8_t)(rt_r8(at) | 1 << (i & 7))); }
static int hundredths(int from, int n, int of) {
    int k = 0;
    for (int i = 0; i < n; i++) k += found(from, i);
    return k * 100 / of;
}

/* What the game gives as one goes into its Extras (overlay 9's 0x021232e4): eras of the Treasure Atlas for certain monsters
 * and items, illustrations for how much has been found, Ayla's fists, the techs of the Rocks. */
static void give_extras(void) {
    enum { BEASTS_AT = MM_FOUND_BYTES, ITEMS = 347, REAL_ITEMS = 259, FISTS = 0x44 };
    #define MET(m) found(BEASTS_AT, m)
    if (MET(154) && MET(188)) find(MM_FOUND_ERAS, 0);
    if (MET(250) || found(MM_FOUND_ART, 6)) find(MM_FOUND_ERAS, 1), find(MM_FOUND_ART, 6);
    if (MET(168) && MET(58) && MET(189) && item_found(0x42)) find(MM_FOUND_ERAS, 2);
    if (item_found(0x55) && item_found(0x3016)) find(MM_FOUND_ERAS, 3);
    if (MET(190) && item_found(0x3026)) find(MM_FOUND_ERAS, 4);
    if (MET(239)) find(MM_FOUND_ERAS, 5);
    if (MET(176)) find(MM_FOUND_ERAS, 6);
    if (MET(296)) find(MM_FOUND_ERAS, 7);
    if (found(MM_FOUND_ENDINGS, 0)) find(MM_FOUND_MOVIES, 1);
    if (found(MM_FOUND_ENDINGS, 12)) find(MM_FOUND_MOVIES, 2);
    int fists = (int)rt_r16(STATE + 0x8be + 5 * 0x60) - FISTS;
    if (rt_r8(STATE + 0x1171) & 4 && fists >= 0 && fists < 5) for (int i = 0; i <= fists; i++) find(MM_FOUND_ITEMS, mm_item_string(FISTS + i));
    int items = hundredths(MM_FOUND_ITEMS, ITEMS, REAL_ITEMS), beasts = 0;
    if (items >= 30 && found(MM_FOUND_MOVIES, 7)) find(MM_FOUND_ART, 10);
    if (items >= 60 && found(MM_FOUND_MOVIES, 8)) find(MM_FOUND_ART, 14);
    for (int i = 0; i < 5; i++) if (item_found(0x301a + i)) find(MM_FOUND_TECHS, 0x6f + i);
    for (int k = 0; k < MM_BEASTS; k++) beasts += mmd_beast_part(k, 2) >= 0 && MET(mmd_beast_part(k, 2));
    beasts = beasts * 100 / MM_BEASTS;
    if (beasts >= 30 && found(MM_FOUND_MOVIES, 4)) find(MM_FOUND_ART, 8);
    if (beasts >= 60) find(MM_FOUND_ART, 12);
    int techs = hundredths(MM_FOUND_TECHS, MM_TECHS_COUNT, MM_TECHS_COUNT), tracks = hundredths(MM_FOUND_MUSIC, MM_TRACKS, MM_TRACKS);
    if (techs >= 30) find(MM_FOUND_ART, 9);
    if (techs >= 60) find(MM_FOUND_ART, 13);
    if (tracks >= 30) find(MM_FOUND_ART, 7);
    if (tracks >= 60) find(MM_FOUND_ART, 11);
    find(MM_FOUND_MOVIES, 0);
    #undef MET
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

static void show(void) {
    SDL_SetAtomicInt(&is_open, ++opened), SDL_SetAtomicInt(&holding, HOLD_NO);
}

/* The menu mm_front tells of, until it is left: what it was left with. result: a scene of the front end's (its result's
 * address); it ends too when UI Style is set to DS. */
static MmReq wait(CPU *cpu, const Entry *entry, uint32_t at, uint32_t result) {
    if (!lock) lock = SDL_CreateMutex();
    int number = mm_front.number, lines = video_lines_drawn();
    MmReq r = {0};
    mm_reset(), mm_pages_new();
    door = at;
    mm_snapshot(cpu);
    if (SDL_getenv("EGG_MENU_CHECK") && number < MM_LOAD) mm_check(cpu);
    rt_log("menu: page %d, overlays 12 and 18 resident %d %d", number, rt_overlay_resident(12), rt_overlay_resident(18));
    show();
    for (int open = 1; open;) {
        /* A state saved here is one saved as the game goes into its menu, which loading it does again. */
        put_back(cpu, entry);
        if (rt_state_request) {
            if (number == MM_TITLE) { /* then with the title formed */
                rt_w8(result, 4);
                if (!mm_front.again) rt_w8(result + 1, mm_front.level != 0); /* Load Game, or New Game without files */
            }
            cpu->poll_pc = at;
            rt_state_poll(cpu);
            cpu->poll_pc = 0;
        }
        r = take_request();
        int sound = SDL_SetAtomicInt(&sound_asked, 0);
        if (sound) rt_call_game(cpu, SOUND_EFFECT, (uint32_t)sound - 1, 0, 0);
        rt_call_game(cpu, SOUND_FRAME, 0, 0, 0); /* before the request: a save takes a while */
        switch (r.kind) {
        case MM_REQ_NONE: break;
        case MM_REQ_CLOSE: open = 0, done(1); break;
        case MM_REQ_MUSIC: play_music(cpu, r.a), done(1); break;
        case MM_REQ_MOVIE:
            SDL_SetAtomicInt(&is_open, 0);
            play_movie(cpu, r.a);
            play_music(cpu, -1);
            done(1);
            show();
            break;
        case MM_REQ_OLD_PAGE:
            SDL_SetAtomicInt(&is_open, 0);
            old_menu(cpu, entry, r.a);
            rt_w8(MENU_NUMBER, (uint8_t)number);
            mm_snapshot(cpu);
            done(1);
            if (ours(number)) show();
            else open = 0; /* turned off there */
            break;
        default: {
            int ok = mm_act(cpu, &r);
            if (ok && r.kind != MM_REQ_LOAD) mm_snapshot(cpu); /* a file loaded: its colours are not the title's */
            done(ok);
        }
        }
        if (open && !ours(number) && !sysmenu_is_open()) { /* UI Style set to one without this page: the DS's own instead */
            open = 0;
            if (!result) {
                SDL_SetAtomicInt(&is_open, 0);
                if (number == MM_EQUIPMENT) rt_w8(rt_r32(MENU_KEEPS) + 0x15, (uint8_t)mm_front.mode);
                put_back(cpu, entry);
                rt_ret_push(cpu, entry->lr);
                rt_call_wrapped(cpu, "main", at);
                rt_ret_pop(cpu);
            }
        }
        if (number == MM_EXTRAS) SDL_SetAtomicInt(&music, (int)rt_call_game(cpu, MUSIC_NOW, 0, 0, 0));
        if (open) rt_call_game(cpu, WAIT_VBLANK, 0, 0, 0);
    }
    rt_log("menu: closed, %d DS lines drawn meanwhile", video_lines_drawn() - lines);
    if ((number >= MM_LOAD && number < MM_SHOP) || number == MM_EXTRAS || number == MM_CLEAR) SDL_SetAtomicInt(&holding, HOLD_PAGE);
    SDL_SetAtomicInt(&is_open, 0);
    put_back(cpu, entry);
    return r;
}

RT_API void rt_ct_menu_door(CPU *cpu);
void rt_ct_menu_door(CPU *cpu) {
    int number = (int)rt_r8(MENU_NUMBER);
    int naming = number == NAME_ENTRY && rt_r8(rt_r32(MENU_KEEPS) + 0x13) < 8;
    if (cpu->resume_pc || !ours(naming ? MM_NAME : number) || (number >= MM_DOORS && number != MM_SHOP && !(naming && mm_name_read()))) { /* resume_pc: loaded from a state saved in the DS menu */
        rt_call_wrapped(cpu, "main", DOOR);
        return;
    }
    Entry entry = {{R[0], R[1], R[2], R[3]}, R[12], R[14]};
    mm_front = (struct MmFront){.number = number};
    if (naming) { /* as its setup does (overlay 12's 0x02122898); in the rooms where they join, the name is the default one */
        int c = (int)rt_r8(rt_r32(MENU_KEEPS) + 0x13);
        uint32_t field = rt_r32(FIELD);
        mm_front = (struct MmFront){MM_NAME, c, (int)rt_r32(FRONT + 0x18c), (c == 7 && rt_r8(rt_r32(field) + 0xba) & 0x80) | (rt_r16(field + 0x18) == (c == 7 ? 0xf1 : 0x124)) << 1};
    }
    if (number == MM_LOAD) mm_front.mode = (int)rt_r8(R[13] + 0x31); /* the front end keeps the title's entry there */
    if (number == MM_EQUIPMENT) mm_front.mode = (int)rt_r8(rt_r32(MENU_KEEPS) + 0x15), rt_w8(rt_r32(MENU_KEEPS) + 0x15, 0); /* whose: the party member touched on the bottom screen */
    wait(cpu, &entry, DOOR, 0);
    RT_RETURN(R[14]); /* loaded from a state, the caller has to be gone into again */
}

/* The Arena of the Ages: its monster's page and its shop, each a function that loads overlay 13 and runs a scene. Only what
 * a monster comes home with needs that overlay's code, before the menu opens: a state saved in it has the field's. */
static void arena_door(CPU *cpu, uint32_t at, int number) {
    if (cpu->resume_pc || !mm_modern()) {
        rt_call_wrapped(cpu, "main", at);
        return;
    }
    Entry entry = {{R[0], R[1], R[2], R[3]}, R[12], R[14]};
    mm_front = (struct MmFront){.number = number};
    if (number == MM_ARENA) {
        uint32_t was = rt_r8(MM_MONSTER_AT + 4);
        R[13] -= 8;
        rt_call_game(cpu, OVERLAY_IN, R[13], 13, 0);
        mm_front.mode = rt_call_game(cpu, MONSTER_COMES, MM_MONSTER_AT, 0, 0) == 1;
        rt_call_game(cpu, OVERLAY_BACK, R[13], 0, 0);
        R[13] += 8;
        rt_call_game(cpu, MONSTER_ERAS, MM_MONSTER_AT, 0, 0);
        if (was == MM_AWAY && rt_r8(MM_MONSTER_AT + 4) == MM_BROUGHT) mm_give_item(cpu, (int)rt_r16(MM_MONSTER_AT + 0x60));
    }
    wait(cpu, &entry, at, 0);
    uint32_t state = number == MM_ARENA ? rt_r8(MM_MONSTER_AT + 4) : 0;
    if (state && state != MM_AWAY) rt_call_game(cpu, MONSTER_KNOWN, MM_MONSTER_AT, 0, 0);
    put_back(cpu, &entry);
    RT_RETURN(R[14]);
}
RT_API void rt_ct_arena_door(CPU *cpu);
void rt_ct_arena_door(CPU *cpu) { arena_door(cpu, ARENA, MM_ARENA); }
RT_API void rt_ct_arena_shop_door(CPU *cpu);
void rt_ct_arena_shop_door(CPU *cpu) { arena_door(cpu, ARENA_SHOP, MM_ARENA_SHOP); }

/* The title's Extras: the whole of them is one function, which loads overlay 9 or, for a movie, 8 and 17. */
RT_API void rt_ct_extras_door(CPU *cpu);
void rt_ct_extras_door(CPU *cpu) {
    if (cpu->resume_pc || !mm_modern()) {
        rt_call_wrapped(cpu, "main", EXTRAS);
        return;
    }
    Entry entry = {{R[0], R[1], R[2], R[3]}, R[12], R[14]};
    mm_front = (struct MmFront){.number = MM_EXTRAS};
    give_extras();
    play_music(cpu, -1);
    wait(cpu, &entry, EXTRAS, 0);
    rt_call_game(cpu, MUSIC_STOP, 0, 0, 0), rt_call_game(cpu, SOUND_FRAME, 0, 0, 0);
    put_back(cpu, &entry);
    RT_RETURN(R[14]);
}

/* ---- the front end's scenes: the logos, the title and New Game's settings ---- */

#define TITLE_LANGUAGE GAME_ADDR(0x02127768u, 0x02127640u) /* overlay 7's: the console's language to the game */
#define SAVED GAME_ADDR(0x02076088u, 0x020760a8u)
#define LAST_FILE (rt_r32(GAME_ADDR(0x020708dcu, 0x020708fcu)) + 0x1f)

/* Which of ours is for the scene (overlay 6's is the same in both games); its table names it. */
static int front_page(uint32_t table) {
    if (table == 0x0212792cu && rt_overlay_resident(6)) return MM_CLEAR;
    if (!rt_overlay_resident(7)) return 0;
    return table == GAME_ADDR(0x0212ad68u, 0x0212abe8u) ? MM_LOGOS : table == GAME_ADDR(0x0212aed4u, 0x0212ad54u) ? MM_TITLE : table == GAME_ADDR(0x0212b300u, 0x0212b180u) ? MM_NEW : 0;
}

/* The keys the game last read as pressed, and as repeated. On New Game's settings the B that left the DS's (ss_game_keys)
 * is still there when its scene is back, and would leave it at once, for the title. */
#define KEYS_NEW GAME_ADDR(0x02070890u, 0x020708b0u)

static int title_menu; /* the next title comes up with its menu */
static int new_kept;   /* 4 and New Game's choices (bit 0 Wait, bit 1 movies off), as UI Style changes on it */

void mm_new_keep(int of_ds) {
    uint32_t c = rt_r32(GAME_ADDR(0x020708d0u, 0x020708f0u));
    new_kept = 4 | (of_ds ? (rt_r8(c) >> 6 & 1) | ((rt_r8(c + 2) >> 3 & 3) != 0) << 1 : mm_new_picked());
}
void mm_new_put(void) {
    if (!new_kept) return;
    mm_config_write(MM_CFG_BATTLE, new_kept & 1), mm_config_write(MM_CFG_MOVIES, new_kept >> 1 & 1);
    new_kept = 0;
    ss_style_open(); /* where it was changed */
}

RT_API void rt_ct_scene_run(CPU *cpu);
void rt_ct_scene_run(CPU *cpu) {
    int page = cpu->resume_pc ? 0 : front_page(rt_r32(R[0]));
    if (!page || !ours(page)) {
        rt_call_wrapped(cpu, "main", SCENE_RUN);
        return;
    }
    Entry entry = {{R[0], R[1], R[2], R[3]}, R[12], R[14]};
    uint32_t result = R[0] + SCENE_RESULT;
    rt_w32(SCENE_NOW, 0); /* the DS scene is made, but never set up: nothing of it may run */
    if (page == MM_TITLE) { /* as its setup does (overlay 7's 0x02124b80) */
        rt_call_game(cpu, TITLE_LANGUAGE, 0, 0, 0);
        if (rt_r8(FRONT + 0x191) == 1) rt_w8(SAVED + 0x58, 2);
        rt_w8(LAST_FILE, rt_r8(SAVED + 0x74));
        rt_call_game(cpu, MUSIC_NEW, 0, 0, 0);
        rt_call_game(cpu, MUSIC_PLAY, 0x30, 0, 0);
    }
    mm_front = (struct MmFront){page, rt_r8(result + 1), rt_r8(SAVED + 0x58), rt_r8(result) == 4};
    if (page == MM_TITLE && title_menu) mm_front.again = 1, mm_front.mode = mm_front.level != 0; /* on Load Game, if there is one */
    if (page == MM_TITLE) title_menu = 0;
    if (page == MM_NEW) mm_front.again = new_kept, new_kept = 0;
    uint32_t clear = R[0] - 8 + MM_CLEAR_AT;
    if (page == MM_CLEAR) { /* as its setup does (overlay 6's 0x02122284) */
        uint32_t count = rt_r8(STATE + 0x1184);
        rt_w8(clear + 1, count == 1), rt_w8(clear + 0xb, (uint8_t)count), rt_w8(clear + 0xa, rt_r8(clear + 2) == MM_CLEAR_TITLE);
        mm_front = (struct MmFront){.number = MM_CLEAR, .level = (int)(R[0] - 8)};
    }
    MmReq r = wait(cpu, &entry, SCENE_RUN, result);
    if (page == MM_TITLE) rt_call_game(cpu, MUSIC_STOP, 0, 0, 0);
    put_back(cpu, &entry);
    if (r.kind != MM_REQ_CLOSE) { /* UI Style was set to DS: the game's own scene, the title with its menu */
        SDL_SetAtomicInt(&holding, HOLD_NO);
        if (page == MM_NEW) mm_new_keep(0), rt_w32(KEYS_NEW, 0);
        rt_ret_push(cpu, entry.lr);
        rt_call_wrapped(cpu, "main", SCENE_RUN);
        rt_ret_pop(cpu);
        return;
    }
    if (page == MM_CLEAR) rt_w8(clear + 7, 0); /* its loop is over */
    if (page == MM_LOGOS) rt_w8(result, 2);
    if (page == MM_TITLE) rt_w8(result, (uint8_t)r.a), rt_w8(result + 1, (uint8_t)r.b);
    if (page == MM_NEW) {
        rt_w8(result, r.a ? 7 : 4);
        mm_config_write(MM_CFG_MODE, ss_classic_only());
        mm_config_write(MM_CFG_BATTLE, r.b & 1);
        mm_config_write(MM_CFG_MOVIES, r.b >> 1 & 1);
    }
    RT_RETURN(R[14]);
}

void mm_title_menu(int on) { title_menu = on; }
void mm_black(void) { if (mm_ours()) SDL_SetAtomicInt(&holding, HOLD_BLACK); }

void mm_vblank(void) {
    if (SDL_GetAtomicInt(&holding) && rt_r32(SCENE_NOW)) SDL_SetAtomicInt(&holding, HOLD_NO); /* the DS has a scene again */
    int c = SDL_SetAtomicInt(&config_asked, 0);
    if (c) mm_config_write((c - 1) >> 8, (c - 1) & 0xff);
    if (SDL_SetAtomicInt(&state_asked, 0) || c || mm_texts_old()) mm_refresh();
    mm_arena_battle_vblank();
}

/* ---- host thread ---- */

/* A page of ours is open and seen: not while UI Style is one without it, chosen in its System Settings. */
static int page_here(void) { return ours(mm_data()->number) ? mm_is_open() : 0; }
int mm_covers(void) { return sysmenu_is_open() && mm_ours(); }
static int held_black(void) { return !mm_is_open() && SDL_GetAtomicInt(&holding) == HOLD_BLACK; }
int mm_shown(void) { return mm_start_shown() || attract_shown() || page_here() || (SDL_GetAtomicInt(&holding) && !movie_running()) || (mm_covers() && !sysmenu_asking_load() && mm_ready()); }
int mm_config(int setting, int value) { return SDL_CompareAndSwapAtomicInt(&config_asked, 0, 1 + (setting << 8 | value)); }

int mm_request(MmReq r) {
    if (!mm_is_open()) return 0;
    SDL_LockMutex(lock);
    int free = asked.kind == MM_REQ_NONE;
    if (free) asked = r, answered = 0;
    SDL_UnlockMutex(lock);
    return free;
}

int mm_busy(void) {
    if (!lock) return 0;
    SDL_LockMutex(lock);
    int busy = asked.kind != MM_REQ_NONE;
    SDL_UnlockMutex(lock);
    return busy;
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

void mm_want_letters(void) { if (!mm_ready()) SDL_SetAtomicInt(&state_asked, 1); }
void mm_sound(int sound) { SDL_SetAtomicInt(&sound_asked, 1 + sound); }

static int has_input(void) { return page_here() ? 2 + page_here() : mm_covers() ? 2 : 0; }
void mm_finger(int down, float x, float y) { mm_pages_finger(down, x, y, has_input() != seen_open || !seen_open); }
int mm_back(void) { return has_input() ? mm_pages_back(), 1 : 0; }
uint32_t mm_input(uint32_t keys) {
    static uint32_t repeat_key, repeat_at;
    int open = has_input();
    if (open != seen_open) {
        seen_open = open, held = keys;
        if (open > 2) mm_pages_open();
        if (open == 2) SDL_SetAtomicInt(&state_asked, 1), mm_pages_settings();
    }
    if (open && mm_settings_grabs()) held = keys; /* nor when let go of */
    held &= keys;
    keys &= ~held;
    uint32_t pressed = keys & ~prev_keys, now = (uint32_t)SDL_GetTicks();
    prev_keys = keys;
    if (!open) return keys;
    /* a direction held: again after a third of a second, then every 70 ms; the SNES's, and L and R, after 32 frames, then
     * every 5, or 4 while a list slides */
    int snes = mm_snes();
    const uint32_t ways = KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT | (snes ? KEY_L | KEY_R : 0);
    if (pressed & ways) repeat_key = pressed & ways, repeat_at = now + (snes ? 533 : 330);
    uint32_t again = keys & repeat_key;
    if (!again) repeat_key = 0;
    else if ((int32_t)(now - repeat_at) >= 0) pressed |= again, repeat_at = (snes && now - repeat_at < 50 ? repeat_at : now) + (!snes ? 70 : ui_sliding() ? 67 : 83);
    mm_pages_frame(pressed, keys);
    return 0;
}

static const uint32_t *cover_name(void) {
    if (mm_start_shown()) return mm_words("Egg of Time");
    if (mm_ready() && attract_running()) return mm_words(ui_text("Playing demo mode"));
    if (!mm_ready() || (held_black() && !mm_covers())) return NULL;
    if (mm_is_open() || mm_covers() || SDL_GetAtomicInt(&holding)) return mm_pages_name();
    return mm_ages_shown() ? mm_words(ui_text("Era Selection")) : mm_text(MMT_ARENA, 0x15);
}
/* The open page's own for that screen; else its name. */
static int cover_page(uint32_t *key) { return mm_ready() && !attract_running() && (mm_is_open() || mm_covers() || SDL_GetAtomicInt(&holding) == HOLD_PAGE) && mm_pages_above(key); }
static int mm_snes_now(void) { return mm_ready() && !attract_running() && (mm_is_open() || mm_covers()) && mm_pages_snes(); } /* the page open is that style's */
uint32_t mm_cover_key(void) {
    const MmData *d = mm_data();
    uint32_t page;
    if (cover_page(&page)) return SDL_crc32((uint32_t)d->design + (mm_snes() ? 25 : 9), &page, sizeof page);
    const uint32_t *t = cover_name();
    size_t n = 0;
    while (t && t[n] != MMT_END) n++;
    return SDL_crc32(mm_ready() || t ? (uint32_t)d->design + (mm_snes_now() ? 17 : 1) : 0, t, n * 4);
}
void mm_cover_finger(int down, float x, float y) { mm_pages_toggle_finger(down && mm_covers(), x, y), mm_pages_above_finger(down && mm_is_open(), has_input() != seen_open); }
void mm_cover_draw(SDL_Renderer *ren, const SDL_Rect *area) {
    const MmData *d = mm_data();
    const uint32_t *t = cover_name();
    uint32_t key;
    int own = cover_page(&key);
    if ((t || own) && mmd_begin(ren, area, d->design, 0)) {
        if (mm_snes_now()) {
            mmd_snes_stage();
            if (own) mm_pages_above_draw(d);
            else mm_pages_snes_name(t);
            if (!own && mm_covers()) mmd_page(0), mm_pages_toggle();
            mmd_end();
            return;
        }
        if (own && mm_pages_black()) mmd_fill(0, 0, mmd.w, mmd.h, 0);
        else mmd_backdrop(), mmd_clock((uint32_t)d->seconds, 0, 0);
        if (own) mm_pages_above_draw(d);
        else {
            ui_top(mm_words("")), ui_foot(); /* the page's bars, empty */
            if (mm_covers()) mm_pages_toggle();
            mmd_text_big(t, (mmd.w - 2 * mmd_text_width(t)) / 2, mmd.h / 2 - 2 * mmd_text_middle(), MM_WHITE);
        }
        mmd_end();
    }
}

void mm_draw(SDL_Renderer *ren, const SDL_Rect *area) {
    static uint64_t total;
    static int frames;
    uint64_t t = SDL_GetPerformanceCounter();
    const MmData *d = mm_data();
    if (!mm_ready() || !mmd_begin(ren, area, d->design, !attract_shown())) return;
    if (attract_shown()) attract_draw();
    else if (held_black() && mm_shown() && !mm_covers()) mmd_fill(0, 0, mmd.w, mmd.h, 0);
    else if (mm_shown()) mm_pages_draw(d);
    else mm_start_ask(); /* Quick load's */
    mmd_end();
    total += SDL_GetPerformanceCounter() - t;
    if (++frames == 240) {
        if (SDL_getenv("EGG_LOG_FPS")) rt_log("menu: %d quads, %.3f ms a frame", mmd_quads(), (double)total * 1000 / (double)SDL_GetPerformanceFrequency() / frames);
        total = 0, frames = 0;
    }
}
