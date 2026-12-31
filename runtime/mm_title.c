/* The modern menus' boot and title (mm_ui.h): the logos a pendulum uncovers, the title forming as the classic one does,
 * its menu, and New Game's settings. What moves is a function of the time, so it is as smooth as the window is. With both
 * screens shown the logos and the title are on the main one (Page.above), and the touch screen has the menu alone. */
#include "mm_ui.h"

#include <math.h>

#include "attract.h"
#include "display.h"
#include "sound.h"
#include "system_menu.h"
#include "ui_text.h"

/* start.msg's strings */
enum { S_GAME_SETTINGS = 73, S_BATTLE_MODE = 79, S_ACTIVE, S_WAIT, S_ACTIVE_IS, S_WAIT_IS, S_MOVIES, S_ON, S_OFF, S_ON_IS, S_OFF_IS, S_LATER = 91, S_TOUCH };
static const uint32_t *S(int s) { return mm_text(MMT_START, s); }

/* The time a picture has been up: a frame that took long (its art read) does not skip over what moves. */
static float shown_ms;
static uint32_t frame_ms;
static int gone; /* left: the last picture stays until the game has another */
static void begin(void) { shown_ms = 0, frame_ms = 0; }
static void tick(void) { shown_ms += frame_ms ? (float)SDL_min(mmd.now - frame_ms, 50u) : 0, frame_ms = mmd.now; }
static void leave(int a, int b) { gone = 1, ui_close(a, b); }

static float part(float t, float from, float to) { return SDL_clamp((t - from) / (to - from), 0.0f, 1.0f); }
static float ease(float x) { return x = SDL_clamp(x, 0.0f, 1.0f), 1 - (1 - x) * (1 - x); }
static float width(void) { return mmd.pw; }

/* ---- the logos: each swing uncovers one and covers the one before ---- */

static void logos_open(void) { begin(), gone = 0; }
static void logos_key(uint32_t k) { (void)k, leave(0, 0); }
static uint32_t moves(void) { static uint32_t n; return ++n; } /* an above_key: it is drawn each frame */
static void logos_show(void) {
    mmd_stage(0);
    enum { SWING_MS = 1500, TOP_Y = -371, LONG = 626, LOGOS = 3 };
    static const struct { int art; float y; } logo[LOGOS] = {{MM_LICENSED, 168}, {MM_SQUARE_ENIX, 162}, {MM_CREDIT, 162}};
    if (gone) return;
    tick();
    int n = (int)(shown_ms / SWING_MS), right = n % 2;
    if (n > LOGOS) {
        leave(0, 0);
        return;
    }
    float far = asinf(SDL_min((mmd.w / 2 + 75) / LONG * 1.02f, 0.97f)), c = width() / 2; /* past the window's edges */
    float turn = (right ? -1.0f : 1.0f) * far * cosf(SDL_PI_F * (shown_ms / SWING_MS - (float)n));
    mmd_page(1);
    for (int i = n; i >= SDL_max(n - 1, 0); i--) {
        if (i == LOGOS) continue;
        float w = 2 * mmd_art_width(logo[i].art);
        mmd_art_beside(logo[i].art, roundf((width() - w) / 2), logo[i].y, 2, c, TOP_Y, turn, (i == n) != right);
    }
    mmd_art_turned(MM_PENDULUM, c, TOP_Y, 29.5f, 0, 2, turn);
}
static void logos_draw(void) {
    ui_touch(UI_KEYS | KEY_A, 0, 0, mmd.w, mmd.h);
    if (!display_both_shown()) logos_show();
}
static uint32_t logos_above_key(void) { return gone ? 0 : moves(); }
const Page logos_page = {logos_open, logos_key, logos_draw, NULL, NULL, NULL, logos_show, logos_above_key};

/* ---- the title ---- */

enum { NEW_GAME, LOAD_GAME, NEW_GAME_PLUS, EXTRAS, ARENA, SETTINGS_ENTRY }; /* the game's numbers, and ours */
enum { FORMING, FORMED, MENU };
enum { TO_MOVIE = 2, TO_SETTINGS = 5, TO_FILES = 6 }; /* the front end's states */
enum { IDLE_MS = 30000, ENTER_MS = 140 };
#define FORMED_AT 620.0f /* in thirtieths of a second, as all of the title's times */
#define FIRST_TICK 24.0f /* the music's: from there its bell rings, 9.85 s in, as the C comes out */
#define TICK 36.93f      /* between two of the clock's ticks in it, the DS's and the Steam version's alike */
static int phase, entry[6], entries, cur;
static uint32_t enter_ms, idle_from, asked_ms;
static int in_time; /* the title forms by the music: -1 waits for it, 0 it did not come */

