/* The modern menus' pages: where everything is, and what the keys do (mm_pages.h). A page is drawn whole each frame from
 * the copy of the game's state (mm_data.h); what changes the game is asked of the game thread (modern_menu.h). */
#include "mm_pages.h"

#include <math.h>
#include <string.h>

#include "mm_draw.h"
#include "modern_menu.h"
#include "rt.h"

enum { TOP_H = 27, FOOT_H = 24, HIT_MS = 140 };
/* menu.msg's strings */
enum {
    T_TIME = 5, T_G = 6, T_BACK = 10, T_LV = 0, T_HP = 1, T_MP = 2, T_MAIN_MENU = 30, T_PAGE = 31 /* + the page number - 1, but Bestiary... */,
    T_EXP = 55, T_NEXT = 56, T_NO_PARTY = 149, T_NO_SAVE = 151, T_ACCEPT = 103,
};
#define HP_COLOR 0x3fd0a8
#define MP_COLOR 0x69a8ff
#define AREA_END_OF_TIME 0x5c /* map.msg's: no time passes there */

typedef struct Page {
    int title;                     /* menu.msg's string */
    void (*open)(void);
    void (*key)(uint32_t pressed);
    void (*draw)(void);
} Page;

static const MmData *D; /* the state drawn and acted on */
static int page, cur, leaving;
static uint32_t opened_ms, hit_ms; /* an entry chosen: it flashes, then opens */
static int next_page;

static int has(uint32_t pressed, uint32_t key) { return (pressed & key) != 0; }
static void go(int p);

/* ---- shared pieces ---- */

static const uint32_t *T(int s) { return mm_text(MMT_MENU, s); }

/* The bar above: the page's title, then from the x returned. */
static float top_bar(const uint32_t *title) {
    mmd_page(0);
    mmd_fill(0, 0, mmd.w, TOP_H - 1, mml.bar), mmd_fill(0, TOP_H - 1, mmd.w, 1, mml.edge);
    float x = mmd.ox + (mmd.std ? 16 : 20);
    return x + mmd_text_big(title, x, 3, MM_WHITE) + 8;
}
static float separator(float x) { return mmd_fill(x, 7, 1, 12, mml.edge), x + 9; }

/* A button and its word at the right end of the bar below, ending at x; the next one's end. */
static float foot_key(const char *key, const uint32_t *word, float x, int off) {
    float w = mmd_text_width(word), a = mmd_alpha(off ? 0.35f : 1), y = mmd.h - 17;
    mmd_text(word, x - w, y, 0, MM_WHITE);
    float k = SDL_strlen(key) > 1 ? 10 + mmd_text_width(mm_words(key)) : 14;
    mmd_key(x - w - 4 - k, y - 1.5f, k, key, SDL_strlen(key) == 1 && *key != 'L' && *key != 'R');
    mmd_alpha(a);
    return x - w - 4 - k - 12;
}
static float foot_bar(void) {
    mmd_page(0);
    mmd_fill(0, mmd.h - FOOT_H + 1, mmd.w, FOOT_H - 1, mml.bar), mmd_fill(0, mmd.h - FOOT_H, mmd.w, 1, mml.edge);
    return mmd.w - mmd.ox - (mmd.std ? 16 : 20);
}
static void foot_line(const uint32_t *line, float right) {
    float x = mmd.ox + (mmd.std ? 16 : 20);
    mmd_text(line, x, mmd.h - 17, right - x, MM_WHITE);
}

/* Attack and defense go to 255; the others to 99, shown as two stars. Ends at x (right) or starts there. */
static float stat_number(int stat, int v, float x, float y, int right, uint32_t color) {
    if (stat <= MM_DEFENSE || v < 99) return right ? mmd_number_right(v, x, y, color) : mmd_number(v, x, y, color);
    float x0 = right ? x - 15 : x;
    mmd_art_scaled(MM_STAR, 0, x0, y + 1, 2.0f / 3), mmd_art_scaled(MM_STAR, 0, x0 + 7.5f, y + 1, 2.0f / 3);
    return 15;
}

