/* The modern menus' Equipment and Inventory (mm_ui.h). */
#include "mm_ui.h"

#include <string.h>

/* What a piece does, at x: its stats' icons with + and the number, then its effect in words: the lines of the game's own
 * that do not tell a stat (a + without a %). */
static float effects(int item, float x, float y, float max_w, uint32_t color, int words) {
    int bonus[MM_STATS];
    float x0 = x;
    mmr_bonus(item, bonus);
    for (int s = 0; s < MM_STATS; s++) {
        if (!bonus[s]) continue;
        char v[8];
        SDL_snprintf(v, sizeof v, "+%d", bonus[s]);
        mmd_art_at(MM_STAT + s, 0, x + 5.5f, y + 5);
        x += 14, x += mmd_text(mm_words(v), x, y, 0, color) + 7;
    }
    if (!words) return x - x0;
    const uint32_t *t = mm_item_effect(item);
    uint32_t line[MMT_CAP + 1], plus = RT_JAPAN ? 0x15du : mm_letter('+'), percent = RT_JAPAN ? 0x356u : mm_letter('%'), space = *mm_words(" ");
    int n = 0;
    while (*t != MMT_END) {
        int start = n, stat = 0, part = 0;
        if (n) line[n++] = space;
        for (; *t != MMT_END && *t != MMT_BREAK; t++) stat |= *t == plus, part |= *t == percent, line[n++] = *t;
        if (stat && !part) n = start;
        if (*t == MMT_BREAK) t++;
    }
    line[n] = MMT_END;
    if (n) x += mmd_text(line, x, y, max_w - (x - x0), color);
    return x - x0;
}
static int has_effect(int item) { return *mm_item_effect(item) != MMT_END; }

/* A piece's attack or defense, ending at x; its width. */
static float power(int item, float x, float y) {
    float w = mmd_number_right(mmr_power(item), x, y, MM_WHITE) + 14;
    mmd_art_at(MM_STAT + (MM_KIND(item) ? MM_DEFENSE : MM_ATTACK), 0, x - w + 5.5f, y + 5);
    return w;
}
/* A row's right side: how many, before them the power or the bonus; its width. */
static float row_right(int item, int count, float right, float y, uint32_t color) {
    float w = SDL_max(mmd_number_right(count, right, y, color), 12) + 6;
    if (MM_KIND(item) > MM_ACCESSORY) return w;
    if (mmr_power(item) >= 0) return w + power(item, right - w, y);
    int bonus[MM_STATS], n = mmr_bonus(item, bonus);
    if (!n) return w;
    float bw = 0;
    for (int s = 0; s < MM_STATS; s++) {
        char v[8];
        SDL_snprintf(v, sizeof v, "+%d", bonus[s]);
        if (bonus[s]) bw += 21 + mmd_text_width(mm_words(v));
    }
    effects(item, right - w - bw + 7, y, 0, color, 0);
    return w + bw - 7;
}

/* ---- Equipment ---- */

static const uint8_t slot_kind[] = {MM_WEAPON, MM_HELM, MM_ARMOR, MM_ACCESSORY};
static int who, slot, picking;
static UiList bag;
static uint16_t pieces[MM_BAG];

