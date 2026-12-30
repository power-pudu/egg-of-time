/* The modern menus' Arena of the Ages (mm_ui.h): the monster, on its stage, with what it can do; what it is trained with and
 * in which era, both on one page; and its release. */
#include "mm_ui.h"

enum { TRAIN, RELEASE, ENTRIES };
enum { ON_MENU, ON_ITEMS, ON_ERAS, ON_QUESTION };
enum { ITEMS = 0x100, ERAS = 0x200 }; /* ui_touch: + which row; an entry of the menu: itself */
/* wireless1.msg's strings */
enum { A_TITLE = 0x15, A_WINS, A_HP, A_ITEM = 0x21, A_TRAIN = 0x22, A_RELEASE = 0x24, A_ERA = 0x26 /* Future to Prehistory */, A_QUESTION = 0x2b,
       A_UNKNOWN = 0x3b, A_TECHS, A_NO_MONSTER = 0x4e, A_TRAIN_LINE = 0x51, A_RELEASE_LINE = 0x53, A_ITEM_LINE = 0x58, A_ERA_LINE = 0x60 };
/* What it can do, as listed, and as mm_data.c reads it. */
static const uint8_t trait_name[MM_TRAITS] = {0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x20, 0x3a};
static const int trait_art[MM_TRAITS] = {MM_STAT + MM_STRENGTH, MM_STAT + MM_ACCURACY, MM_STAT + MM_SPEED, MM_STAT + MM_MAGIC, MM_STAT + MM_EVASION, MM_STAT + MM_STAMINA, MM_STAT + MM_MDEFENSE, MM_PAW};
/* What an era trains: a bit a trait, or HP or techs. The game tells it only in words (A_ERA_LINE). */
enum { TRAINS_HP = 1 << MM_TRAITS, TRAINS_TECHS = 1 << (MM_TRAITS + 1) };
static const uint16_t trains[MM_ERAS] = {1 << 1 | 1 << 5, TRAINS_HP, 1 << 0, TRAINS_TECHS, 1 << 2};

const int8_t mm_training_element[MM_TRAININGS] = {-1, 0, 1, 2, 3, -1, -1, -1};

static int entry, on, yes;
static UiList items, eras;

static const uint32_t *A(int s) { return mm_text(MMT_ARENA, s); }
static int era(void) { return MM_ERAS - 1 - eras.cur; } /* from the oldest down */
static int known(int e) { return D->monster.eras >> e & 1; }
static int away(void) { return D->monster.state == MM_AWAY || D->monster.fresh; } /* neither entry can be chosen */
static int owned(int item) {
    for (int i = 0; i < MM_BAG; i++) if (D->bag[i].item == item) return D->bag[i].count;
    return 0;
}

/* A label without the colon some languages end it with. */
static const uint32_t *label(int s) {
    static uint32_t t[MMT_CAP + 1];
    const uint32_t *from = A(s), colon = mm_letter(':'), wide = RT_JAPAN ? 0x79u : mm_letter(0xff1a), space = mm_letter(' ');
    int n = 0;
    while (from[n] != MMT_END) t[n] = from[n], n++;
    while (n && (t[n - 1] == colon || t[n - 1] == wide || t[n - 1] == space)) n--;
    t[n] = MMT_END;
    return t;
}
/* What came of its training: the code left in one of them is what it brought. */
static const uint32_t *message(void) {
    static uint32_t t[MMT_CAP + 1];
    const uint32_t *from = A(D->monster.message);
    int n = 0;
    for (; *from != MMT_END && n < MMT_CAP; from++) {
        if (*from < MMT_CODE) t[n++] = *from;
        else for (const uint32_t *item = mm_item_name(D->monster.found); *item != MMT_END && n < MMT_CAP;) t[n++] = *item++;
    }
    t[n] = MMT_END;
    return t;
}

static void arena_open(void) { entry = TRAIN, on = ON_MENU, items = (UiList){.n = MM_TRAININGS}, eras = (UiList){.n = MM_ERAS}; }

