/* The modern menus' pages: what they share (mm_ui.h), the Main Menu, and going from one to another. A page is drawn whole
 * each frame from the copy of the game's state (mm_data.h); what changes the game is asked of the game thread
 * (modern_menu.h), and the keys wait for its answer. */
#include "mm_pages.h"

#include <math.h>
#include <string.h>

#include "display.h"
#include "mm_snes.h"
#include "system_menu.h"
#include "ui_text.h"

enum { HIT_MS = 140, FLASH_MS = 160, SHAKE_MS = 240 };
#define AREA_END_OF_TIME 0x5c /* map.msg's: no time passes there */

const MmData *D;
static int page, cur, leaving, waiting;
static uint32_t hit_ms, flash_ms, shake_ms; /* hit: an entry was chosen; it flashes, then opens */
static int leave_a, leave_b; /* what ui_close tells the game */
static int next_page, came_from; /* came_from: the page to come back to from one of the game's own */

/* ---- touch ---- */

enum { HITS = 128 };
static struct { int id; SDL_FRect r; } hit[HITS]; /* what the last picture has to touch */
static int hits, tapped = -1;
static float tapped_at;
static struct { int down; float x, y; } finger; /* in the menu's pixels */
static uint32_t held;

static int deaf;
void ui_deaf(int on) { deaf = on; }
void ui_touch(int id, float x, float y, float w, float h) {
    if (hits < HITS && !deaf) hit[hits].id = id, hit[hits++].r = mmd_pixels(x, y, w, h);
}
static int hit_at(float x, float y, int list) { /* the topmost there; or the list */
    for (int i = hits - 1; i >= 0; i--)
        if ((hit[i].id == UI_LIST) == list && SDL_PointInRectFloat(&(SDL_FPoint){x, y}, &hit[i].r)) return i;
    return -1;
}
int ui_touched(float x, float y) {
    int i = hit_at(x, y, 0);
    return i < 0 ? -1 : hit[i].id;
}
void ui_page(int kind) {
    hits = 0, mmd_page(0);
    if (kind == UI_OVER) {
        float a = mmd_alpha(0.6f);
        mmd_fill(0, 0, mmd.w, mmd.h, 0), mmd_alpha(a);
    } else mmd_backdrop(), mmd_clock((uint32_t)D->seconds, D->area != AREA_END_OF_TIME, kind == UI_PAGE);
}
static void drag(int rows);

/* A list follows the finger, and goes on by itself when let go of in a swipe. The rows are the page's (drag), what is left
 * of one is `pull`. */
static UiList *pulled;
static const UiList *bar; /* the list whose bar can be dragged */
static int pulled_fit, bar_fit;
static float pull, fling; /* units; units a ms */
static float row_h(const UiList *l) { return l->h > 0 ? l->h : (float)ROW_H; }
static void scroll(float by) {
    pull += by;
    drag(0); /* which list it is */
    float h = pulled ? row_h(pulled) : (float)ROW_H;
    int rows = (int)(pull / h);
    pull -= (float)rows * h;
    drag(rows);
    if (pulled && (pulled->top <= 0 ? pull < 0 : pulled->top >= pulled->n - pulled_fit && pull > 0)) pull = fling = 0;
}
void mm_pages_finger(int down, float x, float y, int fresh) {
    static int was, id, on_list, moved;
    static SDL_FRect r;
    static float last, held_x, held_y;
    static uint32_t at;
    uint32_t now = (uint32_t)SDL_GetTicks();
    float ms = (float)SDL_min(now - at, 100u), v = 0;
    at = now;
    if (fresh) was = down, id = -1, on_list = 0, fling = 0; /* a press begun before the menu opened is not its */
    if (down && !was) {
        int i = hit_at(x, y, 0);
        id = i < 0 ? -1 : hit[i].id, on_list = id != UI_BAR && hit_at(x, y, 1) >= 0, last = y;
        moved = id == UI_BAR || (on_list && fling != 0), fling = 0; /* one that stops a list chooses nothing */
        if (i >= 0) r = hit[i].r;
    }
    if (down) held_x = x, held_y = y; /* let go, there is no finger to ask where */
    finger.down = down && !fresh, finger.x = held_x, finger.y = held_y;
    if (down && id >= 0 && id & UI_LIVE) tapped = id, tapped_at = r.w > 0 ? SDL_clamp((x - r.x) / r.w, 0, 1) : 0;
    else if (down && id == UI_BAR && bar) {
        float part = SDL_clamp((y - r.y) / r.h * 1.2f - 0.1f, 0, 1);
        int rows = (int)lroundf(part * (float)(bar->n - bar_fit)) - bar->top;
        pull = 0;
        if (rows) drag(rows);
    } else if (down && on_list) {
        float by = (last - y) / mmd.scale;
        if (moved || fabsf(by) > (float)ROW_H / 4) scroll(by), v = by, last = y, moved = 1;
        if (ms > 0) fling += (v / ms - fling) * SDL_min(ms / 40, 1);
    } else if (!down && fling != 0) {
        scroll(fling * ms), fling *= expf(-ms / 650);
        if (fabsf(fling) < 0.03f) fling = 0;
    }
    if (!down && was && (!on_list || !moved || fabsf(fling) < 0.15f)) fling = 0;
    if (!down && fling == 0) pull = 0;
    if (!down && was && id >= 0 && !(id & UI_LIVE) && !moved && SDL_PointInRectFloat(&(SDL_FPoint){held_x, held_y}, &r)) tapped = id;
    was = down;
}
int ui_finger(float *x, float *y) { return *x = finger.x / mmd.scale - mmd.ox, *y = finger.y / mmd.scale - mmd.oy, finger.down; }
uint32_t ui_held(void) { return held; }
void mm_pages_back(void) { tapped = UI_KEYS | KEY_B; }
void ui_list_drag(UiList *l, int fit, int rows) {
    pulled = l, pulled_fit = fit;
    l->top = SDL_clamp(l->top + rows, 0, SDL_max(l->n - fit, 0));
    l->cur = SDL_clamp(l->cur, l->top, SDL_max(SDL_min(l->top + fit, l->n) - 1, 0));
}

