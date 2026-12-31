/* The bottom screen in play in the modern style (mm_touch.h).
 *
 * On the field and the world map it is an object of overlay 16 (cFieldMenu, cWorldMenu), which goes on as ever: it follows
 * the touches, says what they do, has the map's tiles made and places the marker. Its two routines a frame are wrapped to
 * see what it shows, and the one that places its sprites places the map's markers alone. Of that screen video.c then draws
 * the map and nothing else (in a battle and for a question's answers nothing at all), and the rest is drawn here, from the game's numbers.
 * A touch is handed to the game where the DS has the button touched, so its sounds and rules are the game's. */
#include "mm_touch.h"

#include <string.h>

#include "attract.h"
#include "dispatch.h"
#include "discord_presence.h"
#include "display.h"
#include "mm_battle.h"
#include "mm_data.h"
#include "mm_dialog.h"
#include "mm_draw.h"
#include "mm_ui.h"
#include "modern_menu.h"
#include "rt.h"
#include "single_screen.h"
#include "ui_text.h"

#define FIELD_FRAME 0x02198698u /* overlay 16 is at the same addresses in both games */
#define WORLD_FRAME 0x0219c588u
#define SPRITES 0x0219ae00u
#define SPRITES_BEGIN GAME_ADDR(0x02034edcu, 0x02034ee8u)
#define SPRITE_PLACE GAME_ADDR(0x020345dcu, 0x020345e8u)
#define SPRITES_END GAME_ADDR(0x02034eecu, 0x02034ef8u)
#define SPRITES_SEND GAME_ADDR(0x02034f04u, 0x02034f10u)
#define BUTTONS rt_r32(GAME_ADDR(0x020708dcu, 0x020708fcu)) /* +2 a button: 1 there, its place */
#define CHARACTERS (GAME_ADDR(0x02072088u, 0x020720a8u) + 0x88c) /* 0x60 each */
#define PARTY rt_r32(rt_r32(GAME_ADDR(0x020708d4u, 0x020708f4u)) + 0x874) /* who is in each place */
#define CONFIG rt_r32(GAME_ADDR(0x020708d0u, 0x020708f0u)) /* +2: bit 7 Classic */
#define RIDING (rt_r32(GAME_ADDR(0x0207b520u, 0x0207b540u)) + 0x27e) /* on the world map; 2: the Epoch, in flight */
#define SCENE GAME_ADDR(0x0210c2f8u, 0x0210c318u) /* returns the scene */
#define SCENE_CHOICE 0x10080 /* of it: 2 the lines are buttons, +1 the one chosen, +3 the last, +4 the first */
#define PLACE GAME_ADDR(0x020720a0u, 0x020720c0u) /* the location */
#define DESIGN GAME_ADDR(0x02072909u, 0x02072929u)

/* The object: what it shows, the frames left of its panels' way in or out, what is held and whether the finger is still on it. */
enum { STATE = 0x2e78, LEFT = 0x2e7a, HELD_BUTTON = 0x3100, HELD_MEMBER, HELD_ON, HELD_WHICH = 0x3104, HELD_WARP = 0x3150,
       NO_FLIGHT = 0x3156, SAVE_LOOK = 0x197c /* 1: greyed */, SPRITE = 0xa18, SPRITE_SIZE = 0x9c, MARKER = 26, MARKERS = 3 };
enum { SHOWN, HIDDEN, COMING, GOING, ASKING /* its panels gone, for a choice */, CHOICE, MOVE = 6 /* frames */ };
enum { PLACES = 3, ENTRIES = 8, MEMBER = ENTRIES, WARP = MEMBER + PLACES, LINES = 4, LINE_ROOM = 48, LATE = 60 };

typedef struct Member { int16_t c /* -1 none */, hp, hp_max, mp, mp_max; } Member;
typedef struct Seen {
    int page, year /* MM_TOUCH_ERA's: a string of MMT_MENU, -1 none */, design, lit, away /* 0 to MOVE: the panels */, held /* a button, MEMBER + one, WARP; -1 */, no_save, warp;
    uint8_t place[ENTRIES]; /* 0 to 3 at the left, to 7 at the right, 0xff not there */
    Member m[PLACES];
    int foe[PLACES]; /* -1 none */
    int lines, chosen; /* a choice's */
    uint32_t line[LINES][LINE_ROOM];
} Seen;
static Seen now, shown, s; /* the game thread's, the last frame's, the host's */
static SDL_SpinLock lock;
static uint64_t followed; /* the frame the object was last seen in */