static void gauge(float x, float y, float w, int label, int v, int max, uint32_t color) {
    char s[24];
    SDL_snprintf(s, sizeof s, "%d/%d", v, max);
    const uint32_t *t = mm_words(s);
    float tw = mmd_text_width(t);
    mmd_text(T(label), x, y, 12, mml.dim);
    mmd_bar(x + 16, y + 3, w - 20 - tw, 4, v, max, 0, color);
    mmd_text(t, x + w - tw, y, 0, MM_WHITE);
}

static int element_of(int c) {
    static const int8_t of[] = {3, 1, 0, -1, 1, -1, 2};
    return of[c];
}

/* A character's portrait and small walking self in a box, their name's bar under it. art_h: the portrait's height; from: its
 * first row. */
static void tall(int c, float x, float y, float w, float art_h, float from) {
    const MmChar *m = &D->ch[c];
    mmd_fill(x, y, w, art_h, mml.mid);
    mmd_art_part(MM_BODY + c, 0, x + (w - 120) / 2, y, 0, from, 120, art_h);
    mmd_art(MM_WALK + c, (int)(mmd.now / 160 % 6), x + w - 32, y + art_h - 38);
    y += art_h;
    mmd_fill(x, y, w, 19, mml.bar), mmd_fill(x, y, w, 1, mml.edge);
    int e = element_of(c);
    float n = mmd_text(mm_char_name(c), x + 6, y + 5, 52, MM_WHITE);
    n += mmd_text(T(T_LV), x + 12 + n, y + 5, 0, MM_WHITE);
    mmd_number(m->level, x + 16 + n, y + 5, MM_WHITE);
    if (e >= 0) mmd_art(MM_ELEMENT + e, 0, x + w - 19, y + 2);
}

static void exp_line(int c, float x, float y, float w) {
    const MmChar *m = &D->ch[c];
    float t = mmd_text(T(T_EXP), x, y, 0, mml.dim) + 4;
    t += mmd_number(m->exp, x + t, y, MM_WHITE);
    float n = mmd_number_right(m->exp_next, x + w, y, MM_WHITE);
    mmd_text_right(T(T_NEXT), x + w - n - 4, y, w - t - n - 10, mml.dim);
}

/* ---- Main Menu ---- */

static const uint8_t entries[] = {MM_EQUIPMENT, MM_INVENTORY, MM_TECHS, MM_PARTY, MM_BESTIARY, MM_SETTINGS, MM_SAVE};
enum { ENTRIES = 7 };
static int title_of(int p) {
    static const uint8_t of[] = {30, 31, 32, 33, 34, 35, 36, 37, 37};
    return of[p];
}
static int line_of(int p) {
    static const uint8_t of[] = {30, 144, 145, 146, 152, 147, 148, 150, 150};
    return of[p];
}

static void main_key(uint32_t k) {
    if (has(k, KEY_UP | KEY_DOWN)) cur = (cur + (has(k, KEY_DOWN) ? 1 : ENTRIES - 1)) % ENTRIES, mm_sound(MM_SOUND_CURSOR);
    if (has(k, KEY_A)) {
        if (entries[cur] == MM_SAVE && !D->can_save) mm_sound(MM_SOUND_REFUSED);
        else hit_ms = mmd.now | 1, next_page = entries[cur], mm_sound(MM_SOUND_CURSOR);
    } else if (has(k, KEY_B | KEY_X)) {
        go(-1);
    }
}