/* ---- shared pieces ---- */

const uint32_t *T(int s) { return mm_menu_text(s); }
const uint32_t *title_text(int p) {
    static const uint8_t of[] = {30, 31, 32, 33, 34, 35, 36, 37, 37};
    return T(of[p]);
}
const uint32_t *ui_line(int p) {
    static const uint8_t of[] = {30, 144, 145, 146, 152, 147, 148, 150, 150};
    return mm_after_colon(T(of[p]));
}

void ui_leave(void) { mm_sound(MM_SOUND_CURSOR), ui_go(-1); }
void ui_ask(MmReq r) { waiting = mm_request(r); }
void ui_old_page(int p) { ui_away((MmReq){MM_REQ_OLD_PAGE, p, 0, 0}); }
void ui_away(MmReq r) {
    ui_ask(r);
    if (!waiting) return;
    came_from = page;
    sysmenu_close(); /* or it would cover that page */
}
void ui_shake(void) { shake_ms = mmd.now | 1, mm_sound(MM_SOUND_REFUSED); }
float ui_shaken(void) {
    uint32_t t = mmd.now - shake_ms;
    return shake_ms && t < SHAKE_MS ? 3 * sinf((float)t * 6.2832f / SHAKE_MS) : 0;
}
void ui_flash(void) { flash_ms = mmd.now | 1; }
int ui_flashing(void) { return flash_ms && mmd.now - flash_ms < FLASH_MS / 2; }

static float margin(void) { return mmd.ox + (mmd.std ? 16 : mmd.touch ? 14 : 20); }
float ui_top(const uint32_t *title) {
    mmd_page(0);
    mmd_pane(0, 0, mmd.w, TOP_H - 1, mml.bar), mmd_fill(0, TOP_H - 1, mmd.w, 1, mml.edge);
    return margin() + mmd_text_big(title, margin(), BAR_Y - 5, MM_WHITE) + 8;
}
float ui_separator(float x) { return mmd_fill(x, BAR_Y - 1, 1, 12, mml.edge), x + 9; }

void ui_lr(float x, int left) {
    if (mmd.touch) return; /* what they go through is touched */
    mmd_key(x, 7, 16, left ? "L" : "R", 0);
    ui_touch(UI_KEYS | (left ? KEY_L : KEY_R), x - (left ? 12 : 2), 0, 30, TOP_H);
}
void ui_members(int c) {
    float x = mmd.w - margin() - (mmd.touch ? 0 : 16), w = mmd.touch ? 30 : 23, up = (w - 23) / 2;
    ui_lr(x, 0);
    for (int i = 8; i >= 0; i--) {
        int m = D->place[i];
        if (m < 0) continue;
        x -= w;
        ui_touch(UI_FACE | m, x, 0, w, TOP_H);
        if (m == c) mmd_fill(x + 1, 3, w - 3, w - 3, MARK_COLOR), mmd_fill(x + 2, 4, w - 5, w - 5, mml.bar);
        else mmd_tint(MM_WHITE, 0.45f);
        mmd_art(MM_SMALL + m, 0, x + 3 + up, 5 + up);
        mmd_tint(MM_WHITE, 1);
    }
    ui_lr(x - 20, 1);
}
int ui_next_member(int c, int by) {
    int i = 0;
    while (i < 9 && D->place[i] != c) i++;
    for (int k = 0; k < 9; k++) {
        i = (i + by + 9) % 9;
        if (D->place[i] >= 0) return D->place[i];
    }
    return c;
}

/* The player's own Accept, Cancel and Main Menu buttons: the pages know them as A, B and X. */
static int button_of(int action) { /* 0-2: which of A, B, X, Y it is; -1: no such setting */
    static const uint8_t at[] = {4, 6, 5}, code[] = {0x80, 0x08, 0x40, 0x04};
    for (int b = 0; b < 4; b++) if (D->config[at[action]] == code[b]) return b;
    return -1;
}
/* The one left over, which the pages know as Y. */
static int free_button(void) {
    int b = 3;
    while (b && (b == button_of(0) || b == button_of(1) || b == button_of(2))) b--;
    return b;
}
static uint32_t as_assigned(uint32_t keys) {
    static const uint32_t key[] = {KEY_A, KEY_B, KEY_X, KEY_Y};
    int b[3];
    for (int i = 0; i < 3; i++) if ((b[i] = button_of(i)) < 0) return keys;
    uint32_t k = keys & ~(KEY_A | KEY_B | KEY_X | KEY_Y);
    for (int i = 0; i < 3; i++) if (keys & key[b[i]]) k |= key[i];
    if (keys & key[free_button()]) k |= KEY_Y;
    return k;
}
const char *ui_key_label(const char *key) {
    int b = SDL_strcmp(key, "A") == 0 ? button_of(0) : SDL_strcmp(key, "B") == 0 ? button_of(1) : SDL_strcmp(key, "X") == 0 ? button_of(2) : SDL_strcmp(key, "Y") == 0 ? free_button() : -1;
    static const char *const name[] = {"A", "B", "X", "Y"};
    return b < 0 ? key : name[b];
}

