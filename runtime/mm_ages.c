/* The age selector in the modern style (mm_ages.h).
 *
 * The scene (overlay 12) runs as ever, with its keys and sounds. Of its two screens video.c draws only the swirl and the
 * ring, of the bottom one. The maps are the game's files, one turning into the next as the needle goes; the needle, the line
 * and the names are drawn here from the scene's own numbers, and move as there: the chosen age's name stays while the needle turns; once it has arrived the line goes back from the name
 * to the ring while the new one comes out of it, and the new name shows when the game shows its own. */
#include "mm_ages.h"

#include <math.h>
#include <string.h>

#include "attract.h"
#include "display.h"
#include "gfx_rom.h"
#include "mm_data.h"
#include "mm_draw.h"
#include "mm_ui.h"
#include "modern_menu.h"
#include "rt.h"
#include "single_screen.h"
#include "ui_text.h"
#include "video.h"
#include "vpad.h"

#define SCENE_NOW GAME_ADDR(0x0207088cu, 0x020708acu)
#define DESIGN GAME_ADDR(0x02072909u, 0x02072929u)
/* Of the scene's object, 8 before what the scenes' list has. */
enum { STATE = 0x7378 /* 1: turning */, NEEDLE = 0x737c /* 0x10000 a turn, 0 up, to the right */, LEFT = 0x7384 /* frames, of TURN */, NAMED = 0x739c, AGE = 0x739e /* 0 End of Time to 6 Prehistory */, BACK = 0x73a0 /* to the age before */, TURN = 25 };
enum { AGES = 7, NAMES = 194, YEARS = 187 }; /* strings of MMT_MENU: End of Time's name, the others' before it; the years */
enum { LINE = 10 /* frames */, ARROW_W = 26, ARROW_H = 34 };

typedef struct Shown { int w, lit, design, age, was, frames /* since it was chosen */, named, map, map_to; float needle, turned /* 0 to 1: from one map to the other */; } Shown;
static Shown now, shown; /* the game thread's, the host's */
static uint32_t swirl_px[VIDEO_LINE_MAX * 192], ring_px[MM_AGES_RING_W * MM_AGES_RING_H];
static SDL_Mutex *lock;
static SDL_AtomicInt up, fresh;

/* ---- game thread ---- */

int mm_ages_on(void) { return mm_modern() && ss_main_alone() && !attract_running() && ss_in_ages(); }

/* The map of an age as the story has it, of the scene's fifteen (its 0x021302b8; Antiquity's last, 0x0212e6dc). */
static int map_of(int age) {
    static const uint8_t first[AGES] = {0, 1, 2, 3, 5, 9, 12};
    uint32_t state = rt_r32(rt_r32(GAME_ADDR(0x020708d4u, 0x020708f4u))), story = rt_r8(state);
    int more = age == 3   ? rt_r8(state + 0x19e) & 1
               : age == 4 ? (story >= 0x51) + (story >= 0x87) + (story >= 0x8a)
               : age == 5 ? rt_r8(rt_r32(GAME_ADDR(0x0207b520u, 0x0207b540u)) + 0x1ba6) >= 0xcc ? 2 : story >= 0xb7
               : age == 6 ? (story >= 0x8a) + (story >= 0x99)
                          : 0;
    return first[age] + more;
}

void mm_ages_frame(const uint32_t *swirl, int w, const uint32_t *ring, int lit) {
    if (!lock) lock = SDL_CreateMutex();
    int opened = !SDL_GetAtomicInt(&up);
    if (opened) mm_refresh();
    uint32_t s = rt_r32(SCENE_NOW) - 8;
    int age = SDL_clamp((int)rt_r8(s + AGE), 0, AGES - 1);
    now.named = rt_r8(s + NAMED);
    if (opened) now.was = age, now.frames = now.named ? LINE : 0;
    else if (age != now.age) now.was = now.age, now.frames = 0;
    else if (now.frames < LINE) now.frames++;
    now.w = w, now.lit = lit, now.age = age, now.design = rt_r8(DESIGN) & 7, now.needle = (float)(rt_r32(s + NEEDLE) & 0xffff) * (2 * SDL_PI_F / 0x10000);
    int to = rt_r8(s + STATE) == 1 ? SDL_clamp(age + (rt_r8(s + BACK) ? -1 : 1), 0, AGES - 1) : age;
    now.map = map_of(age), now.map_to = map_of(to), now.turned = 1 - (float)SDL_min(rt_r32(s + LEFT), TURN) / TURN;
    SDL_LockMutex(lock);
    shown = now;
    memcpy(swirl_px, swirl, (size_t)w * 192 * 4), memcpy(ring_px, ring, sizeof ring_px);
    SDL_UnlockMutex(lock);
    SDL_SetAtomicInt(&fresh, 1), SDL_SetAtomicInt(&up, 1);
}