static void card(int c, float x, float y, float w, float h) {
    const MmChar *m = &D->ch[c];
    int std = mmd.std;
    float art_h = std ? 69 : 105, pad = std ? 5 : 6, py = std ? 2 : 3, row = std ? 12 : 13;
    mmd_panel(x, y, w, h);
    x++, w -= 2, y++;
    tall(c, x, y, w, art_h, 0);
    y += art_h + 19;
    mmd_fill(x, y, w, 1, mml.edge);
    y += 1 + py;
    gauge(x + pad, y, w - 2 * pad, T_HP, m->hp, m->hp_max, HP_COLOR), gauge(x + pad, y + 11, w - 2 * pad, T_MP, m->mp, m->mp_max, MP_COLOR);
    y += 21 + py;
    mmd_fill(x, y, w, 1, mml.edge);
    y += 1 + py;
    static const uint8_t kinds[] = {MM_WEAPON, MM_HELM, MM_ARMOR, MM_ACCESSORY};
    for (int i = 0; i < 4; i++) {
        int kind = kinds[i], icon = kind == MM_WEAPON ? MM_ICON_WEAPON + 2 * c : kind == MM_HELM ? MM_ICON_HELM : kind == MM_ARMOR ? MM_ICON_ARMOR : MM_ICON_RING;
        mmd_art_at(MM_ICON + icon, 0, x + pad + 7, y + row / 2);
        mmd_text(mm_item_name(m->gear[kind]), x + pad + 18, y + (row - 10) / 2, w - 2 * pad - 18, MM_WHITE);
        y += row;
    }
    y += py;
    mmd_fill(x, y, w, 1, mml.edge);
    y += 5;
    float col = (w - 12 - 10) / 3;
    for (int i = 0; i < MM_STATS; i++) {
        float sx = x + 6 + (float)(i % 3) * (col + 5), sy = y + (float)(i / 3) * 13;
        mmd_art_at(MM_STAT + i, 0, sx + 5.5f, sy + 5.5f);
        stat_number(i, m->stat[i], sx + col, sy + 0.5f, 1, MM_WHITE);
    }
    y += 41;
    mmd_fill(x, y, w, 1, mml.edge);
    exp_line(c, x + pad, y + 1 + py, w - 2 * pad);
}

/* A member who waits: the square portrait, the name, the level, HP and MP. */
static void reserve(int c, float x, float y, float w) {
    const MmChar *m = &D->ch[c];
    mmd_art(MM_FACE + c, 0, x, y);
    x += 52, w -= 52;
    mmd_text(mm_char_name(c), x, y - 1, w, MM_WHITE);
    float t = mmd_text(T(T_LV), x, y + 10, 0, mml.dim) + 4;
    mmd_number(m->level, x + t, y + 10, mml.dim);
    for (int i = 0; i < 2; i++) {
        float ly = y + 22 + (float)i * 11, n = mmd_number_right(i ? m->mp : m->hp, x + w, ly, MM_WHITE);
        mmd_bar(x, ly + 3.5f, w - n - 2, 3, i ? m->mp : m->hp, i ? m->mp_max : m->hp_max, 0, i ? MP_COLOR : HP_COLOR);
    }
}

