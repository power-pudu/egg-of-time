/* The runtime's own panels, drawn as the game draws its menus (System Settings, the start-up screens): see
 * ui_panel.h. */
#include <SDL3/SDL.h>

#include "ui_panel.h"
#include "video.h"

const UiStyle UI_BAR = {{57, 66, 74}, {206, 206, 214}, {57, 66, 74}, {165, 165, 173}, {99, 107, 115},
                         {123, 132, 140}, {57, 66, 74}, 16};
const UiStyle UI_BUTTON = {{8, 16, 16}, {99, 99, 99}, {8, 16, 16}, {82, 82, 82}, {49, 49, 57},
                            {57, 62, 66}, {28, 34, 36}, 9};
const UiStyle UI_BUTTON_LIT = {{49, 49, 49}, {214, 214, 214}, {49, 49, 49}, {181, 181, 181}, {140, 140, 140},
                                {140, 140, 148}, {90, 99, 107}, 16};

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
