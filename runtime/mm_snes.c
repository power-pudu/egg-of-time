/* The SNES style's menu pages: that version's menu, place by place, from this game's state; what it did not have (the
 * members that wait, more of the settings) in the same windows. */
#include "mm_snes.h"

#include <math.h>
#include <string.h>

#include "display.h"
#include "ui_text.h"

#define YELLOW SNES_YELLOW
#define DIM SNES_DIM
#define RH SNES_ROW
#define BETTER 0x39e7f7
enum { TOP_Y = 16, FOOT_Y = 208, PAGE_H = FOOT_Y - TOP_Y };

/* ---- shared ---- */

int snes_behind;
static float frames;  /* how many 60ths since the picture before */
static int still;     /* pictures until they glide: a page just opened has them in place */

const uint32_t *snes_word(const char *en, int s) { return display_ui_language() == LANGUAGE_ID_ENGLISH ? mm_words(en) : T(s); }
static int english(void) { return display_ui_language() == LANGUAGE_ID_ENGLISH; }
void snes_put(const char *s, float x, float y, uint32_t color) { mmd_snes_text(mm_words(s), x, y, 0, color); }
#define put snes_put
void snes_number(int v, float x, float y, uint32_t color) {
    char s[16];
    SDL_snprintf(s, sizeof s, "%d", v);
    mmd_snes_right(s, x, y, color);
}
#define num snes_number
void snes_middle(const uint32_t *t, float cx, float y, float max_w, uint32_t color) {
    float w = mmd_text_width(t);
    if (max_w > 0) w = SDL_min(w, max_w);
    mmd_text(t, roundf(cx - w / 2), y, max_w, color);
}
float snes_typed(const uint32_t *t, float x, float y, float w, int centred) {
    static uint32_t was, since;
    uint32_t some[MMT_CAP + 1], key;
    int n = 0;
    if (snes_behind) return 0;
    while (n < MMT_CAP && t[n] != MMT_END) some[n] = t[n], n++;
    some[n] = MMT_END, key = SDL_crc32(1, some, (size_t)n * 4);
    if (key != was) was = key, since = mmd.now;
    int there = (int)((mmd.now - since) / 16) + 1;
    float all = mmd_text_width(some);
    if (all > w) there = n, all = w; /* narrowed: at once, or its letters would move */
    if (there < n) some[there] = MMT_END;
    mmd_text(some, centred ? roundf(x - all / 2) : x, y, w, MM_WHITE);
    return there < n ? 0 : all;
}
static void line(const uint32_t *t, float x, float y, float w) { snes_typed(mm_letters(t), x, y, w, 0); }
void snes_hand(float x, float y) { if (!snes_behind) mmd_snes_hand(x + ui_shaken(), y, 0); }
void snes_hand_left(float x, float y) { if (!snes_behind) mmd_snes_hand(x + ui_shaken(), y, 1); }
void snes_up_down(float x, float y, int up, int down) { /* 9 wide, 7 tall: the point first, or last */
    for (int i = 0; i < 7; i++) {
        float half = (float)((i * 2 + 1) / 3);
        if (up) mmd_fill(x + 4 - half, y - 7 + (float)i, 1 + 2 * half, 1, i == 6 ? 0x9c9ca5 : MM_WHITE);
        if (down) mmd_fill(x + 4 - half, y + 7 - (float)i, 1 + 2 * half, 1, i == 6 ? 0x9c9ca5 : MM_WHITE);
    }
}
#define up_down snes_up_down
void snes_back(void) {
    if (snes_behind) return;
    still = 0;
    if (!mmd.touch) return;
    float w = 56, h = 32, x = 256 + (mmd.ox - w) / 2, y = 176;
    if (mmd.ox < w + 4) x = 184, h = SDL_clamp(floorf((mmd.oy + 16) / 8) * 8, 16, 32), y = 224 + mmd.oy - h - (mmd.oy > 24 ? (mmd.oy + 16 - h) / 2 : 0);
    mmd_snes_window((int)x, (int)y, (int)w, (int)h, 0, (int)h, 0);
    snes_middle(T(T_BACK), x + w / 2, y + h / 2 - 5, w - 8, MM_WHITE);
    ui_touch(UI_KEYS | KEY_B, x - 8, y - 8, w + 16, h + 24);
}
int snes_fit(float h) { return (int)((h - 8) / (float)RH); }
int snes_list(UiList *l, float x, float y, float w, float h, int *last, float *top) {
    int fit = snes_fit(h);
    float off;
    mmd_clip(x, y + 4, w, h - 8), ui_touch(UI_LIST, x, y, w, h);
    l->h = (float)RH, l->wide = 1;
    if (snes_behind || still) l->ms = 0;
    int first = ui_list_rows(l, fit, last, &off);
    *top = y + 4 - off + (float)(RH - 8) / 2;
    return first;
}
void snes_list_end(UiList *l, float x, float y, float w, float h) {
    int fit = snes_fit(h);
    if (mmd.touch) ui_list_end(l, x, y + 3, w, fit);
    else mmd_clip(0, 0, 0, 0);
}
void snes_more(const UiList *l, float x, float y, float h) {
    if (!mmd.touch) up_down(x, y, l->top > 0, l->top + snes_fit(h) < l->n);
}
static void to(float *v, float want, float speed) { /* evenly: so many pixels in a 60th */
    *v = snes_behind || still ? want : *v + SDL_clamp(want - *v, -speed * frames, speed * frames);
}
static void begin(void) { /* a page's picture */
    static uint32_t was;
    frames = (float)SDL_min(mmd.now - was, 100u) * 0.06f, was = mmd.now;
}

/* Name and level, HP, MP: at the SNES's 8 a line. use: as it would leave them. */
static void vitals(int c, float x, float y, uint32_t color, const MmUse *use, int pays) {
    const MmChar *m = &D->ch[c];
    char s[24];
    int hp = m->hp, mp = m->mp - pays;
    if (use) hp = SDL_min(hp + use->hp, m->hp_max), mp = SDL_min(mp + use->mp, m->mp_max);
    mmd_snes_text(mm_char_name(c), x, y, 40, color);
    SDL_snprintf(s, sizeof s, "LV%2d", m->level), put(s, x + 48, y, color);
    put("HP", x, y + 8, color), num(hp, x + 48, y + 8, hp > m->hp ? BETTER : color), SDL_snprintf(s, sizeof s, "/%3d", m->hp_max), put(s, x + 48, y + 8, color);
    put("MP", x, y + 16, color), num(mp, x + 48, y + 16, mp > m->mp ? BETTER : mp < m->mp ? YELLOW : color), SDL_snprintf(s, sizeof s, "/%3d", m->mp_max), put(s, x + 48, y + 16, color);
}
static void piece_icon(int item, int c, float x, float y, uint32_t color) {
    static const int8_t of[] = {0, SNES_ARMOR, SNES_HELM, SNES_RING, -1, -1};
    int kind = MM_KIND(item);
    if (kind == MM_WEAPON) for (int i = 0; c < 0 && i < 7; i++) if (mmr_can_wear(i, item)) c = i;
    if (of[kind] >= 0) mmd_snes_small(kind == MM_WEAPON ? SNES_WEAPON + SDL_max(c, 0) : of[kind], x, y, color);
}
static uint32_t changed(int now, int then, uint32_t color) { return then > now ? BETTER : then < now ? DIM : color; }
static void powers(int c, float x, float y, uint32_t color, const int *then) {
    const MmChar *m = &D->ch[c];
    int a = m->stat[MM_ATTACK], d = m->stat[MM_DEFENSE], a2 = then ? then[MM_ATTACK] : a, d2 = then ? then[MM_DEFENSE] : d;
    mmd_snes_small(SNES_WEAPON + c, x + 8, y, color), num(a2, x + 40, y, changed(a, a2, color));
    mmd_snes_small(SNES_SHIELD, x + 48, y, color), num(d2, x + 80, y, changed(d, d2, color));
}
static int member_at(int i) { /* of those there are, in the party's order */
    for (int k = 0; k < 9; k++) if (D->place[k] >= 0 && !i--) return D->place[k];
    return -1;
}

