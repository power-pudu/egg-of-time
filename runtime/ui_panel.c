/* The runtime's own panels, drawn as the game draws its menus (System Settings, the start-up screens): see
 * ui_panel.h. */
#include <SDL3/SDL.h>

#include "ui_panel.h"
#include "rt.h"
#include "video.h"

const UiStyle UI_BAR = {{57, 66, 74}, {206, 206, 214}, {57, 66, 74}, {165, 165, 173}, {99, 107, 115},
                         {123, 132, 140}, {57, 66, 74}, 16};
const UiStyle UI_BUTTON = {{8, 16, 16}, {99, 99, 99}, {8, 16, 16}, {82, 82, 82}, {49, 49, 57},
                            {57, 62, 66}, {28, 34, 36}, 9};
const UiStyle UI_BUTTON_LIT = {{49, 49, 49}, {214, 214, 214}, {49, 49, 49}, {181, 181, 181}, {140, 140, 140},
                                {140, 140, 148}, {90, 99, 107}, 16};

/* ui_designs.inc (tools/ui/window_designs.py): by design, its colours (0: not drawn) and each panel's rows: its left corner (SKIN_CX), a strip of its fill (SKIN_P), its right corner; the
 * top and bottom SKIN_CY rows are its edges. */
enum { SKIN_CX = 16, SKIN_CY = 8, SKIN_P = 32, SKIN_W = 2 * SKIN_CX + SKIN_P };
typedef struct SkinPanel { int h; uint8_t px[24 * SKIN_W]; } SkinPanel;
typedef struct Skin { uint32_t pal[256]; SkinPanel panel[3]; } Skin;
static const Skin skins[8] = {
#include "ui_designs.inc"
};

/* The game's settings in its save data (0x02072088 + 0x881): bits 0-2 the Window Design. Japan: as the other save
 * data, 0x20 on (unchecked there). */
#define WINDOW_DESIGN GAME_ADDR(0x02072909u, 0x02072929u)

static const Skin *skin(void) { return &skins[rt_r8(WINDOW_DESIGN) & 7]; }

/* Where along a source of n (corners of c, then the middle) target position i of m comes from: the corners as they
 * are (halved when m is too short for both), the middle repeated (tile) or stretched. */
static int slice(int i, int m, int n, int c, int tile) {
    int end = SDL_min(c, m / 2);
    if (i < m - end && i < SDL_min(c, (m + 1) / 2)) return i;
    if (i >= m - end) return n - (m - i);
    int mid = n - 2 * c, at = i - c;
    if (tile) return c + at % mid;
    if (m - 2 * c <= mid) return c + at * mid / SDL_max(m - 2 * c, 1);
    /* taller than the source: its rows there and back (stretched, each row drawn many times streaked the texture) */
    int k = at % (2 * mid - 2 > 0 ? 2 * mid - 2 : 1);
    return c + (k < mid ? k : 2 * mid - 2 - k);
}

void ui_design_panel_in(uint32_t *s, int stride, UiRect r, int which) {
    const Skin *k = skin();
    const SkinPanel *p = &k->panel[which];
    for (int y = 0; y < r.h; y++) {
        const uint8_t *row = &p->px[slice(y, r.h, p->h, SKIN_CY, 0) * SKIN_W];
        for (int x = 0; x < r.w; x++) {
            uint8_t i = row[slice(x, r.w, SKIN_W, SKIN_CX, 1)];
            if (i) s[(r.y + y) * stride + r.x + x] = k->pal[i];
        }
    }
}

/* The backdrop's two stripes by design, measured on the game's Settings screen where design 1 has its greys
 * (the game's own fades across, at its 256 columns, look coarse on a big window). */
static const UiRgb stripes[8][2] = {{{24, 24, 24}, {16, 16, 16}}, {{41, 33, 24}, {33, 24, 24}}, {{16, 16, 57}, {8, 16, 41}},
                                    {{24, 16, 24}, {16, 8, 16}},  {{16, 24, 0}, {16, 16, 0}},   {{49, 33, 0}, {49, 24, 0}},
                                    {{8, 16, 33}, {0, 8, 24}},    {{74, 16, 16}, {66, 8, 8}}};

uint32_t ui_design_back(int y) {
    UiRgb c = stripes[rt_r8(WINDOW_DESIGN) & 7][(y & 1) ? 0 : 1];
    return ui_rgb(c.r, c.g, c.b);
}

uint32_t ui_rgb(int r, int g, int b) {
    r = SDL_clamp(r, 0, 255), g = SDL_clamp(g, 0, 255), b = SDL_clamp(b, 0, 255);
    return 0xFF000000u | (uint32_t)b << 16 | (uint32_t)g << 8 | (uint32_t)r;
}

