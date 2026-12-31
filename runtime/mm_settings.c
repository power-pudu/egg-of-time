/* The modern menus' Settings: System Settings (system_menu.c) with the categories at the left and the chosen one's rows
 * at the right, and before them the game's own settings. Inside the game's menu it is a page like the others; opened
 * from the title, the pause or with F1 it is drawn alone, over the whole window. */
#include "display.h"
#include "mm_snes.h"

#include <string.h>

#include "controls.h"
#include "single_screen.h"
#include "system_menu.h"
#include "ui_buttons.h"
#include "ui_text.h"

enum { CAT_GAME = -1 };                       /* the others: SM_SEC_* */
enum { G_BUTTON = MM_CFG_COUNT, G_SHORTCUTS = G_BUTTON + 4, G_HEAD }; /* the Game rows after the settings: ids */
#define LIST_H (mmd.snes ? SNES_LIST_H : FULL_H - 2)
enum { SNES_LIST_H = 120 };
enum { ROWS = 512, HEAD_H = 18, TALL_H = 30, BADGE_H = 34, PAGE = 6 };

typedef struct Line { /* a row as drawn */
    int kind;          /* SM_ROW_*, K_* */
    const uint32_t *title;
    int count, current;
} Line;
enum { K_KEYS = 100, K_DESIGN };

static int cat, inside, at, top, cell;
static int ids[ROWS], n;
static unsigned present; /* the sections with rows */
static int keys_were = -1; /* the buttons' order when the cursor came to their row */

/* ---- the game's settings ---- */

static const uint8_t KEY_CODE[] = {0x80, 0x08, 0x40, 0x04}; /* A, B, X, Y as the game stores them */
static const uint8_t KEY_AT[] = {4, 6, 5, 8};               /* Accept, Cancel, Main Menu, Warp */

/* Which button each action has, two bits each. */
static int keys_now(void) {
    int v = 0;
    for (int a = 0; a < 4; a++)
        for (int k = 0; k < 4; k++) if (D->config[KEY_AT[a]] == KEY_CODE[k]) v |= k << 2 * a;
    return v;
}
static int game_value(int id) {
    const uint8_t *c = D->config;
    switch (id) {
    case MM_CFG_MODE: return c[2] >> 7;
    case MM_CFG_BATTLE: return c[0] >> 6 & 1;
    case MM_CFG_SPEED: return c[0] & 7;
    case MM_CFG_MESSAGES: return c[1] >> 3 & 7;
    case MM_CFG_MEMORY: return c[2] & 3;
    case MM_CFG_BARS: return c[2] >> 2 & 1;
    case MM_CFG_MOVEMENT: return SDL_min(c[2] >> 5 & 3, 1);
    case MM_CFG_MENU_MEMORY: return c[0] >> 5 & 1;
    case MM_CFG_MOVIES: return SDL_min(c[2] >> 3 & 3, 1);
    case MM_CFG_DESIGN: return c[1] & 7;
    default: return id >= G_BUTTON && id < G_BUTTON + 4 ? keys_now() >> 2 * (id - G_BUTTON) & 3 : 0;
    }
}

/* Its names and lines are the game's (menu.msg); its values are pictures there, so they are ours. */
static const struct { uint8_t title, line, count; const char *value[4]; } GAME[] = {
    [MM_CFG_MODE] = {85, 153, 2, {"DS", "Classic"}},
    [MM_CFG_BATTLE] = {86, 154, 2, {"Active", "Wait"}},
    [MM_CFG_SPEED] = {87, 155, 8, {0}},
    [MM_CFG_MESSAGES] = {88, 156, 8, {0}},
    [MM_CFG_MEMORY] = {89, 157, 4, {"Full", "Actions", "Commands", "Off"}},
    [MM_CFG_BARS] = {90, 158, 2, {"On", "Off"}},
    [MM_CFG_MOVEMENT] = {108, 162, 2, {"Walk", "Run"}},
    [MM_CFG_MENU_MEMORY] = {97, 164, 2, {"On", "Off"}},
    [MM_CFG_MOVIES] = {94, 165, 2, {"On", "Off"}},
    [MM_CFG_DESIGN] = {93, 166, 8, {0}},
    [G_BUTTON] = {103, 161, 4, {0}}, {104, 161, 4, {0}}, {105, 161, 4, {0}}, {106, 161, 4, {0}},
    [G_SHORTCUTS] = {95, 163, 0, {0}},
};
static const char *game_label(int id, int v) {
    static const char *const speed[] = {"Fastest", "Very Fast", "Fast", "Moderate", "Normal", "Slow", "Very Slow", "Slowest"};
    static char s[64];
    if (id != MM_CFG_SPEED && id != MM_CFG_MESSAGES) return ui_text(GAME[id].value[v]);
    SDL_snprintf(s, sizeof s, "%d (%s)", v + 1, ui_text(speed[v]));
    return s;
}