static void title_open(void) {
    static const uint8_t order[] = {NEW_GAME, LOAD_GAME, NEW_GAME_PLUS, EXTRAS, ARENA, SETTINGS_ENTRY};
    entries = cur = 0;
    for (int i = 0; i < 6; i++) { /* level 0: nothing saved yet; 2: a game was completed */
        int e = order[i];
        if (e != NEW_GAME && e != SETTINGS_ENTRY && D->level < (e == NEW_GAME_PLUS ? 2 : 1)) continue;
        if (e == (D->again ? D->mode : D->level ? LOAD_GAME : NEW_GAME)) cur = entries;
        entry[entries++] = e;
    }
    phase = D->again ? MENU : FORMING;
    begin(), gone = 0, enter_ms = 0, in_time = -1, asked_ms = 0, idle_from = (uint32_t)SDL_GetTicks();
    if (D->again) shown_ms = 1e6f; /* back from a page: nothing slides in */
}

/* shown_ms while the title forms: how far the player hears the music, whose clock ticks as the pendulum passes the
 * middle. The first tick is the music's first sound, so the pendulum comes in just behind it and catches up. */
static void keep_time(void) {
    enum { COMES_IN = -200, WAIT_MS = 5000 };
    int heard = snd_music_ms();
    if (!asked_ms) asked_ms = mmd.now | 1;
    if (in_time < 0 && (heard || mmd.now - asked_ms > WAIT_MS)) in_time = heard > 0, begin(), shown_ms = COMES_IN;
    float was = shown_ms;
    tick();
    if (in_time <= 0) return;
    float off = (float)heard - shown_ms;
    shown_ms = fabsf(off) > 300 ? (float)heard : shown_ms + off * (shown_ms - was) / 100;
}

static void to(int p) { phase = p, begin(), mmd_cursor_jump(); }
static void title_key(uint32_t k) {
    idle_from = mmd.now;
    if (gone || enter_ms) return;
    if (phase != MENU) {
        to(MENU), mm_sound(MM_SOUND_CURSOR);
        return;
    }
    int two = mm_snes() ? !display_both_shown() : mmd.std || display_both_shown(), row = two ? 2 : 1, was = cur;
    if (has(k, KEY_A)) enter_ms = mmd.now | 1, mm_sound(MM_SOUND_CURSOR);
    else if (has(k, KEY_B)) to(FORMED), mm_sound(MM_SOUND_CURSOR);
    else if (has(k, KEY_Y)) mm_sound(MM_SOUND_CURSOR), attract_ask(), leave(TO_MOVIE, 0);
    else if (has(k, KEY_SELECT)) mm_sound(MM_SOUND_CURSOR), ui_go(MM_SETTINGS);
    else if (has(k, KEY_UP | KEY_DOWN)) cur = (cur + (has(k, KEY_DOWN) ? row : entries - row)) % entries;
    else if (two && has(k, KEY_LEFT | KEY_RIGHT)) cur = SDL_min(cur ^ 1, entries - 1);
    if (cur != was) mm_sound(MM_SOUND_CURSOR);
}
static uint32_t title_touch(int id, float across) {
    (void)across;
    if (!enter_ms) cur = id;
    return KEY_A;
}

/* The classic title: the pendulum comes from close by, as on the SNES, and swings a little less each time as it draws
 * back, until it hangs still; the C comes from behind it, H, R, O, N and O from behind the C; TRIGGER from the right, a
 * wave running through it that dies down; then the hands, under it. From the C on, in the Steam version's times. */