static void look(void) { bag = (UiList){.n = mmr_wearable(D, who, slot_kind[slot], pieces, MM_BAG)}; }
static void equip_open(void) {
    int at = D->number == MM_EQUIPMENT ? D->mode : 0, n = 0;
    who = 0, slot = picking = 0;
    for (int i = 0; i < 3; i++)
        if (D->place[i] >= 0 && n++ <= at) who = D->place[i];
    look();
}
static void equip_key(uint32_t k) {
    if (has(k, KEY_L | KEY_R)) {
        who = ui_next_member(who, has(k, KEY_R) ? 1 : -1), picking = 0;
        look(), mm_sound(MM_SOUND_CURSOR);
    } else if (picking) {
        if (ui_list_move(&bag, k)) return;
        if (has(k, KEY_A)) ui_ask((MmReq){MM_REQ_EQUIP, who, slot_kind[slot], pieces[bag.cur]});
        else if (has(k, KEY_B)) picking = 0, look(), mm_sound(MM_SOUND_CURSOR);
    } else if (has(k, KEY_UP | KEY_DOWN)) {
        slot = (slot + (has(k, KEY_DOWN) ? 1 : 3)) % 4;
        look(), mm_sound(MM_SOUND_CURSOR);
    } else if (has(k, KEY_A | KEY_RIGHT)) {
        if (bag.n) picking = 1, mm_sound(MM_SOUND_CURSOR);
        else ui_shake();
    } else if (has(k, KEY_B | KEY_X)) ui_leave();
}
enum { PIECE = 0x100, PLACE = 0x200, TAB = 0x300 }; /* ui_touch: + which; a slot or an item: itself */
static uint32_t equip_touch(int id, float across) {
    (void)across;
    if (id & UI_FACE) who = id & 0xff, picking = 0, look();
    else if (id < PIECE) return slot = id, picking = 0, look(), KEY_A;
    else if (picking && bag.cur == id - PIECE) return KEY_A;
    else picking = 1, bag.cur = id - PIECE;
    mm_sound(MM_SOUND_CURSOR);
    return 0;
}
static void equip_drag(int rows) {
    if (bag.n > FIT) picking = 1, ui_list_drag(&bag, FIT, rows);
}
static void equip_done(int ok) {
    if (!ok) {
        ui_shake();
        return;
    }
    picking = 0;
    look(), ui_flash(), mm_sound(MM_SOUND_CURSOR);
}