/* The game's in three groups; those of its two screens only where both show. */
static int game_rows(int *out) {
    static const int8_t all[] = {G_HEAD, MM_CFG_MODE, MM_CFG_BATTLE, MM_CFG_SPEED, MM_CFG_MESSAGES, MM_CFG_MEMORY, MM_CFG_BARS,
                                 G_HEAD + 1, MM_CFG_MOVEMENT, MM_CFG_MENU_MEMORY, G_BUTTON, G_BUTTON + 1, G_BUTTON + 2, G_BUTTON + 3, G_SHORTCUTS,
                                 G_HEAD + 2, MM_CFG_MOVIES, MM_CFG_DESIGN};
    int k = 0, two = !ss_main_alone();
    for (size_t i = 0; i < SDL_arraysize(all); i++) {
        if (!two && ((all[i] == MM_CFG_MODE && (ss_classic_only() || mm_modern())) || all[i] == MM_CFG_BARS || all[i] == G_SHORTCUTS)) continue;
        if (all[i] == G_SHORTCUTS && !mm_is_open()) continue; /* the game's own page */
        out[k++] = all[i];
    }
    return k;
}
static int groups(void) { return cat == CAT_GAME && !mmd.snes && !mmd.std && !mmd.touch && ss_main_alone(); } /* three panels, not a list */

/* A button given to another action: the two change places, counted from how they were when the cursor came to the row. */
static int keys_with(int action, int key) {
    int v = keys_were < 0 ? keys_now() : keys_were, had = v >> 2 * action & 3;
    for (int a = 0; a < 4; a++) if ((v >> 2 * a & 3) == key) v = (v & ~(3 << 2 * a)) | had << 2 * a;
    return (v & ~(3 << 2 * action)) | key << 2 * action;
}

int ui_config(int id) { return game_value(id); }
const char *ui_config_label(int id, int v) { return game_label(id, v); }
const uint32_t *ui_config_title(int id) { return T(GAME[id].title); }
int ui_config_button(int action) { return keys_now() >> 2 * action & 3; }
void ui_config_give(int action, int button) {
    if (keys_were < 0) keys_were = keys_now();
    mm_config(MM_CFG_BUTTONS, keys_with(action, button));
}
void ui_config_row(void) { keys_were = -1; }

/* ---- the rows ---- */

static int game_there(void) { return mm_is_open() ? D->number < MM_LOAD || (D->number >= MM_SHOP && D->number != MM_EXTRAS) : ss_in_play(); }
static int listed(int c) { return c == CAT_GAME ? game_there() : present >> c & 1; }

static void gather(void) {
    if (cat == CAT_GAME) {
        n = game_rows(ids);
        return;
    }
    static int all[ROWS];
    int k = sysmenu_rows(all, ROWS), settings = sysmenu_page() == SM_PAGE_SETTINGS;
    if (settings) present = 0;
    n = 0;
    for (int i = 0; i < k; i++) {
        int sec = sysmenu_section_of(all[i]);
        if (settings) present |= 1u << sec;
        if (sec == cat) ids[n++] = all[i];
    }
}

static Line line_of(int i) {
    int id = ids[i];
    if (cat == CAT_GAME) {
        if (id >= G_HEAD) return (Line){SM_ROW_HEADING, id == G_HEAD ? mm_words(ui_text("Battle")) : T(114 + id - G_HEAD), 0, 0};
        int kind = id == MM_CFG_DESIGN ? K_DESIGN : id == G_SHORTCUTS ? SM_ROW_ACTION : id >= G_BUTTON ? K_KEYS : SM_ROW_CHOICE;
        return (Line){kind, T(GAME[id].title), GAME[id].count, game_value(id)};
    }
    SmRow r = sysmenu_row(id, 512);
    return (Line){r.kind, mm_words(r.title), r.count, r.current};
}
static int heading(int i) { return line_of(i).kind == SM_ROW_HEADING; }
static float height(int kind, int first) {
    return kind == SM_ROW_HEADING ? first ? HEAD_H : HEAD_H + 1 : kind == K_DESIGN ? TALL_H : kind == SM_ROW_ACHIEVEMENT ? BADGE_H : ROW_H;
}

static void cursor_there(void) { /* the menu's own cursor on the row, so its line and its keys are the row's */
    if (cat != CAT_GAME && n) sysmenu_press(ids[at] | (cell && sysmenu_page() == SM_PAGE_CONTROLS ? 0x100 : 0), 0);
}
static void to_row(int i) {
    at = i, keys_were = -1;
    cursor_there();
}
static int step(int from, int by) {
    for (int k = 0; k < n; k++) {
        from = (from + by + n) % n;
        if (!heading(from)) break;
    }
    return from;
}