/* The three an item or a tech is used on, over the right side from y on. */
enum { TARGET = 0x400 }; /* ui_touch: + the place */
static int next_place(int from, int by) {
    for (int i = 0; i < 3; i++) {
        from = (from + by + 3) % 3;
        if (D->place[from] >= 0) return from;
    }
    return 0;
}
static void targets(int y, const MmUse *use, int at, int payer, int cost) {
    static const char *const names[] = {[MM_STRENGTH] = "PWR.", [MM_MAGIC] = "MAG.", [MM_SPEED] = "SPD."};
    for (int i = 0; i < 3; i++) {
        int c = D->place[i], on = use->all || i == at;
        if (c < 0) continue;
        mmd_snes_window(112, y, 128, 48, 0, 48, !on);
        vitals(c, 128, (float)y + 8, on ? MM_WHITE : DIM, on ? use : NULL, c == payer ? cost : 0);
        mmd_does(c, D->ch[c].hp <= D->ch[c].hp_max / 10 ? MM_KNEELS : -1, mmd.now, 226, (float)y + 40);
        if (use->stat >= 0) {
            int v = D->ch[c].stat[use->stat], then = on ? SDL_min(v + 1, use->stat == MM_SPEED ? 16 : 99) : v;
            if (english()) put(names[use->stat], 128, (float)y + 32, on ? MM_WHITE : DIM);
            else mmd_art_at(MM_STAT + use->stat, 0, 134, (float)y + 36);
            num(then, 208, (float)y + 32, changed(v, then, on ? MM_WHITE : DIM));
        }
        ui_touch(TARGET + i, 112, (float)y, 128, 48);
        if (on) snes_hand(106, (float)y + 20);
        y += 48;
    }
}

/* ---- the first page: the icons over the page each opens ---- */

static const uint8_t entries[] = {MM_EQUIPMENT, MM_INVENTORY, MM_TECHS, MM_CONFIG, MM_PARTY, MM_BESTIARY, MM_SAVE};
enum { ENTRIES = 7 };
static int cur;

static int big(void) { return mmd.touch || display_both_shown(); }
static void behind(void) { if (ui_page_of(entries[cur])->open) ui_page_of(entries[cur])->open(); }
/* With the menu's cursor memory off (Config), it opens at its first entry, and choosing another one forgets the pages' places. */
static void forget(void);
static void main_open(void) {
    if (ui_config(MM_CFG_MENU_MEMORY)) cur = 0, forget();
    behind();
}
static void choose(int i) {
    if (ui_config(MM_CFG_MENU_MEMORY)) forget();
    cur = i, behind();
}
static int movable(void) {
    int n = 0;
    for (int i = 0; i < 9; i++) n += D->place[i] >= 0 && !D->fixed[i];
    return n;
}
static void main_key(uint32_t k) {
    if (has(k, KEY_LEFT | KEY_L)) choose((cur + ENTRIES - 1) % ENTRIES);
    else if (has(k, KEY_RIGHT | KEY_R)) choose((cur + 1) % ENTRIES);
    else if (has(k, KEY_A)) {
        if ((entries[cur] == MM_SAVE && !D->can_save) || (entries[cur] == MM_PARTY && movable() < 2)) mm_sound(MM_SOUND_REFUSED);
        else mm_sound(MM_SOUND_CURSOR), ui_go(entries[cur]);
        return;
    } else {
        if (has(k, KEY_B | KEY_X)) ui_leave();
        return;
    }
    mm_sound(MM_SOUND_CURSOR);
}
static uint32_t main_touch(int id, float across) {
    (void)across;
    if (id != cur) choose(id);
    return KEY_A;
}
/* An entry's icon, or the page's own: the SNES's and the DS's four cut to be like them, or the DS's as they are. */
static void icon(int i, int dull, float cx, float cy, float k) {
    static const uint8_t ds[ENTRIES] = {1, 2, 3, 5, 6, 4, 7};
    int own = display_setting_get(SET_UI_ICONS), art = own ? MM_MICON + ds[i] : i < 3 ? MM_SNES + i : MM_MICON_CUT + ds[i];
    float w = mmd_art_width(art) * k, h = mmd_art_height(art) * k;
    mmd_art_scaled(art, dull, roundf(cx - w / 2), roundf(cy - h / 2), k);
}
static void popup(void) {
    int two = big(), cell = two ? 34 : display_setting_get(SET_UI_ICONS) ? 24 : 17; /* for a finger */
    float w = (float)(cell * ENTRIES + 28), h = two ? 64 : 47, x = 128 - w / 2, y = two ? 80 : 96, cy = y + h / 2, up = two ? 27 : 21;
    mmd_snes_popup(x, y, w, h);
    for (int i = 0; i < ENTRIES; i++) {
        int off = entries[i] == MM_SAVE && !D->can_save;
        float cx = x + 14 + (float)cell * ((float)i + 0.5f), a = mmd_alpha(off ? 0.5f : 1);
        icon(i, i != cur, cx, cy, two ? 1.5f : 1);
        mmd_alpha(a);
        if (i == cur) up_down(roundf(cx) - 5, cy - up, 0, 1), up_down(roundf(cx) - 5, cy + up, 1, 0);
        ui_touch(i, cx - (float)cell / 2, y, (float)cell, h);
    }
}
static void main_behind(void) {
    snes_behind = 1, ui_deaf(1);
    ui_page_of(entries[cur])->draw();
    snes_behind = 0, ui_deaf(0);
}
static void main_draw(void) {
    if (!display_both_shown()) main_behind();
    popup(), snes_back();
    still = 1;
}
static uint32_t main_above_key(void) { return SDL_crc32((uint32_t)cur, D, sizeof *D); }
const Page snes_main_page = {main_open, main_key, main_draw, NULL, main_touch, NULL, main_behind, main_above_key};

/* ---- status and what is worn ---- */

static const uint8_t slot_kind[] = {MM_WEAPON, MM_HELM, MM_ARMOR, MM_ACCESSORY};
static UiList crew = {.h = 48}, wear;
static uint16_t pieces[MM_BAG];
static int slot = -1, picking;
static float list_y, who_y, foot_y;
#define WHO member_at(crew.cur)
enum { MEMBER = 0x10, SLOT = 0x20, PIECE = 0x100 };