static void equip_draw(void) {
    int std = mmd.std, now[MM_STATS], then[MM_STATS];
    const MmChar *m = &D->ch[who];
    ui_top(title_text(MM_EQUIPMENT)), ui_members(who);
    mmd_page(1);
    float x = page_x(), w = std ? 114 : 122, y = TOP;
    float art = (float)FULL_H - 66;
    mmd_panel(x, y, w, FULL_H);
    ui_tall(who, x + 1, y + 1, w - 2, art, 1);
    float gy = y + 1 + art + 19, pad = std ? 5 : 6;
    mmd_fill(x + 1, gy, w - 2, 1, mml.edge);
    ui_gauge(x + 1 + pad, gy + 4, w - 2 - 2 * pad, T_HP, m->hp, m->hp_max, HP_COLOR);
    ui_gauge(x + 1 + pad, gy + 15, w - 2 - 2 * pad, T_MP, m->mp, m->mp_max, MP_COLOR);
    mmd_fill(x + 1, gy + 28, w - 2, 1, mml.edge);
    ui_exp(who, x + 1 + pad, gy + 32, w - 2 - 2 * pad);

    float sx = x + w + page_gap(), sw = std ? 166 : 206, hand_x = sx, hand_y = 0;
    float step = SDL_min(((float)FULL_H - 62) / 4, 46), sh = step - 4;
    for (int i = 0; i < 4; i++) {
        int on = i == slot, item = m->gear[slot_kind[i]], two = has_effect(item);
        float sy = y + (float)i * step, dx = on && !picking ? ui_shaken() : 0, a = mmd_alpha(picking && !on ? 0.5f : 1), p = std ? 5 : 8;
        ui_touch(i, sx, sy, sw, step);
        if (on && !picking) mmd_lit(sx + dx, sy, sw, sh), hand_y = sy + (sh - 12) / 2;
        else mmd_box(sx, sy, sw, sh, on ? mml.lit : mml.panel, mml.edge);
        if (on && ui_flashing()) mmd_fill(sx + 1, sy + 1, sw - 2, sh - 2, MM_WHITE);
        float ty = sy + (sh - (two ? 24 : 10)) / 2, pw = mmr_power(item) >= 0 ? power(item, sx + dx + sw - p, ty) : 0;
        ui_item_icon(slot_kind[i] << 12, who, sx + dx + p + 7, ty + 5);
        mmd_text(mm_item_name(item), sx + dx + p + 20, ty, sw - 2 * p - 24 - pw, MM_WHITE);
        if (two) effects(item, sx + dx + p + 20, ty + 14, sw - 2 * p - 20, mml.dim, 1);
        mmd_alpha(a);
    }
    float ty = y + 4 * step, sth = SDL_min((float)FULL_H - 4 * step, 70);
    mmd_panel(sx, ty, sw, sth);
    if (picking && bag.n) mmr_preview(D, who, pieces[bag.cur], then);
    for (int s = 0; s < MM_STATS; s++) now[s] = m->stat[s];
    float p = std ? 5 : 7, col = (sw - 2 * p + (std ? 4 : 8)) / 3;
    for (int s = 0; s < MM_STATS; s++) ui_stat_change(s, now[s], picking && bag.n ? then[s] : now[s], sx + p + (float)(s % 3) * col, ty + sth / 2 - 26 + (float)(s / 3) * 20);

    float bx = sx + sw + page_gap(), bw = x + page_w() - bx, off, a = mmd_alpha(picking ? 1 : 0.55f);
    int last, first = ui_list_begin(&bag, bx, y, bw, FIT, &last, &off), wide = bag.n > FIT ? 5 : 0;
    for (int i = first; i < last; i++) {
        float ry = y + 1 + (float)(i * ROW_H) - off, dx = picking && i == bag.cur ? ui_shaken() : 0, r = bx + bw - (std ? 7 : 10) - (float)wide + dx;
        ui_touch(PIECE + i, bx, ry, bw, ROW_H);
        if (picking && i == bag.cur) mmd_lit(bx + 1, ry, bw - 2 - (float)wide, ROW_H);
        int item = pieces[i], count = 0;
        for (int b = 0; b < MM_BAG; b++) if (D->bag[b].item == item) count = D->bag[b].count;
        ui_item_icon(item, who, bx + (std ? 10 : 13) + dx, ry + ROW_Y + 5);
        if (mmr_power(item) >= 0) {
            int s = MM_KIND(item) ? MM_DEFENSE : MM_ATTACK;
            mmr_preview(D, who, item, then);
            r -= SDL_max(mmd_number_right(count, r, ry + ROW_Y, mml.dim), 12) + 4;
            if (then[s] != now[s]) mmd_triangle(r - 6, ry + ROW_Y + 3, then[s] > now[s], then[s] > now[s] ? MM_UP : MM_DOWN);
            r -= 9, r -= power(item, r, ry + ROW_Y);
        } else r -= row_right(item, count, r, ry + ROW_Y, mml.dim);
        float nx = bx + (std ? 20 : 25) + dx;
        mmd_text(mm_item_name(item), nx, ry + ROW_Y, r - nx - 3, MM_WHITE);
    }
    if (!bag.n) mmd_text(mm_words("-----"), bx + 7, y + 6, 0, mml.dim);
    ui_list_end(&bag, bx, y, bw, FIT);
    mmd_alpha(a);
    if (picking) hand_x = bx, hand_y = y + ROW_Y + (float)((bag.cur - bag.top) * ROW_H);
    mmd_cursor(hand_x - 13, hand_y);
    ui_foot_usual(mm_item_line(picking ? pieces[bag.cur] : m->gear[slot_kind[slot]]), !bag.n);
}
const Page equipment_page = {equip_open, equip_key, equip_draw, equip_done, equip_touch, equip_drag, NULL, NULL};

/* ---- Inventory: two columns; at the right the party an item is used on, or who can wear it ---- */