static void show(int c) {
    static const uint8_t page_of[SM_SEC_COUNT] = {[SM_SEC_STEAM] = SM_PAGE_STEAM, [SM_SEC_CHEATS] = SM_PAGE_CHEATS, [SM_SEC_CONTROLS] = SM_PAGE_CONTROLS,
                                                  [SM_SEC_ACHIEVEMENTS] = SM_PAGE_ACHIEVEMENTS};
    cat = c, top = at = cell = 0;
    sysmenu_go(c == CAT_GAME ? SM_PAGE_SETTINGS : page_of[c]);
    gather();
    if (n) to_row(step(n - 1, 1));
}
static void category(int by) {
    int c = cat;
    do c = (c + 1 + by + SM_SEC_COUNT + 1) % (SM_SEC_COUNT + 1) - 1;
    while (!listed(c) && c != cat);
    show(c), rt_menu_cursor_sound();
}

static void settings_open(void) {
    int styled = sysmenu_is_open() && sysmenu_page() == SM_PAGE_SETTINGS && sysmenu_row(SET_UI_STYLE, 8).lit; /* changed in the DS's */
    if (!sysmenu_is_open()) sysmenu_open();
    inside = 0, cat = SM_SEC_GAME;
    gather(); /* which there are */
    if (styled) {
        show(sysmenu_section_of(SET_UI_STYLE)), inside = 1;
        for (int i = 0; i < n; i++) if (ids[i] == SET_UI_STYLE) to_row(i);
        return;
    }
    show(game_there() && !mm_snes() ? CAT_GAME : SM_SEC_GAME); /* the SNES style's menu has the game's on a page before this one */
}

static void leave(void) {
    if (mm_is_open()) ui_leave();
    else sysmenu_f1();
}

/* ---- keys ---- */

int mm_settings_asks(uint32_t k) {
    const char *q[3];
    int yes, id = 0;
    if (!sysmenu_question(q, 3, &yes)) return 0;
    if (cat != CAT_GAME && n && !sysmenu_asking_load()) id = ids[at];
    k &= KEY_A | KEY_B | KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT;
    if (k) sysmenu_press(id, k);
    return 1;
}
int mm_settings_grabs(void) { return sysmenu_typing() || controls_capturing(); }

/* UI Style goes around, as it does in the DS's. */
static int around(int i) { return cat != CAT_GAME && ids[i] == SET_UI_STYLE; }
static void change(int to) {
    int id = ids[at];
    Line l = line_of(at);
    if (around(at)) to = (to + l.count) % l.count;
    if (to < 0 || to >= l.count || to == l.current) return;
    if (cat != CAT_GAME) {
        sysmenu_pick(id, to);
        return;
    }
    if (l.kind == K_KEYS && keys_were < 0) keys_were = keys_now();
    if (l.kind == K_KEYS ? mm_config(MM_CFG_BUTTONS, keys_with(id - G_BUTTON, to)) : mm_config(id, to)) rt_menu_cursor_sound();
}

static void settings_key(uint32_t k) {
    gather();
    at = SDL_clamp(at, 0, SDL_max(n - 1, 0));
    if (has(k, KEY_L | KEY_R)) category(has(k, KEY_R) ? 1 : -1);
    else if (has(k, KEY_SELECT)) leave();
    else if (has(k, KEY_Y) && display_both_shown()) {
        display_setting_set(SET_MENU_SCREEN, !display_setting_get(SET_MENU_SCREEN));
        mmd_cursor_jump(), rt_menu_cursor_sound();
    }
    else if (!inside) {
        if (has(k, KEY_B | KEY_X)) leave();
        else if (has(k, mm_snes() ? KEY_LEFT | KEY_RIGHT : KEY_UP | KEY_DOWN)) category(has(k, KEY_DOWN | KEY_RIGHT) ? 1 : -1);
        else if (has(k, KEY_A | KEY_RIGHT | KEY_DOWN) && n) inside = 1, rt_menu_cursor_sound();
    } else if (has(k, KEY_B)) inside = 0, keys_were = -1, rt_menu_cursor_sound();
    else if (!n) return;
    else if (has(k, KEY_UP | KEY_DOWN)) to_row(step(at, has(k, KEY_DOWN) ? 1 : -1)), rt_menu_cursor_sound();
    else if (has(k, KEY_LEFT | KEY_RIGHT | KEY_A)) {
        Line l = line_of(at);
        int by = has(k, KEY_LEFT) ? -1 : 1, a = has(k, KEY_A);
        switch (l.kind) {
        case SM_ROW_SWITCH: /* On is drawn first */
            if (a || by == (l.current ? 1 : -1)) change(!l.current);
            break;
        case SM_ROW_CHOICE: case K_KEYS: case K_DESIGN: change(a ? (l.current + 1) % l.count : l.current + by); break;
        case SM_ROW_SLIDER: if (!a) change(l.current + by); break;
        case SM_ROW_BINDING:
            if (a) sysmenu_press(ids[at] | (cell ? 0x100 : 0), KEY_A);
            else cell = !cell, cursor_there(), rt_menu_cursor_sound();
            break;
        case SM_ROW_ACHIEVEMENT:
            if (a) break;
            for (int i = 0; i < PAGE && at + by >= 0 && at + by < n; i++) at += by;
            if (heading(at)) at = step(at, 1);
            cursor_there(), rt_menu_cursor_sound();
            break;
        default:
            if (!a) break;
            if (cat == CAT_GAME) ui_old_page(MM_SETTINGS);
            else sysmenu_press(ids[at], KEY_A);
        }
    }
}

