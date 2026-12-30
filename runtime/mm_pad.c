/* The virtual gamepad's buttons in the style of the modern menus: flat panels with an edge in the Window Design's colours, a
 * pressed one lit as a chosen row is.
 *
 * Not drawn with mm_draw's texture: that one is made for one scale, and a text box over the field has it at the picture's
 * scale while the pad is at the window's; and in TV mode the pad has a renderer of its own. Each face (letters, or an
 * icon) is a small texture made once, white with its black shadow. */
#include "mm_pad.h"

#include "display.h"
#include "gfx_font.h"
#include "mm_draw.h"
#include "rt.h"
#include "ui_text.h"

#define DESIGN GAME_ADDR(0x02072909u, 0x02072929u)
#define HELD_EDGE 0x18c6ad
enum { FACES = MM_PAD_WORDS + 4 };

static SDL_Renderer *ren;
static SDL_FColor panel, lit_panel, edge, lit_edge;
static float line, solid;
static struct { SDL_Texture *t; int w, h, k; } faces[FACES];
static const void *made_with; /* the font */
static int made_hd;

void mm_pad_drop(void) {
    for (int b = 0; b < FACES; b++) SDL_DestroyTexture(faces[b].t), faces[b].t = NULL;
    ren = NULL;
}

void mm_pad_begin(SDL_Renderer *r, float scale, float opacity) {
    const void *font = mm_ready() ? mm_font()->data : NULL;
    int hd = gfxfont_menu_hd() << 1 | display_smooth();
    if (r != ren || font != made_with || hd != made_hd) mm_pad_drop(), ren = r, made_with = font, made_hd = hd;
    uint32_t e, l, p = mmd_design(rt_r8(DESIGN) & 7, &e, &l);
    float a = opacity * display_ui_opacity();
    panel = mmd_color(p, a), lit_panel = mmd_color(l, a), edge = mmd_color(e, opacity), lit_edge = mmd_color(HELD_EDGE, opacity);
    line = SDL_max(SDL_roundf(scale), 1), solid = opacity;
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
}

/* The outline of r, moved in by `in`: a quarter circle a corner, from the top right one clockwise. */
enum { STEPS = 14, AROUND = 4 * (STEPS + 1), RINGS = 4 };
static void outline(SDL_Vertex *v, SDL_FRect r, const float *radius, float in, SDL_FColor c) {
    for (int k = 0; k < 4; k++) {
        float q = radius[k], at = SDL_max(q - in, 0), off = SDL_max(q, in); /* a corner with no radius: a point */
        float cx = k < 2 ? r.x + r.w - off : r.x + off, cy = k == 0 || k == 3 ? r.y + off : r.y + r.h - off;
        for (int i = 0; i <= STEPS; i++) {
            float a = SDL_PI_F / 2 * ((float)k - 1 + (float)i / STEPS);
            *v++ = (SDL_Vertex){{cx + at * SDL_cosf(a), cy + at * SDL_sinf(a)}, c, {0, 0}};
        }
    }
}

void mm_pad_shape(SDL_FRect r, int shape, int lit) {
    static SDL_Vertex v[RINGS * AROUND + 1];
    static int index[(RINGS - 1) * AROUND * 6 + AROUND * 3];
    if (!index[1]) {
        int n = 0;
        for (int g = 0; g < RINGS - 1; g++)
            for (int i = 0; i < AROUND; i++) {
                int a = g * AROUND + i, b = g * AROUND + (i + 1) % AROUND, quad[] = {a, b, a + AROUND, b, b + AROUND, a + AROUND};
                for (int k = 0; k < 6; k++) index[n++] = quad[k];
            }
        for (int i = 0; i < AROUND; i++) index[n++] = RINGS * AROUND, index[n++] = (RINGS - 1) * AROUND + i, index[n++] = (RINGS - 1) * AROUND + (i + 1) % AROUND;
    }
    float half = SDL_min(r.w, r.h) / 2, big = 1.2f * half, small = 0.25f * half, w = lit && shape != MM_PAD_BOX ? 2 * line : line;
    float corners[][4] = {{half, half, half, half}, {0, 0, 0, 0}, {small, small, small, big}, {big, small, small, small}};
    if (shape != MM_PAD_ROUND) r = (SDL_FRect){SDL_roundf(r.x), SDL_roundf(r.y), SDL_roundf(r.w), SDL_roundf(r.h)};
    SDL_FColor in = lit ? lit_panel : panel, out = lit ? lit_edge : edge, clear = out;
    clear.a = 0;
    float soft = shape == MM_PAD_BOX ? 0 : 1; /* a pixel from the edge to nothing: round ones have no steps */
    const float *q = corners[shape];
    outline(v, r, q, 0, clear), outline(v + AROUND, r, q, soft, out), outline(v + 2 * AROUND, r, q, w, out), outline(v + 3 * AROUND, r, q, w + soft, in);
    v[RINGS * AROUND] = (SDL_Vertex){{r.x + r.w / 2, r.y + r.h / 2}, in, {0, 0}};
    SDL_RenderGeometry(ren, NULL, v, SDL_arraysize(v), index, SDL_arraysize(index));
}

void mm_pad_face(int b, SDL_FRect r, int k) {
    static const char *const words[FACES] = {"A", "B", "X", "Y", "L", "R", "Select", "Start", [MM_PAD_WORDS] = "Drag a button to move it.", "Drag its dot to resize it.", "Reset", "Done"};
    int fine = made_hd ? SDL_clamp(k, 1, 8) : 1;
    if (!faces[b].t || faces[b].k != fine) {
        SDL_DestroyTexture(faces[b].t), faces[b].t = NULL;
        SDL_Surface *s = made_with ? words[b] ? mmd_word_image(b < MM_PAD_WORDS ? words[b] : ui_text(words[b]), fine) : mmd_pad_icon(b - 8) : NULL;
        if (!s) return;
        faces[b].t = SDL_CreateTextureFromSurface(ren, s), faces[b].k = fine;
        faces[b].w = words[b] ? s->w / fine : s->w, faces[b].h = words[b] ? s->h / fine : s->h;
        SDL_DestroySurface(s);
        if (!faces[b].t) return;
        SDL_SetTextureBlendMode(faces[b].t, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(faces[b].t, SDL_SCALEMODE_NEAREST);
    }
    while (k > 1 && (float)(faces[b].w * k) > r.w * 0.9f) k--;
    float w = (float)(faces[b].w * k), h = (float)(faces[b].h * k);
    SDL_FRect to = {SDL_roundf(r.x + (r.w - w) / 2), SDL_roundf(r.y + (r.h - h) / 2), w, h};
    SDL_SetTextureAlphaModFloat(faces[b].t, solid);
    SDL_RenderTexture(ren, faces[b].t, NULL, &to);
}
