/* The modern menus' Techs and Party (mm_ui.h). */
#include "mm_ui.h"

#include <math.h>

/* ---- Techs: one member's; at the right who performs the chosen one, or whom it heals ---- */

#define TECH_FIT (FIT - 1)
static int who, group, using = -1;
static UiList list;
static uint8_t ids[48];

static void look(void) { list = (UiList){.n = mmr_techs(D, who, group, ids, SDL_arraysize(ids))}, using = -1; }
static int any(int g) {
    uint8_t one;
    return !g || mmr_techs(D, who, g, &one, 1);
}
static void techs_open(void) { who = D->place[0] >= 0 ? D->place[0] : 0, group = 0, look(); }
static int next_place(int from, int by) {
    for (int i = 0; i < 3; i++) {
        from = (from + by + 3) % 3;
        if (D->place[from] >= 0) return from;
    }
    return 0;
}
static void techs_key(uint32_t k) {
    MmUse u = {0};
    int usable = list.n && mmr_tech_use(D, who, ids[list.cur], &u);
    if (using >= 0) {
        if (has(k, KEY_B)) using = -1, mm_sound(MM_SOUND_CURSOR);
        else if (has(k, KEY_A)) ui_ask((MmReq){MM_REQ_TECH, who, ids[list.cur], using});
        else if (has(k, KEY_UP | KEY_DOWN) && !u.all) using = next_place(using, has(k, KEY_DOWN) ? 1 : -1), mm_sound(MM_SOUND_CURSOR);
        return;
    }
    if (has(k, KEY_L | KEY_R)) {
        who = ui_next_member(who, has(k, KEY_R) ? 1 : -1);
        if (!any(group)) group = 0;
        look(), mm_sound(MM_SOUND_CURSOR);
    } else if (has(k, KEY_LEFT | KEY_RIGHT)) {
        int was = group;
        do group = (group + (has(k, KEY_RIGHT) ? 1 : 2)) % 3;
        while (!any(group));
        if (group != was) look(), mm_sound(MM_SOUND_CURSOR);
    } else if (has(k, KEY_B | KEY_X)) ui_leave();
    else if (ui_list_move(&list, k)) return;
    else if (has(k, KEY_A)) {
        if (usable) using = next_place(-1, 1), mm_sound(MM_SOUND_CURSOR);
        else ui_shake();
    }
}
enum { PLACE = 0x200, GROUP = 0x300 }; /* ui_touch: + which; a tech: its row */
static uint32_t techs_touch(int id, float across) {
    (void)across;
    if (id & UI_FACE) {
        who = id & 0xff;
        if (!any(group)) group = 0;
        look();
    } else if (id >= GROUP) group = id - GROUP, look();
    else if (id >= PLACE) {
        MmUse u = {0};
        mmr_tech_use(D, who, ids[list.cur], &u);
        return using = u.all ? using : id - PLACE, KEY_A;
    } else if (using < 0 && list.cur == id) return KEY_A;
    else using = -1, list.cur = id;
    mm_sound(MM_SOUND_CURSOR);
    return 0;
}
static void techs_drag(int rows) { if (using < 0) ui_list_drag(&list, TECH_FIT, rows); }
static void techs_done(int ok) {
    MmUse u;
    if (!ok) {
        ui_shake();
        return;
    }
    ui_flash();
    if (!mmr_tech_use(D, who, ids[list.cur], &u)) using = -1; /* no MP for another */
}

static void tech_icon(const MmTech *t, float cx, float cy) { mmd_art_at(t->element >= 0 ? MM_ELEMENT + t->element : MM_STAT + t->kind, 0, cx, cy); }