static void look(void) { wear = (UiList){.n = mmr_wearable(D, WHO, slot_kind[SDL_max(slot, 0)], pieces, MM_BAG)}; }
static void status_open(void) {
    crew.n = D->members;
    if (D->number == MM_EQUIPMENT) crew.cur = D->mode;
    crew.cur = SDL_clamp(crew.cur, 0, SDL_max(crew.n - 1, 0));
    slot = -1, picking = 0, still = 1;
}
static void status_key(uint32_t k) {
    crew.n = D->members;
    if (slot < 0) {
        if (has(k, KEY_B | KEY_X)) ui_leave();
        else if (has(k, KEY_A | KEY_RIGHT)) slot = 0, look(), mm_sound(MM_SOUND_CURSOR);
        else ui_snes_move(&crew, 3, k & (KEY_UP | KEY_DOWN));
    } else if (picking) {
        if (has(k, KEY_A)) ui_ask((MmReq){MM_REQ_EQUIP, WHO, slot_kind[slot], pieces[wear.cur]});
        else if (has(k, KEY_B)) picking = 0, mm_sound(MM_SOUND_CURSOR);
        else ui_snes_move(&wear, snes_fit(112), k);
    } else {
        if (has(k, KEY_UP | KEY_DOWN)) slot = (slot + (has(k, KEY_DOWN) ? 1 : 3)) % 4, look();
        else if (has(k, KEY_L | KEY_R)) crew.cur = (crew.cur + (has(k, KEY_R) ? 1 : crew.n - 1)) % crew.n, look();
        else if (has(k, KEY_A)) {
            if (!wear.n) {
                ui_shake();
                return;
            }
            picking = 1;
        } else if (has(k, KEY_B | KEY_LEFT)) slot = -1;
        else return;
        mm_sound(MM_SOUND_CURSOR);
    }
}
static uint32_t status_touch(int id, float across) {
    (void)across;
    if (id >= PIECE) {
        if (picking && wear.cur == id - PIECE) return KEY_A;
        picking = 1, wear.cur = id - PIECE;
    } else if (id >= SLOT) slot = id - SLOT, picking = 0, look();
    else if (slot >= 0) slot = -1, picking = 0;
    else if (crew.cur == id - MEMBER) return KEY_A;
    else crew.cur = id - MEMBER;
    mm_sound(MM_SOUND_CURSOR);
    return 0;
}
static void status_drag(int rows) {
    if (slot >= 0) ui_list_drag(&wear, snes_fit(112), rows);
    else ui_list_drag(&crew, 3, rows);
}
static void status_done(int ok) {
    if (ok) picking = 0, look(), mm_sound(MM_SOUND_EQUIP);
    else ui_shake();
}

static void stat_name(const char *en, int stat, float x, float y) {
    if (english()) put(en, x, y, MM_WHITE);
    else mmd_art_at(MM_STAT + stat, 0, x + 6, y + 4);
}
static void right_side(int c, const int *then) { /* a member's; then: its stats with something else worn */
    static const int8_t element[] = {3, 1, 0, -1, 1, -1, 2};
    static const char *const names[] = {"Fire", "Water", "Shadow", "Lightning"};
    static const struct { const char *name; uint8_t stat; } rows[] = {
        {"PWR.", MM_STRENGTH}, {"SPD.", MM_SPEED}, {"HIT", MM_ACCURACY}, {"EV.", MM_EVASION}, {"MAG.", MM_MAGIC}, {"STAM.", MM_STAMINA}, {"M DEF.", MM_MDEFENSE}};
    const MmChar *m = &D->ch[c];
    char s[16];
    /* by touch the pieces are further apart */
    float step = mmd.touch ? 18 : 12, py = 80, sy = mmd.touch ? 149 : 132, ss = mmd.touch ? 10 : 12, ey = mmd.touch ? 188 : 184;
    mmd_snes_window(112, TOP_Y, 128, PAGE_H, 0, PAGE_H, 0);
    mmd_art(MM_FACE + c, 0, 120, 26);
    int e = element[c];
    if (e >= 0 && display_setting_get(SET_UI_ELEMENTS)) mmd_art(MM_KANJI + e, 0, 176, 24); /* as the Japanese version */
    else if (e >= 0) {
        int own = english() && mmd_snes_plate(e, 176, 24); /* the player's has the word on it */
        if (!english()) mmd_art(MM_PLATE + e, 0, 176, 24), mmd_art(MM_ELEMENT + e, 0, 192, 24);
        else if (!own) snes_middle(mm_words(names[e]), 200, 27, 46, e == 3 ? 0x4a1808 : e == 0 ? 0xffb552 : MM_WHITE);
    }
    mmd_snes_text(mm_char_name(c), 176, 48, 56, MM_WHITE);
    SDL_snprintf(s, sizeof s, english() ? "LEVEL%2d" : "LV %2d", m->level), put(s, 176, 64, MM_WHITE);
    for (int i = 0; i < 4; i++) {
        float y = py + step * (float)i;
        int off = slot >= 0 && slot != i && !snes_behind, item = m->gear[slot_kind[i]];
        piece_icon(item, c, 136, y, off ? DIM : MM_WHITE);
        mmd_snes_text(mm_item_name(item), 144, y, 88, off ? DIM : MM_WHITE);
        ui_touch(SLOT + i, 112, y - (step - 8) / 2, 128, step);
    }
    for (int i = 0; i < 7; i++) {
        int now = m->stat[rows[i].stat], v = then ? then[rows[i].stat] : now, right = i & 1;
        float x = right ? 176 : 120, y = sy + ss * (float)(i / 2);
        stat_name(rows[i].name, rows[i].stat, x, y);
        num(v, i == 6 || right ? 232 : 168, y, changed(now, v, MM_WHITE));
    }
    mmd_snes_text(snes_word("EXP", T_EXP), 120, ey, 48, MM_WHITE), num(m->exp, 232, ey, MM_WHITE);
    mmd_snes_text(snes_word("NEXT", T_NEXT), 120, ey + 8, 48, MM_WHITE), num(m->exp_next, 232, ey + 8, MM_WHITE);
}