void mm_ages_off(void) { SDL_SetAtomicInt(&up, 0); }

/* ---- host thread ---- */

int mm_ages_shown(void) { return SDL_GetAtomicInt(&up) && mm_ready(); }

static Shown s;
static SDL_Renderer *renderer;
static const SDL_Rect *window;
static float ring_k, pivot_x, pivot_y, map_k, map_x, warp_x, back_x; /* where the page has them, for the touch too */

/* A straight band from one point to another, half as wide as told at each, its sides smooth. In units. */
static void band(SDL_FPoint a, float half_a, SDL_FPoint b, float half_b, uint32_t color, float alpha) {
    static const int index[18] = {0, 1, 5, 0, 5, 4, 1, 2, 6, 1, 6, 5, 2, 3, 7, 2, 7, 6};
    float dx = b.x - a.x, dy = b.y - a.y, l = SDL_sqrtf(dx * dx + dy * dy), k = mmd.scale, f = (float)s.lit / 16 / 255;
    if (l < 0.01f) return;
    SDL_Vertex v[8];
    for (int i = 0; i < 8; i++) {
        SDL_FPoint p = i < 4 ? a : b;
        float half = (i < 4 ? half_a : half_b) * k, side = i % 4 == 0 ? -half - 0.5f : i % 4 == 1 ? SDL_min(0.5f - half, 0) : i % 4 == 2 ? SDL_max(half - 0.5f, 0) : half + 0.5f;
        v[i] = (SDL_Vertex){.position = {(float)window->x + p.x * k - dy / l * side, (float)window->y + p.y * k + dx / l * side},
                            .color = {(float)(color >> 16 & 0xff) * f, (float)(color >> 8 & 0xff) * f, (float)(color & 0xff) * f, i % 4 % 3 ? alpha : 0}};
    }
    SDL_RenderGeometry(renderer, NULL, v, 8, index, 18);
}

static SDL_FPoint around(float turn, float r) { return (SDL_FPoint){pivot_x + sinf(turn) * r * ring_k, pivot_y - cosf(turn) * r * ring_k}; }

/* An age's line: from the ring, a slope, then a short level end beside its name. */
typedef struct Line { SDL_FPoint p[3]; } Line;
static Line line_of(int age) {
    float turn = (float)(1 - age) * (0x1996 * 2 * SDL_PI_F / 0x10000), over = age < 4 ? -1 : 1;
    SDL_FPoint tip = around(turn, 46), bend = {tip.x - 11 * ring_k, tip.y + over * 7 * ring_k};
    if (age == 0) bend = (SDL_FPoint){mmd.w - 29, tip.y - 40}, tip.x = bend.x + 40; /* its place is past the window's edge */
    return (Line){{tip, bend, {bend.x - 13, bend.y}}};
}
static void draw_line(const Line *l, float from, float to) { /* the part of it between, 0 the ring to 1 the name */
    float d[2], all = 0, at = 0;
    for (int i = 0; i < 2; i++) d[i] = SDL_sqrtf((l->p[i + 1].x - l->p[i].x) * (l->p[i + 1].x - l->p[i].x) + (l->p[i + 1].y - l->p[i].y) * (l->p[i + 1].y - l->p[i].y)), all += d[i];
    from *= all, to *= all;
    for (int i = 0; i < 2; at += d[i++]) {
        float a = SDL_clamp((from - at) / d[i], 0, 1), b = SDL_clamp((to - at) / d[i], 0, 1), dx = l->p[i + 1].x - l->p[i].x, dy = l->p[i + 1].y - l->p[i].y;
        if (b <= a) continue;
        if (i == 1) a -= 0.3f / d[i]; /* no notch at the bend */
        band((SDL_FPoint){l->p[i].x + dx * a, l->p[i].y + dy * a}, 0.5f, (SDL_FPoint){l->p[i].x + dx * b, l->p[i].y + dy * b}, 0.5f, MM_WHITE, 1);
    }
}

static const uint32_t *name_of(int age) { return mm_text(MMT_MENU, NAMES - age); }
static const uint32_t *year_of(int age) { /* 65,000,000 B.C., 12,000 B.C., 600, 1000, 2300 and 1999 A.D., from 182 */
    static const uint8_t at[AGES] = {0, 186, 187, 185, 184, 183, 182};
    return mm_text(MMT_MENU, at[age]);
}

static void text_scaled(const uint32_t *t, float x, float y, float k) {
    for (; *t != MMT_END && *t != MMT_BREAK; t++) x += mmd_letter(*t, x, y, k, MM_WHITE);
}