static void techs_draw(void) {
    int std = mmd.std;
    ui_top(title_text(MM_TECHS)), ui_members(who);
    mmd_page(1);
    float x = page_x(), y = TOP, w = std ? 298 : 392, kw = (w - 8) / 3, off;
    for (int g = 0; g < 3; g++) {
        if (!any(g)) continue;
        float kx = x + (float)g * (kw + 4);
        const uint32_t *t = T(T_TECH_KINDS + g);
        ui_touch(GROUP + g, kx, y - 5, kw + 4, ROW_H + 9);
        mmd_box(kx, y, kw, ROW_H, g == group ? mml.lit : mml.panel, mml.edge);
        mmd_text(t, kx + SDL_max((kw - mmd_text_width(t)) / 2, 3), y + ROW_Y + 1, kw - 6, g == group ? MM_WHITE : mml.dim);
    }
    MmTech t = {0};
    MmUse u = {0};
    int usable = 0;
    if (list.n) t = mmr_tech(D, ids[list.cur]), usable = mmr_tech_use(D, who, t.id, &u);
    float ly = y + (float)ROW_H + 4, a = mmd_alpha(using >= 0 ? 0.55f : 1), base = using >= 0 ? 0.55f : 1;
    int last, first = ui_list_begin(&list, x, ly, w, TECH_FIT, &last, &off), wide = list.n > TECH_FIT ? 5 : 0;
    for (int i = first; i < last; i++) {
        MmTech e = mmr_tech(D, ids[i]);
        MmUse each;
        int on = i == list.cur;
        float ry = ly + 1 + (float)(i * ROW_H) - off, dx = on && using < 0 ? ui_shaken() : 0, nx = x + (std ? 3 : 6) + dx, r = x + w - (std ? 5 : 10) - (float)wide + dx;
        ui_touch(i, x, ry, w, ROW_H);
        if (on && using < 0) mmd_lit(x + 1, ry, w - 2 - (float)wide, ROW_H);
        else if (on) mmd_fill(x + 1, ry, w - 2 - (float)wide, ROW_H, mml.lit);
        mmd_alpha(base * (mmr_tech_use(D, who, e.id, &each) ? 1 : on ? 0.75f : 0.5f));
        tech_icon(&e, nx + 8, ry + ROW_Y + 5);
        if (e.known) {
            for (int k = e.n - 1; k >= 0; k--) {
                mmd_number_right(e.cost[k], r, ry + ROW_Y, D->ch[e.users[k]].mp < e.cost[k] ? MM_DOWN : MM_WHITE);
                mmd_art(MM_SMALL + e.users[k], 0, r - 31, ry + ROW_Y - 3);
                r -= std ? 36 : 39;
            }
        } else {
            r -= mmd_number_right(D->ch[who].tp_next, r, ry + ROW_Y, MM_WHITE) + 4;
            r -= mmd_text_right(mm_letters(T(T_TP_NEEDED)), r, ry + ROW_Y, 0, MM_WHITE);
        }
        mmd_text(mm_tech_name(e.id), nx + 22, ry + ROW_Y, r - nx - 24, MM_WHITE);
        mmd_alpha(base);
    }
    if (!list.n) mmd_text(mm_words("-----"), x + 8, ly + 6, 0, mml.dim);
    ui_list_end(&list, x, ly, w, TECH_FIT);
    mmd_alpha(a);
    float hand_x = x, hand_y = ly + ROW_Y + (float)((list.cur - list.top) * ROW_H), px = x + w + page_gap(), pw = x + page_w() - px;
    if (using >= 0) {
        int mp = D->ch[who].mp;
        mmd_panel(px, y, pw, 21);
        mmd_art(MM_SMALL + who, 0, px + 5, y + 2.5f);
        float r = px + pw - 6;
        r -= mmd_number_right(mp - t.cost[0], r, y + 6, MM_DOWN) + 9;
        mmd_triangle(r, y + 9, 0, MM_DOWN);
        r -= 2 + mmd_text_right(T(T_MP), r - 3, y + 6, 0, mml.dim);
        mmd_text(mm_tech_name(t.id), px + 26, y + 6, r - px - 32, MM_WHITE);
        for (int i = 0, n = 0; i < 3; i++) {
            int c = D->place[i], on = u.all || i == using;
            if (c < 0) continue;
            float ty = y + 25 + 59 * (float)n++;
            if (on && (!u.all || n == 1)) hand_x = px, hand_y = ty + 22;
            ui_touch(PLACE + i, px, ty, pw, 59);
            ui_target(c, px, ty, pw, 1, on, on ? &u : NULL, c == who ? t.cost[0] : 0);
            if (u.all && on && n > 1) mmd_cursor_more(px - 13, ty + 22);
        }
    } else if (!list.n) ui_target(who, px, y, pw, 1, 0, NULL, 0);
    else for (int k = 0; k < t.n; k++) ui_target(t.users[k], px, y + 59 * (float)k, pw, 1, 0, NULL, t.known && D->ch[t.users[k]].mp >= t.cost[k] ? t.cost[k] : 0);
    if (list.n) mmd_cursor(hand_x - 13, hand_y);
    ui_foot_usual(list.n ? mm_letters(mm_text(MMT_TECH_MES, t.id)) : T(T_TECH_KINDS), !usable);
}
const Page techs_page = {techs_open, techs_key, techs_draw, techs_done, techs_touch, techs_drag, NULL, NULL};