static void status_draw(void) {
    begin();
    crew.n = D->members, crew.cur = SDL_clamp(crew.cur, 0, SDL_max(crew.n - 1, 0));
    int c = WHO, last, then[MM_STATS], compare = slot >= 0 && picking && wear.n;
    float off;
    if (c < 0) return;
    if (still || snes_behind) crew.ms = 0;
    int first = ui_list_rows(&crew, 3, &last, &off);
    float place = TOP_Y + 48 * (float)crew.cur - off;
    to(&list_y, slot < 0 ? FOOT_Y + 32 : picking ? 64 : 96, slot < 0 || list_y > 96 ? 6 : 4), to(&who_y, slot < 0 ? place : TOP_Y, 6), to(&foot_y, compare ? 176 : FOOT_Y, 4);
    if (slot < 0 && list_y >= FOOT_Y) who_y = place;
    if (compare) mmr_preview(D, c, pieces[wear.cur], then);

    if (list_y > 96) { /* the members, the time and the gold */
        char s[24];
        mmd_clip(16, TOP_Y, 96, 144), ui_touch(slot < 0 ? UI_LIST : SLOT - 1, 16, TOP_Y, 96, 144);
        for (int i = first; i < last; i++) {
            int k = member_at(i), on = i == crew.cur;
            float y = TOP_Y + 48 * (float)i - off;
            if (k < 0 || (on && slot >= 0)) continue;
            mmd_snes_window(16, (int)y, 96, 48, 48 * SDL_clamp(i - crew.top, 0, 2), PAGE_H, !on && !snes_behind);
            vitals(k, 24, y + 8, on || snes_behind ? MM_WHITE : DIM, NULL, 0), powers(k, 24, y + 32, on || snes_behind ? MM_WHITE : DIM, NULL);
            ui_touch(MEMBER + i, 16, y, 96, 48);
        }
        mmd_clip(0, 0, 0, 0);
        mmd_snes_window(16, 160, 96, 48, 144, PAGE_H, 0);
        SDL_snprintf(s, sizeof s, "%d:%02d", D->seconds / 3600, D->seconds / 60 % 60);
        mmd_snes_text(snes_word("TIME", T_TIME), 25, 176, 34, MM_WHITE), mmd_snes_right(s, 104, 176, MM_WHITE);
        SDL_snprintf(s, sizeof s, "%dG", D->gold), mmd_snes_right(s, 104, 192, MM_WHITE);
    }
    right_side(c, compare ? then : NULL);
    if (slot < 0) up_down(108, 27, crew.top > 0, crew.top + 3 < crew.n); /* over the edge of both windows */
    if (slot >= 0 || list_y < FOOT_Y + 32) { /* what there is for the slot rises over them */
        float seen = SDL_min(foot_y, FOOT_Y), h = 112, name_y = list_y - 32;
        int k = SDL_max(slot, 0);
        static const char *const names[] = {"Weapon", "Helmet", "Armor", "Accessory"};
        const uint32_t *t = snes_word(names[k], T_TABS + 1 + k);
        #define SEEN mmd_clip(16, 64, 96, seen - 64)
        SEEN;
        mmd_snes_window(16, (int)name_y, 96, 32, 48, PAGE_H, 0), mmd_snes_window(16, (int)list_y, 96, (int)h, 80, PAGE_H, 0);
        if (english()) mmd_snes_text(t, 64 - 4 * (float)strlen(names[k]), roundf(name_y) + 12, 0, MM_WHITE);
        else snes_middle(t, 64, roundf(name_y) + 11, 84, MM_WHITE);
        float top;
        int from = snes_list(&wear, 16, roundf(list_y), 96, h, &last, &top);
        float y0 = SDL_max(roundf(list_y) + 4, 64), y1 = SDL_min(roundf(list_y) + h - 4, seen);
        mmd_clip(16, y0, 96, SDL_max(y1 - y0, 0.01f));
        for (int i = from; i < last; i++) {
            float y = top + (float)(RH * i);
            mmd_snes_text(mm_item_name(pieces[i]), 24, y, mmd.touch && wear.n > snes_fit(h) ? 62 : 80, MM_WHITE);
            ui_touch(PIECE + i, 16, y - (float)(RH - 8) / 2, 96, (float)RH);
        }
        if (!wear.n) put("-----", 24, top, DIM);
        snes_list_end(&wear, 16, roundf(list_y), 96, h);
        snes_more(&wear, 104, roundf(list_y) + 6, h);
        mmd_snes_window(16, (int)roundf(who_y), 96, 48, 0, PAGE_H, 0);
        vitals(c, 24, roundf(who_y) + 8, MM_WHITE, NULL, 0), powers(c, 24, roundf(who_y) + 32, MM_WHITE, compare ? then : NULL);
        if (foot_y < FOOT_Y) {
            mmd_clip(16, foot_y, 224, FOOT_Y - foot_y);
            mmd_snes_window(16, (int)roundf(foot_y), 224, 32, 0, 32, 0);
            if (compare) line(mm_item_line(pieces[wear.cur]), 24, roundf(foot_y) + 11, 208);
            mmd_clip(0, 0, 0, 0);
        }
        if (compare) snes_hand(10, top + (float)(RH * wear.cur));
    }
    if (slot < 0) snes_hand(10, place + 21);
    else if (!picking) snes_hand(122, 80 + (mmd.touch ? 18 : 12) * (float)slot);
    snes_back();
}
const Page snes_status_page = {status_open, status_key, status_draw, status_done, status_touch, status_drag, NULL, NULL};

/* ---- the items ---- */

enum { ON_BAR, IN_LIST, USING, SHOWING /* who can wear it */ };
static int depth, on_sort, held = -1, target; /* held: the item taken up, to be used (it again) or moved (another) */
static UiList goods;
static struct { uint16_t item, place; uint8_t count; } own[MM_BAG];

