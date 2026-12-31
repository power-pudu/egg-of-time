/* The modern menus' Bestiary (mm_ui.h). Its 246 entries are overlay 18's two tables of 20 bytes, bosses and the others
 * (gfx_rom.c reads the overlay from the ROM: the game never loads it for this), the numbers the main program's. */
#include <math.h>
#include <string.h>

#include "display.h"
#include "gfx_rom.h"
#include "mm_snes.h"

/* zukan.msg's strings */
enum { Z_HP = 1, Z_EXP = 4, Z_TP, Z_G, Z_TREASURE, Z_CHARM, Z_WEAK = 10, Z_ABSORBS, Z_IMMUNE, Z_LOCALES, Z_TECHS, Z_DISCOVERED = 16 };
static const uint32_t *Z(int s) { return mm_text(MMT_ZUKAN, s); }
#define STATS GAME_ADDR(0x02062868u, 0x02062888u)   /* + 24 x the monster */
#define REWARDS GAME_ADDR(0x02061b64u, 0x02061b84u) /* + 10 x: EXP, G, treasure, charm, TP */
enum { ALL = MM_BEASTS, OTHERS = 158 }; /* the first are those that are not bosses */

static UiList list = {.n = ALL};
static uint32_t since; /* when the row was chosen: its picture is read once it stays */

static int monster(int k) { return mmd_beast_part(k, 2); }
static int known(int k) {
    int e = monster(k);
    return e >= 0 && e / 8 < (int)sizeof D->seen && D->seen[e / 8] >> (e & 7) & 1;
}
static int string_of(int k) { return k < OTHERS ? k : k + 2; }

static void beast_open(void) { since = mmd.now; }
static void beast_key(uint32_t k) {
    if (has(k, KEY_B | KEY_X)) {
        ui_leave();
        return;
    }
    if (mm_snes() && !has(k, KEY_LEFT | KEY_RIGHT)) {
        int was = list.cur;
        if (ui_snes_move(&list, FIT, k) && list.cur != was) since = mmd.now;
    } else if (ui_list_move(&list, k)) since = mmd.now;
    else if (has(k, KEY_LEFT | KEY_RIGHT | KEY_L | KEY_R)) {
        int by = has(k, KEY_RIGHT | KEY_R) ? FIT : -FIT, to = SDL_clamp(list.cur + by, 0, ALL - 1);
        if (to == list.cur) return;
        list.cur = to, list.top += by, since = mmd.now;
        mm_sound(MM_SOUND_CURSOR);
    }
}

static uint32_t beast_touch(int id, float across) {
    (void)across;
    list.cur = id, since = mmd.now, mm_sound(MM_SOUND_CURSOR);
    return 0;
}
static void beast_drag(int rows) {
    int was = list.cur;
    ui_list_drag(&list, FIT, rows);
    if (list.cur != was) since = mmd.now;
}

/* ---- the texts' lines ---- */

static int ends(uint32_t c) { return c == MMT_END || c == MMT_BREAK; }
/* A copy that lasts: mm_text's are used again after eight. */
const uint32_t *ui_kept(uint32_t *to, const uint32_t *t) {
    int n = 0;
    while (n < MMT_CAP && t[n] != MMT_END) to[n] = t[n], n++;
    to[n] = MMT_END;
    return to;
}
/* The mark of an element in the game's texts, as MM_ELEMENT's; -1. */
static int element_of(uint32_t c) {
    const uint32_t marks[] = {GAME_ADDR(0x53u, 0x154u), GAME_ADDR(0x5eu, 0x1a8u), GAME_ADDR(0x58u, 0x170u), GAME_ADDR(0x5du, 0x199u)};
    for (int i = 0; i < 4; i++) if (c == marks[i]) return i;
    return -1;
}
static int is_slash(uint32_t c) { return c == mm_letter('/') || c == GAME_ADDR(MMT_END, 0x79u); } /* the Japanese one */
/* The letters from t to `end`: the elements as their icons, what follows a slash (a tech's effect) dimmed. Its width;
 * draws nothing when max_w is 0. */