/* ---- Party: the three who fight, the others under them; at the right what they can do together ---- */

static int here, held = -1;         /* seats */
static int seat[9], seats, front;   /* the places taken, the party's first: the game leaves gaps between the others */

static void sit(void) {
    seats = front = 0;
    for (int i = 0; i < 9; i++)
        if (D->place[i] >= 0) seat[seats++] = i, front += i < 3;
}
static void party_open(void) { here = 0, held = -1; }

/* The seats as the page lays them out: the party's row, then rows of four or two. */
static int a_row(void) { return mmd.std ? 2 : 4; }
static int row_of(int i) { return i < front ? 0 : 1 + (i - front) / a_row(); }
static int first_of(int row) { return row ? front + (row - 1) * a_row() : 0; }
static int width_of(int row) { return row ? SDL_min(seats - first_of(row), a_row()) : front; }
static void party_key(uint32_t k) {
    sit();
    int row = row_of(here), x = here - first_of(row), n = width_of(row), rows = row_of(seats - 1) + 1;
    if (has(k, KEY_LEFT | KEY_RIGHT) && n) here = first_of(row) + (x + (has(k, KEY_RIGHT) ? 1 : n - 1)) % n;
    else if (has(k, KEY_UP | KEY_DOWN)) {
        int to = (row + (has(k, KEY_DOWN) ? 1 : rows - 1)) % rows, m = width_of(to);
        here = first_of(to) + (n > 1 ? (int)lroundf((float)(x * (m - 1)) / (float)(n - 1)) : 0);
    } else if (has(k, KEY_A)) {
        if (D->fixed[seat[here]]) {
            ui_shake();
            return;
        }
        if (held < 0) held = here;
        else if (held == here) held = -1;
        else {
            ui_ask((MmReq){MM_REQ_SWAP, seat[held], seat[here], 0});
            return;
        }
    } else if (has(k, KEY_B | KEY_X)) {
        if (held < 0) {
            ui_leave();
            return;
        }
        held = -1;
    } else return;
    mm_sound(MM_SOUND_CURSOR);
}
static uint32_t party_touch(int id, float across) { return (void)across, here = id, KEY_A; }
static void party_done(int ok) {
    if (ok) held = -1, ui_flash(), mm_sound(MM_SOUND_CURSOR);
    else ui_shake();
}

/* The Dual and Triple Techs these n know that they can do together. */
static int joint(const int *c, int n, uint8_t *out, int max) {
    int found = 0;
    for (int id = n == 2 ? 57 : 102; id <= (n == 2 ? 101 : 116) && found < max; id++) {
        MmTech t = mmr_tech(D, id);
        int in = 0;
        for (int k = 0; k < t.n; k++) for (int i = 0; i < n; i++) in += t.users[k] == c[i];
        if (t.known && in == n) out[found++] = (uint8_t)id;
    }
    return found;
}

