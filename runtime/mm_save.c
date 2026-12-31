/* The modern menus' Save, and the title's Load Game, New Game +, Arena and Extras, which all load a file (mm_ui.h): the
 * game card's three files, the chosen one's members at the right. */
#include "mm_snes.h"

/* start.msg's strings */
enum { S_FILE = 9, S_CORRUPTED = 12, S_EMPTY = 14, S_SELECT = 17, S_NEW = 18, S_OVER = 19, S_SAVING = 20, S_DONE = 22, S_LOAD_SELECT = 24, S_LOAD = 25, S_LOADING = 26, S_UNREADABLE = 39, S_OVER_BAD = 41, S_FIRST = 51 };
static const uint32_t *S(int s) { return mm_text(MMT_START, s); }

enum { CHOOSE, ASK, SAVING, SAID };
static int at, state, yes, said, next; /* said: what the box tells, next: and after it */
static uint32_t said_ms;
static int loading(void) { return D->number == MM_LOAD; }

static void save_open(void) {
    at = SDL_clamp(D->last_file, 0, 2), state = CHOOSE;
    ui_ask((MmReq){MM_REQ_FILES, 0, 0, 0});
}
static void say(int s, int then) { state = SAID, said = s, next = then, said_ms = mmd.now; }
static void save_key(uint32_t k) {
    const MmCardFile *f = &D->file[at];
    if (state == SAID) {
        if (!has(k, KEY_A | KEY_B)) return;
        if (next) say(next, 0);
        else state = CHOOSE;
    } else if (state == ASK) {
        if (has(k, KEY_LEFT | KEY_RIGHT | KEY_UP | KEY_DOWN)) yes = !yes;
        else if (has(k, KEY_A) && yes) {
            state = SAVING, mm_sound(MM_SOUND_CURSOR);
            ui_ask((MmReq){loading() ? MM_REQ_LOAD : MM_REQ_SAVE, at, 0, 0});
            return;
        } else if (has(k, KEY_A | KEY_B)) state = CHOOSE;
        else return;
    } else if (has(k, KEY_UP | KEY_DOWN)) at = (at + (has(k, KEY_DOWN) ? 1 : 2)) % 3;
    else if (has(k, KEY_A)) {
        if (f->state == MM_FILE_NO_CARD) {
            say(S_UNREADABLE, 0), mm_sound(MM_SOUND_REFUSED);
            return;
        }
        if (loading() && f->state != MM_FILE_GOOD) {
            mm_sound(MM_SOUND_REFUSED);
            return;
        }
        if (mm_snes() && !loading() && f->state == MM_FILE_EMPTY) { /* as that version: nothing is lost, nothing is asked */
            state = SAVING, mm_sound(MM_SOUND_CURSOR);
            ui_ask((MmReq){MM_REQ_SAVE, at, 0, 0});
            return;
        }
        state = ASK, yes = loading() || f->state == MM_FILE_EMPTY;
    } else if (has(k, KEY_B | KEY_X)) {
        ui_leave();
        return;
    } else return;
    mm_sound(MM_SOUND_CURSOR);
}
static uint32_t save_touch(int id, float across) {
    (void)across;
    if (id == UI_YES || id == UI_NO) yes = id == UI_YES;
    else at = id;
    return KEY_A;
}
/* The save's answer: 1, 2 for the first of all, or less 0 the string that tells what failed. */
static void save_done(int ok) {
    if (state != SAVING) return;
    if (loading() && ok > 0) ui_close(1, 0);
    else if (ok > 0) ui_flash(), mm_sound(MM_SOUND_SAVED), say(S_DONE, ok == 2 ? S_FIRST : 0);
    else say(-ok, 0), mm_sound(MM_SOUND_REFUSED);
}

