/* The modern style's words and buttons over the game's own picture (mm_hint.h). */
#include "mm_hint.h"

#include "display.h"
#include "mm_data.h"
#include "mm_draw.h"
#include "mm_ui.h"
#include "modern_menu.h"
#include "rt.h"
#include "ui_text.h"

static SDL_AtomicInt shown;
static SDL_FRect button; /* parts of the picture; empty: none */

void mm_hint_set(int kind) {
    if (kind && !mm_ready()) mm_refresh(); /* the texts and the design */
    SDL_SetAtomicInt(&shown, kind);
}

int mm_hint_shown(int kind) { return SDL_GetAtomicInt(&shown) == kind && mm_ready(); }

static void draw_button(const uint32_t *t, float x, float y, float w, float h, int over_picture) {
    if (over_picture) mmd_panel(x, y, w, h);
    else mmd_box(x, y, w, h, mml.lit, mml.edge);
    mmd_text(t, x + (w - mmd_text_width(t)) / 2, y + h / 2 - mmd_text_middle(), 0, MM_WHITE);
    button = (SDL_FRect){(x - 4) / mmd.w, (y - 4) / mmd.h, (w + 8) / mmd.w, (h + 8) / mmd.h};
}

void mm_hint_draw(SDL_Renderer *ren, const SDL_Rect *area) {
    D = mm_data();
    button = (SDL_FRect){0};
    if (!mmd_begin(ren, area, D->design, 1)) return;
    if (mm_hint_shown(MM_HINT_BACK)) draw_button(T(T_BACK), mmd.w - 14 - 72, mmd.h - 29, 72, 26, 0);
    else {
        const uint32_t *t = mm_words(ui_text("System Settings")), *key = mm_words("SELECT");
        float tw = mmd_text_width(t), kw = 8 + mmd_text_width(key), x = (mmd.w - tw - kw - 6) / 2;
        if (mmd.touch) {
            float w = SDL_max(tw + 24, 140);
            draw_button(t, (mmd.w - w) / 2, mmd.h * 0.88f - 34, w, 34, 1); /* over the pad's Select and Start */
        } else mmd_key(x, mmd.h - 25.5f, kw, "SELECT", 0), mmd_text(t, x + kw + 6, mmd.h - 24, 0, MM_WHITE);
    }
    mmd_end();
}

uint32_t mm_hint_finger(int down, float x, float y) {
    static int was, on;
    int kind = SDL_GetAtomicInt(&shown);
    if (down && !was) on = kind && SDL_PointInRectFloat(&(SDL_FPoint){x, y}, &button);
    was = down;
    return !down || !on || !kind ? 0 : kind == MM_HINT_BACK ? KEY_B : KEY_SELECT;
}