static void party_draw(void) {
    int std = mmd.std;
    sit();
    ui_top(title_text(MM_PARTY));
    mmd_page(1);
    float x = page_x(), y = TOP, w = std ? 298 : 392, big_w = (w - 8) / 3, art = std ? 116 : (float)FULL_H - 114, big_h = art + 49, small_w = std ? (w - 4) / 2 : (w - 12) / 4;
    float hand_x = 0, hand_y = 0;
    for (int pass = 0; pass < 2; pass++) { /* the held one over the others */
        for (int i = 0; i < seats; i++) {
            int c = D->place[seat[i]], big = i < front;
            if ((i == held) != pass) continue;
            int k = i - first_of(row_of(i));
            float px = x + (float)k * ((big ? big_w : small_w) + 4), py = big ? y : y + big_h + 4 + (float)(row_of(i) - 1) * 57;
            float pw = big ? big_w : small_w, ph = big ? big_h : 53;
            ui_touch(i, px, py, pw, ph);
            if (i == here) hand_x = px, hand_y = py + (big ? 50 : 4), px += ui_shaken();
            if (pass) {
                py -= 1 - cosf((float)(mmd.now % 1000) * 6.2832f / 1000);
                mmd_fill(px - 2, py - 2, pw + 4, ph + 4, 0), mmd_fill(px - 1, py - 1, pw + 2, ph + 2, MM_WHITE);
                mmd_box(px, py, pw, ph, mml.held, MM_WHITE);
            } else if (i == here) mmd_lit(px, py, pw, ph);
            else mmd_panel(px, py, pw, ph);
            if (big) {
                const MmChar *m = &D->ch[c];
                ui_tall(c, px + 1, py + 1, pw - 2, art, 0);
                float gy = py + 1 + art + 19;
                mmd_fill(px + 1, gy, pw - 2, 1, mml.edge);
                ui_gauge(px + 6, gy + 4, pw - 12, T_HP, m->hp, m->hp_max, HP_COLOR), ui_gauge(px + 6, gy + 15, pw - 12, T_MP, m->mp, m->mp_max, MP_COLOR);
            } else ui_reserve(c, px + 5, py + 5, pw - 10);
            if (D->fixed[seat[i]]) { /* the story needs them there */
                float a = mmd_alpha(0.45f);
                mmd_fill(px + 1, py + 1, pw - 2, ph - 2, 0), mmd_alpha(a);
            }
            if (i == here && ui_flashing()) mmd_fill(px + 1, py + 1, pw - 2, ph - 2, MM_WHITE);
        }
    }
    /* with a member held: what the party would have after the change, what is new in green */
    int now[3], then[3], n = 0, have = 0;
    for (int i = 0; i < front; i++) {
        int to = held < 0 ? i : i == held ? here : i == here ? held : i;
        now[n] = D->place[seat[i]], then[n++] = D->place[seat[to]];
    }
    uint8_t known[64];
    static const uint8_t pair[4][3] = {{0, 1}, {0, 2}, {1, 2}, {0, 1, 2}};
    for (int g = 0; g < 4; g++) {
        int c[3], size = g == 3 ? 3 : 2;
        if (pair[g][size - 1] >= n || (g == 3 && n < 3)) continue;
        for (int i = 0; i < size; i++) c[i] = now[pair[g][i]];
        have += joint(c, size, known + have, (int)sizeof known - have);
    }
    float cx = x + w + page_gap(), cw = x + page_w() - cx, cy = y, line = mmd.touch ? 10.5f : 13, names = mmd.touch ? 21 : 25; /* its techs */
    for (int g = 0; g < 4; g++) {
        int c[3], size = g == 3 ? 3 : 2;
        uint8_t can[8];
        if (pair[g][size - 1] >= n) continue;
        for (int i = 0; i < size; i++) c[i] = then[pair[g][i]];
        float h = names + (g == 3 ? 1 : 3) * line + 3;
        mmd_panel(cx, cy, cw, h);
        for (int i = 0; i < size; i++) mmd_art(MM_SMALL + c[i], 0, cx + 6 + (float)i * 19, cy + 4);
        int count = joint(c, size, can, g == 3 ? 1 : 3);
        for (int i = 0; i < count; i++) {
            int old = 0;
            for (int k = 0; k < have; k++) old |= known[k] == can[i];
            mmd_text(mm_tech_name(can[i]), cx + 7, cy + names + (float)i * line, cw - 14, old ? MM_WHITE : MM_UP);
        }
        if (!count) mmd_text(mm_words("-----"), cx + 7, cy + names, 0, mml.dim);
        cy += h + 4;
    }
    mmd_cursor(hand_x - 13, hand_y);
    ui_foot_usual(T(T_SELECT_MEMBERS), D->fixed[seat[here]]);
}
const Page party_page = {party_open, party_key, party_draw, party_done, party_touch, NULL, NULL, NULL};