static int same(const uint32_t *a, const uint32_t *b) {
    while (*a == *b && *a != MMT_END) a++, b++;
    return *a == *b;
}
float ui_foot_key(const char *key, const uint32_t *word, float x, int off) {
    if (mmd.touch && *key == 'A' && same(word, T(T_ACCEPT))) return x; /* what it accepts is touched */
    int does = *key == 'A' ? KEY_A : *key == 'B' ? KEY_B : *key == 'Y' ? KEY_Y : *key == 'X' ? KEY_X : SDL_strcmp(key, "START") ? KEY_SELECT : KEY_START;
    if (mmd.touch) { /* a button */
        float w = SDL_max(mmd_text_width(word) + 20, 72), y = mmd.h - FOOT_H + 3, a = mmd_alpha(off ? 0.35f : 1);
        mmd_box(x - w, y, w, FOOT_H - 6, mml.lit, mml.edge);
        mmd_text(word, x - (w + mmd_text_width(word)) / 2, y + 8, 0, MM_WHITE);
        mmd_alpha(a);
        ui_touch(UI_KEYS | does, x - w - 3, mmd.h - FOOT_H, w + 6, FOOT_H);
        return x - w - 8;
    }
    key = ui_key_label(key);
    float w = mmd_text_width(word), a = mmd_alpha(off ? 0.35f : 1), y = mmd.h - 17;
    mmd_text(word, x - w, y, 0, MM_WHITE);
    int round = SDL_strlen(key) == 1 && *key != 'L' && *key != 'R';
    float k = SDL_strlen(key) > 1 ? 8 + mmd_text_width(mm_words(key)) : round ? 14 : 16;
    mmd_key(x - w - 4 - k, y - 1.5f, k, key, round);
    mmd_alpha(a);
    ui_touch(UI_KEYS | does, x - w - 10 - k, mmd.h - FOOT_H, w + k + 16, FOOT_H);
    return x - w - 4 - k - 12;
}
float ui_foot(void) {
    mmd_page(0);
    mmd_pane(0, mmd.h - FOOT_H + 1, mmd.w, FOOT_H - 1, mml.bar), mmd_fill(0, mmd.h - FOOT_H, mmd.w, 1, mml.edge);
    return mmd.w - margin();
}
void ui_foot_line(const uint32_t *line, float right) { mmd_text(line, margin(), mmd.h - FOOT_H + BAR_Y - (mmd.touch ? 0 : 1), right - margin(), MM_WHITE); }
void ui_foot_usual(const uint32_t *line, int no_accept) {
    float r = ui_foot_key("B", T(T_BACK), ui_foot(), 0);
    ui_foot_line(line, ui_foot_key("A", T(T_ACCEPT), r, no_accept));
}

/* Attack and defense go to 255; the others to 99, shown as two stars. */
float ui_stat(int stat, int v, float x, float y, int right, uint32_t color) {
    if (stat <= MM_DEFENSE || v < 99) return right ? mmd_number_right(v, x, y, color) : mmd_number(v, x, y, color);
    float x0 = right ? x - 15 : x;
    mmd_art_scaled(MM_STAR, 0, x0, y + 1, 2.0f / 3), mmd_art_scaled(MM_STAR, 0, x0 + 7.5f, y + 1, 2.0f / 3);
    return 15;
}
void ui_stat_change(int stat, int now, int then, float x, float y) {
    mmd_art_at(MM_STAT + stat, 0, x + 5.5f, y + 5);
    x += 14, x += ui_stat(stat, now, x, y, 0, MM_WHITE) + 2;
    if (then == now) return;
    uint32_t c = then > now ? MM_UP : MM_DOWN;
    mmd_triangle(x, y + 3, then > now, c), ui_stat(stat, then, x + 8, y, 0, c);
}

static const uint32_t *of_text(int v, int max) {
    char s[24];
    SDL_snprintf(s, sizeof s, "%d/%d", v, max);
    return mm_words(s);
}
void ui_gauge(float x, float y, float w, int label, int v, int max, uint32_t color) {
    const uint32_t *t = of_text(v, max);
    float tw = mmd_text_width(t);
    mmd_text(T(label), x, y, 12, mml.dim);
    mmd_bar(x + 16, y + 3, w - 20 - tw, 4, v, max, 0, color);
    mmd_text(t, x + w - tw, y, 0, MM_WHITE);
}
void ui_gauge_change(float x, float y, float w, int label, int v, int then, int max, uint32_t color) {
    char s[16];
    SDL_snprintf(s, sizeof s, "/%d", max);
    mmd_text(T(label), x, y, 0, mml.dim);
    uint32_t c = then > v ? MM_UP : then < v ? MM_DOWN : MM_WHITE;
    float r = x + w - mmd_text_right(mm_words(s), x + w, y, 0, mml.dim);
    r -= mmd_number_right(then, r, y, c);
    if (then != v) mmd_triangle(r - 9, y + 3, then > v, c);
    mmd_bar(x, y + 12, w, 4, SDL_min(v, then), max, SDL_max(v, then), color);
}

static int element_of(int c) {
    static const int8_t of[] = {3, 1, 0, -1, 1, -1, 2};
    return of[c];
}

void ui_tall(int c, float x, float y, float w, float art_h, int from_foot) {
    const MmChar *m = &D->ch[c];
    int weak = m->hp < m->hp_max / 8; /* as the battles have it */
    mmd_fill(x, y, w, art_h, mml.mid);
    mmd_body(c, x, y, w, art_h, from_foot);
    mmd_art(MM_WALK + c, weak ? MM_WEAK + (int)(mmd.now / 480 % 2) : (int)(mmd.now / 160 % 6), x + w - 32, y + art_h - 38);
    y += art_h;
    mmd_fill(x, y, w, 19, mml.bar), mmd_fill(x, y, w, 1, mml.edge);
    int e = element_of(c);
    float n = mmd_text(mm_char_name(c), x + 6, y + 5, w - 68, MM_WHITE);
    n += mmd_text(T(T_LV), x + 12 + n, y + 5, 0, MM_WHITE);
    mmd_number(m->level, x + 16 + n, y + 5, MM_WHITE);
    if (e >= 0) mmd_art(MM_ELEMENT + e, 0, x + w - 19, y + 2);
}
void ui_exp(int c, float x, float y, float w) {
    const MmChar *m = &D->ch[c];
    float t = mmd_text(T(T_EXP), x, y, 0, mml.dim) + 4;
    t += mmd_number(m->exp, x + t, y, MM_WHITE);
    float n = mmd_number_right(m->exp_next, x + w, y, MM_WHITE);
    mmd_label_right("Next", x + w - n - 4, y, w - t - n - 8, mml.dim);
}
void ui_reserve(int c, float x, float y, float w) {
    const MmChar *m = &D->ch[c];
    mmd_art(MM_FACE + c, 0, x, y);
    x += FACE_W + 4, w -= FACE_W + 4;
    mmd_text(mm_char_name(c), x, y - 1, w, MM_WHITE);
    float t = mmd_text(T(T_LV), x, y + 10, 0, mml.dim) + 4;
    mmd_number(m->level, x + t, y + 10, mml.dim);
    for (int i = 0; i < 2; i++) {
        float ly = y + 22 + (float)i * 11, n = mmd_number_right(i ? m->mp : m->hp, x + w, ly, MM_WHITE);
        mmd_bar(x, ly + 3.5f, w - n - 2, 3, i ? m->mp : m->hp, i ? m->mp_max : m->hp_max, 0, i ? MP_COLOR : HP_COLOR);
    }
}