static void logo(float f, float x, float y, float right) {
    const float S = 1.6f;
    static const uint8_t at[6][2] = {{7, 15}, {57, 38}, {76, 38}, {90, 38}, {112, 38}, {129, 38}};
    float c = part(f, 319.5f, 347.5f), h = part(f, 377, 409);
    for (int i = 1; i < 6 && f >= 377; i++) mmd_art_scaled(MM_LOGO + i, 0, x + (43 + ((float)at[i][0] - 43) * h) * S, y + (float)at[i][1] * S, S);
    if (f >= 319.5f) mmd_art_scaled(MM_LOGO, 0, x + ((float)at[0][0] + 157 * (1 - c)) * S, y + ((float)at[0][1] + 68 * (1 - powf(c, 1.5f))) * S, S);
    float left = 1 - SDL_min((f - FIRST_TICK) / 252, 1), k = 1 / (1 - 0.485f * left); /* of its swinging; how near it is */
    float turn = 49 * SDL_PI_F / 180 * left * sinf(SDL_PI_F * (f - FIRST_TICK) / TICK);
    mmd_art_turned(MM_PENDULUM, x + 222.5f * S, y + (132 - 258) * S - 490 * (k - 1), 29.5f, 55, S * k, turn);
    if (f >= 541) mmd_art_scaled(MM_LOGO + 7, 0, x + 13 * S, y + 56 * S, S);
    if (f >= 413) {
        float to_x = x + 38 * S, tx = to_x + (right - to_x) * (1 - part(f, 413, 540.6f)), rise = 4 * S * (1 - part(f, 543, 619));
        if (rise > 0) mmd_art_wave(MM_LOGO + 6, tx, y + 63 * S, S, rise, (12 * (f - 549) - 21) * SDL_PI_F / 180);
        else mmd_art_scaled(MM_LOGO + 6, 0, tx, y + 63 * S, S);
    }
    if (f >= FORMED_AT) mmd_art_scaled(MM_LOGO + 8, 0, x + 234 * S, y + 80 * S, S);
}

/* start.msg starts with their names, Arena before Extras. */
const uint32_t *ui_entry_name(int e) { return e == SETTINGS_ENTRY ? title_text(MM_SETTINGS) : S(e == ARENA ? 3 : e == EXTRAS ? 4 : e); }
static void entry_line(int e, float right) {
    static const char *const says[] = {"Start a new adventure.", "Continue from a saved file.", "Start over with the levels, techs and items of a completed game.",
                                       "View in-game movies.", "Visit the Arena of the Ages."};
    ui_foot_line(e == SETTINGS_ENTRY ? ui_line(MM_SETTINGS) : mm_words(ui_text(says[e])), right);
}

static void title_menu(void) {
    int std = mmd.std, flash = enter_ms && mmd.now - enter_ms < ENTER_MS / 2;
    float w = std ? 124 : mmd.touch ? 142 : 122, h = std ? 26 : mmd.touch ? 34 : 28, pad = std ? 5 : 8, hx = 0, hy = 0;
    mmd_page(1);
    for (int i = 0; i < entries; i++) {
        int on = i == cur;
        float x = std ? 20 + (float)(i % 2) * 140 : page_x(), y = std ? 201 + (float)(i / 2) * 30 : mmd.touch ? 18 + (float)i * 38 : 36 + (float)i * 32;
        if (on) hx = x, hy = y + (h - 12) / 2;
        ui_touch(i, x - 4, y - 2, w + 8, h + 4);
        x -= (1 - ease((shown_ms - (float)i * 35) / 220)) * (x + w + mmd.ox); /* in from the left, one after the other */
        if (on) mmd_lit(x, y, w, h);
        else mmd_panel(x, y, w, h);
        if (on && flash) mmd_fill(x + 1, y + 1, w - 2, h - 2, MM_WHITE);
        mmd_art(entry[i] == SETTINGS_ENTRY ? MM_ENTRY + MM_SETTINGS : MM_START + entry[i], 0, x + pad, y + (h - 16) / 2);
        mmd_text(ui_entry_name(entry[i]), x + pad + 16 + (std ? 5 : 7), y + (h - 10) / 2, w - 2 * pad - (std ? 21 : 23), MM_WHITE);
    }
    if (shown_ms > 220) mmd_cursor(hx - 15, hy);
    entry_line(entry[cur], ui_foot_key("Y", mm_words(ui_text("Play Demo")), ui_foot_key("A", T(T_ACCEPT), ui_foot(), 0), 0));
}