/* ---- game thread ---- */

static int modern_now(void) { return mm_modern() && !attract_running(); }

static void read_party(void) {
    for (int i = 0; i < PLACES; i++) now.m[i] = (Member){.c = -1};
    for (uint32_t i = 0, n = 0; i < PLACES; i++) {
        uint32_t c = rt_r8(PARTY + i), r = CHARACTERS + 0x60 * c;
        if (c < MM_CHARACTERS) now.m[n++] = (Member){(int16_t)c, (int16_t)rt_r16(r + 0xa), (int16_t)rt_r16(r + 0x8), (int16_t)rt_r16(r + 0xe), (int16_t)rt_r16(r + 0xc)};
    }
}

static void read_places(void) {
    for (uint32_t i = 0; i < ENTRIES; i++) {
        uint32_t place = rt_r8(BUTTONS + 3 + 2 * i);
        now.place[i] = !rt_r8(BUTTONS + 2 + 2 * i) ? 0xff : place < ENTRIES ? (uint8_t)place : (uint8_t)i;
    }
}

static void follow(CPU *cpu, uint32_t o, int world) {
    int state = (int16_t)rt_r16(o + STATE), left = SDL_clamp((int16_t)rt_r16(o + LEFT), 0, (int)MOVE);
    memset(&now, 0, sizeof now); /* its gaps too: it is compared whole */
    now.away = state == SHOWN ? 0 : state == COMING ? left : state == GOING ? MOVE - left : state == ASKING && !world ? MOVE - left : MOVE;
    now.no_save = (rt_r32(o + SAVE_LOOK) & 0xff) == 1;
    now.warp = world && rt_r8(RIDING) == 2 && !rt_r8(o + NO_FLIGHT);
    read_places();
    int which = rt_r16(o + HELD_WHICH);
    now.held = !rt_r8(o + HELD_ON) ? -1 : rt_r8(o + HELD_BUTTON) ? which : rt_r8(o + HELD_MEMBER) ? MEMBER + which : world && rt_r8(o + HELD_WARP) ? WARP : -1;
    read_party();
    for (int i = 0; i < PLACES; i++) now.foe[i] = -1;
    if (state == CHOICE && !world) {
        uint32_t c = rt_call_game(cpu, SCENE, 0, 0, 0) + SCENE_CHOICE, first = rt_r8(c + 4);
        now.lines = SDL_clamp((int)(rt_r8(c + 3) - first) + 1, 0, (int)LINES), now.chosen = (int)(rt_r8(c + 1) - first);
        for (int i = 0; i < now.lines; i++) mm_dialog_line((int)first + i, now.line[i], LINE_ROOM);
    }
    followed = rt_frame_count;
}

static void frame(CPU *cpu, uint32_t routine, int world) {
    uint32_t o = R[0];
    rt_call_wrapped(cpu, "ov016", routine);
    mm_battle_page(NULL, NULL); /* the last battle's */
    follow(cpu, o, world);
}
RT_API void rt_ct_touch_field(CPU *cpu);
void rt_ct_touch_field(CPU *cpu) { frame(cpu, FIELD_FRAME, 0); }
RT_API void rt_ct_touch_world(CPU *cpu);
void rt_ct_touch_world(CPU *cpu) { frame(cpu, WORLD_FRAME, 1); }

RT_API void rt_ct_touch_sprites(CPU *cpu);
void rt_ct_touch_sprites(CPU *cpu) {
    uint32_t o = R[0], lr = R[14], list = o + 0x30;
    if (!modern_now()) {
        rt_call_wrapped(cpu, "ov016", SPRITES);
        return;
    }
    rt_call_game(cpu, SPRITES_BEGIN, list, 0, 0);
    for (uint32_t i = MARKER; i < MARKER + MARKERS; i++) rt_call_game(cpu, SPRITE_PLACE, o + SPRITE + SPRITE_SIZE * i, list, 0);
    rt_call_game(cpu, SPRITES_END, list, 0, 0);
    rt_call_game(cpu, SPRITES_SEND, list, rt_r32(o + 0x28), 0);
    RT_RETURN(lr);
}

/* The field is paused: its object is not seen meanwhile, and all stays as it was; from a state loaded there, as it begins. */
static void still(void) {
    if (!followed || rt_frame_count - followed > LATE) {
        memset(&now, 0, sizeof now);
        now.held = -1;
        read_places(), read_party();
    }
    followed = rt_frame_count;
}