float ui_marked(const uint32_t *t, const uint32_t *end, float x, float y, float max_w, uint32_t color) {
    uint32_t part[MMT_CAP + 1];
    float at = 0;
    while (t < end) {
        int n = 0, e = element_of(*t);
        if (e >= 0) {
            if (max_w > 0) mmd_art_scaled(MM_ELEMENT + e, 0, x + at, y - 1, 0.75f);
            at += 13, t++;
            continue;
        }
        if (is_slash(*t)) color = mml.dim;
        do part[n++] = *t++; while (t < end && element_of(*t) < 0 && !is_slash(*t));
        part[n] = MMT_END;
        at += max_w > 0 ? mmd_text(part, x + at, y, SDL_max(max_w - at, 1), color) : mmd_text_width(part);
    }
    return at;
}

/* Where it is met: "Era - Place", or a place under another of the same era, after blanks. */
static float locale(const uint32_t *t, int first, float x, float y, float w) {
    const uint32_t *end = t, *dash = NULL;
    uint32_t minus = mm_letter('-'), space = mm_letter(' ');
    while (!ends(*end)) end++;
    for (const uint32_t *p = t; p + 1 < end && !dash; p++) if (*p == minus && p[1] == space && (p == t || p[-1] == space || t[0] == t[1])) dash = p;
    if (!dash) return ui_marked(t, end, x, y, w, MM_WHITE);
    float era = !first && t[0] == t[1] ? 0 : ui_marked(t, dash, x, y, w, mml.dim), pw = SDL_min(ui_marked(dash + 2, end, 0, 0, 0, 0), w - era - 4);
    return ui_marked(dash + 2, end, x + w - pw, y, pw, MM_WHITE);
}

typedef struct Row { const uint32_t *t, *end; int head, sub, dim; } Row;
enum { ROWS = 24 };
/* The techs, a row each; an effect that does not fit in w takes the next. The game's lines are " - Tech / Effect", a
 * heading ("Counters:"), or after blanks the rest of the line above. */
static int tech_rows(Row *r, const uint32_t *text, float w) {
    static uint32_t title_kept[MMT_CAP + 1];
    const uint32_t minus = mm_letter('-'), space = mm_letter(' '), blank = GAME_ADDR(0x38u, 0x54u), blank2 = GAME_ADDR(0x70u, 0x25au);
    const uint32_t none = MMT_END, dot = GAME_ADDR(none, 0x68u), dot2 = GAME_ADDR(none, 0x27eu), wide = GAME_ADDR(none, 0x0du), counters = GAME_ADDR(none, 0xceu);
    const uint32_t *title = ui_kept(title_kept, Z(Z_TECHS)), *t = title;
    int n = 0, effect = 0;
    while (!ends(*t)) t++;
    r[n++] = (Row){title, t, 1, 0, 0};
    for (t = text; *t != MMT_END && n < ROWS - 1;) {
        const uint32_t *s = t, *e = t, *cut = NULL;
        while (!ends(*e)) e++;
        t = e + (*e == MMT_BREAK);
        if (s == e) continue;
        int rest = *s == blank || *s == wide || (*s == space && s + 1 < e && s[1] == space);
        int head = !rest && (e[-1] == mm_letter(':') || (e[-1] == counters && *s != dot && *s != dot2));
        while (s < e && (*s == minus || *s == space || *s == blank || *s == blank2 || *s == wide || *s == dot || *s == dot2)) s++;
        if (!rest) effect = 0;
        for (const uint32_t *p = s; p < e; p++) if (is_slash(*p)) cut = p, effect = 1;
        if (rest || !cut || cut == s || ui_marked(s, e, 0, 0, 0, 0) <= w - 7) r[n++] = (Row){s, e, head, rest, rest && effect};
        else r[n++] = (Row){s, cut, head, 0, 0}, r[n++] = (Row){cut, e, 0, 1, 1};
    }
    return n;
}

/* ---- the page ---- */

