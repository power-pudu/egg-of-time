/* The modern menus' shop (mm_ui.h): Buy, Sell and Equip at the left, the goods by kind, and at the right who can wear the
 * chosen one or, once it is chosen, how many. The game's shop trades no accessories. */
#include "mm_ui.h"

enum { BUY, SELL, EQUIP };
enum { ON_MENU, ON_GOODS, ON_AMOUNT };
enum { TAB = 0x100, GOODS = 0x1000 }; /* ui_touch: + which; an entry of the menu: itself */
enum { TABS = 4 }; /* the Inventory's first */
static const uint8_t tab_kind[TABS] = {MM_CONSUMABLE, MM_WEAPON, MM_HELM, MM_ARMOR};
static int entry, tab, on, amount;
static int entries(void) { return D->number == MM_ARENA_SHOP ? EQUIP : EQUIP + 1; } /* the Arena's has no Equip */
static UiList list;
static uint16_t goods[MM_BAG];

static void gather(void) {
    list.n = 0;
    if (entry == BUY) {
        for (int i = 0; i < MM_STOCK && D->stock[i]; i++) if (MM_KIND(D->stock[i]) == tab_kind[tab]) goods[list.n++] = D->stock[i];
    } else if (entry == SELL) {
        for (int i = 0; i < MM_BAG; i++)
            if (D->bag[i].count && D->bag[i].item && MM_KIND(D->bag[i].item) == tab_kind[tab] && mmr_sellable(D->bag[i].item)) goods[list.n++] = D->bag[i].item;
    }
    list.cur = SDL_clamp(list.cur, 0, SDL_max(list.n - 1, 0));
}
static void show_tab(int t) { tab = (t + TABS) % TABS, list = (UiList){0}, gather(); }
static void show(int e) { /* on its first tab that has something */
    entry = e, on = ON_MENU;
    for (int t = 0; t < TABS; t++) {
        show_tab(t);
        if (list.n) return;
    }
    show_tab(0);
}
static int most(void) { return list.n ? mmr_most(D, goods[list.cur], entry == SELL) : 0; }

static void shop_open(void) { show(BUY); }
static void shop_key(uint32_t k) {
    gather();
    if (on == ON_AMOUNT) {
        int max = most(), to = amount;
        if (has(k, KEY_B)) on = ON_GOODS, mm_sound(MM_SOUND_CURSOR);
        else if (has(k, KEY_A)) ui_ask((MmReq){entry == SELL ? MM_REQ_SELL : MM_REQ_BUY, goods[list.cur], amount, 0});
        else if (has(k, KEY_LEFT | KEY_RIGHT)) to = has(k, KEY_RIGHT) ? amount % max + 1 : amount > 1 ? amount - 1 : max;
        else if (has(k, KEY_UP | KEY_DOWN)) to = SDL_clamp(amount + (has(k, KEY_UP) ? 10 : -10), 1, max);
        if (to != amount) amount = to, mm_sound(MM_SOUND_CURSOR);
    } else if (has(k, KEY_L | KEY_R)) {
        if (entry != EQUIP) show_tab(tab + (has(k, KEY_R) ? 1 : -1)), mm_sound(MM_SOUND_CURSOR);
    } else if (on == ON_GOODS) {
        if (ui_list_move(&list, k)) return;
        if (has(k, KEY_B | KEY_LEFT)) on = ON_MENU, mm_sound(MM_SOUND_CURSOR);
        else if (has(k, KEY_A)) {
            if (most()) on = ON_AMOUNT, amount = 1, mm_sound(MM_SOUND_CURSOR);
            else ui_shake();
        }
    } else if (has(k, KEY_UP | KEY_DOWN)) show((entry + (has(k, KEY_DOWN) ? 1 : entries() - 1)) % entries()), mm_sound(MM_SOUND_CURSOR);
    else if (has(k, KEY_A | KEY_RIGHT)) {
        mm_sound(MM_SOUND_CURSOR);
        if (entry == EQUIP) ui_go(MM_EQUIPMENT);
        else on = ON_GOODS;
    } else if (has(k, KEY_B)) ui_leave();
}
static uint32_t shop_touch(int id, float across) {
    (void)across;
    if (id < TAB) return show(id), KEY_A;
    if (id < GOODS) show_tab(id - TAB), on = ON_GOODS;
    else if (on == ON_GOODS && list.cur == id - GOODS) return KEY_A;
    else on = ON_GOODS, list.cur = id - GOODS;
    mm_sound(MM_SOUND_CURSOR);
    return 0;
}
static void shop_drag(int rows) {
    if (on != ON_AMOUNT && list.n > FIT) on = ON_GOODS, ui_list_drag(&list, FIT, rows);
}
static void shop_done(int ok) {
    if (!ok) {
        ui_shake();
        return;
    }
    on = ON_GOODS, gather(), ui_flash(), mm_sound(MM_SOUND_TRADE);
}