static void gather(void) {
    static const uint8_t kinds[] = {MM_CONSUMABLE, MM_KEY_ITEM, MM_WEAPON, MM_ARMOR, MM_HELM, MM_ACCESSORY};
    goods.n = 0;
    for (size_t k = 0; k < SDL_arraysize(kinds); k++)
        for (int i = 0; i < MM_BAG; i++) {
            int item = D->bag[i].item;
            if (!item || !D->bag[i].count || MM_KIND(item) != kinds[k]) continue;
            own[goods.n].item = (uint16_t)item, own[goods.n].place = (uint16_t)i, own[goods.n++].count = D->bag[i].count;
        }
    goods.cur = SDL_clamp(goods.cur, 0, SDL_max(goods.n - 1, 0));
}
static void items_open(void) { gather(), depth = ON_BAR, on_sort = 0, held = -1, still = 1; }
static int usable(MmUse *u) { return goods.n && mmr_item_use(D, own[goods.cur].item, u); }
static void items_key(uint32_t k) {
    MmUse u = {0};
    int can = usable(&u);
    if (depth == SHOWING) {
        if (!has(k, KEY_A | KEY_B)) return;
        depth = IN_LIST;
    } else if (depth == USING) {
        if (has(k, KEY_A)) {
            ui_ask((MmReq){MM_REQ_ITEM, own[goods.cur].item, target, 0});
            return;
        }
        if (has(k, KEY_B)) depth = IN_LIST;
        else if (has(k, KEY_UP | KEY_DOWN) && !u.all) target = next_place(target, has(k, KEY_DOWN) ? 1 : -1);
        else return;
    } else if (depth == IN_LIST) {
        if (has(k, KEY_UP | KEY_DOWN | KEY_L | KEY_R)) {
            ui_snes_move(&goods, snes_fit(128), k);
            return;
        }
        if (has(k, KEY_A)) {
            if (held < 0) held = goods.cur;
            else if (held != goods.cur) {
                ui_ask((MmReq){MM_REQ_MOVE, own[held].place, own[goods.cur].place, 0});
                return;
            } else {
                held = -1;
                if (can) depth = USING, target = next_place(-1, 1);
                else if (MM_KIND(own[goods.cur].item) <= MM_ACCESSORY) depth = SHOWING;
            }
        } else if (has(k, KEY_B)) {
            if (held >= 0) held = -1;
            else depth = ON_BAR;
        } else return;
    } else if (has(k, KEY_B | KEY_X)) {
        ui_leave();
        return;
    } else if (has(k, KEY_LEFT | KEY_RIGHT)) on_sort = !on_sort;
    else if (has(k, KEY_A | KEY_DOWN) && goods.n) {
        if (on_sort && has(k, KEY_A)) ui_ask((MmReq){MM_REQ_SORT, -1, 0, 0});
        else depth = IN_LIST;
    } else return;
    mm_sound(MM_SOUND_CURSOR);
}
enum { BAR = 0x500, GOOD = 0x1000 };
static uint32_t items_touch(int id, float across) {
    MmUse u = {0};
    (void)across;
    if (id >= GOOD) {
        int was = goods.cur, in = depth == IN_LIST;
        depth = IN_LIST, goods.cur = id - GOOD;
        if (in && held >= 0) return KEY_A;
        if (in && was == goods.cur) {
            held = was; /* at once: a second tap uses it */
            return KEY_A;
        }
    } else if (id >= BAR) {
        depth = ON_BAR, held = -1, on_sort = id - BAR;
        return KEY_A;
    } else if (id >= TARGET) {
        usable(&u);
        if (!u.all) target = id - TARGET;
        return KEY_A;
    }
    mm_sound(MM_SOUND_CURSOR);
    return 0;
}
static void items_drag(int rows) { if (depth < USING) ui_list_drag(&goods, snes_fit(128), rows), depth = goods.n ? IN_LIST : ON_BAR; }
static void items_done(int ok) {
    int item = goods.n ? own[goods.cur].item : 0;
    held = -1, on_sort = 0;
    if (!ok) {
        ui_shake();
        return;
    }
    gather();
    if (depth == USING && (!goods.n || own[goods.cur].item != item)) depth = goods.n ? IN_LIST : ON_BAR; /* the last one */
}
static void bearers(int item) {
    int power = mmr_power(item);
    mmd_snes_window(112, 80, 128, 128, 0, 128, 0), ui_touch(UI_KEYS | KEY_A, 112, 80, 128, 128);
    snes_middle(english() ? mm_words("Can be used by:") : mm_item_name(item), 176, 92, 112, MM_WHITE);
    for (int i = 0, k = 0; i < 9; i++) {
        int c = D->place[i];
        if (c < 0 || !mmr_can_wear(c, item)) continue;
        mmd_snes_text(mm_char_name(c), k % 2 ? 184 : 128, 112 + 12 * (float)(k / 2), 48, MM_WHITE);
        k++;
    }
    if (power >= 0) piece_icon(item, -1, 128, 168, MM_WHITE), num(power, 168, 168, MM_WHITE);
    const uint32_t *t = mm_item_effect(item);
    for (int row = 0; row < 2 && *t != MMT_END; row++, t++) { /* its lines */
        mmd_text(t, 128, 180 + 11 * (float)row, 104, MM_WHITE);
        while (*t != MMT_END && *t != MMT_BREAK) t++;
        if (*t == MMT_END) break;
    }
}
static void items_draw(void) {
    static const char *const kinds[] = {"WEAPON", "ARMOR", "HELMET", "ACCESSORY", "ITEM", "KEY ITEM"};
    static const uint8_t strings[] = {T_TABS + 1, T_TABS + 3, T_TABS + 2, T_TABS + 4, T_TABS, T_TABS + 5};
    begin();
    mmd_snes_window(16, 16, 224, 32, 0, 32, 0), mmd_snes_window(16, 48, 224, 32, 0, 32, 0), mmd_snes_window(16, 80, 224, 128, 0, 128, 0);
    icon(1, 0, 32, 32, 1);
    mmd_snes_text(mm_words(ui_text("Use/Move")), 56, 28, 80, depth == ON_BAR || !on_sort ? MM_WHITE : DIM);
    mmd_snes_text(snes_word("Organize", T_SORT), 152, 28, 80, MM_WHITE);
    ui_touch(BAR, 48, 16, 90, 32), ui_touch(BAR + 1, 140, 16, 100, 32);
    MmUse u = {0};
    int last, first, all = goods.n > snes_fit(128);
    float top;
    first = snes_list(&goods, 16, 80, 224, 128, &last, &top);
    for (int i = first; i < last; i++) {
        int item = own[i].item, kind = MM_KIND(item);
        MmUse each;
        float y = top + (float)(RH * i);
        piece_icon(item, -1, 40, y, MM_WHITE);
        mmd_snes_text(mm_item_name(item), 48, y, 80, kind == MM_CONSUMABLE && mmr_item_use(D, item, &each) ? YELLOW : MM_WHITE);
        put(":", 128, y, MM_WHITE), num(own[i].count, 152, y, MM_WHITE);
        mmd_snes_text(snes_word(kinds[kind], strings[kind]), 160, y, mmd.touch && all ? 60 : 72, MM_WHITE);
        ui_touch(GOOD + i, 16, y - (float)(RH - 8) / 2, 224, (float)RH);
    }
    snes_list_end(&goods, 16, 80, 224, 128);
    snes_more(&goods, 236, 97, 128);
    if (depth != ON_BAR && goods.n) {
        float y = top + (float)(RH * goods.cur) + 1;
        line(mm_item_line(own[goods.cur].item), 24, 59, 208);
        if (depth == USING) {
            usable(&u);
            if (own[goods.cur].item == 0x400d) u = (MmUse){0, 0, -1, 0}; /* what an Ambrosia does is not known before */
            targets(64, &u, target, -1, 0);
        } else if (depth == SHOWING) bearers(own[goods.cur].item);
        else {
            if (held >= first && held < last && held != goods.cur) snes_hand(29, top + (float)(RH * held) + 1);
            if (held == goods.cur) snes_hand(29, y);
            snes_hand(27, y);
        }
    } else snes_hand(on_sort ? 134 : 38, 29);
    snes_back();
}
const Page snes_items_page = {items_open, items_key, items_draw, items_done, items_touch, items_drag, NULL, NULL};

/* ---- the techs ---- */

static int group, deep; /* deep: 0 a member, 1 the list, 2 used on */
static uint32_t cast_ms; /* when it was used */
static UiList team, list;
static uint8_t ids[80];
#define WHOSE member_at(team.cur)
enum { GROUP = 0x500 };