/* The SNES style's: a stone window under the logo, two a row; alone on the touch screen, the whole page, one a row. */
static void snes_title(int alone) {
    int wide = !alone && mmd.touch, y0 = alone ? 16 : wide ? 112 : 120;
    int step = alone ? 32 : wide ? 24 : 16, h = alone ? entries * step : 8 + (entries + 1) / 2 * step;
    float first = (float)(y0 + (alone ? 12 : 8)), w = alone ? 224 : 96;
    if (alone) mmd_snes_stage();
    else mmd_snes_units();
    mmd_snes_window(alone ? 16 : 8, y0, alone ? 224 : 192, h, 0, h, 0);
    for (int i = 0; i < entries; i++) {
        float x = alone ? 56 : i % 2 ? 124 : 28, y = first + (float)((alone ? i : i / 2) * step);
        ui_touch(i, alone ? 16 : x - 18, y - (float)(step - 8) / 2, w, (float)step);
        mmd_snes_text(ui_entry_name(entry[i]), x, y, alone ? 176 : i % 2 ? 72 : 80, MM_WHITE);
        if (i == cur) mmd_snes_hand(x - 17, y - 4, 0);
    }
}

/* Alone on the touch screen: two a row, as large as three rows leave them. */
static void title_buttons(void) {
    int flash = enter_ms && mmd.now - enter_ms < ENTER_MS / 2;
    mmd_backdrop(), mmd_clock((uint32_t)D->seconds, 1, 1);
    mmd_page(1);
    float y0 = 16, w = (page_w() - 14) / 2, step = ((mmd.touch ? mmd.ph : 360) - (float)FOOT_H - 2 * y0 + 12) / 3, h = step - 12;
    for (int i = 0; i < entries; i++) {
        float x = page_x() + (float)(i % 2) * (w + 14), y = y0 + (float)(i / 2) * step;
        ui_touch(i, x - 6, y - 5, w + 12, h + 10);
        if (i == cur) mmd_lit(x, y, w, h);
        else mmd_panel(x, y, w, h);
        if (i == cur && flash) mmd_fill(x + 1, y + 1, w - 2, h - 2, MM_WHITE);
        mmd_art_scaled(entry[i] == SETTINGS_ENTRY ? MM_ENTRY + MM_SETTINGS : MM_START + entry[i], 0, x + 14, y + (h - 32) / 2, 2);
        ui_name(ui_entry_name(entry[i]), x + 58, y, h, w - 64, 1, MM_WHITE);
        if (i == cur) mmd_cursor(x - 14, y + (h - 14) / 2);
    }
    entry_line(entry[cur], ui_foot_key("Y", mm_words(ui_text("Play Demo")), ui_foot_key("A", T(T_ACCEPT), ui_foot(), 0), 0));
}

int title_waits(void) { return phase != MENU; }
static const uint32_t *start_text(void) {
#ifdef __ANDROID__
    return S(S_TOUCH);
#else
    return mm_words(ui_text("Press any button"));
#endif
}
/* The title forms: how far, in its times. */
static float forms(void) {
    if (!gone && phase == FORMING) keep_time();
    float f = phase == FORMING ? FIRST_TICK + shown_ms * 0.03f : FORMED_AT;
    if (phase == FORMING && f >= FORMED_AT) to(FORMED);
    return f;
}
static void title_above(void) {
    mmd_stage(0);
    float W = width(), f = forms();
    mmd_page(1);
    if (phase != FORMING || in_time >= 0) logo(f, (W - 250 * 1.6f) / 2, 13, mmd.w - mmd.ox);
    if (phase != FORMING) mmd_art(MM_COPYRIGHT, 0, roundf((W - mmd_art_width(MM_COPYRIGHT)) / 2) - (mmd.std ? 30 : 0), 316);
}
static uint32_t title_above_key(void) { return phase == FORMING && !gone ? moves() : 0; }