static float money(int v, float right, float y, uint32_t color) {
    float w = mmd_text_right(T(T_G), right, y, 0, color) + 3;
    return w + mmd_number_right(v, right - w, y, color);
}
static int owned(int item) {
    for (int i = 0; i < MM_BAG; i++) if (D->bag[i].item == item) return D->bag[i].count;
    return 0;
}

/* A line of the amount's box: what it would be, and whether that is more. */
static void outcome(int label, int v, int more, float x, float y, float w) {
    uint32_t c = more ? MM_UP : MM_DOWN;
    mmd_text(T(label), x, y, w / 2, mml.dim);
    float n = label == T_FUNDS ? money(v, x + w, y, c) : mmd_number_right(v, x + w, y, c);
    mmd_triangle(x + w - n - 9, y + 3, more, c);
}
static void amount_box(int item, float x, float y, float w) {
    int sell = entry == SELL, total = amount * mmr_cost(D, item, sell);
    float pad = mmd.std ? 6 : 10, mid = x + w / 2, sy = y + 48, in = w - 2 * pad;
    mmd_lit(x, y, w, 158);
    ui_piece(item, x, y, w);
    mmd_fill(x + 1, y + 39, w - 2, 1, mml.edge);
    const uint32_t *n = mm_words((char[4]){(char)(amount > 9 ? '0' + amount / 10 : '0' + amount), (char)(amount > 9 ? '0' + amount % 10 : 0)});
    mmd_text_big(n, mid - mmd_text_width(n), sy, MM_WHITE);
    for (int s = -1; s <= 1; s += 2) {
        float ax = mid + (float)s * 28, bx = mid + (float)s * (w / 2 - pad - 13);
        const uint32_t *ten = mm_words(s < 0 ? "-10" : "+10");
        mmd_arrow(ax - 2.5f, sy + 6, s > 0, MM_WHITE);
        ui_touch(UI_KEYS | (s < 0 ? KEY_LEFT : KEY_RIGHT), ax - 14, sy - 6, 28, 32);
        mmd_box(bx - 13, sy + 1, 26, 18, mml.panel, mml.edge);
        mmd_text(ten, bx - mmd_text_width(ten) / 2, sy + 6, 0, MM_WHITE);
        ui_touch(UI_KEYS | (s < 0 ? KEY_DOWN : KEY_UP), bx - 14, sy - 6, 28, 32);
    }
    float ly = y + 80;
    mmd_text(T(T_PRICE), x + pad, ly, in / 2, mml.dim), money(total, x + pad + in, ly, MM_WHITE);
    outcome(T_FUNDS, SDL_min(D->gold + (sell ? total : -total), MM_MOST_GOLD), sell, x + pad, ly + 15, in);
    outcome(T_STOCK, owned(item) + (sell ? -amount : amount), !sell, x + pad, ly + 30, in);
    const uint32_t *word = T(T_BUY + entry);
    mmd_box(x + pad, y + 129, in, 20, MM_WHITE, MM_WHITE);
    mmd_text_flat(word, mid - mmd_text_width(word) / 2, y + 135, MM_KEY_INK);
    ui_touch(UI_KEYS | KEY_A, x + pad, y + 126, in, 26);
}