void ui_item_icon(int item, int c, float cx, float cy) {
    static const uint8_t of[] = {0, MM_ICON_ARMOR, MM_ICON_HELM, MM_ICON_RING};
    int kind = MM_KIND(item);
    if (kind > MM_ACCESSORY) return;
    if (kind == MM_WEAPON && c < 0)
        for (c = 0; c < MM_CHARACTERS - 1 && !mmr_can_wear(c, item);) c++;
    mmd_art_at(MM_ICON + (kind ? of[kind] : MM_ICON_WEAPON + 2 * c), 0, cx, cy);
}

void ui_target(int c, float x, float y, float w, int small, int on, const MmUse *use, int pays) {
    const MmChar *m = &D->ch[c];
    float h = small ? 55 : (float)TARGET_H, ix;
    if (on) x += ui_shaken(), mmd_lit(x, y, w, h);
    else mmd_panel(x, y, w, h);
    if (on && ui_flashing()) mmd_fill(x + 1, y + 1, w - 2, h - 2, MM_WHITE);
    if (small) mmd_art(MM_FACE + c, 0, x + (mmd.std ? 3 : 5), y + 6), ix = x + (mmd.std ? 3 : 5) + FACE_W + 5;
    else {
        float pw = mmd.std ? 50 : 72;
        mmd_fill(x + 1, y + 1, pw, h - 2, mml.mid);
        mmd_body(c, x + 1, y + 1, pw, h - 2, 0);
        mmd_fill(x + 1 + pw, y + 1, 1, h - 2, mml.edge);
        ix = x + 2 + pw + (mmd.std ? 4 : 6);
    }
    float iw = x + w - 6 - ix, space = small ? 1 : h < 82 ? 4 : 7;
    y += small ? 3 : h < 82 ? 5 : 8;
    int hp = m->hp, mp = m->mp - pays;
    if (use) hp = SDL_min(hp + use->hp, m->hp_max), mp = SDL_min(mp + use->mp, m->mp_max);
    float n = 0;
    if (use && use->stat >= 0) {
        int v = m->stat[use->stat], most = use->stat == MM_SPEED ? 16 : 99;
        ui_stat_change(use->stat, v, SDL_min(v + 1, most), ix + iw - 50, y), n = 54;
    } else {
        n = mmd_number_right(m->level, ix + iw, y, MM_WHITE) + 4;
        n += mmd_text_right(T(T_LV), ix + iw - n, y, 0, MM_WHITE) + 4;
    }
    mmd_text(mm_char_name(c), ix, y, iw - n, MM_WHITE);
    ui_gauge_change(ix, y + 12 + space, iw, T_HP, m->hp, hp, m->hp_max, HP_COLOR);
    ui_gauge_change(ix, y + 30 + 2 * space, iw, T_MP, m->mp, mp, m->mp_max, MP_COLOR);
}

void ui_question(const uint32_t *const *text, int n, int yes, int lead) {
    const uint32_t *line[8];
    int lines = 0;
    float w = 168;
    for (int i = 0; i < SDL_abs(n); i++) {
        for (const uint32_t *t = text[i]; lines < 8;) {
            line[lines++] = t, w = SDL_max(w, mmd_text_width(t));
            while (*t != MMT_END && *t != MMT_BREAK) t++;
            if (n < 0 || *t++ == MMT_END) break;
        }
    }
    ui_page(UI_OVER);
    if (yes < 0) ui_touch(UI_KEYS | KEY_A, 0, 0, mmd.w, mmd.h);
    w = SDL_min(w + 32, mmd.w);
    float bw = mmd.touch ? 76 : 50, bh = mmd.touch ? 30 : 18;
    float h = 20 + (float)lines * 14 - 4 + (yes >= 0 ? bh + 10 : 0), x = (mmd.w - w) / 2, y = (mmd.h - h) / 2;
    if (mmd.snes) mmd_snes_popup(x, y, w, h);
    else mmd_box(x, y, w, h, mml.panel, mml.edge);
    for (int i = 0; i < lines; i++) {
        float tw = SDL_min(mmd_text_width(line[i]), w - 8);
        mmd_text(line[i], x + (w - tw) / 2, y + 10 + (float)i * 14, tw, n > 1 && (i == 0) != lead ? mml.dim : MM_WHITE);
    }
    for (int i = 0; yes >= 0 && i < 2; i++) {
        const uint32_t *t = mm_text(MMT_START, 15 + i);
        float bx = x + w / 2 + (i ? 4 : -4 - bw), by = y + h - bh - 10, tw = mmd_text_width(t);
        int on = yes != i;
        ui_touch(i ? UI_NO : UI_YES, bx - (i ? 4 : 10), by - 8, bw + 14, bh + 16);
        mmd_box(bx, by, bw, bh, on ? MM_WHITE : mml.panel, on ? MM_WHITE : mml.edge);
        if (on) mmd_text_flat(t, bx + (bw - tw) / 2, by + (bh - 8) / 2, 0x111111);
        else mmd_text(t, bx + (bw - tw) / 2, by + (bh - 8) / 2, 0, MM_WHITE);
    }
}