static void arena_key(uint32_t k) {
    if (on == ON_QUESTION) {
        if (has(k, KEY_B) || (has(k, KEY_A) && !yes)) on = ON_MENU, mm_sound(MM_SOUND_CURSOR);
        else if (has(k, KEY_A)) ui_ask((MmReq){MM_REQ_RELEASE, 0, 0, 0});
        else if (has(k, KEY_LEFT | KEY_RIGHT)) yes = !yes, mm_sound(MM_SOUND_CURSOR);
    } else if (on == ON_ERAS) {
        if (ui_list_move(&eras, k)) return;
        if (has(k, KEY_B | KEY_LEFT)) on = ON_ITEMS, mm_sound(MM_SOUND_CURSOR);
        else if (has(k, KEY_A)) {
            if (known(era())) ui_ask((MmReq){MM_REQ_TRAIN, MM_TRAINING + items.cur, era(), 0});
            else ui_shake();
        }
    } else if (on == ON_ITEMS) {
        if (ui_list_move(&items, k)) return;
        if (has(k, KEY_B)) on = ON_MENU, mmd_cursor_jump(), mm_sound(MM_SOUND_CURSOR);
        else if (has(k, KEY_A | KEY_RIGHT)) {
            if (owned(MM_TRAINING + items.cur)) on = ON_ERAS, mm_sound(MM_SOUND_CURSOR);
            else ui_shake();
        }
    } else if (has(k, KEY_UP | KEY_DOWN)) entry = !entry, mm_sound(MM_SOUND_CURSOR);
    else if (has(k, KEY_A)) {
        if (away()) ui_shake();
        else on = entry == TRAIN ? ON_ITEMS : ON_QUESTION, yes = 0, mmd_cursor_jump(), mm_sound(MM_SOUND_CURSOR);
    } else if (has(k, KEY_B)) ui_leave();
}
static uint32_t arena_touch(int id, float across) {
    (void)across;
    if (id == UI_YES || id == UI_NO) return yes = id == UI_YES, KEY_A;
    if (id < ITEMS) return entry = id, KEY_A;
    UiList *l = id < ERAS ? &items : &eras;
    int row = id & 0xff, to = id < ERAS ? ON_ITEMS : ON_ERAS;
    if (to == ON_ERAS && !owned(MM_TRAINING + items.cur)) return ui_shake(), 0;
    if (on == to && l->cur == row) return KEY_A;
    on = to, l->cur = row, mm_sound(MM_SOUND_CURSOR);
    return 0;
}
static void arena_done(int ok) {
    if (ok) mm_sound(MM_SOUND_TRADE), ui_close(0, 0); /* as the game: the monster is gone */
    else on = ON_MENU, ui_shake();
}

/* A value that ends at x: what it was, when it is another now; or that it will grow. */
static void value(int v, int was, int grows, float x, float y) {
    uint32_t c = was >= 0 && v < was ? MM_DOWN : grows || (was >= 0 && v > was) ? MM_UP : MM_WHITE;
    float n = mmd_number_right(v, x, y, c);
    if (c == MM_WHITE) return;
    mmd_triangle(x - n - 9, y + 3, c == MM_UP, c);
    if (was >= 0) mmd_number_right(was, x - n - 13, y, mml.dim);
}

float ui_monster(float x, float y, float w, float stage, int item, int hp) {
    const MmMonster *m = &D->monster;
    float pad = mmd.std ? 6 : 10, foot = y + stage - 16, r = x + w - pad, top = y + 4;
    mmd_panel(x, y, w, stage);
    if (m->state == MM_NO_MONSTER) {
        const uint32_t *t = A(A_NO_MONSTER);
        float tw = SDL_min(mmd_text_width(t), w - 8);
        mmd_text(t, x + (w - tw) / 2, y + stage / 2 - 5, tw, MM_WHITE);
        return stage;
    }
    mmd_fill(x + 1, foot, w - 2, 15, mml.mid), mmd_fill(x + 1, foot, w - 2, 1, mml.edge);
    if (m->message && stage >= 100) { /* its lines in the middle; over the monster, when it is there */
        const uint32_t *t = message();
        for (float ly = m->state == MM_AWAY ? y + (stage - 16) / 2 - 5 : y + 8;; ly += 13) {
            float tw = SDL_min(mmd_text_width(t), w - 8);
            mmd_text(t, x + (w - tw) / 2, ly, tw, MM_WHITE);
            top = ly + 13;
            while (*t != MMT_END && *t != MMT_BREAK) t++;
            if (*t++ == MMT_END) break;
        }
    }
    if (m->state != MM_AWAY) mmd_monster(m, x + w / 2, foot + 6, foot + 6 - top);
    y += stage + 6;
    float h = item ? 64 : 48;
    mmd_panel(x, y, w, h);
    mmd_text(mm_text(MMT_ARENA_MON, m->name), x + pad, y + 8, w - 2 * pad - 18, MM_WHITE);
    if (m->element < 4) mmd_art_at(MM_ELEMENT + m->element, 0, r - 7, y + 12);
    mmd_text(label(A_HP), x + pad, y + 22, 0, mml.dim), value(m->hp, m->hp_was, hp, r, y + 22);
    char s[24];
    SDL_snprintf(s, sizeof s, "%d (%d)", m->wins, m->wins_now);
    mmd_text(label(A_WINS), x + pad, y + 35, 0, mml.dim), mmd_text_right(mm_words(s), r, y + 35, 0, MM_WHITE);
    if (item) {
        float n = mmd_text(label(A_ITEM), x + pad, y + 49, 0, mml.dim) + 6;
        mmd_text_right(mm_item_name(item), r, y + 49, w - 2 * pad - n, MM_WHITE);
    }
    return stage + 6 + h;
}