/* Touch: ui_touch's id tells what of row i it is, and which value or half. */
enum { ON_CATEGORY = 1, ON_ROW, ON_VALUE, ON_HALF, ON_SLIDER, ON_CELL };
#define PART(what, v, i) ((what) << 20 | (v) << 12 | (i))
static uint32_t settings_touch(int id, float across) {
    int what = id >> 20 & 15, v = id >> 12 & 255, i = id & 4095;
    if (what == ON_CATEGORY) {
        inside = 0, show(v - 1), rt_menu_cursor_sound();
        return 0;
    }
    gather();
    if (i >= n) return 0;
    Line l = line_of(i);
    if (!inside || i != at) {
        inside = 1, cell = what == ON_CELL ? v : cell, to_row(i);
        if (what != ON_SLIDER) rt_menu_cursor_sound();
    }
    if (what == ON_VALUE) change(v);
    if (what == ON_HALF) change(l.current + (v ? 1 : -1));
    if (what == ON_SLIDER) change((int)(across * (float)(l.count - 1) + 0.5f));
    if (what == ON_CELL) cell = v, cursor_there();
    return what == ON_CELL || l.kind == SM_ROW_ACTION || l.kind == SM_ROW_FIELD ? KEY_A : 0;
}
static void settings_drag(int rows) {
    gather();
    int last = n;
    for (float h = 0; last > 0 && (h += height(line_of(last - 1).kind, 0)) <= LIST_H;) last--;
    if (groups() || !last) return;
    top = SDL_clamp(top + rows, 0, last);
    int i = SDL_clamp(top, 0, n - 1);
    while (i < n - 1 && heading(i)) i++;
    inside = 1;
    if (i != at) to_row(i);
}

/* ---- drawing ---- */

/* Words with buttons in them ("{A} change."): the buttons as keys. */
static float say(const char *s, float x, float y, float w) {
    float x0 = x;
    char part[256];
    while (*s) {
        int len = 0;
        const UiButtonFace *f = ui_button_token(s, &len);
        if (f) {
            const char *label = ui_key_label(f->label);
            float kw = SDL_max(mmd_text_width(mm_words(label)) + 8, 14);
            mmd_key(x, y - 1.5f, kw, label, f->shape == UI_BTN_ROUND), x += kw + 1, s += len;
            continue;
        }
        size_t m = 1;
        while (s[m] && s[m] != '{') m++;
        SDL_strlcpy(part, s, SDL_min(m + 1, sizeof part));
        x += mmd_text(mm_words(part), x, y, w > 0 ? SDL_max(x0 + w - x, 1) : 0, MM_WHITE), s += m;
    }
    return x - x0;
}

/* The bar below's line, in two when it is too long for one. */
static void foot_line(const char *s, float right) {
    float x = mmd.snes ? 24 : mmd.ox + (mmd.std ? 16 : mmd.touch ? 14 : 20), w = right - x, y = mmd.snes ? 187 : mmd.h - FOOT_H + (mmd.touch ? 11 : 7);
    char a[256];
    SDL_strlcpy(a, s, sizeof a);
    if (mmd_text_width(mm_words(a)) <= w || a[0] == '{') {
        say(a, x, y, w);
        return;
    }
    char *cut = a + SDL_strlen(a);
    do {
        *cut = 0, cut = SDL_strrchr(a, ' ');
        if (cut) *cut = 0;
    } while (cut && mmd_text_width(mm_words(a)) > w);
    say(a, x, y - 5, w), say(s + SDL_strlen(a) + (cut != NULL), x, y + 5.5f, w);
}

static void pill(const uint32_t *t, float x, float y, float w, int on) {
    float tx = x + (w - SDL_min(mmd_text_width(t), w - 4)) / 2, more = mmd.touch ? 3 : 0;
    if (on) mmd_fill(x, y - more, w, 14 + 2 * more, MM_WHITE), mmd_text_flat(t, tx, y + 2, MM_KEY_INK);
    else mmd_text(t, tx, y + 2, w - 4, mml.dim);
}
static void round_shape(float x, float y, float w, float h, uint32_t c) { mmd_fill(x + 2, y, w - 4, h, c), mmd_fill(x + 1, y + 1, w - 2, h - 2, c), mmd_fill(x, y + 2, w, h - 4, c); }