static void study(void) { list = (UiList){.n = mmr_techs(D, WHOSE, group, ids, SDL_arraysize(ids))}; }
static int any(int g) {
    uint8_t one;
    return !g || mmr_techs(D, WHOSE, g, &one, 1);
}
static void techs_open(void) {
    team.h = 48, team.n = D->members, team.cur = SDL_clamp(team.cur, 0, SDL_max(team.n - 1, 0)), deep = 0, cast_ms = 0, still = 1;
    if (!any(group)) group = 0;
    study();
}
static void techs_key(uint32_t k) {
    MmUse u = {0};
    int can = list.n && mmr_tech_use(D, WHOSE, ids[list.cur], &u);
    team.n = D->members;
    if (deep == 2) {
        if (has(k, KEY_A)) {
            ui_ask((MmReq){MM_REQ_TECH, WHOSE, ids[list.cur], target});
            return;
        }
        if (has(k, KEY_B)) deep = 1;
        else if (has(k, KEY_UP | KEY_DOWN) && !u.all) target = next_place(target, has(k, KEY_DOWN) ? 1 : -1);
        else return;
    } else if (!deep && has(k, KEY_LEFT | KEY_RIGHT)) {
        int was = group;
        do group = (group + (has(k, KEY_RIGHT) ? 1 : 2)) % 3;
        while (!any(group));
        if (group == was) return;
        study();
    } else if (deep == 1) {
        if (has(k, KEY_UP | KEY_DOWN | KEY_L | KEY_R)) {
            ui_snes_move(&list, snes_fit(112), k);
            return;
        }
        if (has(k, KEY_B)) deep = 0;
        else if (has(k, KEY_A)) {
            if (!can) {
                ui_shake();
                return;
            }
            deep = 2, target = next_place(-1, 1);
        } else return;
    } else if (has(k, KEY_B | KEY_X)) {
        ui_leave();
        return;
    } else if (has(k, KEY_UP | KEY_DOWN)) {
        int was = team.cur;
        if (!ui_snes_move(&team, 3, k & (KEY_UP | KEY_DOWN)) || team.cur == was) return;
        if (!any(group)) group = 0;
        study();
        return;
    } else if (has(k, KEY_A) && !list.n) {
        ui_shake();
        return;
    } else if (has(k, KEY_A)) deep = 1;
    else return;
    mm_sound(MM_SOUND_CURSOR);
}
static uint32_t techs_touch(int id, float across) {
    (void)across;
    if (id >= GROUP) {
        if (!any(id - GROUP)) return 0;
        group = id - GROUP, deep = SDL_min(deep, 1), study();
    } else if (id >= TARGET) {
        MmUse u = {0};
        mmr_tech_use(D, WHOSE, ids[list.cur], &u);
        if (!u.all) target = id - TARGET;
        return KEY_A;
    } else if (id >= PIECE) {
        if (deep == 1 && list.cur == id - PIECE) return KEY_A;
        deep = 1, list.cur = id - PIECE;
    } else if (deep) deep = 0;
    else {
        team.cur = id - MEMBER;
        if (!any(group)) group = 0;
        study();
    }
    mm_sound(MM_SOUND_CURSOR);
    return 0;
}
static int on_team; /* the finger is on the members */
static void techs_drag(int rows) {
    float x, y;
    if (ui_finger(&x, &y)) on_team = x < 128 && !deep;
    if (!on_team) {
        if (deep < 2) ui_list_drag(&list, snes_fit(112), rows);
        return;
    }
    int was = team.cur;
    ui_list_drag(&team, 3, rows);
    if (team.cur == was) return;
    if (!any(group)) group = 0;
    study();
}
static void techs_done(int ok) {
    MmUse u;
    if (!ok) {
        ui_shake();
        return;
    }
    cast_ms = mmd.now | 1;
    if (!mmr_tech_use(D, WHOSE, ids[list.cur], &u)) deep = 1; /* no MP for another */
}
static void techs_draw(void) {
    static const char *const names[] = {"Single Tech", "Dual Tech", "Triple Tech"};
    begin();
    team.n = D->members;
    if (WHOSE < 0) return;
    MmTech t = {0};
    MmUse u = {0};
    int in = deep && list.n && !snes_behind, last;
    if (in) t = mmr_tech(D, ids[list.cur]);
    mmd_snes_window(16, 16, 112, 144, 0, 144, 0), mmd_snes_window(128, 16, 112, 32, 0, 144, 0), mmd_snes_window(128, 48, 112, 112, 32, 144, 0);
    mmd_snes_window(16, 160, 224, 48, 0, 48, 0);
    mmd_clip(12, 18, 116, 140), ui_touch(UI_LIST, 16, 16, 112, 144);
    if (still || snes_behind) team.ms = 0;
    float off, top;
    int first = ui_list_rows(&team, 3, &last, &off);
    if (in) first = 0, last = t.n, off = 0;
    for (int i = first; i < last; i++) {
        int c = in ? t.users[i] : member_at(i);
        float y = 24 + 48 * (float)i - off;
        if (c < 0) continue;
        mmd_does(c, cast_ms && c == WHOSE ? MM_CASTS : -1, mmd.now - cast_ms, 28, roundf(y) + 32);
        vitals(c, 40, roundf(y), MM_WHITE, NULL, 0);
        mmd_snes_text(snes_word("MP Used", T_MP_COST), 40, roundf(y) + 24, 56, MM_WHITE);
        if (in) num(t.cost[i], 120, y + 24, D->ch[c].mp < t.cost[i] ? DIM : MM_WHITE);
        ui_touch(MEMBER + i, 16, y - 8, 112, 48);
    }
    mmd_clip(0, 0, 0, 0);
    if (!in) up_down(124, 27, team.top > 0, team.top + 3 < team.n);
    for (int i = 0; i < 3; i++) {
        float x = 144 + 32 * (float)i, a = mmd_alpha(any(i) ? 1 : 0.4f);
        mmd_art(MM_SNES_GROUP + i, i == group, x, 24), mmd_alpha(a);
        ui_touch(GROUP + i, x - 8, 16, 32, 32);
    }
    first = snes_list(&list, 128, 48, 112, 112, &last, &top);
    for (int i = first; i < last; i++) {
        MmTech r = mmr_tech(D, ids[i]);
        MmUse each;
        float y = top + (float)(RH * i);
        uint32_t color = !r.known ? DIM : mmr_tech_use(D, WHOSE, ids[i], &each) ? YELLOW : MM_WHITE;
        if (r.element >= 0) mmd_snes_small(SNES_STAR, 136, y, color);
        mmd_snes_text(mm_tech_plain(ids[i]), 144, y, mmd.touch && list.n > snes_fit(112) ? 72 : 88, color);
        ui_touch(PIECE + i, 128, y - (float)(RH - 8) / 2, 112, (float)RH);
    }
    snes_list_end(&list, 128, 48, 112, 112);
    snes_more(&list, 236, 68, 112);
    if (in && !t.known) {
        char s[16];
        float w = snes_typed(mm_letters(T(T_TP_NEEDED)), 24, 180, 150, 0);
        SDL_snprintf(s, sizeof s, "%d", D->ch[WHOSE].tp_next);
        if (w > 0) mmd_text(mm_words(s), 24 + w + 6, 180, 0, YELLOW);
    } else if (in) line(mm_text(MMT_TECH_MES, t.id), 24, 180, 208);
    else snes_typed(snes_word(names[group], T_TECH_KINDS + group), 128, 180, 208, 1);
    if (deep == 2) mmr_tech_use(D, WHOSE, t.id, &u), targets(16, &u, target, WHOSE, t.cost[0]);
    else if (in) snes_hand(130, top + (float)(RH * list.cur) + 1);
    else snes_hand(8, 29 + 48 * (float)team.cur - off);
    snes_back();
}
const Page snes_techs_page = {techs_open, techs_key, techs_draw, techs_done, techs_touch, techs_drag, NULL, NULL};

/* ---- the settings: at the left what is on or off, and what has more to choose from, at the right ---- */

enum { C_SPEED = 5, C_COLOR, C_CONTROLS, C_SYSTEM };
static const uint8_t switches[] = {MM_CFG_BATTLE, MM_CFG_MENU_MEMORY, MM_CFG_MEMORY, MM_CFG_MOVEMENT, MM_CFG_MOVIES};
static int row, inside, sub; /* row: an icon; sub: which of the two speeds, or the button */