enum { TRAIT_H = 17 };
static float traits(float x, float y, float w, int grow) {
    float pad = mmd.std ? 5 : 8, h = MM_TRAITS * TRAIT_H + 6;
    mmd_panel(x, y, w, h);
    for (int i = 0; i < MM_TRAITS; i++) {
        float ty = y + 7 + (float)(i * TRAIT_H);
        mmd_art_at(trait_art[i], 0, x + pad + 5.5f, ty + 5);
        value(D->monster.trait[i], D->monster.was[i], grow >> i & 1, x + w - pad, ty);
        mmd_text(A(trait_name[i]), x + pad + 16, ty, w - 2 * pad - (D->monster.was[i] >= 0 ? 60 : 42), mml.dim);
    }
    return h;
}

static void few_traits(float x, float y, float w, int grow) {
    float half = w / 2, step = 18;
    mmd_panel(x, y, w, MM_TRAITS / 2 * step + 4);
    for (int i = 0; i < MM_TRAITS; i++) {
        float tx = x + (i % 2 ? half : 0), ty = y + 7 + (float)(i / 2) * step;
        mmd_art_at(trait_art[i], 0, tx + 13, ty + 5);
        value(D->monster.trait[i], D->monster.was[i], grow >> i & 1, tx + half - 10, ty);
    }
}

static void techs(float x, float y, float w) {
    float pad = mmd.std ? 5 : 8, ty = y + 8;
    mmd_panel(x, y, w, 64);
    mmd_text(label(A_TECHS), x + pad, ty, w - 2 * pad, mml.dim);
    if (!D->monster.tech[0].name) mmd_text(mm_words("---"), x + pad, ty + 14, 0, mml.dim);
    for (int i = 0; i < 3 && D->monster.tech[i].name; i++) {
        ty += 14;
        if (D->monster.tech[i].element < 4) mmd_art_scaled(MM_ELEMENT + D->monster.tech[i].element, 0, x + w - pad - 12, ty - 1, 0.75f);
        mmd_text(mm_text(MMT_ARENA_TECH, D->monster.tech[i].name), x + pad, ty, w - 2 * pad - 16, MM_WHITE);
    }
}

