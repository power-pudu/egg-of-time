#include "mm_ages.h"

#include "mm_data.h"
#include "mm_draw.h"
#include "mm_ui.h"
#include "rt.h"
#include "ui_text.h"

static SDL_SpinLock lock;
static MmAges shown; /* w 0: none */

void mm_ages_set(const MmAges *a) {
    if (!a && !shown.w) return;
    if (a && !mm_ready()) mm_refresh(); /* the font */
    SDL_LockSpinlock(&lock);
    shown = a ? *a : (MmAges){0};
    SDL_UnlockSpinlock(&lock);
}

static MmAges now(void) {
    SDL_LockSpinlock(&lock);
    MmAges a = shown;
    SDL_UnlockSpinlock(&lock);
    return a;
}

int mm_ages_shown(void) { return now().lit && mm_ready(); }

void mm_ages_draw(SDL_Renderer *ren, const SDL_Rect *area) {
    static const char *const key[] = {"A", "B"};
    enum { BADGE = 14, ARROW = 9 };
    MmAges a = now();
    mm_data(); /* takes the texts just read, and with them the font */
    if (!a.w || !mmd_begin(ren, area, a.design)) return;
    float k = mmd.w / (float)a.w; /* units to the main screen's pixel */
    float was = mmd_alpha((float)a.lit / 16);
    for (int i = 0; i < (a.arrows ? MM_AGES_BOXES : MM_AGES_UP); i++) {
        float x = (float)a.box[i].x * k, y = (float)a.box[i].y * k, w = (float)a.box[i].w * k, h = (float)a.box[i].h * k;
        mmd_panel(x, y, w, h);
        if (i >= MM_AGES_UP) {
            for (int r = 0; r < ARROW; r++) {
                float half = (float)(i == MM_AGES_UP ? r : ARROW - 1 - r) + 0.5f;
                mmd_fill(x + w / 2 - half, y + (h - ARROW) / 2 + (float)r, 2 * half, 1, MM_WHITE);
            }
            continue;
        }
        const uint32_t *t = i == MM_AGES_BACK ? T(T_BACK) : mm_words(ui_text("Warp"));
        float most = w - BADGE - 16, tw = SDL_min(mmd_text_width(t), most), at = x + (w - BADGE - 4 - tw) / 2;
        mmd_key(at, y + (h - 13) / 2, BADGE, key[i], 1);
        mmd_text(t, at + BADGE + 4, y + h / 2 - mmd_text_middle(), most, MM_WHITE);
    }
    mmd_alpha(was);
    mmd_end();
}