/* A binding's key or pad button, in a cell w wide. */
static void bound(const char *s, float x, float y, float w) {
    int len;
    const UiButtonFace *f = ui_button_token(s, &len);
    static const char *const symbol[] = {"", "X", "O", "", ""};
    if (!strcmp(s, "-")) {
        mmd_text(mm_words(s), x + w / 2 - 2, y + 2, 0, mml.dim);
        return;
    }
    const char *label = f ? f->symbol ? symbol[f->symbol] : f->label : s;
    float kw = f && f->shape == UI_BTN_ROUND ? 13 : SDL_min(SDL_max(mmd_text_width(mm_words(label)) + 7, 13), w - 2), kx = x + (w - kw) / 2;
    mmd_key(kx, y + 1, kw, label, f && f->shape == UI_BTN_ROUND);
    if (f && f->symbol == UI_SYM_SQUARE) mmd_box(kx + 3, y + 4, 7, 7, MM_WHITE, MM_KEY_INK);
    if (f && f->symbol == UI_SYM_TRIANGLE) mmd_triangle(kx + 3.5f, y + 5, 1, MM_KEY_INK);
}

/* A row's value, ending at r, in a row at y; m: how wide a value between arrows may be. Returns its left end. */
static float value(int i, const Line *l, float r, float y, float m, int on) {
    int id = ids[i], game = cat == CAT_GAME;
    float gap = mmd.std ? 3 : 4, my = y + (height(l->kind, 0) - 14) / 2;
    uint32_t ground = on ? mml.lit : mml.panel;
    #define LABEL(V) (game ? game_label(id, V) : sysmenu_choice_label(id, V))
    switch (l->kind) {
    case K_KEYS:
        for (int k = 3; k >= 0; k--) {
            char s[2] = {"ABXY"[k], 0};
            const uint32_t *t = mm_words(s);
            float x = r -= 14;
            ui_touch(PART(ON_VALUE, k, i), x - gap / 2, y, 14 + gap, ROW_H);
            if (k == l->current) round_shape(x, my, 14, 14, MM_WHITE), mmd_text_flat(t, x + (14 - mmd_text_width(t)) / 2 + 0.5f, my + 2, MM_KEY_INK);
            else round_shape(x, my, 14, 14, mml.dim), round_shape(x + 1, my + 1, 12, 12, ground), mmd_text(t, x + (14 - mmd_text_width(t)) / 2 + 0.5f, my + 2, 0, mml.dim);
            r -= k ? gap : 0;
        }
        return r;
    case K_DESIGN: {
        float w = mmd.snes ? 13 : mmd.std ? 26 : 45;
        for (int k = 7; k >= 0; k--) {
            uint32_t edge, lit, fill = mmd_design(k, &edge, &lit);
            char s[2] = {(char)('1' + k), 0};
            r -= w;
            ui_touch(PART(ON_VALUE, k, i), r - gap / 2, y, w + gap, TALL_H);
            if (k == l->current) mmd_fill(r - 2, my - 4, w + 4, 22, MM_WHITE), mmd_fill(r - 1, my - 3, w + 2, 20, 0);
            mmd_box(r, my - 2, w, 18, fill, edge);
            const uint32_t *t = mm_words(s);
            mmd_text(t, r + (w - mmd_text_width(t)) / 2, my + 2, 0, MM_WHITE);
            r -= k ? gap : 0;
        }
        return r;
    }
    case SM_ROW_SWITCH: case SM_ROW_CHOICE:
        if (l->count < 3) {
            for (int k = l->count - 1; k >= 0; k--) {
                int v = l->kind == SM_ROW_SWITCH ? 1 - k : k;
                const uint32_t *t = mm_words(LABEL(v));
                float w = SDL_max(mmd_text_width(t) + 10, mmd.touch ? 48 : 37);
                ui_touch(PART(ON_VALUE, v, i), r - w - gap / 2, y, w + gap, ROW_H);
                r -= w, pill(t, r, my, w, v == l->current), r -= k ? gap : 0;
            }
            return r;
        } else {
            const uint32_t *t = mm_words(LABEL(l->current));
            float w = SDL_min(mmd_text_width(t), m), x = r - 7 - gap - m, dots = l->count < 13 ? 6 * (float)l->count - 2 : 0;
            for (int k = 0; k < 2; k++) ui_touch(PART(ON_HALF, k, i), x - gap - 12 + (float)k * (m / 2 + gap + 12), y, m / 2 + gap + 12, ROW_H);
            if (on || mmd.touch) {
                float a = mmd_alpha(l->current == l->count - 1 && !around(i) ? 0.25f : 1);
                mmd_arrow(r - 5, my + 3, 1, MM_WHITE), mmd_alpha(l->current || around(i) ? 1 : 0.25f);
                mmd_arrow(x - gap - 6, my + 3, 0, MM_WHITE), mmd_alpha(a);
            }
            mmd_text(t, x + (m - w) / 2, my + (dots > 0 ? 0 : 2), m, MM_WHITE);
            for (int k = 0; dots > 0 && k < l->count; k++) mmd_fill(x + (m - dots) / 2 + 6 * (float)k, my + 12, 4, 2, k == l->current ? MM_WHITE : mml.edge);
            return x - gap - 7;
        }
    case SM_ROW_SLIDER: {
        char s[8];
        SDL_snprintf(s, sizeof s, "%d%%", l->current * 100 / SDL_max(l->count - 1, 1));
        mmd_text_right(mm_words(s), r, my + 2, 0, MM_WHITE);
        float w = mmd.snes ? 60 : mmd.std ? 85 : 99, x = r - 26 - gap - 7 - gap - w;
        ui_touch(UI_LIVE | PART(ON_SLIDER, 0, i), x, y, w, ROW_H);
        if (on || mmd.touch) {
            float a = mmd_alpha(l->current == l->count - 1 ? 0.25f : 1);
            mmd_arrow(x + w + gap + 1, my + 3, 1, MM_WHITE), mmd_alpha(l->current ? 1 : 0.25f);
            mmd_arrow(x - gap - 6, my + 3, 0, MM_WHITE), mmd_alpha(a);
        }
        mmd_bar(x, my + 5, w, 4, l->current, l->count - 1, 0, MM_WHITE);
        return x - gap - 7;
    }
    case SM_ROW_ACTION: {
        const char *v = game ? "" : sysmenu_row(id, 512).value;
        mmd_arrow(r - 5, my + 3, 1, on ? MM_WHITE : mml.dim);
        r -= 7 + gap;
        return *v && *v != '{' ? r - mmd_text_right(mm_words(v), r, my + 2, mmd.snes ? 90 : 140, mml.dim) : r; /* "{A} change" and the like: the arrow says it */
    }
    case SM_ROW_FIELD: {
        const char *v = sysmenu_row(id, 512).value;
        float fw = mmd.snes ? 100 : 140, x = r - fw;
        mmd_box(x, my - 0.5f, fw, 15, mml.side, on && l->current ? MM_WHITE : mml.edge);
        if (*v == '{') return x;
        while (*v && mmd_text_width(mm_words(v)) > fw - 8) do v++; while ((*v & 0xC0) == 0x80); /* its end, being typed */
        mmd_text(mm_words(v), x + 4, my + 2, 0, MM_WHITE);
        return x;
    }
    case SM_ROW_BINDING: {
        float w = mmd.snes ? 52 : 71;
        for (int k = 1; k >= 0; k--) {
            SmRow row = sysmenu_row(id, 512); /* its texts last until the next one */
            const char *s = k ? row.value2 : row.value;
            r -= w;
            ui_touch(PART(ON_CELL, k, i), r, y, w + gap, ROW_H);
            if (on && k == cell) mmd_box(r, my - 0.5f, w, 15, ground, MM_WHITE);
            if (on && k == cell && controls_capturing()) mmd_text(mm_words(s), r + (w - SDL_min(mmd_text_width(mm_words(s)), w - 4)) / 2, my + 2, w - 4, MM_WHITE);
            else bound(s, r, my - 0.5f, w);
            r -= k ? gap : 0;
        }
        return r;
    }
    }
    return r;
    #undef LABEL
}