static uint32_t slid_ms; /* a list slid in this picture */
int ui_sliding(void) { return slid_ms && (uint32_t)SDL_GetTicks() - slid_ms < 50; }
/* The SNES's: one that is longer than what is seen ends at its ends, and R turns a page up, L down, the cursor in its row. */
int ui_snes_move(UiList *l, int fit, uint32_t k) {
    int most = SDL_max(l->n - fit, 0), cur = l->cur, top = SDL_clamp(l->top, 0, most);
    if (!has(k, KEY_L | KEY_R)) return !most || !has(k, KEY_UP | KEY_DOWN) ? ui_list_move(l, k) : cur == (has(k, KEY_DOWN) ? l->n - 1 : 0) || ui_list_move(l, k);
    int to = SDL_clamp(top + (has(k, KEY_L) ? fit : -fit), 0, most);
    if (!most) return 1;
    l->cur = to != top ? cur + to - top : has(k, KEY_L) ? l->n - 1 : 0, l->top = to, l->ms = 0;
    if (l->cur != cur) mm_sound(MM_SOUND_CURSOR);
    return 1;
}
int ui_list_move(UiList *l, uint32_t k) {
    if (l->n < 1 || !has(k, KEY_UP | KEY_DOWN)) return 0;
    l->cur = (l->cur + (has(k, KEY_DOWN) ? 1 : l->n - 1)) % l->n;
    mm_sound(MM_SOUND_CURSOR);
    return 1;
}
float ui_list_height(int n, int fit) { return 2 + (float)ROW_H * (float)SDL_clamp(n, 1, fit); }
int ui_list_rows(UiList *l, int fit, int *last, float *off) {
    float row = row_h(l);
    l->top = SDL_max(SDL_min(SDL_clamp(l->top, l->cur - fit + 1, SDL_max(l->cur, 0)), l->n - fit), 0);
    float to = SDL_clamp((float)l->top * row + (l == pulled ? pull : 0), 0, (float)SDL_max(l->n - fit, 0) * row), k = 1 - expf(-(float)SDL_min(mmd.now - l->ms, 100u) * 0.03f);
    if (mmd.snes && (l != pulled || pull == 0)) { /* a row at a time and evenly: a list's in 4 frames, a member's in 12 */
        float left = to - l->at, by = (row > 40 ? row / 200 : row * 60 / 4000) * (float)SDL_min(mmd.now - l->ms, 100u);
        if (left != 0) slid_ms = mmd.now | 1;
        k = fabsf(left) <= by || fabsf(left) > row * 1.5f || held & KEY_START ? 1 : by / fabsf(left);
    }
    if (!l->ms) l->at = to;
    l->at += (to - l->at) * k, l->ms = mmd.now | 1;
    if (fabsf(l->at - to) < 0.3f) l->at = to;
    *off = l->at, *last = SDL_min((int)ceilf(l->at / row) + fit, l->n);
    return SDL_max((int)(l->at / row), 0);
}
int ui_list_begin(UiList *l, float x, float y, float w, int fit, int *last, float *off) {
    float h = ui_list_height(l->n, fit);
    mmd_panel(x, y, w, h);
    mmd_clip(x + 1, y + 1, w - 2, h - 2);
    ui_touch(UI_LIST, x, y, w, h);
    l->h = 0;
    return ui_list_rows(l, fit, last, off);
}
void ui_list_end(const UiList *l, float x, float y, float w, int fit) {
    mmd_clip(0, 0, 0, 0);
    if (l->n <= fit) return;
    float h = ui_list_height(l->n, fit) - 2, part = SDL_max(h * (float)fit / (float)l->n, l->wide ? 34 : 12), bw = l->wide ? 14 : 3;
    float by = y + 1 + (h - part) * l->at / (float)((l->n - fit) * ROW_H);
    if (!l->wide) {
        mmd_fill(x + w - 5, by, bw, part, mml.edge);
        return;
    }
    bar = l, bar_fit = fit;
    ui_touch(UI_BAR, x + w - 24, y, 24 + 10, h + 2);
    mmd_box(x + w - bw - 2, by, bw, part, mml.mid, mml.edge);
    for (int i = -1; i < 2; i++) mmd_fill(x + w - bw + 2, roundf(by + part / 2) + (float)(i * 4), bw - 8, 1, mml.edge);
}

/* ---- Main Menu ---- */

static const uint8_t entries[] = {MM_EQUIPMENT, MM_INVENTORY, MM_TECHS, MM_PARTY, MM_BESTIARY, MM_SETTINGS, MM_SAVE};
enum { ENTRIES = 7 };