static void label_value(int label, int v, int show, float x, float y, float w) {
    mmd_text(Z(label), x, y, w, mml.dim);
    if (show) mmd_number_right(v, x + w, y, MM_WHITE);
    else mmd_text_right(mm_words("???"), x + w, y, 0, MM_WHITE);
}
static void stat_value(int stat, int v, int show, float x, float y, float w) {
    mmd_art(MM_STAT + stat, 0, x, y - 1);
    if (show) mmd_number_right(v, x + w, y, MM_WHITE);
    else mmd_text_right(mm_words("???"), x + w, y, 0, MM_WHITE);
}
static void prize(int label, int item, int show, float x, float y, float w) {
    float n = mmd_text(Z(label), x, y, 0, mml.dim) + 4;
    const uint32_t *t = show ? item ? mm_item_name(item) : mm_words("---") : mm_words("???");
    int icon = show && item && MM_KIND(item) <= MM_ACCESSORY;
    float tw = SDL_min(mmd_text_width(t), w - n - (icon ? 17 : 0));
    if (icon) ui_item_icon(item, -1, x + w - tw - 9, y + 5);
    mmd_text(t, x + w - tw, y, tw, show && !item ? mml.dim : MM_WHITE);
}
static void elements(int label, int mask, int show, float x, float y, float w) {
    float label_w = mmd_text(Z(label), x, y, w, mml.dim);
    if (!show || !mask) {
        mmd_text_right(mm_words(show ? "---" : "???"), x + w, y, 0, show ? mml.dim : MM_WHITE);
        return;
    }
    int n = 0;
    for (int e = 0; e < 4; e++) n += mask >> e & 1;
    float k = SDL_min(mmd.std ? 0.8f : 1, ((w - label_w - 3) / (float)n - 2) / 16), r = x + w;
    for (int e = 0; e < 4; e++) if (mask >> e & 1) r -= 16 * k + 2, mmd_art_scaled(MM_ELEMENT + e, 0, r, y + 5 - 8 * k, k);
}

/* The elements it is weak to, absorbs and is immune to, a bit each. */
static void hurts(uint32_t st, int mask[3]) {
    mask[0] = mask[1] = mask[2] = 0;
    for (uint32_t i = 0; i < 4; i++) { /* light, dark, water, fire: how much of it hurts */
        int v = rt_r8(st + 16 + i), bit = 1 << (3 - i);
        if (!v) mask[2] |= bit;
        else if (v < 4) mask[0] |= bit;
        else if (v > 127) mask[1] |= bit;
    }
    if (mask[2] == 15) mask[2] = 0; /* as the game shows No. 199 */
}

/* All about the one chosen, in w from bx on, down to `foot`: its picture (named: with its name below) and beside it, or on
 * a narrow page under both, the rest. */