static void member(const MmCardFile *f, int file, int c, float x, float y, float w) {
    const MmChar *m = &f->ch[c];
    int std = mmd.std;
    float g = std ? 65 : 84, gap = std ? 6 : 10, r = x + w - (std ? 5 : 8);
    mmd_art_scaled(MM_FACE + c, 0, x + 2, y + 1, mmd.touch ? 0.6f : 2.0f / 3);
    mmd_text(mm_file_name(file, c), x + 34 + gap, y + 4, w - 2 * g - 3 * gap - 44, MM_WHITE);
    float n = mmd_text(T(T_LV), x + 34 + gap, y + 16, 0, mml.dim) + 4;
    mmd_number(m->level, x + 34 + gap + n, y + 16, MM_WHITE);
    ui_gauge_change(r - 2 * g - gap, y + 7, g, T_HP, m->hp, m->hp, m->hp_max, HP_COLOR);
    ui_gauge_change(r - g, y + 7, g, T_MP, m->mp, m->mp, m->mp_max, MP_COLOR);
}

static void questions(void) {
    const MmCardFile *f = &D->file[at];
    if (state == ASK) {
        const uint32_t *q[] = {S(S_FILE + at), S(loading() ? S_LOAD : f->state == MM_FILE_EMPTY ? S_NEW : f->state == MM_FILE_GOOD ? S_OVER : S_OVER_BAD)};
        ui_question(q, 2, yes, 0);
    } else if (state == SAVING) ui_question((const uint32_t *[]){S(loading() ? S_LOADING : S_SAVING)}, -1, -1, 0); /* its first line: nothing is lost here by leaving */
    else if (state == SAID) {
        ui_question((const uint32_t *[]){S(said)}, 1, -1, 1);
        if (said == S_DONE && mmd.now - said_ms > 1200) {
            if (next) say(next, 0);
            else state = CHOOSE;
        }
    }
}

static void save_draw(void) {
    int std = mmd.std;
    ui_top(loading() ? ui_entry_name(D->mode) : title_text(MM_SAVE));
    mmd_page(1);
    float x = page_x(), y = TOP, w = std ? 170 : 240, nw = std ? 22 : 31, pad = std ? 5 : 8, hand = 0, h = (float)TARGET_H, k82 = h / 82;
    for (int i = 0; i < 3; i++) {
        const MmCardFile *f = &D->file[i];
        float fx = x, fy = y + (h + 4) * (float)i, in = fx + nw + 1 + pad, iw = w - nw - 2 - 2 * pad;
        ui_touch(i, fx, fy, w, h + 2);
        if (i == at) mmd_lit(fx, fy, w, h), hand = fy + h / 2 - 6;
        else mmd_panel(fx, fy, w, h);
        if (i == at && ui_flashing()) mmd_fill(fx + 1, fy + 1, w - 2, h - 2, MM_WHITE);
        char n[2] = {(char)('1' + i), 0};
        const uint32_t *no = mm_words(n);
        mmd_text_big(no, fx + (nw - 2 * mmd_text_width(no)) / 2, fy + h / 2 - 10, MM_WHITE);
        mmd_fill(fx + nw, fy + 1, 1, h - 2, mml.edge);
        if (f->state != MM_FILE_GOOD) {
            if (f->state) mmd_text(S(f->state == MM_FILE_EMPTY ? S_EMPTY : S_CORRUPTED), in, fy + h / 2 - 5, iw, mml.dim);
            continue;
        }
        mmd_text(mm_text(MMT_CHAPTER, f->chapter), in, fy + 9 * k82, iw, MM_WHITE);
        float e = f->era >= 0 ? mmd_text_right(T(f->era), in + iw, fy + 23 * k82, iw / 2, mml.dim) : 0;
        if (f->area >= 0) mmd_text(mm_text(MMT_MAP, f->area), in, fy + 23 * k82, iw - e - 6, mml.dim);
        float px = in;
        for (int k = 0; k < 9; k++) {
            if (k == 3) px += 5;
            if (f->place[k] >= 0) mmd_art(MM_SMALL + f->place[k], 0, px, fy + 38 * k82), px += 18;
        }
        char t[16];
        SDL_snprintf(t, sizeof t, "%d:%02d", f->seconds / 3600, f->seconds / 60 % 60);
        mmd_text(mm_words(t), in, fy + 61 * k82, 0, MM_WHITE);
        float g = mmd_text_right(T(T_G), in + iw, fy + 61 * k82, 0, MM_WHITE) + 4;
        mmd_number_right(f->gold, in + iw - g, fy + 61 * k82, MM_WHITE);
    }
    const MmCardFile *f = &D->file[at];
    float dx = x + w + page_gap(), dw = x + page_w() - dx, ry = y + 20;
    mmd_panel(dx, y, dw, FULL_H);
    if (f->state == MM_FILE_GOOD) {
        mmd_text(title_text(MM_PARTY), dx + 7, y + 5, 0, mml.dim), mmd_fill(dx + 1, y + 18, dw - 2, 1, mml.edge);
        for (int k = 0; k < 9; k++) {
            if (k == 3) ry += 6, mmd_fill(dx + 1, ry - 3, dw - 2, 1, mml.edge);
            if (f->place[k] >= 0) member(f, at, f->place[k], dx + 1, ry, dw - 2), ry += SDL_min(((float)FULL_H - 27) / 7, 31);
        }
    } else if (f->state) {
        const uint32_t *t = S(f->state == MM_FILE_EMPTY ? S_EMPTY : S_CORRUPTED);
        mmd_text(t, dx + (dw - mmd_text_width(t)) / 2, y + 122, dw, mml.dim);
    }
    if (state == CHOOSE) mmd_cursor(x - 13, hand);
    ui_foot_usual(S(loading() ? S_LOAD_SELECT : S_SELECT), loading() && f->state != MM_FILE_GOOD);
    questions();
}
const Page save_page = {save_open, save_key, save_draw, save_done, save_touch, NULL, NULL, NULL};