/* A row of the two lists: how it lies, and the x of its words. */
static float row(const UiList *l, int i, int with, int id, float x, float y, float w) {
    int chosen = i == l->cur && on >= with, here = i == l->cur && on == with;
    ui_touch(id + i, x, y, w, ROW_H);
    if (here) mmd_lit(x + 1, y, w - 2, ROW_H);
    else if (chosen) mmd_fill(x + 1, y, w - 2, ROW_H, mml.lit);
    return x + (mmd.std ? 6 : 10) + (here ? ui_shaken() : 0);
}
static void training(float x) {
    int std = mmd.std, last, item = MM_TRAINING + items.cur, e = era();
    float y = TOP, gap = page_gap(), iw = std ? 158 : 186, ew = std ? 132 : 190, cw = page_w() - iw - ew - 2 * gap, ex = x + iw + gap, cx = ex + ew + gap, off;
    ui_list_begin(&items, x, y, iw, MM_TRAININGS, &last, &off);
    for (int i = 0; i < MM_TRAININGS; i++) {
        int n = owned(MM_TRAINING + i);
        float ry = y + 1 + (float)(i * ROW_H), r = x + iw - (std ? 6 : 10), nx = row(&items, i, ON_ITEMS, ITEMS, x, ry, iw);
        uint32_t color = n && (on == ON_ITEMS || i == items.cur) ? MM_WHITE : mml.dim;
        mmd_number_right(n, r, ry + ROW_Y, color);
        if (mm_training_element[i] >= 0) mmd_art_at(MM_ELEMENT + mm_training_element[i], 0, r - 28, ry + ROW_Y + 5);
        mmd_text(mm_item_name(MM_TRAINING + i), nx, ry + ROW_Y, r - 38 - nx, color);
    }
    ui_list_end(&items, x, y, iw, MM_TRAININGS);
    ui_list_begin(&eras, ex, y, ew, MM_ERAS, &last, &off);
    for (int i = 0; i < MM_ERAS; i++) {
        int of = MM_ERAS - 1 - i, there = known(of);
        float ry = y + 1 + (float)(i * ROW_H), r = ex + ew - (std ? 6 : 10), nx = row(&eras, i, ON_ERAS, ERAS, ex, ry, ew), a = mmd_alpha(on == ON_ERAS ? 1 : 0.55f);
        uint32_t color = there && on == ON_ERAS ? MM_WHITE : mml.dim;
        if (there && trains[of] >= TRAINS_HP) r -= mmd_text_right(label(trains[of] == TRAINS_HP ? A_HP : A_TECHS), r, ry + ROW_Y, 0, color) + 4;
        for (int t = MM_TRAITS - 1; there && t >= 0; t--) if (trains[of] >> t & 1) mmd_art_at(trait_art[t], 0, r - 5.5f, ry + ROW_Y + 5), r -= 17;
        mmd_alpha(a);
        mmd_text(A(there ? A_ERA + of : A_UNKNOWN), nx, ry + ROW_Y, r - nx, color);
    }
    ui_list_end(&eras, ex, y, ew, MM_ERAS);
    int grow = on == ON_ERAS && known(e) ? trains[e] : 0;
    int short_ = mmd.touch && !std; /* the traits under the eras, by their icons alone */
    y += ui_monster(cx, y, cw, short_ ? (float)FULL_H - 70 : 72, on == ON_ERAS ? item : 0, (grow & TRAINS_HP) != 0) + 6;
    if (short_) few_traits(ex, TOP + ui_list_height(MM_ERAS, MM_ERAS) + 6, ew, grow);
    else traits(cx, y, cw, grow);
    if (on == ON_ERAS) mmd_cursor(ex - 13, TOP + ROW_Y + (float)(eras.cur * ROW_H));
    else mmd_cursor(x - 13, TOP + ROW_Y + (float)(items.cur * ROW_H));
}

static void arena_draw(void) {
    int std = mmd.std, train = on == ON_ITEMS || on == ON_ERAS;
    float t = ui_top(A(train ? A_TRAIN : A_TITLE));
    if (D->monster.state != MM_NO_MONSTER) mmd_text(mm_text(MMT_ARENA_MON, D->monster.name), ui_separator(t), BAR_Y, 0, MM_WHITE);
    mmd_page(1);
    float x = page_x(), y = TOP, gap = page_gap();
    if (train) training(x);
    else {
        float mw = std ? 87 : 103, rw = std ? 142 : 190, sx = x + mw + gap, sw = page_w() - mw - rw - 2 * gap;
        for (int i = 0; i < ENTRIES; i++) {
            float ey = y + (float)i * 32, ex = x + (i == entry ? 3 + ui_shaken() : 0), a;
            ui_touch(i, x - 10, ey - 2, mw + 14, 32);
            if (i == entry) mmd_lit(ex, ey, mw, 28);
            else mmd_panel(ex, ey, mw, 28);
            a = mmd_alpha(away() ? 0.45f : 1);
            mmd_text(A(i == TRAIN ? A_TRAIN : A_RELEASE), ex + (std ? 6 : 10), ey + 9, mw - (std ? 10 : 16), MM_WHITE);
            mmd_alpha(a);
        }
        ui_monster(sx, y, sw, 140, D->monster.item, 0);
        techs(sx + sw + gap, y + traits(sx + sw + gap, y, rw, 0) + 6, rw);
        mmd_cursor(x - 13, y + 8 + (float)entry * 32);
    }
    const uint32_t *line = on == ON_ITEMS ? A(A_ITEM_LINE + items.cur) : on == ON_ERAS ? A(known(era()) ? A_ERA_LINE + era() : A_UNKNOWN) : A(entry == TRAIN ? A_TRAIN_LINE : A_RELEASE_LINE);
    ui_foot_usual(line, on == ON_ITEMS ? !owned(MM_TRAINING + items.cur) : on == ON_ERAS ? !known(era()) : away());
    if (on == ON_QUESTION) ui_question((const uint32_t *[]){A(A_QUESTION)}, 1, yes, 0);
}
const Page arena_page = {arena_open, arena_key, arena_draw, arena_done, arena_touch, NULL, NULL, NULL};