static void details(float bx, float y, float w, float foot, int std, int named) {
    int k = list.cur, show = known(k);
    float iw = w - 126, ix = bx + 126, iy = y;
    uint32_t waited = mmd.now - since;
    mmd_panel(bx, y, 122, named ? 190 : 169);
    if (show && waited >= 80) {
        float in = SDL_min((float)(waited - 80) / 220, 1), a = mmd_alpha(in);
        mmd_clip(bx + 1, y + 1, 120, 167);
        mmd_beast(k, bx + 1 - 8 * (1 - in) * (1 - in), y + 1);
        mmd_clip(0, 0, 0, 0), mmd_alpha(a);
    }
    if (named) {
        mmd_fill(bx + 1, y + 168, 120, 1, mml.edge);
        mmd_text(show ? mm_text(MMT_MON, string_of(k)) : mm_words("???"), bx + 4, y + 174, 114, MM_WHITE);
    }

    uint32_t e = (uint32_t)SDL_max(monster(k), 0), st = STATS + 24 * e, re = REWARDS + 10 * e;
    int mask[3];
    hurts(st, mask);

    /* its places: known before the panel's height is */
    static uint32_t where_kept[MMT_CAP + 1], techs_kept[MMT_CAP + 1];
    const uint32_t *where = ui_kept(where_kept, show ? mm_text(MMT_MON_SPOT, string_of(k)) : mm_words("???"));
    int places = 1;
    for (const uint32_t *t = where; *t != MMT_END; t++) places += *t == MMT_BREAK;
    int tight = std || mmd.touch;
    float line_h = tight ? 14 : 18, pad = std ? 3 : 8, up = tight ? 2 : 4, mid = (line_h - 10) / 2;
    float h1 = (std ? 3 : 2) * line_h + (std ? 0 : 3) + 2 * up, h2 = 3 * line_h + 2 * up, h2a = 2 * line_h + 2 * up, h3 = (float)places * line_h + 2 * up;
    float ih = std ? 190 : 2 + h1 + 1 + h2 + 1 + h3;
    mmd_panel(ix, iy, iw, ih);
    float cx = ix + 1 + pad, cy = iy + 1 + up + mid, cw = iw - 2 - 2 * pad;
    if (std) {
        float half = (cw - 8) / 2, x2 = cx + half + 8;
        label_value(Z_HP, (int)rt_r16(st), show, cx, cy, half);
        stat_value(MM_DEFENSE, rt_r8(st + 15), show, cx, cy + line_h, half);
        stat_value(MM_MDEFENSE, rt_r8(st + 13), show, cx, cy + 2 * line_h, half);
        label_value(Z_EXP, (int)rt_r16(re), show, x2, cy, half);
        label_value(Z_TP, (int)rt_r16(re + 8), show, x2, cy + line_h, half);
        label_value(Z_G, (int)rt_r16(re + 2), show, x2, cy + 2 * line_h, half);
    } else {
        float third = (cw - 24) / 3, step = third + 12, y2 = cy + line_h + 3;
        label_value(Z_HP, (int)rt_r16(st), show, cx, cy, third);
        stat_value(MM_DEFENSE, rt_r8(st + 15), show, cx + step, cy, third);
        stat_value(MM_MDEFENSE, rt_r8(st + 13), show, cx + 2 * step, cy, third);
        label_value(Z_EXP, (int)rt_r16(re), show, cx, y2, third);
        label_value(Z_TP, (int)rt_r16(re + 8), show, cx + step, y2, third);
        label_value(Z_G, (int)rt_r16(re + 2), show, cx + 2 * step, y2, third);
    }
    cy += h1;
    mmd_fill(ix + 1, cy - up - mid, iw - 2, 1, mml.edge), cy++;
    float pw = std ? cw : floorf(iw * 0.56f) - 1 - 2 * pad, ex = cx, ew = cw, ey = cy;
    prize(Z_TREASURE, (int)rt_r16(re + 4), show, cx, cy, pw), prize(Z_CHARM, (int)rt_r16(re + 6), show, cx, cy + line_h, pw);
    if (std) ey += h2a, mmd_fill(ix + 1, ey - up - mid, iw - 2, 1, mml.edge), ey++;
    else ex = cx + pw + 2 * pad + 1, ew = cx + cw - ex, mmd_fill(ex - pad - 1, cy - up - mid, 1, h2, mml.edge);
    elements(Z_WEAK, mask[0], show, ex, ey, ew), elements(Z_ABSORBS, mask[1], show, ex, ey + line_h, ew), elements(Z_IMMUNE, mask[2], show, ex, ey + 2 * line_h, ew);
    cy = ey + h2;
    mmd_fill(ix + 1, cy - up - mid, iw - 2, 1, mml.edge), cy++;
    for (int i = 0; i < places; i++) {
        locale(where, !i, cx, cy + (float)i * line_h, cw);
        while (!ends(*where)) where++;
        where++;
    }

    /* the techs in two columns: parted at a heading where that is short enough, else in half */
    float tx = std ? bx : ix, ty = iy + ih + 4, tw = bx + w - tx, th = foot - ty, col = (tw - 2 - 2 * pad - 6) / 2;
    mmd_panel(tx, ty, tw, th);
    if (!show) {
        mmd_text(Z(Z_TECHS), tx + 1 + pad, ty + 5, 0, mml.dim), mmd_text(mm_words("???"), tx + 8 + pad, ty + 18, 0, MM_WHITE);
    } else {
        Row rows[ROWS];
        int n = tech_rows(rows, ui_kept(techs_kept, mm_text(MMT_MON_TECH, string_of(k))), col), cut = 0;
        #define TALLEST(c) SDL_max(c, n - (c))
        for (int i = 1; i < n; i++) if (rows[i].head && (!cut || TALLEST(i) < TALLEST(cut))) cut = i;
        int room = SDL_max((int)((th - 8) / 13), 1);
        if (!cut || TALLEST(cut) > room) cut = n <= room ? n : (n + 1) / 2;
        while (cut < n && rows[cut].sub) cut++;
        float step = SDL_min(13, (th - 7) / (float)TALLEST(cut));
        for (int i = 0; i < n; i++) {
            float rx = tx + 1 + pad + (i < cut ? 0 : col + 6), in = rows[i].head ? 0 : rows[i].sub ? 14 : 7;
            ui_marked(rows[i].t, rows[i].end, rx + in, ty + 5 + (float)(i < cut ? i : i - cut) * step, col - in, rows[i].head || rows[i].dim ? mml.dim : MM_WHITE);
        }
        #undef TALLEST
    }
}