static void shop_draw(void) {
    int std = mmd.std;
    gather();
    float t = ui_top(T(T_BUY + entry)), room = mmd.w - mmd.ox - (std ? 190 : 200) - t;
    if (D->area >= 0 && room > 60) mmd_text(mm_text(MMT_MAP, D->area), ui_separator(t), BAR_Y, room, MM_WHITE);
    if (entry != EQUIP) ui_tabs(TAB, TABS, tab);
    mmd_page(1);
    float x = page_x(), y = TOP, mw = std ? 87 : 103, hand_x = x, hand_y = y + 8 + (float)entry * 32;
    for (int i = 0; i < entries(); i++) {
        float ey = y + (float)i * 32, ex = x + (i == entry ? 3 : 0);
        ui_touch(i, x - 10, ey - 2, mw + 14, 32);
        if (i == entry && on == ON_MENU) mmd_lit(ex, ey, mw, 28);
        else mmd_box(ex, ey, mw, 28, i == entry ? mml.lit : mml.panel, mml.edge);
        mmd_text(T(T_BUY + i), ex + 10, ey + 9, mw - 16, MM_WHITE);
    }
    mmd_panel(x, y + 104, mw, 38);
    mmd_text(T(T_FUNDS), x + 7, y + 111, mw - 14, mml.dim);
    money(D->gold, x + mw - 7, y + 125, MM_WHITE);

    int item = list.n ? goods[list.cur] : 0;
    if (entry != EQUIP) {
        float lx = x + mw + page_gap(), pw = std ? 140 : 190, lw = x + page_w() - pw - page_gap() - lx, px = lx + lw + page_gap(), off;
        float a = mmd_alpha(on == ON_GOODS ? 1 : 0.55f);
        int last, first = ui_list_begin(&list, lx, y, lw, FIT, &last, &off), bar = list.n > FIT ? 5 : 0;
        if (!list.n) mmd_text(mm_letters(T(T_NOTHING + 4 * entry + tab)), lx + 8, y + 6, lw - 16, mml.dim);
        for (int i = first; i < last; i++) {
            int chosen = i == list.cur && on != ON_MENU, can = mmr_most(D, goods[i], entry == SELL) > 0;
            float ry = y + 1 + (float)(i * ROW_H) - off, dx = chosen && on == ON_GOODS ? ui_shaken() : 0, r = lx + lw - (std ? 7 : 10) - (float)bar + dx;
            uint32_t color = can ? MM_WHITE : mml.dim;
            ui_touch(GOODS + i, lx, ry, lw, ROW_H);
            if (chosen && on == ON_GOODS) mmd_lit(lx + 1, ry, lw - 2 - (float)bar, ROW_H);
            else if (chosen) mmd_fill(lx + 1, ry, lw - 2 - (float)bar, ROW_H, mml.lit);
            if (chosen && ui_flashing()) mmd_fill(lx + 1, ry, lw - 2 - (float)bar, ROW_H, MM_WHITE);
            float nx = lx + (std ? 6 : 9) + dx;
            if (tab) ui_item_icon(goods[i], -1, nx + 6, ry + ROW_Y + 5), nx += 18;
            r -= SDL_max(money(mmr_cost(D, goods[i], entry == SELL), r, ry + ROW_Y, color), std ? 40 : 48) + 6;
            if (entry == SELL) r -= SDL_max(mmd_number_right(owned(goods[i]), r, ry + ROW_Y, mml.dim), 12) + 6;
            mmd_text(mm_item_name(goods[i]), nx, ry + ROW_Y, r - nx, color);
        }
        ui_list_end(&list, lx, y, lw, FIT);
        if (on == ON_GOODS) hand_x = lx, hand_y = y + ROW_Y + (float)((list.cur - list.top) * ROW_H);
        if (on == ON_AMOUNT) {
            mmd_alpha(a);
            amount_box(item, px, y, pw);
            hand_x = px, hand_y = y + 52;
        } else if (item) {
            float pad = std ? 6 : 8;
            mmd_panel(px, y, pw, 24);
            float n = mmd_text(T(T_STOCK), px + pad, y + 7, 0, mml.dim) + 4;
            mmd_number(owned(item), px + pad + n, y + 7, MM_WHITE);
            if (tab) {
                n = mmd_number_right(mmr_worn(D, item), px + pw - pad, y + 7, MM_WHITE) + 4;
                mmd_text_right(T(T_IN_USE), px + pw - pad - n, y + 7, 0, mml.dim);
                ui_bearers(item, px, y + 30, pw);
            }
        }
        if (entries() == EQUIP && on != ON_AMOUNT && (!item || !tab)) ui_monster(px, y + (item ? 30 : 0), pw, 110, D->monster.item, 0);
        mmd_alpha(a);
    }
    if (on != ON_GOODS || list.n) mmd_cursor(hand_x - 13, hand_y);
    float r = ui_foot_key("B", T(T_BACK), ui_foot(), 0);
    r = ui_foot_key("A", T(T_ACCEPT), r, on == ON_GOODS && !most());
    if (entry == EQUIP) ui_foot_line(ui_line(MM_EQUIPMENT), r);
    else if (item && on != ON_MENU) ui_foot_line(mm_item_line(item), r);
}
const Page shop_page = {shop_open, shop_key, shop_draw, shop_done, shop_touch, shop_drag, NULL, NULL};