static void achievement(int i, float x, float y, float w) {
    SmRow r = sysmenu_row(ids[i], 512);
    char title[160];
    SDL_strlcpy(title, r.title, sizeof title); /* cut at the next call */
    mmd_fill(x + 7, y + 2.5f, 29, 29, mml.side);
    if (r.badge) mmd_badge(r.badge, 29, r.grey, x + 7, y + 2.5f);
    float p = mmd_text_right(mm_words(r.value), x + w - 7, y + 12, 0, r.unlocked ? MM_WHITE : mml.dim);
    x += 42, w -= 42 + 7 + p + 6;
    mmd_text(mm_words(title), x, y + 6, w, r.unlocked ? MM_WHITE : mml.dim);
    mmd_text(mm_words(r.value2), x, y + 18, w, mml.dim);
}

/* Row i at y; its height. */
static float row(int i, float x, float y, float w, float m, int first, float *hand) {
    Line l = line_of(i);
    float h = height(l.kind, first);
    if (l.kind == SM_ROW_HEADING) {
        if (!first) mmd_fill(x, y, w, 1, mml.edge), y++;
        mmd_text(l.title, x + 7, y + 4, w - 14, mml.dim), mmd_fill(x, y + HEAD_H - 1, w, 1, mml.edge);
        return h;
    }
    int on = inside && i == at;
    ui_touch(PART(ON_ROW, 0, i), x, y, w, h);
    if (on) mmd_lit(x, y, w, h), *hand = y + (h - 12) / 2;
    if (l.kind == SM_ROW_ACHIEVEMENT) achievement(i, x, y, w);
    else {
        float left = value(i, &l, x + w - (mmd.std ? 5 : 6), y, m, on);
        mmd_text(line_of(i).title, x + 7, y + (h - 10) / 2, left - x - 13, MM_WHITE); /* asked again: the value's words took its place */
    }
    return h;
}