static void beast_draw(void) {
    int std = mmd.std, k = list.cur, found = 0, both = display_both_shown();
    ui_top(title_text(MM_BESTIARY));
    for (int i = 0; i < ALL; i++) found += known(i);
    char s[24];
    float r = mmd.w - page_x();
    SDL_snprintf(s, sizeof s, "%d%%", (found * 100 + ALL - 1) / ALL);
    r -= mmd_text_right(mm_words(s), r, BAR_Y, 0, MM_WHITE) + 8;
    SDL_snprintf(s, sizeof s, "%d/%d", found, ALL);
    r -= mmd_text_right(mm_words(s), r, BAR_Y, 0, MM_WHITE) + 6;
    mmd_text_right(Z(Z_DISCOVERED), r, BAR_Y, 0, mml.dim);

    mmd_page(1);
    list.wide = both;
    float x = page_x(), y = TOP, lw = both ? page_w() : std ? 170 : 192, bar = both ? 20 : 7, off;
    int last, first = ui_list_begin(&list, x, y, lw, FIT, &last, &off);
    for (int i = first; i < last; i++) {
        float ry = y + 1 + (float)(i * ROW_H) - off, end = x + lw - bar - (std ? 1 : 5);
        int seen = known(i);
        ui_touch(i, x, ry, lw, ROW_H);
        if (i == k) mmd_lit(x + 1, ry, lw - bar, ROW_H);
        float a = mmd_alpha(seen ? 1 : i == k ? 0.9f : 0.6f);
        SDL_snprintf(s, sizeof s, "%03d", i + 1);
        mmd_text(mm_words(s), x + (std ? 3 : 6), ry + ROW_Y, 0, mml.dim);
        if (seen && i >= OTHERS) end -= 18, mmd_art_at(MM_BOSS, 0, end + 9, ry + ROW_Y + 5);
        float nx = x + (std ? 23 : 28);
        const uint32_t *name = seen ? mm_text(MMT_MON, string_of(i)) : mm_words("???");
        if (both && mmd.touch) mmd_text_big(name, nx + 8, roundf(ry + ROW_H / 2.0f - 2 * mmd_text_middle()), seen ? MM_WHITE : mml.dim);
        else mmd_text(name, nx, ry + ROW_Y, end - nx - 3, seen ? MM_WHITE : mml.dim);
        mmd_alpha(a);
    }
    ui_list_end(&list, x, y, lw, FIT);
    float bx = x + lw + (std ? 4 : 8);
    if (!both) details(bx, y, x + page_w() - bx, (float)(std && !mmd.touch ? 292 : TOP + FULL_H), std, 1);
    mmd_cursor(x - 13, y + ROW_Y + (float)((list.cur - list.top) * ROW_H));
    ui_foot_usual(ui_line(MM_BESTIARY), 1);
}