static const uint8_t tab_kind[] = {MM_CONSUMABLE, MM_WEAPON, MM_HELM, MM_ARMOR, MM_ACCESSORY, MM_KEY_ITEM};
enum { TABS = 6 };
static int tab, at, using = -1; /* using: the place it is used on */
static UiList lines;            /* two items a row */
static struct { uint16_t item; uint8_t count; } own[MM_BAG];
static int owned;

static void gather(void) {
    owned = 0;
    for (int i = 0; i < MM_BAG; i++)
        if (D->bag[i].count && D->bag[i].item && MM_KIND(D->bag[i].item) == tab_kind[tab]) own[owned].item = D->bag[i].item, own[owned++].count = D->bag[i].count;
    at = SDL_clamp(at, 0, SDL_max(owned - 1, 0));
    lines.n = (owned + 1) / 2, lines.cur = at / 2;
}
static void show_tab(int t) { tab = (t + TABS) % TABS, at = 0, using = -1, lines = (UiList){0}, gather(); }
static void bag_open(void) { show_tab(0); }

static int next_place(int from, int by) {
    for (int i = 0; i < 3; i++) {
        from = (from + by + 3) % 3;
        if (D->place[from] >= 0) return from;
    }
    return 0;
}
static void bag_key(uint32_t k) {
    MmUse u = {0};
    int usable = owned && mmr_item_use(D, own[at].item, &u);
    if (using >= 0) {
        if (has(k, KEY_B)) using = -1, mm_sound(MM_SOUND_CURSOR);
        else if (has(k, KEY_A)) ui_ask((MmReq){MM_REQ_ITEM, own[at].item, using, 0});
        else if (has(k, KEY_UP | KEY_DOWN) && !u.all) using = next_place(using, has(k, KEY_DOWN) ? 1 : -1), mm_sound(MM_SOUND_CURSOR);
        return;
    }
    if (has(k, KEY_L | KEY_R)) show_tab(tab + (has(k, KEY_R) ? 1 : -1)), mm_sound(MM_SOUND_CURSOR);
    else if (has(k, KEY_B | KEY_X)) ui_leave();
    else if (!owned) return;
    else if (has(k, KEY_SELECT)) ui_ask((MmReq){MM_REQ_SORT, tab_kind[tab], 0, 0}), at = 0;
    else if (has(k, KEY_A)) {
        if (usable) using = next_place(-1, 1), mm_sound(MM_SOUND_CURSOR);
        else ui_shake();
    } else if (has(k, KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) {
        if (has(k, KEY_DOWN)) at = at + 2 < owned ? at + 2 : at / 2 < (owned - 1) / 2 ? owned - 1 : at % 2;
        else if (has(k, KEY_UP)) at = at > 1 ? at - 2 : SDL_min((owned - 1) / 2 * 2 + at % 2, owned - 1);
        else if ((at ^ 1) < owned) at ^= 1;
        lines.cur = at / 2, mm_sound(MM_SOUND_CURSOR);
    }
}
static uint32_t bag_touch(int id, float across) {
    MmUse u = {0};
    (void)across;
    if (id >= TAB) show_tab(id - TAB);
    else if (id >= PLACE) {
        if (!owned || !mmr_item_use(D, own[at].item, &u)) return 0;
        if (using >= 0) return using = u.all ? using : id - PLACE, KEY_A;
        using = u.all ? next_place(-1, 1) : id - PLACE;
    } else if (using < 0 && at == id) return KEY_A;
    else using = -1, at = id, lines.cur = at / 2;
    mm_sound(MM_SOUND_CURSOR);
    return 0;
}
static void bag_drag(int rows) {
    if (using >= 0) return;
    ui_list_drag(&lines, FIT, rows);
    at = SDL_clamp(lines.cur * 2 + at % 2, 0, SDL_max(owned - 1, 0));
}
static void bag_done(int ok) {
    int item = owned ? own[at].item : 0, was = using >= 0;
    if (!ok) {
        ui_shake();
        return;
    }
    gather();
    if (was) {
        if (!owned || own[at].item != item) using = -1; /* the last one */
        ui_flash();
    }
}

void ui_tabs(int touch, int n, int on) {
    static const uint8_t icon[] = {MM_ICON_BAG, MM_ICON_WEAPON, MM_ICON_HELM, MM_ICON_ARMOR, MM_ICON_RING, MM_ICON_KEY};
    float x = mmd.w - mmd.ox - (mmd.std ? 16 : mmd.touch ? 14 : 20) - (mmd.touch ? 0 : 16), w = mmd.touch ? 30 : 23;
    ui_lr(x, 0);
    for (int i = n - 1; i >= 0; i--) {
        x -= w;
        ui_touch(touch + i, x, 0, w, TOP_H);
        if (i == on) mmd_fill(x + 1, 3, w - 3, w - 3, MARK_COLOR), mmd_fill(x + 2, 4, w - 5, w - 5, mml.bar);
        else mmd_tint(MM_WHITE, 0.45f);
        mmd_art_at(MM_ICON + icon[i], 0, x + (w - 1) / 2, 3 + (w - 3) / 2);
        mmd_tint(MM_WHITE, 1);
    }
    ui_lr(x - 20, 1);
}

void ui_piece(int item, float x, float y, float w) {
    int two = MM_KIND(item) <= MM_ACCESSORY && has_effect(item);
    float pad = mmd.std ? 4 : 7, ty = y + (two ? 8 : 15), nx = x + pad + (MM_KIND(item) <= MM_ACCESSORY ? 21 : 3);
    ui_item_icon(item, -1, x + pad + 8, ty + 5);
    float pw = mmr_power(item) >= 0 ? power(item, x + w - pad, ty) + 4 : 0;
    mmd_text(mm_item_name(item), nx, ty, x + w - pad - pw - nx, MM_WHITE);
    if (two) effects(item, x + pad, ty + 13, w - 2 * pad, mml.dim, 1);
}
void ui_bearers(int item, float x, float y, float w) {
    int kind = MM_KIND(item), bonus[MM_STATS], s = kind == MM_WEAPON ? MM_ATTACK : kind < MM_ACCESSORY ? MM_DEFENSE : -1;
    float pad = mmd.std ? 4 : 7;
    if (s < 0 && mmr_bonus(item, bonus)) while (!bonus[++s]) {}
    float step = SDL_min(((float)(TOP + FULL_H) - y - 40) / (float)D->members, 26);
    mmd_panel(x, y, w, 38 + step * (float)D->members + 2);
    ui_piece(item, x, y, w);
    y += 39;
    for (int i = 0; i < 9; i++) {
        int c = D->place[i], then[MM_STATS];
        if (c < 0) continue;
        int can = mmr_can_wear(c, item), worn = D->ch[c].gear[kind] == item;
        mmd_fill(x + 1, y, w - 2, 1, mml.edge);
        float a = mmd_alpha(can ? 1 : 0.35f), n = x + pad + 22;
        mmd_art(MM_SMALL + c, 0, x + pad, y + (step - 16) / 2);
        n += mmd_text(mm_char_name(c), n, y + (step - 10) / 2, w - pad - 22 - 66, MM_WHITE) + 6;
        if (worn) mmd_text(T(T_EQUIPPED), n, y + (step - 10) / 2, 0, MARK_COLOR);
        if (can && s >= 0) {
            mmr_preview(D, c, item, then);
            ui_stat_change(s, D->ch[c].stat[s], worn ? D->ch[c].stat[s] : then[s], x + w - pad - 60, y + (step - 10) / 2);
        }
        mmd_alpha(a);
        y += step;
    }
}

static void bag_draw(void) {
    int std = mmd.std;
    float t = ui_top(title_text(MM_INVENTORY));
    if (!std) mmd_text(T(T_TABS + tab), ui_separator(t), BAR_Y, 0, MM_WHITE);
    ui_tabs(TAB, TABS, tab);
    mmd_page(1);
    MmUse u = {0};
    int item = owned ? own[at].item : 0, usable = item && mmr_item_use(D, item, &u), kind = tab_kind[tab];
    float x = page_x(), y = TOP, w = std ? 298 : 392, gap = std ? 8 : 12, off, hand_x = 0, hand_y = 0;
    float a = mmd_alpha(using >= 0 ? 0.55f : 1);
    int last, first = ui_list_begin(&lines, x, y, w, FIT, &last, &off);
    float cw = (w - 2 - gap - (lines.n > FIT ? 5 : 0)) / 2;
    if (!owned) mmd_text(T(T_NONE + tab), x + 8, y + 6, w - 16, mml.dim);
    for (int i = 2 * first; i < SDL_min(2 * last, owned); i++) {
        MmUse each;
        int on = i == at, dull = kind == MM_CONSUMABLE && !mmr_item_use(D, own[i].item, &each);
        float rx = x + 1 + (float)(i % 2) * (cw + gap), ry = y + 1 + (float)(i / 2 * ROW_H) - off, dx = on && using < 0 ? ui_shaken() : 0, nx = rx + (std ? 4 : 6) + dx;
        ui_touch(i, rx, ry, cw, ROW_H);
        if (on && using < 0) mmd_lit(rx, ry, cw, ROW_H), hand_x = rx;
        else if (on) mmd_fill(rx, ry, cw, ROW_H, mml.lit);
        float b = mmd_alpha((using >= 0 ? 0.55f : 1) * (dull ? 0.6f : 1));
        if (kind <= MM_ACCESSORY) ui_item_icon(own[i].item, -1, nx + 7, ry + ROW_Y + 5), nx += 19;
        float r = rx + cw - (std ? 5 : 9) + dx;
        r -= row_right(own[i].item, own[i].count, r, ry + ROW_Y, dull ? mml.dim : MM_WHITE);
        mmd_text(mm_item_name(own[i].item), nx, ry + ROW_Y, r - nx - 3, dull ? mml.dim : MM_WHITE);
        mmd_alpha(b);
    }
    ui_list_end(&lines, x, y, w, FIT);
    mmd_alpha(a);
    hand_y = y + ROW_Y + (float)((lines.cur - lines.top) * ROW_H);
    float px = x + w + page_gap(), pw = x + page_w() - px;
    if (kind == MM_CONSUMABLE) {
        if (item == 0x400d) u = (MmUse){0, 0, -1, 0}; /* what an Ambrosia does is not known before */
        for (int i = 0, n = 0; i < 3; i++) {
            int c = D->place[i], on = using >= 0 && (u.all || i == using);
            if (c < 0) continue;
            float ty = y + (float)(TARGET_H + 4) * (float)n++;
            if (on && (!u.all || n == 1)) hand_x = px, hand_y = ty + (float)TARGET_H / 2 - 6;
            ui_touch(PLACE + i, px, ty, pw, TARGET_H + 2);
            ui_target(c, px, ty, pw, 0, on, on && usable ? &u : NULL, 0);
            if (u.all && on && n > 1) mmd_cursor_more(px - 13, ty + (float)TARGET_H / 2 - 6);
        }
    } else if (item && kind <= MM_ACCESSORY) ui_bearers(item, px, y, pw);
    if (owned) mmd_cursor(hand_x - 13, hand_y);
    float r = ui_foot_key("B", T(T_BACK), ui_foot(), 0);
    r = ui_foot_key("A", T(T_ACCEPT), r, !usable);
    if (using < 0) r = ui_foot_key("SELECT", T(T_SORT), r, !owned);
    if (item) ui_foot_line(mm_item_line(item), r);
}
const Page inventory_page = {bag_open, bag_key, bag_draw, bag_done, bag_touch, bag_drag, NULL, NULL};