/* The first row shown: the cursor's in view, and the heading over the first ones. */
static void scroll(void) {
    top = inside ? SDL_min(top, at) : 0;
    while (inside && top > 0 && heading(top - 1)) top--;
    float h = 0;
    int i = SDL_min(at, n - 1);
    for (; inside && i >= top; i--)
        if ((h += height(line_of(i).kind, i == top)) > LIST_H) break;
    if (inside) top = SDL_max(top, i + 1);
}

static const char *description(void) {
    if (cat == CAT_GAME) return NULL;
    return sysmenu_row(ids[at], 512).description;
}

static void settings_draw(void) {
    int std = mmd.std;
    gather();
    at = SDL_clamp(at, 0, SDL_max(n - 1, 0));
    if (cat == SM_SEC_ACHIEVEMENTS) /* typing the name ends on the password, logging in on other rows */
        for (int i = 0; i < SDL_min(n, 6); i++) if (sysmenu_row(ids[i], 8).lit && !heading(i)) at = i;
    float tx = ui_separator(ui_top(title_text(MM_SETTINGS)));
    #define NAME(C) ((C) == CAT_GAME ? mm_words(ui_text("Game")) : mm_words(sysmenu_section_title(C)))
    mmd_text(NAME(cat), tx, BAR_Y, 0, MM_WHITE);
    float kx = mmd.w - mmd.ox - (std ? 16 : 20) - 16;
    ui_lr(kx, 0), ui_lr(kx - 20, 1);

    mmd_page(1);
    float x = page_x(), cw = std ? 85 : 103, hand_x = x, hand = 0, y = TOP + 1;
    int cats = 0;
    for (int c = CAT_GAME; c < SM_SEC_COUNT; c++) cats += listed(c) != 0;
    float step = SDL_min((float)(FULL_H - 2) / (float)cats, (float)ROW_H), ty = (step - 11) / 2;
    mmd_panel(x, TOP, cw, 2 + step * (float)cats);
    for (int c = CAT_GAME; c < SM_SEC_COUNT; c++) {
        if (!listed(c)) continue;
        ui_touch(PART(ON_CATEGORY, c + 1, 0), x, y, cw, step);
        if (c == cat && inside) mmd_fill(x + 1, y, cw - 2, step, mml.lit);
        else if (c == cat) mmd_lit(x + 1, y, cw - 2, step), hand = y + ty - 1;
        mmd_text(NAME(c), x + (std ? 5 : 7), y + ty, cw - (std ? 10 : 14), MM_WHITE);
        y += step;
    }
    #undef NAME
    float lx = x + cw + page_gap(), lw = x + page_w() - lx;
    if (groups()) {
        float gw = (lw - 12) / 2, below = 0;
        for (int i = 0, g = 0; i < n; g++) {
            int end = i + 1;
            float h = height(SM_ROW_HEADING, 1);
            while (end < n && ids[end] < G_HEAD) h += height(line_of(end).kind, 0), end++;
            float gx = g == 1 ? lx + gw + 12 : lx, gy = g == 2 ? TOP + below + 4 : TOP, w = g == 2 ? lw : gw, ry = gy + 1;
            mmd_panel(gx, gy, w, h + 2);
            if (g < 2) below = SDL_max(below, h + 2);
            for (int first = i; i < end; i++) {
                float was = hand;
                ry += row(i, gx + 1, ry, w - 2, 79, i == first, &hand);
                if (hand != was) hand_x = gx;
            }
        }
    } else if (n) {
        scroll();
        float h = 0;
        int end = top;
        for (; end < n; end++) {
            float r = height(line_of(end).kind, end == top);
            if (h + r > LIST_H) break;
            h += r;
        }
        int more = top > 0 || end < n;
        mmd_panel(lx, TOP, lw, h + 2);
        if (more) ui_touch(UI_LIST, lx, TOP, lw, h + 2);
        float ry = TOP + 1;
        for (int i = top; i < end; i++) ry += row(i, lx + 1, ry, lw - 2 - (more ? 5 : 0), std ? 95 : 99, i == top, &hand);
        if (more) {
            float bar = SDL_max(h * (float)(end - top) / (float)n, 12);
            mmd_fill(lx + lw - 5, TOP + 1 + (h - bar) * (float)top / (float)SDL_max(n - (end - top), 1), 3, bar, mml.edge);
        }
        hand_x = inside ? lx : x;
    }
    if (!mm_settings_grabs()) mmd_cursor(hand_x - 13, hand);

    float r = ui_foot_key("A", T(T_ACCEPT), ui_foot_key("B", T(T_BACK), ui_foot(), 0), !n);
    if (display_both_shown()) r = ui_foot_key("Y", mm_words(ui_text("Toggle")), r, 0); /* to the other screen */
    const char *d = inside && n ? description() : NULL;
    if (d && !(mmd.touch && SDL_strchr(d, '{'))) foot_line(d, r); /* by touch no buttons */
    else ui_foot_line(!inside || !n || d ? ui_line(MM_SETTINGS) : T(GAME[ids[at]].line), r);
}