/* The SNES style's. */
static void snes_draw(void) {
    const MmCardFile *f = &D->file[at];
    char s[24];
    for (int i = 0; i < 3; i++) {
        int y = 16 + 32 * i, st = D->file[i].state, off = i != at && !snes_behind;
        uint32_t color = off ? SNES_DIM : MM_WHITE;
        mmd_snes_window(16, y, 32, 32, 0, 32, off), mmd_snes_window(48, y, 192, 32, 0, 32, off);
        s[0] = (char)('1' + i), s[1] = 0;
        snes_middle(mm_words(s), 31, (float)y + 11, 0, color);
        if (st) snes_middle(st == MM_FILE_GOOD ? mm_text(MMT_CHAPTER, D->file[i].chapter) : S(st == MM_FILE_EMPTY ? S_EMPTY : S_CORRUPTED), 144, (float)y + 11, 176, color);
        ui_touch(i, 16, (float)y, 224, 32);
    }
    mmd_snes_window(16, 128, 96, 80, 0, 80, 0), mmd_snes_window(112, 128, 128, 80, 0, 80, 0);
    if (f->state == MM_FILE_GOOD) {
        if (f->era >= 0) snes_middle(T(f->era), 64, 139, 84, MM_WHITE);
        SDL_snprintf(s, sizeof s, "%d:%02d", f->seconds / 3600, f->seconds / 60 % 60);
        mmd_snes_text(snes_word("TIME", T_TIME), 24, 160, 34, MM_WHITE), mmd_snes_right(s, 104, 160, MM_WHITE);
        SDL_snprintf(s, sizeof s, "%dG", f->gold), mmd_snes_right(s, 104, 176, MM_WHITE);
        for (int i = 0, k = 0; i < 3; i++) {
            int c = f->place[i];
            if (c < 0) continue;
            float y = 136 + 22 * (float)k++;
            mmd_fill(120, y, 16, 16, MM_WHITE), mmd_art(MM_SMALL + c, 0, 120, y);
            mmd_snes_text(mm_file_name(at, c), 144, y, 40, MM_WHITE), snes_put("LV", 192, y, MM_WHITE), snes_number(f->ch[c].level, 232, y, MM_WHITE);
            SDL_snprintf(s, sizeof s, "HP%3d MP", f->ch[c].hp), snes_put(s, 144, y + 8, MM_WHITE), snes_number(f->ch[c].mp, 232, y + 8, MM_WHITE);
        }
    }
    if (state == CHOOSE) snes_hand(10, 22 + 32 * (float)at);
    snes_back();
    if (!snes_behind) questions();
}
const Page snes_save_page = {save_open, save_key, snes_draw, save_done, save_touch, NULL, NULL, NULL};