static void beast_above(void) {
    char s[8];
    SDL_snprintf(s, sizeof s, "%03d", list.cur + 1);
    ui_top(known(list.cur) ? mm_text(MMT_MON, string_of(list.cur)) : mm_words("???"));
    mmd_text_right(mm_words(s), mmd.w - page_x(), BAR_Y, 0, mml.dim);
    mmd_page(1);
    details(page_x(), TOP, page_w(), ABOVE_FOOT, 0, 0);
}
static uint32_t beast_above_key(void) { return (uint32_t)list.cur << 8 | SDL_min(((uint32_t)SDL_GetTicks() - since) / 16, 20u); } /* its picture comes in */
const Page bestiary_page = {beast_open, beast_key, beast_draw, NULL, beast_touch, beast_drag, beast_above, beast_above_key};

/* ---- the SNES style's: the list with the picture beside it, then all about the one chosen ---- */

static int reading;

static void snes_open(void) { beast_open(), reading = 0; }
static void snes_key(uint32_t k) {
    if (reading && has(k, KEY_B | KEY_A)) reading = 0, mm_sound(MM_SOUND_CURSOR);
    else if (!reading && has(k, KEY_A) && !display_both_shown()) reading = 1, mm_sound(MM_SOUND_CURSOR);
    else if (reading && has(k, KEY_LEFT | KEY_RIGHT | KEY_L | KEY_R)) return;
    else beast_key(k);
}
static uint32_t snes_touch(int id, float across) {
    if (id == ALL || id == list.cur) return KEY_A;
    return beast_touch(id, across);
}
static void snes_drag(int rows) {
    int was = list.cur;
    if (reading) return;
    ui_list_drag(&list, snes_fit(192), rows);
    if (list.cur != was) since = mmd.now;
}

static void about(void) {
    int k = list.cur, show = known(k), e = SDL_max(monster(k), 0), mask[3];
    uint32_t st = STATS + 24 * (uint32_t)e, re = REWARDS + 10 * (uint32_t)e;
    static uint32_t where_kept[MMT_CAP + 1], techs_kept[MMT_CAP + 1];
    const uint32_t *where = ui_kept(where_kept, show ? mm_text(MMT_MON_SPOT, string_of(k)) : mm_words("???"));
    int places = 1;
    for (const uint32_t *t = where; *t != MMT_END; t++) places += *t == MMT_BREAK;
    hurts(st, mask);
    float line_h = 11, y = 40, x = 24, half = 60;
    int wh = (int)ceilf((float)(8 + 2 + 11 * SDL_min(places, 5)) / 8) * 8, ty = 128 + wh;
    char s[8];
    SDL_snprintf(s, sizeof s, "%03d", k + 1);
    mmd_snes_window(16, 16, 224, 24, 0, 24, 0), mmd_snes_window(16, 40, 144, 48, 0, 48, 0), mmd_snes_window(160, 40, 80, 48, 0, 48, 0);
    mmd_snes_window(16, 88, 224, 40, 0, 40, 0), mmd_snes_window(16, 128, 224, wh, 0, wh, 0), mmd_snes_window(16, ty, 224, 208 - ty, 0, 208 - ty, 0);
    mmd_text(mm_words(s), x, 23, 0, mml.dim), mmd_text(show ? mm_text(MMT_MON, string_of(k)) : mm_words("???"), x + 24, 23, 170, MM_WHITE);
    y += 7;
    label_value(Z_HP, (int)rt_r16(st), show, x, y, half), label_value(Z_EXP, (int)rt_r16(re), show, x + 68, y, half);
    stat_value(MM_DEFENSE, rt_r8(st + 15), show, x, y + 12, half), label_value(Z_TP, (int)rt_r16(re + 8), show, x + 68, y + 12, half);
    stat_value(MM_MDEFENSE, rt_r8(st + 13), show, x, y + 24, half), label_value(Z_G, (int)rt_r16(re + 2), show, x + 68, y + 24, half);
    elements(Z_WEAK, mask[0], show, 166, y, 68), elements(Z_ABSORBS, mask[1], show, 166, y + 12, 68), elements(Z_IMMUNE, mask[2], show, 166, y + 24, 68);
    prize(Z_TREASURE, (int)rt_r16(re + 4), show, x, 97, 208), prize(Z_CHARM, (int)rt_r16(re + 6), show, x, 110, 208);
    float step = SDL_min(line_h, (float)(wh - 10) / (float)places);
    for (int i = 0; i < places; i++) {
        locale(where, !i, x, 134 + (float)i * step, 208);
        while (!ends(*where)) where++;
        where++;
    }
    float top = (float)ty + 6, th = (float)(208 - ty) - 11, col = 101;
    if (!show) mmd_text(Z(Z_TECHS), x, top, 0, mml.dim), mmd_text(mm_words("???"), x + 7, top + line_h, 0, MM_WHITE);
    else {
        Row rows[ROWS];
        int n = tech_rows(rows, ui_kept(techs_kept, mm_text(MMT_MON_TECH, string_of(k))), col), room = SDL_max((int)(th / line_h), 1), cut = n <= room ? n : (n + 1) / 2;
        while (cut < n && rows[cut].sub) cut++;
        step = SDL_min(line_h, th / (float)SDL_max(cut, n - cut));
        for (int i = 0; i < n; i++) {
            float rx = x + (i < cut ? 0 : col + 6), in = rows[i].head ? 0 : rows[i].sub ? 14 : 7;
            ui_marked(rows[i].t, rows[i].end, rx + in, top + (float)(i < cut ? i : i - cut) * step, col - in, rows[i].head || rows[i].dim ? mml.dim : MM_WHITE);
        }
    }
}