/* The SNES style's: the category above, between arrows, its rows, and what the chosen one is. */
static void snes_draw(void) {
    gather();
    at = SDL_clamp(at, 0, SDL_max(n - 1, 0));
    if (cat == SM_SEC_ACHIEVEMENTS)
        for (int i = 0; i < SDL_min(n, 6); i++) if (sysmenu_row(ids[i], 8).lit && !heading(i)) at = i;
    float w = 224, hand = 0, h = 0;
    mmd_snes_window(16, 16, 224, 32, 0, 32, 0), mmd_snes_window(16, 48, 224, 128, 0, 128, 0), mmd_snes_window(16, 176, 224, 32, 0, 32, 0);
    snes_middle(cat == CAT_GAME ? mm_words(ui_text("Game")) : mm_words(sysmenu_section_title(cat)), 128, 27, 160, MM_WHITE);
    mmd_arrow(34, 28, 0, MM_WHITE), mmd_arrow(217, 28, 1, MM_WHITE);
    ui_touch(UI_KEYS | KEY_L, 16, 16, 56, 32), ui_touch(UI_KEYS | KEY_R, 184, 16, 56, 32);
    int end = 0;
    if (n) {
        if (inside) scroll();
        else top = 0;
        for (end = top; end < n; end++) {
            float r = height(line_of(end).kind, end == top);
            if (h + r > SNES_LIST_H) break;
            h += r;
        }
        int more = top > 0 || end < n;
        float y = 52;
        if (more) ui_touch(UI_LIST, 16, 48, w, 128);
        for (int i = top; i < end; i++) y += row(i, 20, y, w - 8 - (more ? 5 : 0), 72, i == top, &hand);
        if (more) {
            float bar = SDL_max(120 * (float)(end - top) / (float)n, 12);
            mmd_fill(232, 52 + (120 - bar) * (float)top / (float)SDL_max(n - (end - top), 1), 3, bar, mml.dim);
        }
    }
    const char *d = inside && n ? description() : NULL;
    if (d && !(mmd.touch && SDL_strchr(d, '{'))) foot_line(d, 232);
    else if (inside && n && !d) mmd_text(T(GAME[ids[at]].line), 24, 187, 208, MM_WHITE);
    else mmd_text(mm_words(ui_text("System Settings")), 24, 187, 208, MM_WHITE);
    if (!mm_settings_grabs()) snes_hand(inside ? 8 : 14, inside ? hand + 2 : 29);
    snes_back();
    if (display_both_shown()) { /* to the other screen */
        const uint32_t *t = mm_words(ui_text("Toggle"));
        float tw = SDL_ceilf(SDL_max(mmd_text_width(t) + 16, 56) / 8) * 8, y = mmd.oy > 24 ? 212 : 208;
        mmd_snes_window(16, (int)y, (int)tw, 16, 0, 16, 0), snes_middle(t, 16 + tw / 2, y + 3, tw - 6, MM_WHITE);
        ui_touch(UI_KEYS | KEY_Y, 8, y - 2, tw + 16, 24);
    }
}

void mm_settings_question(void) {
    const char *q[3];
    const uint32_t *t[3];
    int yes, lines = sysmenu_question(q, 3, &yes);
    for (int i = 0; i < lines; i++) t[i] = mm_words(q[i]);
    if (lines) ui_question(t, lines, yes, 1);
}

const Page settings_page = {settings_open, settings_key, settings_draw, NULL, settings_touch, settings_drag, NULL, NULL};
const Page snes_settings_page = {settings_open, settings_key, snes_draw, NULL, settings_touch, settings_drag, NULL, NULL};