static uint32_t noise(int x, int y) { /* fixed per pixel, so the texture does not shimmer */
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

void ui_panel(uint32_t *s, UiRect r, const UiStyle *st) { ui_panel_in(s, SCREEN_W, r, st); }

void ui_panel_in(uint32_t *s, int stride, UiRect r, const UiStyle *st) {
    for (int y = 0; y < r.h; y++) {
        for (int x = 0; x < r.w; x++) {
            int left = x, top = y, right = r.w - 1 - x, bottom = r.h - 1 - y;
            int d = SDL_min(SDL_min(left, top), SDL_min(right, bottom));
            int lit = SDL_min(left, top) <= SDL_min(right, bottom);
            UiRgb c;
            if (d == 0) c = st->edge;
            else if (d == 1) c = lit ? st->rim_lit : st->rim_shade;
            else if (d == 2) c = lit ? st->inner_lit : st->inner_shade;
            else {
                int n = (int)(noise(r.x + x, r.y + y) % (uint32_t)(2 * st->noise + 1)) - st->noise;
                c.r = st->fill_top.r + (st->fill_bottom.r - st->fill_top.r) * y / r.h + n;
                c.g = st->fill_top.g + (st->fill_bottom.g - st->fill_top.g) * y / r.h + n;
                c.b = st->fill_top.b + (st->fill_bottom.b - st->fill_top.b) * y / r.h + n;
            }
            s[(r.y + y) * stride + r.x + x] = ui_rgb(c.r, c.g, c.b);
        }
    }
}

/* Measured on the game's Settings screen: its 5 shades (outer, inner, innermost), and which one each 35th of the
 * pulse shows (rest, then up to the flash and back); the pulse takes CURSOR_MS. */
#define CURSOR_MS 1440
static const uint32_t cursor_shades[5][3] = {
    {0xFFADC618u, 0xFF6B8C08u, 0xFF4A5A10u}, {0xFFC6DE18u, 0xFF84A510u, 0xFF637310u}, {0xFFDEEF21u, 0xFF9CBD21u, 0xFF848C08u},
    {0xFFEFEF31u, 0xFFADC631u, 0xFFA5A521u}, {0xFFEFEFB5u, 0xFFE7DE73u, 0xFFDED64Au}};
static const uint8_t cursor_pulse[35] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                         1, 1, 2, 3, 4, 4, 4, 3, 3, 2, 2, 1, 1, 1};

void ui_cursor_in(uint32_t *s, int stride, UiRect r) {
    const uint32_t *c = cursor_shades[cursor_pulse[SDL_GetTicks() * 35 / CURSOR_MS % 35]];
    for (int y = 0; y < r.h; y++)
        for (int x = 0; x < r.w; x++) {
            int d = SDL_min(SDL_min(x, y), SDL_min(r.w - 1 - x, r.h - 1 - y));
            if (d < 4) s[(r.y + y) * stride + r.x + x] = c[d < 2 ? 0 : d - 1];
        }
}

void ui_frame(uint32_t *s, UiRect r, uint32_t color) { ui_frame_in(s, SCREEN_W, r, color); }

void ui_frame_in(uint32_t *s, int stride, UiRect r, uint32_t color) {
    for (int y = r.y; y < r.y + r.h; y++) {
        for (int x = r.x; x < r.x + r.w; x++) {
            if (x - r.x < 2 || r.x + r.w - x <= 2 || y - r.y < 2 || r.y + r.h - y <= 2) s[y * stride + x] = color;
        }
    }
}

void ui_slider_in(uint32_t *s, int stride, UiRect r, int value, int max, int lit) {
    int x0 = r.x + UI_SLIDER_PAD, travel = r.w - 1 - 2 * UI_SLIDER_PAD, at = x0 + travel * value / max, cy = r.y + r.h / 2;
    for (int y = cy - 2; y <= cy + 1; y++) {
        for (int x = x0 - 2; x <= x0 + travel + 2; x++) {
            int edge = y == cy - 2 || y == cy + 1 || x == x0 - 2 || x == x0 + travel + 2;
            s[y * stride + x] = edge ? ui_rgb(0, 0, 0) : x <= at ? (lit ? UI_TEAL : ui_rgb(16, 122, 108)) : ui_rgb(74, 74, 74);
        }
    }
    for (int y = cy - 5; y <= cy + 4; y++) {
        for (int x = at - 3; x <= at + 3; x++) {
            int edge = y == cy - 5 || y == cy + 4 || x == at - 3 || x == at + 3;
            s[y * stride + x] = edge ? ui_rgb(0, 0, 0) : lit ? UI_WHITE : UI_GREY;
        }
    }
}