static void title_draw(void) {
    int std = mmd.std, both = display_both_shown(), snes = mm_snes();
    int touch = mmd.touch;
    if (!both) mmd_stage(0);
    float W = width(), x0 = (W - 236 * 1.6f) / 2, x1 = std || snes ? x0 : 186, copy_x = roundf((W - mmd_art_width(MM_COPYRIGHT)) / 2) - (std || snes ? 30 : 0);
    if (phase != MENU) ui_touch(UI_KEYS | KEY_A, 0, 0, mmd.w, mmd.h);
    if (mmd.now - frame_ms > 1000) idle_from = mmd.now; /* it was not shown */
    if (!gone && phase != FORMING) tick();
    float f = both ? 0 : forms();
    mmd_page(1);
    const uint32_t *t = start_text();
    int lit = fmodf(shown_ms, 1400) < 700;
    if (!both && (phase != FORMING || in_time >= 0)) logo(f, x0 + (phase == MENU ? (x1 - x0) * ease(shown_ms / 220) : 0) - 7 * 1.6f, 13, mmd.w - mmd.ox);
    if (both && phase == MENU && snes) snes_title(1);
    else if (both && phase == MENU) title_buttons();
    else if (both && phase == FORMED && lit) mmd_text_big(t, (W - 2 * mmd_text_width(t)) / 2, mmd.ph / 2 - 2 * mmd_text_middle(), MM_WHITE);
    else if (!both && phase == FORMED) {
        mmd_art(MM_COPYRIGHT, 0, copy_x, 316);
        if (lit) mmd_text(t, (W - mmd_text_width(t)) / 2, 290, 0, MM_WHITE);
    } else if (!both && phase == MENU && snes) {
        mmd_art(MM_COPYRIGHT, 0, copy_x, 316), mmd_stage(mmd.touch), snes_title(0);
    } else if (!both && phase == MENU) {
        if (!std) mmd_art(MM_COPYRIGHT, 0, 186, touch ? 286 : 298);
        mmd_stage(touch), title_menu();
    }
    if (gone) return;
    if (phase == FORMING || sysmenu_is_open()) idle_from = mmd.now;
    if (enter_ms && mmd.now - enter_ms >= ENTER_MS) {
        int e = entry[cur];
        enter_ms = 0;
        if (e == SETTINGS_ENTRY) ui_go(MM_SETTINGS);
        else leave(e == NEW_GAME ? TO_SETTINGS : TO_FILES, e);
    } else if (!enter_ms && (int32_t)(mmd.now - idle_from) >= IDLE_MS) leave(TO_MOVIE, 0); /* the intro again, as the game does */
}
const Page title_page = {title_open, title_key, title_draw, NULL, title_touch, NULL, title_above, title_above_key};

/* ---- New Game: the game's own two settings, and what each means ---- */

enum { STYLE, BATTLE, MOVIES, BEGIN, ROWS }; /* STYLE is ours: UI Style, at once */
static int row, picked[BEGIN];
int mm_new_picked(void) { return picked[BATTLE] | picked[MOVIES] << 1; }

static void new_open(void) { row = D->again ? STYLE : BEGIN, picked[BATTLE] = D->again & 1, picked[MOVIES] = D->again >> 1 & 1, gone = 0; }
static void new_style(int v) {
    if (v == display_setting_get(SET_UI_STYLE)) return;
    display_setting_set(SET_UI_STYLE, v), mm_sound(MM_SOUND_CURSOR);
}
static void new_key(uint32_t k) {
    if (gone) return;
    if (has(k, KEY_UP | KEY_DOWN)) row = (row + (has(k, KEY_DOWN) ? 1 : ROWS - 1)) % ROWS;
    else if (has(k, KEY_LEFT | KEY_RIGHT) && row == STYLE) {
        int n = display_setting_count(SET_UI_STYLE);
        new_style((display_setting_get(SET_UI_STYLE) + (has(k, KEY_RIGHT) ? 1 : n - 1)) % n);
        return;
    } else if (has(k, KEY_LEFT | KEY_RIGHT) && row != BEGIN) {
        int v = has(k, KEY_RIGHT) != 0;
        if (picked[row] == v) return;
        picked[row] = v;
    } else if (has(k, KEY_A) && row != BEGIN) row++;
    else if (has(k, KEY_A | KEY_START)) leave(1, picked[BATTLE] | picked[MOVIES] << 1);
    else if (has(k, KEY_B)) {
        ui_leave();
        return;
    } else return;
    mm_sound(MM_SOUND_CURSOR);
}
static uint32_t new_touch(int id, float across) {
    (void)across;
    row = id >> 4;
    if (row == BEGIN) return KEY_A;
    if (row == STYLE) return new_style(id & 15), 0;
    picked[row] = id & 1, mm_sound(MM_SOUND_CURSOR);
    return 0;
}