static void config_open(void) { inside = sub = 0, ui_config_row(); }
static void config_flip(int i) { /* on: Wait, the cursors kept, running, the movies */
    int v = ui_config(switches[i]);
    mm_config(switches[i], switches[i] == MM_CFG_MEMORY ? (v + 1) % 4 : !v);
}
static void config_value(int by) {
    int id = row == C_COLOR ? MM_CFG_DESIGN : sub ? MM_CFG_MESSAGES : MM_CFG_SPEED, v = ui_config(id);
    if (row == C_CONTROLS) ui_config_give(sub, (ui_config_button(sub) + by + 4) % 4);
    else mm_config(id, (v + by) & 7);
}
static void config_key(uint32_t k) {
    if (inside) {
        int n = row == C_SPEED ? 2 : row == C_CONTROLS ? 4 : 1;
        if (has(k, KEY_LEFT | KEY_RIGHT)) config_value(has(k, KEY_RIGHT) ? 1 : -1);
        else if (has(k, KEY_UP | KEY_DOWN) && n > 1) sub = (sub + (has(k, KEY_DOWN) ? 1 : n - 1)) % n, ui_config_row();
        else if (has(k, KEY_A | KEY_B)) inside = 0, ui_config_row();
        else return;
    } else if (has(k, KEY_UP | KEY_DOWN)) {
        int first = row < C_SPEED ? 0 : C_SPEED, n = first ? 4 : 5;
        row = first + (row - first + (has(k, KEY_DOWN) ? 1 : n - 1)) % n;
    } else if (has(k, KEY_LEFT | KEY_RIGHT)) row = row < C_SPEED ? C_SPEED + SDL_min(row, 3) : row - C_SPEED;
    else if (has(k, KEY_A)) {
        if (row < C_SPEED) config_flip(row);
        else if (row == C_SYSTEM) {
            mm_sound(MM_SOUND_CURSOR), ui_go(MM_SETTINGS);
            return;
        } else inside = 1, sub = 0, ui_config_row();
    } else if (has(k, KEY_B | KEY_X)) {
        ui_leave();
        return;
    } else return;
    mm_sound(MM_SOUND_CURSOR);
}
enum { STRIP = 0x10, GIVE = 0x20 }; /* ui_touch: 0 to 2 the numbers, or a button */
static uint32_t config_touch(int id, float across) {
    int live = id & UI_LIVE;
    id &= ~UI_LIVE;
    if (!live && id < STRIP) {
        inside = 0, row = id;
        return KEY_A;
    }
    int was = row == (id == STRIP + 2 ? C_COLOR : C_SPEED) && inside;
    if (id >= GIVE) {
        if (row != C_CONTROLS || !inside || sub != id - GIVE) ui_config_row();
        row = C_CONTROLS, inside = 1, sub = id - GIVE, config_value(1);
    } else {
        int of = id == STRIP + 2 ? MM_CFG_DESIGN : id == STRIP + 1 ? MM_CFG_MESSAGES : MM_CFG_SPEED, v = SDL_clamp((int)(across * 8), 0, 7);
        row = id == STRIP + 2 ? C_COLOR : C_SPEED, sub = id == STRIP + 1, inside = 1;
        if (was && ui_config(of) == v) return 0;
        if (ui_config(of) != v) mm_config(of, v);
    }
    mm_sound(MM_SOUND_CURSOR);
    return 0;
}

static void box(float x, float y, int on) { /* a frame lit from the left; its tick, by hand: x, y, how wide, in its light or its dark red */
    static const uint8_t tick[][4] = {{10, 0, 3, 1}, {8, 1, 3, 0}, {7, 2, 3, 1}, {6, 3, 2, 0}, {0, 4, 2, 0}, {5, 4, 3, 0}, {0, 5, 3, 1}, {5, 5, 2, 1}, {1, 6, 5, 0}, {2, 7, 4, 1}, {2, 8, 2, 0}, {3, 9, 1, 0}};
    mmd_fill(x + 1, y + 10, 10, 1, 0x18181c), mmd_fill(x + 10, y + 1, 1, 9, 0x18181c);
    mmd_fill(x, y, 10, 1, 0xe7debd), mmd_fill(x, y + 1, 1, 9, 0xbdb58c), mmd_fill(x + 9, y + 1, 1, 9, 0x8c8c84), mmd_fill(x + 1, y + 9, 9, 1, 0x8c8c84);
    for (size_t i = 0; on && i < SDL_arraysize(tick); i++) mmd_fill(x - 1 + tick[i][0], y - 1 + tick[i][1], tick[i][2], 1, tick[i][3] ? 0x9c1010 : 0xe71818);
}
static void eight(int v, float x, float y) {
    for (int i = 0; i < 8; i++) { char s[2] = {(char)('1' + i), 0}; put(s, x + 8 * (float)i, y, i == v ? MM_WHITE : DIM); }
}
static void config_draw(void) {
    static const char *const actions[] = {"Confirm", "Cancel", "Menu", "Warp"};
    static const float hands[] = {29, 56, 80};
    begin();
    mmd_snes_window(16, 16, 96, 160, 0, 160, 0), mmd_snes_window(112, 16, 128, 160, 0, 160, 0), mmd_snes_window(16, 176, 224, 32, 0, 32, 0);
    const int left[] = {ui_config(MM_CFG_BATTLE), !ui_config(MM_CFG_MENU_MEMORY), ui_config(MM_CFG_MEMORY) != 3, ui_config(MM_CFG_MOVEMENT), !ui_config(MM_CFG_MOVIES)};
    for (int i = 0; i < 5; i++) {
        float y = 24 + 32 * (float)i;
        mmd_art(MM_SNES_SET + i, 0, 24, y), box(43, y + 3, left[i]);
        ui_touch(i, 16, y - 8, 48, 32);
        if (i > 3) continue;
        mmd_art(MM_SNES_SET + C_SPEED + i, 0, 72, y), box(91, y + 3, inside && row == C_SPEED + i);
        ui_touch(C_SPEED + i, 64, y - 8, 48, 32);
    }
    mmd_art(MM_SNES_SET + 5, 0, 120, 28);
    eight(ui_config(MM_CFG_SPEED), 152, 24), eight(ui_config(MM_CFG_MESSAGES), 152, 40);
    float w = mmd_snes_text(mm_words(ui_text("Fast")), 144, 32, 40, MM_WHITE);
    const uint32_t *slow = mm_words(ui_text("Slow"));
    int n = 0;
    while (slow[n] != MMT_END) n++;
    mmd_snes_text(slow, SDL_max(224 - 8 * (float)n, 144 + w + 6), 32, 0, MM_WHITE);
    ui_touch(UI_LIVE | STRIP, 152, 16, 64, 19), ui_touch(UI_LIVE | (STRIP + 1), 152, 35, 64, 16), ui_touch(UI_LIVE | (STRIP + 2), 152, 51, 64, 21);
    mmd_art(MM_SNES_SET + 6, 0, 120, 52), eight(ui_config(MM_CFG_DESIGN), 152, 56);
    mmd_art(MM_SNES_SET + 7, 0, 120, 76);
    for (int i = 0; i < 4; i++) {
        float y = 80 + 14 * (float)i;
        char s[2] = {"ABXY"[ui_config_button(i)], 0};
        mmd_snes_text(snes_word(actions[i], T_ACCEPT + i), 144, y, 60, MM_WHITE), put(s, 216, y, MM_WHITE);
        ui_touch(GIVE + i, 140, y - 3, 100, 14);
    }
    mmd_art(MM_SNES_SET + 8, 0, 120, 144);
    const uint32_t *system = mm_words(ui_text("System Settings"));
    if (english()) put("System", 144, 143, MM_WHITE), put("Settings", 144, 153, MM_WHITE);
    else mmd_text(system, 144, 147, 92, MM_WHITE);
    ui_touch(C_SYSTEM, 112, 138, 128, 38);

    /* the one chosen: its name, and what it is */
    const uint32_t *name = system, *is = NULL;
    char v[8];
    int id = row < C_SPEED ? switches[row] : row == C_COLOR ? MM_CFG_DESIGN : sub ? MM_CFG_MESSAGES : MM_CFG_SPEED;
    if (row == C_CONTROLS && inside) name = T(T_ACCEPT + sub), v[0] = "ABXY"[ui_config_button(sub)], v[1] = 0, is = mm_words(v);
    else if (row == C_CONTROLS) name = T(115);
    else if (row != C_SYSTEM) name = ui_config_title(id), SDL_snprintf(v, sizeof v, "%d", ui_config(id) + 1), is = mm_words(id == MM_CFG_DESIGN ? v : ui_config_label(id, ui_config(id)));
    mmd_art(MM_SNES_SET + row, 0, 24, 184);
    w = snes_typed(name, 48, 187, 150, 0);
    if (w > 0 && is) mmd_text(is, 48 + w + 10, 187, 184 - w - 10, YELLOW);
    if (inside) snes_hand(row == C_CONTROLS ? 130 : 138, row == C_CONTROLS ? 81 + 14 * (float)sub : row == C_COLOR ? hands[1] + 1 : 25 + 16 * (float)sub);
    else snes_hand(row < C_SPEED ? 10 : 58, 29 + 32 * (float)(row < C_SPEED ? row : row - C_SPEED));
    snes_back();
}
const Page snes_config_page = {config_open, config_key, config_draw, NULL, config_touch, NULL, NULL, NULL};