/* Beside the line's end, the year centred under the name. */
static void draw_name(int age, const Line *l) {
    const uint32_t *n = name_of(age), *y = year_of(age);
    float left = map_x + (float)MM_AGES_MAP_W * map_k + 6, right = l->p[2].x - 8, room = right - left, nw = mmd_text_width(n), yw = mmd_text_width(y);
    float nk = SDL_min(1.5f, room / nw), yk = SDL_min(0.75f, room / yw), w = nw * nk, half = SDL_max(w, age ? yw * yk : 0) / 2, top = l->p[2].y - mmd_text_middle() * nk;
    text_scaled(n, right - half - w / 2, top, nk);
    if (age) text_scaled(y, right - half - yw * yk / 2, top + 10 * nk + 2, yk);
}

/* End of Time's year: the sign for no end, which the fonts lack, 22 x 10. */
static float endless(float x, float y) {
    static const uint8_t curve[] = {0, 5, 2, 1, 6, 0, 9, 2, 13, 8, 16, 10, 20, 9, 22, 5, 20, 1, 16, 0, 13, 2, 9, 8, 6, 10, 2, 9, 0, 5};
    for (size_t i = 2; i < SDL_arraysize(curve); i += 2)
        band((SDL_FPoint){x + curve[i - 2], y + curve[i - 1]}, 0.8f, (SDL_FPoint){x + curve[i], y + curve[i + 1]}, 0.8f, MM_WHITE, 1);
    return 22;
}

static void place(void) {
    int touch = vpad_touching();
    ring_k = mmd.std ? 2 : 2.5f, map_k = mmd.std ? 1 : 1.5f;
    pivot_x = mmd.w - 11.5f * ring_k, pivot_y = (TOP_H + mmd.h - FOOT_H) / 2;
    map_x = mmd.ox + (mmd.std ? touch ? ARROW_W + 8 : 16 : 40);
}
static float arrow_y(int down) { return pivot_y + (down ? 5 : -5 - ARROW_H); }

/* A map's file: the parchment, nothing around it. */
static SDL_Texture *read_map(int n, SDL_Texture *t) {
    static const char *const names[] = {"hate", "mirai", "1999", "gendai", "gendai2", "cyuusei", "cyuusei2", "cyuusei3", "cyuusei4", "kodai1", "kodai4", "kodai3", "gensi", "gensi2", "gensi3"};
    static uint8_t in[SCREEN_W * SCREEN_H];
    static uint32_t out[MM_AGES_MAP_W * MM_AGES_MAP_H];
    char path[2][48];
    SDL_snprintf(path[0], sizeof path[0], "menu/bg/minimap_W-%s_ncg.bin", names[n]);
    SDL_snprintf(path[1], sizeof path[1], "menu/bg/minimap_W-%s_nsc.bin", names[n]);
    const GfxFile *gf = gfx_find(path[0]), *sf = gfx_find(path[1]), *pf = gfx_find("menu/bg/minimap_W_ncl.bin");
    GfxBlob g = gf ? gfx_open(gf) : (GfxBlob){0}, sc = sf ? gfx_open(sf) : (GfxBlob){0};
    GfxTiles tiles;
    GfxPalette pal;
    GfxLayout l = {0};
    memset(in, 0, sizeof in), memset(out, 0, sizeof out);
    if (g.data && sc.data && pf && gfx_read_tiles(&g, &tiles) && gfx_read_palette(pf, &pal) && gfx_screen_layout(&sc, tiles.bpp8, &l) && l.w == SCREEN_W && l.h == SCREEN_H) {
        gfx_draw(&l, &tiles, in);
        for (int i = 0; i < MM_AGES_MAP_W * MM_AGES_MAP_H; i++) {
            int c = in[(MM_AGES_MAP_Y + i / MM_AGES_MAP_W) * SCREEN_W + MM_AGES_MAP_X + i % MM_AGES_MAP_W];
            if (c) out[i] = 0xff000000u | (uint32_t)pal.c[c].b << 16 | (uint32_t)pal.c[c].g << 8 | pal.c[c].r;
        }
    }
    free(l.tiles);
    gfx_close(&g), gfx_close(&sc);
    display_picture(renderer, &t, out, MM_AGES_MAP_W, MM_AGES_MAP_H);
    return t;
}

static void picture(SDL_Texture *t, float x, float y, float w, float h, float f) { /* f: how much of it, 0 to 1 */
    if (!t) return;
    SDL_SetTextureColorModFloat(t, f, f, f);
    SDL_RenderTexture(renderer, t, NULL, &(SDL_FRect){(float)window->x + x * mmd.scale, (float)window->y + y * mmd.scale, w * mmd.scale, h * mmd.scale});
}