static int year_of_place(void) { /* Prehistory's to the Future's, by the names the menus have of their eras */
    enum { FIRST = 0x27, LAST = 0x2b, YEARS = 182 };
    int era, area;
    return location_strings((int)rt_r16(PLACE), &era, &area) && era >= FIRST && era <= LAST ? YEARS + era - FIRST : -1;
}

int mm_touch_page(void) {
    if (!modern_now()) return MM_TOUCH_NONE;
    if (rt_overlay_resident(3)) return rt_overlay_resident(14) && rt_r8(CONFIG + 2) & 0x80 ? mm_battle_paged() ? MM_TOUCH_BATTLE_MENU : MM_TOUCH_BATTLE : MM_TOUCH_NONE;
    if (ss_in_map_view()) return MM_TOUCH_ERA;
    if (ss_paused() && rt_overlay_resident(16)) still();
    return followed && rt_frame_count - followed <= LATE && rt_overlay_resident(16) ? now.lines ? MM_TOUCH_CHOICE : MM_TOUCH_MAP : MM_TOUCH_NONE;
}

void mm_touch_frame(int page, int lit) {
    if (page == MM_TOUCH_BATTLE) {
        int who[PLACES][5];
        if (mm_battle_page(who, now.foe))
            for (int i = 0; i < PLACES; i++) now.m[i] = (Member){(int16_t)who[i][0], (int16_t)who[i][1], (int16_t)who[i][2], (int16_t)who[i][3], (int16_t)who[i][4]};
        now.away = 0, now.held = -1;
    }
    if (page && !mm_ready()) mm_refresh(); /* the font */
    now.year = page == MM_TOUCH_ERA ? year_of_place() : 0;
    now.page = page, now.lit = lit, now.design = rt_r8(DESIGN) & 7;
    SDL_LockSpinlock(&lock);
    shown = now;
    SDL_UnlockSpinlock(&lock);
}

/* ---- host thread ---- */

enum { W = 480, H = 360 /* the page's units, whichever window has it */, EDGE = 8, CARD_H = 45, CARD_GAP = 6, TOP_Y = 60, BUTTON_W = 64, BUTTON_H = 68, BUTTON_GAP = 7,
       PANEL_X = BUTTON_W + 2 * EDGE, PANEL_W = W - 2 * PANEL_X, PANEL_H = 4 * BUTTON_H + 3 * BUTTON_GAP, WARP_W = 120, WARP_H = 46, LINE_W = 296 };
static const float CARD_W = (W - 2 * EDGE - 2 * CARD_GAP) / 3.0f, MAP_K = (float)PANEL_W / SS_MAP_W;
static uint32_t map_px[SS_MAP_W * SS_MAP_H];
static int map_new = 1;

int mm_touch_changed(const uint32_t *map) {
    static Seen was;
    int redraw = map_new;
    SDL_LockSpinlock(&lock);
    s = shown;
    SDL_UnlockSpinlock(&lock);
    if (memcmp(&s, &was, sizeof s)) was = s, redraw = 1;
    if (s.page == MM_TOUCH_BATTLE_MENU && mm_battle_page_changed()) redraw = 1;
    for (int y = 0; s.page == MM_TOUCH_MAP && y < SS_MAP_H; y++) {
        const uint32_t *from = map + (SS_MAP_Y + y) * SCREEN_W + SS_MAP_X;
        if (memcmp(&map_px[y * SS_MAP_W], from, SS_MAP_W * 4)) memcpy(&map_px[y * SS_MAP_W], from, SS_MAP_W * 4), map_new = redraw = 1;
    }
    return redraw;
}

static float gone(void) { return (float)s.away / MOVE; }
static SDL_FRect card_box(int i) { return (SDL_FRect){EDGE + (float)i * (CARD_W + CARD_GAP), EDGE - gone() * (EDGE + CARD_H), CARD_W, CARD_H}; }
static SDL_FRect button_box(int place) {
    float out = gone() * (EDGE + BUTTON_W);
    return (SDL_FRect){place < 4 ? EDGE - out : W - EDGE - BUTTON_W + out, TOP_Y + (float)(place % 4) * (BUTTON_H + BUTTON_GAP), BUTTON_W, BUTTON_H};
}
static SDL_FRect warp_box(void) { return (SDL_FRect){(W - WARP_W) / 2.0f, TOP_Y + PANEL_H - WARP_H - EDGE, WARP_W, WARP_H}; }
static SDL_FRect line_box(int i) {
    float h = s.lines > 3 ? 56 : 64, gap = 10, all = (float)s.lines * (h + gap) - gap;
    return (SDL_FRect){(W - LINE_W) / 2.0f, TOP_Y + (PANEL_H - all) / 2 + (float)i * (h + gap), LINE_W, h};
}
static SDL_FRect map_box(void) { /* higher over the Epoch's button */
    float h = SS_MAP_H * MAP_K, room = s.warp ? PANEL_H - WARP_H - EDGE : PANEL_H;
    return (SDL_FRect){PANEL_X, TOP_Y + SDL_max((room - h) / 2, 0), PANEL_W, h};
}

