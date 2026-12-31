/* The port's own questions in the modern style (mm_start.h). Before the ROM is read the letters are the runtime's own
 * (mm_data.c, mm_draw.c letter_pixels). */
#include "mm_start.h"

#include <string.h>

#include "display.h"
#include "mm_data.h"
#include "mm_draw.h"
#include "mm_ui.h"
#include "system_menu.h"

static struct { const char *const *text, *const *choices; int count, n, at; float progress; } now;

void mm_start_set(const char *const *text, int count, const char *const *choices, int n, int at, float progress) {
    now.text = text, now.count = count, now.choices = choices, now.n = n, now.at = at, now.progress = progress;
}
int mm_start_shown(void) { return now.count > 0; }
int mm_start_choice(float x, float y) { return ui_touched(x, y); }

/* The strings as one text, a line each. */
static uint32_t *joined(const char *const *s, int n) {
    static uint32_t all[4 * MMT_CAP + 1];
    int k = 0;
    for (int i = 0; i < n; i++) {
        if (i) all[k++] = MMT_BREAK;
        for (const uint32_t *t = mm_words(s[i]); *t != MMT_END && k < 4 * MMT_CAP - n; t++) all[k++] = *t;
    }
    all[k] = MMT_END;
    return all;
}

/* Broken at its spaces to fit w; how many lines. */
static int wrap(uint32_t *t, float w) {
    uint32_t gap = *mm_words(" "), *space = NULL;
    int lines = 1;
    float x = 0;
    for (; *t != MMT_END; t++) {
        if (*t == MMT_BREAK) {
            x = 0, space = NULL, lines++;
            continue;
        }
        if (*t == gap) space = t;
        x += mmd_text_width((uint32_t[]){*t, MMT_END});
        if (x > w && space) *space = MMT_BREAK, t = space, x = 0, space = NULL, lines++;
    }
    return lines;
}

/* Its middle at (cx, cy), k times its size, or less to fit w. */
static void middle(const uint32_t *t, float cx, float cy, float k, float w) {
    float tw = mmd_text_width(t);
    if (tw * k > w) k = tw > w ? w / tw : 1;
    for (float x = cx - tw * k / 2; *t != MMT_END && *t != MMT_BREAK; t++) x += mmd_letter(*t, x, cy - mmd_text_middle() * k, k, MM_WHITE);
}

static void button(const uint32_t *t, int id, int on, float x, float y, float w, float h, float k) {
    (on ? mmd_lit : mmd_panel)(x, y, w, h);
    middle(t, x + w / 2, y + h / 2, k, w - 8);
    ui_touch(id, x, y, w, h);
}

/* title: above the panel, or in it where the touch screen has all of this; NULL: none. */
static void question(const uint32_t *title, uint32_t *text, const uint32_t *const *choices, const int *ids, int n, int at, float progress) {
    int both = display_both_shown(), bar = progress >= 0;
    float k = both ? 1.5f : 1, pitch = both ? 22 : 14, bh = both ? 70 : mmd.touch ? 34 : 26, gap = both ? 12 : 8;
    float w = both ? mmd.w - 40 : title ? 380 : 300, x = (mmd.w - w) / 2, cx = mmd.w / 2;
    int lines = *text == MMT_END ? 0 : wrap(text, (w - 24) / k);
    if (!lines && n) { /* the choices alone, one under the other */
        float h = both ? SDL_min((mmd.h - 40 - gap * (float)(n - 1)) / (float)n, 100) : bh, all = h * (float)n + gap * (float)(n - 1);
        float y = both ? (mmd.h - all) / 2 : mmd.h * 0.40f + 10;
        if (title && !both) middle(title, cx, mmd.h * 0.27f, 2, mmd.w - 40);
        for (int i = 0; i < n; i++) button(choices[i], ids[i], i == at, both ? x : cx - 120, y + (float)i * (h + gap), both ? w : 240, h, both ? 2 : 1);
        return;
    }
    float below = n ? bh + gap : 0, h = both ? mmd.h - 40 - below : (title ? 22 : 30) + pitch * (float)lines + (bar ? 22 : 0);
    float y = both ? 20 : title ? mmd.h * 0.40f : (mmd.h - h - below) / 2;
    float middle_y = y + (both ? h * (title ? 0.64f : 0.5f) : (h - (bar ? 22 : 0)) / 2);
    mmd_panel(x, y, w, h);
    if (title) middle(title, cx, both ? y + h * 0.28f : mmd.h * 0.27f, 2, both ? w - 24 : mmd.w - 40);
    const uint32_t *t = text;
    for (int i = 0; i < lines; i++) {
        middle(t, cx, middle_y + pitch * ((float)i - (float)(lines - 1) / 2), k, w - 16);
        while (*t != MMT_END && *t != MMT_BREAK) t++;
        if (*t == MMT_BREAK) t++;
    }
    if (bar) mmd_fill(x + 20, y + h - 20, w - 40, 6, mml.side), mmd_fill(x + 20, y + h - 20, (w - 40) * SDL_min(progress, 1), 6, mml.edge);
    float each = (w - gap * (float)(n - 1)) / (float)SDL_max(n, 1);
    for (int i = 0; i < n; i++) button(choices[i], ids[i], i == at, x + (float)i * (each + gap), y + h + gap, each, bh, k);
}

void mm_start_draw(SDL_Renderer *ren, const SDL_Rect *area) {
    static const int ids[] = {0, 1, 2, 3};
    D = mm_data();
    if (!mm_start_shown() || !mmd_begin(ren, area, D->design, 1)) return;
    ui_page(UI_BARE);
    const uint32_t *choices[4];
    uint32_t *text = joined(now.text + 1, now.count - 1);
    int n = SDL_min(now.n, 4);
    for (int i = 0; i < n; i++) choices[i] = mm_words(now.choices[i]);
    int named = display_both_shown() && !strcmp(now.text[0], "Egg of Time"); /* the other screen says it */
    question(named ? NULL : mm_words(now.text[0]), text, choices, ids, n, now.at, now.progress);
    mmd_end();
}

void mm_start_ask(void) {
    const char *q[3];
    int yes, n = sysmenu_question(q, 3, &yes), both = display_both_shown();
    if (!n) return;
    D = mm_data();
    ui_page(both ? UI_BARE : UI_OVER);
    uint32_t *text = joined(q + both, n - both);
    question(both ? mm_words(q[0]) : NULL, text, (const uint32_t *[]){mm_text(MMT_START, 15), mm_text(MMT_START, 16)}, (const int[]){UI_YES, UI_NO}, 2, !yes, -1);
}