void mm_ages_draw(SDL_Renderer *ren, const SDL_Rect *area) {
    static SDL_Texture *swirl, *ring, *map[2]; /* the map shown, the next one */
    static int map_is[2], made;
    if (ren != renderer) swirl = ring = map[0] = map[1] = NULL, SDL_SetAtomicInt(&fresh, 1), renderer = ren; /* they went with the old one */
    window = area;
    D = mm_data(); /* takes the texts just read, and with them the font */
    SDL_LockMutex(lock);
    s = shown;
    if (SDL_SetAtomicInt(&fresh, 0)) {
        display_picture(ren, &swirl, swirl_px, s.w, 192);
        display_picture(ren, &ring, ring_px, MM_AGES_RING_W, MM_AGES_RING_H);
    }
    SDL_UnlockMutex(lock);
    int looks = 1 + (display_setting_get(SET_COLOR) << 1 | display_smooth()), want[2] = {s.map, s.map_to};
    if (made != looks) map_is[0] = map_is[1] = -1, made = looks;
    if (map_is[1] == s.map && map_is[0] != s.map) { /* it has become the one shown */
        SDL_Texture *t = map[0];
        int is = map_is[0];
        map[0] = map[1], map_is[0] = map_is[1], map[1] = t, map_is[1] = is;
    }
    for (int i = 0; i < 1 + (s.map != s.map_to); i++) if (!map[i] || map_is[i] != want[i]) map[i] = read_map(want[i], map[i]), map_is[i] = want[i];
    if (!mmd_begin(ren, area, s.design)) return;
    place();
    SDL_SetRenderClipRect(ren, area);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    float k = SDL_max(mmd.w / (float)s.w, mmd.h / 192);
    picture(swirl, (mmd.w - (float)s.w * k) / 2, (mmd.h - 192 * k) / 2, (float)s.w * k, 192 * k, 1); /* faded by the game */
    float lit = (float)s.lit / 16;
    for (int i = 0; i < 1 + (s.map != s.map_to); i++) {
        float f = i ? s.turned : 1;
        if (!map[i]) continue;
        SDL_SetTextureAlphaModFloat(map[i], f);
        picture(map[i], map_x, pivot_y - (float)MM_AGES_MAP_H * map_k / 2, (float)MM_AGES_MAP_W * map_k, (float)MM_AGES_MAP_H * map_k, f * lit);
    }
    picture(ring, pivot_x - 44.5f * ring_k, pivot_y - 41 * ring_k, MM_AGES_RING_W * ring_k, MM_AGES_RING_H * ring_k, lit);
    band(around(s.needle, -2), 3.6f * ring_k, around(s.needle, 42), 0.6f * ring_k, 0xe1e1e1, 0.72f);
    Line l = line_of(s.age);
    float grown = (float)s.frames / LINE;
    draw_line(&l, 0, grown);
    if (s.was != s.age && s.frames < LINE) {
        Line old = line_of(s.was);
        draw_line(&old, 0, 1 - grown);
    }

    float was = mmd_alpha((float)s.lit / 16);
    float x = ui_separator(ui_top(name_of(s.age))), foot = ui_foot();
    if (s.age) mmd_text(year_of(s.age), x, 8, 0, MM_WHITE);
    if (s.named) draw_name(s.age, &l);
    back_x = ui_foot_key("B", T(T_BACK), foot, 0), warp_x = ui_foot_key("A", mm_words(ui_text("Warp")), back_x, 0);
    if (vpad_touching()) {
        for (int i = 0; i < 2; i++) {
            float ax = map_x - ARROW_W - 4, ay = arrow_y(i);
            mmd_panel(ax, ay, ARROW_W, ARROW_H);
            for (int r = 0; r < 9; r++) {
                float half = (float)(i ? 8 - r : r) + 0.5f;
                mmd_fill(ax + ARROW_W / 2.0f - half, ay + (ARROW_H - 9) / 2.0f + (float)r, 2 * half, 1, MM_WHITE);
            }
        }
    }
    if (s.lit < 16) { /* the bars fade as the rest: the foot's words have an opacity of their own */
        mmd_alpha(1 - (float)s.lit / 16);
        mmd_fill(0, mmd.h - FOOT_H, mmd.w, FOOT_H, 0);
    }
    mmd_alpha(was);
    mmd_end();
    if (!s.age) endless(x, 7);
    SDL_SetRenderClipRect(ren, NULL);
}

int mm_ages_touch(float x, float y, int *key, int *row) {
    if (y >= mmd.h - FOOT_H - 4) return *key = x >= back_x + 6 ? KEY_B : KEY_A, x >= warp_x ? SS_TAP_KEYS : SS_TAP_NONE;
    for (int i = 0; i < 2 && vpad_touching(); i++)
        if (x < map_x && SDL_fabsf(y - arrow_y(i) - ARROW_H / 2.0f) <= ARROW_H / 2.0f + 2) return *key = i ? KEY_DOWN : KEY_UP, SS_TAP_KEYS;
    return *row = (int)(y / ring_k), x >= pivot_x - 52 * ring_k ? SS_TAP_DRAG : SS_TAP_NONE;
}