static void box(SDL_FRect b, int lit) { (lit ? mmd_lit : mmd_panel)(b.x, b.y, b.w, b.h); }
static void centred(const uint32_t *t, float cx, float y, float room) {
    float w = SDL_min(mmd_text_width(t), room);
    mmd_text(t, cx - w / 2, y, room, MM_WHITE);
}

static void draw_party(void) {
    for (int i = 0; i < PLACES; i++) {
        const Member *m = &s.m[i];
        SDL_FRect b = card_box(i);
        if (m->c < 0) continue;
        box(b, s.held == MEMBER + i);
        mmd_art(MM_FACE + m->c, 0, b.x + 1, b.y + 1);
        float x = b.x + FACE_W + 6, w = b.w - FACE_W - 12;
        for (int k = 0; k < 2; k++) {
            int v = k ? m->mp : m->hp, max = k ? m->mp_max : m->hp_max;
            float y = b.y + 5 + (float)k * 19;
            char n[16];
            SDL_snprintf(n, sizeof n, "%d/%d", v, max);
            mmd_text(T(k ? T_MP : T_HP), x, y, 0, mml.dim);
            mmd_label_right(n, x + w, y, w - 18, k ? MM_WHITE : !v ? MM_DOWN : v <= max / 8 ? 0xf8f878 : MM_WHITE);
            mmd_bar(x, y + 12, w, 3, v, SDL_max(max, 1), 0, k ? MP_COLOR : HP_COLOR);
        }
    }
}

static void draw_buttons(void) {
    for (int i = 0; i < ENTRIES; i++) {
        if (s.place[i] == 0xff) continue;
        SDL_FRect b = button_box(s.place[i]);
        box(b, s.held == i);
        float was = mmd_alpha(i == MM_SAVE && s.no_save ? 0.45f : 1), x = b.x + (BUTTON_W - 32) / 2, y = b.y + (BUTTON_H - 32 - 14) / 2;
        for (int k = 0; i == MM_MAIN && k < 3; k++) {
            mmd_fill(x + 6, y + 8 + (float)k * 8, 24, 4, 0);
            mmd_fill(x + 4, y + 6 + (float)k * 8, 24, 4, MM_WHITE);
        }
        if (i != MM_MAIN) mmd_art_scaled(MM_ENTRY + i, 0, x, y, 2);
        centred(title_text(i), b.x + BUTTON_W / 2, y + 35, BUTTON_W - 6);
        mmd_alpha(was);
    }
}

static void draw_lines(void) {
    for (int i = 0; i < s.lines; i++) {
        SDL_FRect b = line_box(i);
        box(b, i == s.chosen);
        float w = 2 * mmd_text_width(s.line[i]);
        if (w <= b.w - 20) mmd_text_big(s.line[i], W / 2.0f - w / 2, b.y + b.h / 2 - 2 * mmd_text_middle(), MM_WHITE);
        else centred(s.line[i], W / 2.0f, b.y + b.h / 2 - mmd_text_middle(), b.w - 20);
    }
}

static void draw_foes(void) {
    mmd_panel(EDGE, TOP_Y, W - 2 * EDGE, H - TOP_Y - EDGE);
    mmd_label("Enemies", EDGE + 12, TOP_Y + 10, 0, mml.dim);
    mmd_fill(EDGE + 1, TOP_Y + 27, W - 2 * EDGE - 2, 1, mml.edge);
    for (int i = 0, n = 0; i < PLACES; i++)
        if (s.foe[i] >= 0) mmd_text_big(mm_text(MMT_FOE, s.foe[i]), EDGE + 20, TOP_Y + 40 + (float)n++ * 34, MM_WHITE);
}