static void snes_draw(void) {
    if (reading && !snes_behind) {
        about();
        ui_touch(ALL, 16, 16, 224, 192), snes_back();
        return;
    }
    int k = list.cur, found = 0, last;
    char s[24];
    float top;
    for (int i = 0; i < ALL; i++) found += known(i);
    mmd_snes_window(16, 16, 96, 192, 0, 192, 0), mmd_snes_window(112, 16, 128, 192, 0, 192, 0);
    int first = snes_list(&list, 16, 16, 96, 192, &last, &top);
    for (int i = first; i < last; i++) {
        float y = top + (float)(SNES_ROW * i), room = mmd.touch ? 48 : i >= OTHERS ? 50 : 62;
        int seen = known(i);
        SDL_snprintf(s, sizeof s, "%03d", i + 1);
        mmd_text(mm_words(s), 21, y - 1, 0, mml.dim);
        mmd_text(seen ? mm_text(MMT_MON, string_of(i)) : mm_words("???"), 40, y - 1, room, seen ? MM_WHITE : SNES_DIM);
        if (seen && i >= OTHERS && !mmd.touch) mmd_art_scaled(MM_BOSS, 0, 91, y - 2, 0.75f);
        ui_touch(i, 16, y - (float)(SNES_ROW - 8) / 2, 96, SNES_ROW);
    }
    snes_list_end(&list, 16, 16, 96, 192), snes_more(&list, 106, 27, 192);
    if (known(k) && (snes_behind || mmd.now - since >= 80)) mmd_beast(k, 116, 20);
    snes_middle(known(k) ? mm_text(MMT_MON, string_of(k)) : mm_words("???"), 176, 191, 72, MM_WHITE);
    SDL_snprintf(s, sizeof s, "%d%%", (found * 100 + ALL - 1) / ALL), mmd_text(mm_words(s), 118, 191, 0, mml.dim);
    ui_touch(ALL, 112, 16, 128, 192);
    snes_hand(6, top + (float)(SNES_ROW * k) + 1);
    snes_back();
}
static uint32_t snes_above_key(void) { return (uint32_t)list.cur; }
const Page snes_bestiary_page = {snes_open, snes_key, snes_draw, NULL, snes_touch, snes_drag, about, snes_above_key};