/* With both screens shown the entries have the touch screen to themselves, two a row and Save below. */
static int beside(int at, uint32_t k) {
    if (has(k, KEY_LEFT | KEY_RIGHT)) return at < 6 ? at ^ 1 : at;
    if (has(k, KEY_DOWN)) return at == 6 ? 0 : SDL_min(at + 2, 6);
    return at == 6 ? 4 : at < 2 ? 6 : at - 2;
}
static void main_key(uint32_t k) {
    if (display_both_shown() && has(k, KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) {
        int to = beside(cur, k);
        if (to != cur) cur = to, mm_sound(MM_SOUND_CURSOR);
    } else if (has(k, KEY_UP | KEY_DOWN)) cur = (cur + (has(k, KEY_DOWN) ? 1 : ENTRIES - 1)) % ENTRIES, mm_sound(MM_SOUND_CURSOR);
    if (has(k, KEY_A)) {
        if (entries[cur] == MM_SAVE && !D->can_save) mm_sound(MM_SOUND_REFUSED);
        else hit_ms = mmd.now | 1, next_page = entries[cur], mm_sound(MM_SOUND_CURSOR);
    } else if (has(k, KEY_B | KEY_X)) {
        ui_leave();
    }
}

static uint32_t main_touch(int id, float across) { return (void)across, cur = id, KEY_A; }

static void card(int c, float x, float y, float w, float h) {
    const MmChar *m = &D->ch[c];
    int std = mmd.std || mmd.touch;
    float art_h = h - (mmd.touch ? 147 : std ? 161 : 171), pad = std ? 5 : 6, py = std ? 2 : 3, row = std ? 12 : 13;
    mmd_panel(x, y, w, h);
    x++, w -= 2, y++;
    ui_tall(c, x, y, w, art_h, 0);
    y += art_h + 19;
    mmd_fill(x, y, w, 1, mml.edge);
    y += 1 + py;
    ui_gauge(x + pad, y, w - 2 * pad, T_HP, m->hp, m->hp_max, HP_COLOR), ui_gauge(x + pad, y + 11, w - 2 * pad, T_MP, m->mp, m->mp_max, MP_COLOR);
    y += 21 + py;
    mmd_fill(x, y, w, 1, mml.edge);
    y += 1 + py;
    static const uint8_t kinds[] = {MM_WEAPON, MM_HELM, MM_ARMOR, MM_ACCESSORY};
    for (int i = 0; i < 4; i++) {
        int kind = kinds[i];
        ui_item_icon(kind << 12, c, x + pad + 7, y + row / 2);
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
        ui_stat(i, m->stat[i], sx + col, sy + 0.5f, 1, MM_WHITE);
    }
    if (mmd.touch) return; /* no room: Equipment has it */
    y += 41;
    mmd_fill(x, y, w, 1, mml.edge);
    ui_exp(c, x + pad, y + 1 + py, w - 2 * pad);
}

/* The bar above's right end: the time and the gold. */
static const uint32_t *time_text(void) {
    char s[24];
    SDL_snprintf(s, sizeof s, "%d:%02d", D->seconds / 3600, D->seconds / 60 % 60);
    return mm_words(s);
}
static void time_and_gold(void) {
    float r = mmd.w - margin();
    r -= mmd_text_right(T(T_G), r, BAR_Y, 0, MM_WHITE) + 4;
    r -= mmd_number_right(D->gold, r, BAR_Y, MM_WHITE) + 16;
    r -= mmd_text_right(time_text(), r, BAR_Y, 0, MM_WHITE) + 5;
    mmd_text_right(T(T_TIME), r, BAR_Y, 0, mml.dim);
}

/* The party's cards, ch tall, and the others: in a row below, w wide, or on a wide page in a column after them. */
static void party(float cx, float cw, float gap, float ch, float w) {
    int others = 0, std = mmd.std;
    for (int i = 0, n = 0; i < 9; i++) {
        int c = D->place[i];
        if (c < 0) continue;
        if (i < 3) card(c, cx + (float)n++ * (cw + gap), (float)TOP, cw, ch);
        else others++;
    }
    if (!others) return;
    float rx = std ? cx : cx + 3 * (cw + gap) + 3, ry = std ? (float)TOP + ch + 4 : (float)TOP, rw = std ? w : 93, rh = std ? 49 : (float)others * 52 + 1, step = (rw - 4) / 4;
    others = SDL_min(others, std ? 4 : 5);
    mmd_panel(rx, ry, rw, rh);
    for (int i = 3, n = 0; i < 9 && n < others; i++) {
        if (D->place[i] < 0) continue;
        if (std) ui_reserve(D->place[i], rx + 4 + (float)n * step, ry + 3, step - 4.5f);
        else {
            if (n) mmd_fill(rx + 4, ry + (float)n * 52, rw - 8, 1, mml.edge);
            ui_reserve(D->place[i], rx + 4, ry + 5 + (float)n * 52, rw - 8);
        }
        n++;
    }
}

static void main_above(void) {
    int era = D->area >= 0 ? D->era : -1; /* the world map: the era alone */
    const uint32_t *place = D->area >= 0 ? mm_text(MMT_MAP, D->area) : D->era >= 0 ? T(D->era) : title_text(MM_MAIN);
    int large = 2 * mmd_text_width(place) < mmd.w - 260;
    float x = ui_top(large ? place : mm_words(""));
    if (!large) x = margin() + mmd_text(place, margin(), BAR_Y, 0, MM_WHITE) + 8;
    if (era >= 0) mmd_text(T(era), ui_separator(x), BAR_Y, 0, mml.dim);
    time_and_gold();
    mmd_page(1);
    float gap = mmd.std ? 4 : 6, w = page_w(), h = (float)(ABOVE_FOOT - TOP);
    party(page_x(), mmd.std ? (w - 2 * gap) / 3 : (w - 96 - 3 * gap) / 3, gap, mmd.std ? h - 53 : h, w);
}
static uint32_t main_above_key(void) { return SDL_crc32((uint32_t)SDL_GetTicks() / 160, D, sizeof *D); } /* they walk */

/* Entry i's box, lit where it is chosen; at (x, y) its icon and name, k times their size. */
static void entry(int i, float ex, float y, float w, float h, float pad, int k) {
    int on = i == cur, off = entries[i] == MM_SAVE && !D->can_save;
    const uint32_t *t = title_text(entries[i]);
    if (on) mmd_lit(ex, y, w, h);
    else mmd_panel(ex, y, w, h);
    if (on && hit_ms && mmd.now - hit_ms < HIT_MS / 2) mmd_fill(ex + 1, y + 1, w - 2, h - 2, MM_WHITE);
    float a = mmd_alpha(off ? 0.45f : 1);
    mmd_art_scaled(MM_ENTRY + entries[i], 0, ex + pad, y + (h - (float)(16 * k)) / 2, (float)k);
    if (k > 1) mmd_text_big(t, ex + pad + 48, roundf(y + h / 2 - 2 * mmd_text_middle()), MM_WHITE);
    else mmd_text(t, ex + pad + 15 + (mmd.std ? 5 : 7), y + (h - 10) / 2, w - pad - 24, MM_WHITE);
    mmd_alpha(a);
}
static void main_foot(void) {
    int off = entries[cur] == MM_SAVE && !D->can_save;
    ui_foot_usual(off ? T(T_NO_SAVE) : ui_line(entries[cur]), off);
}
static void main_draw_entries(void) {
    ui_top(title_text(MM_MAIN));
    mmd_page(1);
    float w = page_w(), gap = 14, half = (w - gap) / 2, step = ((float)(mmd.touch ? FULL_H : 291) + 8) / 4;
    for (int i = 0; i < ENTRIES; i++) {
        float x = page_x() + (float)(i % 2) * (half + gap), y = (float)TOP + (float)(i / 2) * step, ew = i == 6 ? w : half;
        ui_touch(i, x - gap / 2, y - 4, ew + gap, step);
        entry(i, x, y, ew, step - 8, 18, 2);
    }
    mmd_cursor(page_x() + (float)(cur % 2) * (half + gap) - 14, (float)TOP + (float)(cur / 2) * step + (step - 20) / 2);
    main_foot();
}

static void main_draw(void) {
    if (display_both_shown()) {
        main_draw_entries();
        return;
    }
    int std = mmd.std;
    float x = ui_top(title_text(MM_MAIN));
    if (D->area >= 0) {
        x = ui_separator(x), x += mmd_text(mm_text(MMT_MAP, D->area), x, BAR_Y, 0, MM_WHITE) + 8;
        if (D->era >= 0) mmd_text(T(D->era), ui_separator(x), BAR_Y, 0, mml.dim);
    }
    if (mmd.touch) time_and_gold(); /* its entries take all of the page */
    mmd_page(1);
    float mx = page_x(), mw = std ? 87 : 103, step = mmd.touch ? ((float)FULL_H + 4) / ENTRIES : 32, eh = step - 4;
    for (int i = 0; i < ENTRIES; i++) {
        float y = (float)TOP + (float)i * step;
        ui_touch(i, mx - 10, y - 2, mw + 14, step);
        entry(i, mx + (i == cur ? 3 : 0), y, mw, eh, std ? 6 : 8, 1);
    }
    if (!mmd.touch) {
        float py = 289;
        mmd_panel(mx, py, mw, 38);
        mmd_text(T(T_TIME), mx + 7, py + 7, 0, mml.dim);
        mmd_text_right(time_text(), mx + mw - 7, py + 7, 0, MM_WHITE);
        float g = mmd_text_right(T(T_G), mx + mw - 7, py + 21, 0, MM_WHITE);
        mmd_number_right(D->gold, mx + mw - 11 - g, py + 21, MM_WHITE);
    }
    party(std ? 115 : mx + 115, std ? 114 : 122, std ? 4 : 6, mmd.touch ? (float)(FULL_H - (std ? 53 : 0)) : std ? 230 : 276, 350);
    mmd_cursor(mx - (mmd.touch ? 13 : 15), (float)TOP + (float)cur * step + (eh - 12) / 2);
    main_foot();
}

/* ---- the pages ---- */

static const Page main_page = {NULL, main_key, main_draw, NULL, main_touch, NULL, main_above, main_above_key};
static const Page *const pages[MM_PAGES] = {
    [MM_MAIN] = &main_page, [MM_EQUIPMENT] = &equipment_page, [MM_INVENTORY] = &inventory_page, [MM_TECHS] = &techs_page, [MM_PARTY] = &party_page,
    [MM_SAVE] = &save_page, [MM_LOAD] = &save_page, [MM_LOGOS] = &logos_page, [MM_TITLE] = &title_page, [MM_NEW] = &new_page,
    [MM_BESTIARY] = &bestiary_page, [MM_SETTINGS] = &settings_page, [MM_SHOP] = &shop_page, [MM_ARENA] = &arena_page, [MM_ARENA_SHOP] = &shop_page,
    [MM_EXTRAS] = &extras_page, [MM_THEATER] = &theater_page, [MM_ART_GALLERY] = &art_page, [MM_MUSIC_BOX] = &music_page, [MM_DOJO] = &dojo_page, [MM_ITEMS] = &items_page,
    [MM_ENDING_LOG] = &endings_page, [MM_ATLAS] = &atlas_page, [MM_NAME] = &name_page, [MM_CLEAR] = &clear_page,
};

/* The SNES style's; for what is not here the game's own DS screens are used (modern_menu.c). */
static const Page *const snes_pages[MM_PAGES] = {
    [MM_MAIN] = &snes_main_page, [MM_EQUIPMENT] = &snes_status_page, [MM_INVENTORY] = &snes_items_page, [MM_TECHS] = &snes_techs_page, [MM_CONFIG] = &snes_config_page,
    [MM_PARTY] = &snes_party_page, [MM_BESTIARY] = &snes_bestiary_page, [MM_SAVE] = &snes_save_page, [MM_LOAD] = &snes_save_page, [MM_SETTINGS] = &snes_settings_page,
};
static const Page *snes_page(int p) { return mm_snes() ? snes_pages[p] : NULL; }
const Page *ui_page_of(int p) {
    const Page *s = snes_page(p);
    return s ? s : pages[p] ? pages[p] : &main_page; /* MM_CONFIG, with the style changed since */
}
int mm_pages_snes_has(int number) { return (number < MM_PAGES && snes_pages[number]) || number == MM_TITLE || number == MM_LOGOS; } /* the title draws both styles */
int mm_pages_snes(void) { return snes_page(page) != NULL; }

void ui_close(int a, int b) { leaving = 1, leave_a = a, leave_b = b; }
/* To page p, or out (-1): back to the main menu, the title or the shop from a page it opened, else to the game. */
void ui_go(int p) {
    if (page == MM_SETTINGS && p != page) sysmenu_close();
    int home = D->number == MM_MAIN || D->number == MM_TITLE || D->number >= MM_SHOP, back = p < 0 && home && page != D->number;
    if (p < 0 && !back) {
        ui_close(0, 0);
        return;
    }
    static int above_settings; /* the SNES's Config, if they were opened from it */
    if (p == MM_SETTINGS) above_settings = page == MM_CONFIG;
    page = !back ? p : page == MM_SETTINGS && above_settings && mm_snes() ? MM_CONFIG : D->number, hits = 0, pull = fling = 0;
    mmd_cursor_jump();
    if (back) return; /* as it was left */
    if (ui_page_of(p)->open) ui_page_of(p)->open();
}

static void drag(int rows) { if (ui_page_of(page)->drag && !waiting && !leaving && !hit_ms && !mm_settings_grabs()) ui_page_of(page)->drag(rows); }

void mm_pages_new(void) { came_from = 0; }
void mm_pages_open(void) {
    D = mm_data();
    page = MM_MAIN, leaving = waiting = 0, hit_ms = flash_ms = shake_ms = 0;
    mm_result(NULL);
    mmd_cursor_jump();
    if (came_from) ui_go(came_from), came_from = 0;
    else if (D->number != MM_MAIN) ui_go(D->number);
    else if (ui_page_of(MM_MAIN)->open) ui_page_of(MM_MAIN)->open();
}

void mm_pages_settings(void) {
    D = mm_data();
    page = MM_SETTINGS, leaving = waiting = 0, hit_ms = flash_ms = shake_ms = 0;
    mmd_cursor_jump();
    settings_page.open();
}

void mm_pages_frame(uint32_t pressed, uint32_t keys) {
    D = mm_data(), held = keys;
    pressed = as_assigned(pressed);
    int tap = tapped;
    tapped = -1;
    if (tap >= 0 && mm_settings_grabs()) { /* a tap elsewhere ends the typing, and hides the keyboard */
        sysmenu_stop_typing();
        return;
    }
    if (tap >= 0 && tap & UI_KEYS) pressed |= (uint32_t)(tap & 0xffff), tap = -1;
    if (mm_settings_asks(pressed)) {
        if (tap == UI_YES || tap == UI_NO) sysmenu_answer(tap == UI_YES);
        return;
    }
    if (waiting) {
        int ok;
        if (!mm_result(&ok)) return;
        waiting = 0, D = mm_data();
        if (ui_page_of(page)->done) ui_page_of(page)->done(ok);
    }
    if (leaving) {
        if (mm_request((MmReq){MM_REQ_CLOSE, leave_a, leave_b, 0})) leaving = 0;
        return;
    }
    if (mm_is_open() && sysmenu_is_open() != (page == MM_SETTINGS)) { /* F1, or closed by what was chosen there */
        ui_go(sysmenu_is_open() ? MM_SETTINGS : -1);
        return;
    }
    if (hit_ms) {
        if ((uint32_t)SDL_GetTicks() - hit_ms < HIT_MS) return;
        hit_ms = 0;
        ui_go(next_page);
        return;
    }
    if (tap >= 0 && ui_page_of(page)->touch) pressed |= ui_page_of(page)->touch(tap, tapped_at);
    if (pressed) pull = fling = 0, ui_page_of(page)->key(pressed);
}

int mm_pages_above(uint32_t *key) {
    D = mm_data();
    if (!display_both_shown() || !ui_page_of(page)->above) return 0;
    uint32_t of_page = ui_page_of(page)->above_key();
    *key = SDL_crc32((uint32_t)page, &of_page, sizeof of_page);
    return 1;
}
static SDL_FPoint toggle; /* from here to the corner it is touched, wider than the button; 0 to 1 */
void mm_pages_toggle(void) {
    const uint32_t *t = mm_words(ui_text("Toggle"));
    float tw = mmd_text_width(t), w = tw + 14, h = 15, x = mmd.w - margin() - w, y = mmd.h - (float)(FOOT_H + 14) / 2;
    if (mmd.snes) w = SDL_ceilf(w / 8) * 8, h = 16, x = SDL_floorf(mmd.w - margin() - w), y = SDL_floorf(y), mmd_snes_window((int)x, (int)y, (int)w, (int)h, 0, (int)h, 0);
    else mmd_box(x, y, w, h, mml.lit, mml.edge);
    mmd_text(t, x + (w - tw) / 2, y + 3, 0, MM_WHITE);
    toggle = (SDL_FPoint){(x - 20) / mmd.w, (y - 24) / mmd.h};
}
void mm_pages_toggle_finger(int down, float x, float y) {
    static int was, from, over;
    int in = x >= toggle.x && x < 1 && y >= toggle.y && y < 1;
    if (down && !was) from = in;
    if (down) over = in; /* let go, there is no finger to ask where */
    else if (was && from && over) tapped = UI_KEYS | KEY_Y;
    was = down;
}
int mm_pages_black(void) { return page == MM_LOGOS || page == MM_TITLE; }
void mm_pages_above_finger(int down, int fresh) {
    static int was, held_over; /* a press begun before the menu opened (the tap that skipped the cutscene) is not its */
    held_over = down && (fresh || held_over);
    if (held_over) down = 0;
    if (was && !down && (page == MM_LOGOS || (page == MM_TITLE && title_waits()))) tapped = UI_KEYS | KEY_A;
    was = down;
}
void mm_pages_above_draw(const MmData *d) { D = d, ui_page_of(page)->above(); }
void mm_pages_snes_name(const uint32_t *t) { mmd_snes_window(48, 96, 160, 32, 0, 32, 0), mmd_text(t, 128 - SDL_min(mmd_text_width(t), 144) / 2, 107, 144, MM_WHITE); }

const uint32_t *mm_pages_name(void) {
    switch (page) {
    case MM_LOGOS: return NULL;
    case MM_TITLE: case MM_NEW: return mm_words("Chrono Trigger");
    case MM_LOAD: return ui_entry_name(mm_data()->mode);
    case MM_SETTINGS: return mm_words(ui_text("System Settings"));
    case MM_CONFIG: return title_text(MM_SETTINGS);
    case MM_SHOP: case MM_ARENA_SHOP: return mm_words(ui_text("Shop"));
    case MM_EXTRAS: case MM_THEATER: case MM_ART_GALLERY: case MM_MUSIC_BOX: case MM_DOJO: case MM_ITEMS: case MM_ENDING_LOG: case MM_ATLAS: return mm_extras_name(page);
    case MM_ARENA: return mm_text(MMT_ARENA, 0x15);
    case MM_NAME: return mm_words(ui_text("Name"));
    case MM_CLEAR: return mm_text(MMT_START, 0x5d);
    default: return title_text(page);
    }
}

void mm_pages_draw(const MmData *d) {
    D = d;
    if (mm_pages_snes()) hits = 0, mmd_snes_stage();
    else if (mm_pages_black()) hits = 0, mmd_fill(0, 0, mmd.w, mmd.h, 0);
    else ui_page(page == MM_CLEAR ? UI_BARE : UI_PAGE);
    ui_page_of(page)->draw();
    mm_settings_question();
}