/* ---- the party: at the left; at the right those who wait. The one under the hand walks, the one taken up cheers ---- */

enum { WAITING = 4 }; /* seen of them */
static int here, taken = -1, others_top; /* seats */
static int seat[9], seats, front;

static void sit(void) {
    seats = front = 0;
    for (int i = 0; i < 9; i++) if (D->place[i] >= 0) seat[seats++] = i, front += i < 3;
}
static int stays(int i) { return D->fixed[seat[i]]; }
/* From i on, by so many, the next who can be moved, i too: the hand passes over the others. */
static int next_free(int i, int by, int first, int n) {
    for (int k = 0; k < n; k++, i += by) {
        i = first + (i - first + n) % n;
        if (!stays(i)) return i;
    }
    return -1;
}
static void party_open(void) {
    sit(), others_top = 0, taken = -1, here = SDL_max(next_free(0, 1, 0, seats), 0);
}
static void party_key(uint32_t k) {
    sit();
    int first = here < front ? 0 : front, n = first ? seats - front : front, was = here;
    if (has(k, KEY_UP | KEY_DOWN) && n) {
        int by = has(k, KEY_DOWN) ? 1 : -1;
        if (n > WAITING && here == first + (by > 0 ? n - 1 : 0)) return; /* a list that scrolls ends there */
        here = next_free(here + by, by, first, n);
    } else if (has(k, KEY_LEFT | KEY_RIGHT)) {
        int row = here - first - (first ? others_top : 0), of = first ? front : seats - front, at = first ? 0 : front;
        if (of > 0) here = next_free(at + SDL_min(row + (first ? 0 : others_top), of - 1), 1, at, of);
    } else if (has(k, KEY_A)) {
        if (stays(here)) {
            ui_shake();
            return;
        }
        if (taken < 0) taken = here;
        else if (taken == here) taken = -1;
        else {
            ui_ask((MmReq){MM_REQ_SWAP, seat[taken], seat[here], 0});
            return;
        }
        was = -1;
    } else if (has(k, KEY_B | KEY_X)) {
        if (taken < 0) {
            ui_leave();
            return;
        }
        taken = was = -1;
    } else return;
    if (here < 0) here = was;
    if (here != was) mm_sound(MM_SOUND_CURSOR);
}
static uint32_t party_touch(int id, float across) { return (void)across, here = id, KEY_A; }
static void party_done(int ok) {
    if (ok) taken = -1, mm_sound(MM_SOUND_CURSOR);
    else ui_shake();
}
static void party_draw(void) {
    static int was_here, was_taken;
    static uint32_t here_ms, taken_ms;
    begin(), sit();
    if (here != was_here) was_here = here, here_ms = mmd.now;
    if (taken != was_taken) was_taken = taken, taken_ms = here_ms = mmd.now;
    int two = seats > front, px = two ? 16 : 64, w = two ? 112 : 128;
    if (here >= front) others_top = SDL_clamp(others_top, here - front - WAITING + 1, here - front);
    others_top = SDL_clamp(others_top, 0, SDL_max(seats - front - WAITING, 0));
    for (int i = front + others_top; i < front + others_top + WAITING && two; i++) mmd_snes_window(128, 16 + 48 * (i - front - others_top), 112, 48, 0, 48, i < seats && stays(i));
    for (int i = 0; i < seats; i++) {
        int c = D->place[seat[i]], in = i < front, k = in ? i : i - front - others_top, x = in ? px : 128, y = 16 + 48 * k;
        if (k < 0 || k >= (in ? 3 : WAITING)) continue;
        int off = stays(i), tx = in ? x + 8 : 152;
        uint32_t color = off ? DIM : MM_WHITE;
        if (in) mmd_snes_window(x, y, w, 48, 0, 48, off);
        vitals(c, (float)tx, (float)y + 8, color, NULL, 0), powers(c, (float)tx, (float)y + 32, color, NULL);
        if (i != taken && i != here) mmd_tint(MM_WHITE, off ? 0.5f : 1);
        mmd_does(c, snes_behind ? -1 : i == taken ? MM_CHEERS : i == here && !off ? MM_WALKS : -1, mmd.now - (i == taken ? taken_ms : here_ms), in ? (float)(x + w - 12) : 140, (float)y + 40);
        mmd_tint(MM_WHITE, 1);
        for (int h = 0; h < 2; h++) { /* the one taken up keeps a hand, blinking */
            if (i != (h ? here : taken) || (!h && mmd.now / 67 % 2)) continue;
            if (in) snes_hand((float)x - 6, (float)y + 22);
            else snes_hand_left(230, (float)y + 22);
        }
        ui_touch(i, (float)x, (float)y, (float)w, 48);
    }
    if (two) up_down(236, 27, others_top > 0, others_top + WAITING < seats - front);
    mmd_snes_window(px, 160, w, 48, 0, 48, 0);
    const uint32_t *t = snes_word("Exchange", 36);
    float tw = english() ? 64 : SDL_min(mmd_text_width(t), 74), x = (float)px + ((float)w - tw - 24) / 2;
    icon(4, 0, x + 10, 184, 1);
    if (english()) mmd_snes_text(t, x + 24, 181, 0, MM_WHITE);
    else mmd_text(t, x + 24, 179, 74, MM_WHITE);
    snes_back();
}
const Page snes_party_page = {party_open, party_key, party_draw, party_done, party_touch, NULL, NULL, NULL};

static void forget(void) { crew.cur = crew.top = goods.cur = goods.top = team.cur = team.top = group = row = 0; }