static void main_draw(void) {
    int std = mmd.std;
    float x = top_bar(T(T_MAIN_MENU));
    if (D->area >= 0) {
        x = separator(x), x += mmd_text(mm_text(MMT_MAP, D->area), x, 8, 0, MM_WHITE) + 8;
        if (D->era >= 0) mmd_text(T(D->era), separator(x), 8, 0, mml.dim);
    }
    mmd_page(1);
    float mx = std ? 20 : 25, mw = std ? 87 : 103;
    for (int i = 0; i < ENTRIES; i++) {
        int on = i == cur, off = entries[i] == MM_SAVE && !D->can_save;
        float y = 36 + (float)i * 32, ex = mx + (on ? 3 : 0);
        if (on) mmd_lit(ex, y, mw, 28);
        else mmd_panel(ex, y, mw, 28);
        if (on && hit_ms && mmd.now - hit_ms < HIT_MS / 2) mmd_fill(ex + 1, y + 1, mw - 2, 26, MM_WHITE);
        float a = mmd_alpha(off ? 0.45f : 1), pad = std ? 6 : 8;
        mmd_art(MM_ENTRY + entries[i], 0, ex + pad, y + 6);
        mmd_text(T(title_of(entries[i])), ex + pad + 15 + (std ? 5 : 7), y + 9, mw - pad - 24, MM_WHITE);
        mmd_alpha(a);
    }
    float py = 289;
    mmd_panel(mx, py, mw, 38);
    mmd_text(T(T_TIME), mx + 7, py + 7, 0, mml.dim);
    char s[24];
    SDL_snprintf(s, sizeof s, "%d:%02d", D->seconds / 3600, D->seconds / 60 % 60);
    mmd_text_right(mm_words(s), mx + mw - 7, py + 7, 0, MM_WHITE);
    float g = mmd_text_right(T(T_G), mx + mw - 7, py + 21, 0, MM_WHITE);
    mmd_number_right(D->gold, mx + mw - 11 - g, py + 21, MM_WHITE);

    float cx = std ? 115 : 140, cw = std ? 114 : 122, gap = std ? 4 : 6, ch = std ? 230 : 276;
    int others = 0;
    for (int i = 0, n = 0; i < 9; i++) {
        int c = D->place[i];
        if (c < 0) continue;
        if (i < 3) card(c, cx + (float)n++ * (cw + gap), 36, cw, ch);
        else others++;
    }
    if (others) {
        float rx = std ? 115 : 527, ry = std ? 284 : 36, rw = std ? 350 : 93, rh = std ? 49 : (float)others * 52 + 1;
        others = SDL_min(others, std ? 4 : 5);
        mmd_panel(rx, ry, rw, rh);
        for (int i = 3, n = 0; i < 9 && n < others; i++) {
            if (D->place[i] < 0) continue;
            if (std) reserve(D->place[i], rx + 4 + (float)n * 86.5f, ry + 3, 82);
            else {
                if (n) mmd_fill(rx + 4, ry + (float)n * 52, rw - 8, 1, mml.edge);
                reserve(D->place[i], rx + 4, ry + 5 + (float)n * 52, rw - 8);
            }
            n++;
        }
    }
    mmd_cursor(mx - (std ? 15 : 15), 36 + (float)cur * 32 + 8);

    float r = foot_key("B", T(T_BACK), foot_bar(), 0);
    r = foot_key("A", T(T_ACCEPT), r, entries[cur] == MM_SAVE && !D->can_save);
    foot_line(entries[cur] == MM_SAVE && !D->can_save ? T(T_NO_SAVE) : mm_after_colon(T(line_of(entries[cur]))), r);
}

/* ---- the pages ---- */

static const Page pages[MM_PAGES] = {
    [MM_MAIN] = {T_MAIN_MENU, NULL, main_key, main_draw},
};

/* To page p, or out (-1): back to the main menu from a page it opened, else to the game. */
static void go(int p) {
    if (p < 0) p = page != MM_MAIN && D->number == MM_MAIN ? MM_MAIN : -1;
    if (p < 0) {
        leaving = 1;
        return;
    }
    if (!pages[p].draw) { /* not ours yet: the DS menu's */
        if (mm_request((MmReq){MM_REQ_OLD_PAGE, p, 0, 0})) page = MM_MAIN;
        if (D->number != MM_MAIN) leaving = 1;
        return;
    }
    page = p;
    mmd_cursor_jump();
    if (pages[p].open) pages[p].open();
}

void mm_pages_open(void) {
    D = mm_data();
    page = MM_MAIN, leaving = 0, hit_ms = 0, opened_ms = (uint32_t)SDL_GetTicks();
    mmd_cursor_jump();
    if (D->number != MM_MAIN) go(D->number);
}

void mm_pages_frame(uint32_t pressed) {
    D = mm_data();
    if (leaving) {
        if (mm_request((MmReq){MM_REQ_CLOSE, 0, 0, 0})) leaving = 0;
        return;
    }
    if (hit_ms) {
        if ((uint32_t)SDL_GetTicks() - hit_ms < HIT_MS) return;
        hit_ms = 0;
        go(next_page);
        return;
    }
    if (pressed && pages[page].key) pages[page].key(pressed);
}

void mm_pages_draw(const MmData *d) {
    D = d;
    mmd_backdrop();
    mmd_clock((uint32_t)d->seconds, d->area != AREA_END_OF_TIME);
    if (pages[page].draw) pages[page].draw();
}