static void new_draw(void) {
    int std = mmd.std;
    float x = page_x(), w = width() - 2 * x, cw = (w - 4) / 2, y = TOP, hand_x = x, hand = 0, pad = std ? 6 : 10;
    float tx = ui_separator(ui_top(ui_entry_name(D->mode)));
    mmd_text(S(S_GAME_SETTINGS), tx, BAR_Y, 0, MM_WHITE);
    mmd_page(1);
    int styles = display_setting_count(SET_UI_STYLE);
    float spare = mmd.touch ? mmd.ph - 288 : 0, sh = 28 + SDL_min(spare, 20), mid = (sh - 28) / 2; /* a taller screen, a taller row */
    float sx = x + SDL_min(w / 3, 160), sw = (x + w - sx + 4) / (float)styles; /* UI Style: one line, however many there are */
    mmd_text(mm_words(ui_text("UI Style")), x + 1, y + mid + 9, sx - x - 6, mml.dim);
    for (int v = 0; v < styles; v++) {
        int on = display_setting_get(SET_UI_STYLE) == v;
        float cx = sx + (float)v * sw;
        ui_touch(STYLE << 4 | v, cx, y - 2, sw - 4, sh + 4);
        if (on && row == STYLE) mmd_lit(cx, y, sw - 4, sh);
        else mmd_box(cx, y, sw - 4, sh, on ? mml.lit : mml.panel, mml.edge);
        mmd_box(cx + pad, y + mid + 10, 7, 7, on ? MM_WHITE : mml.panel, on ? MM_WHITE : mml.edge);
        mmd_text(mm_words(ui_text(display_setting_label(SET_UI_STYLE, v))), cx + pad + 12, y + mid + 9, sw - pad - 18, on ? MM_WHITE : mml.dim);
    }
    if (row == STYLE) hand_x = sx + (float)display_setting_get(SET_UI_STYLE) * sw, hand = y + 8;
    y += sh + 6;
    for (int r = BATTLE; r <= MOVIES; r++) {
        int first = r == MOVIES ? S_MOVIES : S_BATTLE_MODE; /* its name, its two values, what they mean */
        float ch = mmd.touch && r == MOVIES ? 60 : 74;
        mmd_text(S(first), x + 1, y + 2, 0, mml.dim);
        y += 17;
        for (int v = 0; v < 2; v++) {
            int on = picked[r] == v;
            float cx = x + (float)v * (cw + 4), ty = y + 24;
            uint32_t color = on ? MM_WHITE : mml.dim;
            ui_touch(r << 4 | v, cx, y, cw, ch);
            if (on && row == r) mmd_lit(cx, y, cw, ch);
            else mmd_box(cx, y, cw, ch, on ? mml.lit : mml.panel, mml.edge);
            mmd_box(cx + pad, y + 8, 7, 7, on ? MM_WHITE : mml.panel, on ? MM_WHITE : mml.edge);
            mmd_text(S(first + 1 + v), cx + pad + 12, y + 7, 0, color);
            for (const uint32_t *t = S(first + 3 + v); *t != MMT_END; t++) { /* its lines; some are empty */
                if (*t == MMT_BREAK) continue;
                mmd_text(t, cx + pad, ty, cw - 2 * pad, color), ty += 12;
                while (t[1] != MMT_END && t[1] != MMT_BREAK) t++;
            }
        }
        if (row == r) hand = y + 31;
        y += ch + 4;
    }
    const uint32_t *t = mm_words(ui_text("Begin"));
    if (mmd.touch) { /* no room for its button but in the bar */
        float end = ui_foot_key("START", t, ui_foot_key("B", T(T_BACK), ui_foot(), 0), 0);
        ui_foot_line(S(S_LATER), end);
        return;
    }
    float bx = (width() - 122) / 2;
    y += 3;
    ui_touch(BEGIN << 4, bx, y, 122, 28);
    if (row == BEGIN) mmd_lit(bx, y, 122, 28), hand_x = bx, hand = y + 8;
    else mmd_panel(bx, y, 122, 28);
    mmd_text(t, bx + (122 - mmd_text_width(t)) / 2, y + 9, 0, MM_WHITE);
    mmd_cursor(hand_x - 15, hand);
    ui_foot_usual(S(S_LATER), 0);
}
const Page new_page = {new_open, new_key, new_draw, NULL, new_touch, NULL, NULL, NULL};