void mm_touch_draw(SDL_Renderer *ren, const SDL_Rect *area) {
    static SDL_Texture *map;
    static SDL_Renderer *of;
    static int looks;
    int look = 1 + (display_setting_get(SET_COLOR) << 1 | display_smooth());
    D = mm_data(); /* takes the texts just read, and with them the font */
    if (!mmd_begin(ren, area, s.design, s.page == MM_TOUCH_ERA)) return;
    mmd_backdrop();
    if (s.page == MM_TOUCH_ERA) {
        mmd_clock((uint32_t)D->seconds, 0, 0);
        ui_top(mm_words(""));
        const uint32_t *t = s.year < 0 ? mm_words("") : T(s.year);
        mmd_text_big(t, mmd.w / 2 - mmd_text_width(t), mmd.h / 2 - 2 * mmd_text_middle(), MM_WHITE);
        ui_foot_key("B", T(T_BACK), ui_foot(), 0);
    } else if (s.page == MM_TOUCH_BATTLE) draw_foes();
    else if (s.page == MM_TOUCH_BATTLE_MENU) mm_battle_page_draw();
    else mmd_panel(PANEL_X, TOP_Y, PANEL_W, PANEL_H);
    if (s.page == MM_TOUCH_CHOICE) draw_lines();
    if (s.away < MOVE && s.page != MM_TOUCH_BATTLE_MENU && s.page != MM_TOUCH_ERA) draw_party();
    if (s.page == MM_TOUCH_MAP && s.away < MOVE) draw_buttons();
    if (s.warp && !s.away && s.page != MM_TOUCH_ERA) {
        SDL_FRect b = warp_box();
        box(b, s.held == WARP);
        centred(mm_words(ui_text("Warp")), W / 2.0f, b.y + b.h / 2 - mmd_text_middle(), b.w - 12);
    }
    if (s.lit < 16) mmd_alpha(1 - (float)s.lit / 16), mmd_fill(0, 0, mmd.w, mmd.h, 0), mmd_alpha(1);
    mmd_end();
    if (s.page != MM_TOUCH_MAP) return;
    if (of != ren) map = NULL, of = ren; /* it went with the old one */
    if (!map || map_new || looks != look) display_picture(ren, &map, map_px, SS_MAP_W, SS_MAP_H), map_new = 0, looks = look;
    SDL_FRect m = map_box();
    float k = (float)area->h / H; /* its fading is in the picture */
    if (map) SDL_RenderTexture(ren, map, NULL, &(SDL_FRect){(float)area->x + m.x * k, (float)area->y + m.y * k, m.w * k, m.h * k});
}

static int in(SDL_FRect b, float x, float y) { return x >= b.x - 3 && x < b.x + b.w + 3 && y >= b.y - 3 && y < b.y + b.h + 3; }

int mm_touch_point(int px, int py, int *tx, int *ty) {
    float x = ((float)px + 0.5f) * W / SCREEN_W, y = ((float)py + 0.5f) * H / SCREEN_H;
    if (s.page == MM_TOUCH_ERA) return *tx = 240, *ty = 180, x > W * 0.7f && y > H * 0.86f; /* the DS's B */
    if (s.page != MM_TOUCH_MAP && s.page != MM_TOUCH_CHOICE) return 0;
    for (int i = 0; i < s.lines; i++) { /* the DS's are 162 x 40, one below the other */
        static const uint8_t top[LINES + 1][LINES] = {[2] = {0x30, 0x68}, [3] = {0x18, 0x4c, 0x80}, [4] = {0x0c, 0x38, 0x64, 0x90}};
        if (in(line_box(i), x, y)) return *tx = SCREEN_W / 2, *ty = top[s.lines][i] + 20, 1;
    }
    if (s.lines) return 0;
    if (!s.away) {
        for (int i = 0; i < ENTRIES; i++)
            if (s.place[i] != 0xff && in(button_box(s.place[i]), x, y)) return *tx = s.place[i] < 4 ? 12 : 0xe8 + 12, *ty = 0x28 + 12 + s.place[i] % 4 * 0x20, 1;
        for (int i = 0; i < PLACES; i++)
            if (s.m[i].c >= 0 && in(card_box(i), x, y)) return *tx = 0x30 + i * 0x50, *ty = 12, 1;
        if (s.warp && in(warp_box(), x, y)) return *tx = 16, *ty = 0xa8 + 12, 1;
    }
    SDL_FRect m = map_box(); /* anywhere else is the map, where the party walks to the finger */
    *tx = SS_MAP_X + SDL_clamp((int)((x - m.x) / MAP_K), 0, SS_MAP_W - 1);
    *ty = SS_MAP_Y + SDL_clamp((int)((y - m.y) / MAP_K), 0, SS_MAP_H - 1);
    return 1;
}
