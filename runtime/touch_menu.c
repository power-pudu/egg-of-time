/* System Settings as a touch screen: the menu of system_menu.c laid out for fingers, in the game's steel look (the
 * battle UI's bars and buttons, its teal frame, the runtime's pixel letters on a dark striped backdrop).
 *
 * A header bar with Back at its left end and the section's name; under Back, the sections (the settings page split
 * by what its rows change, then the menu's other pages: Steam version, Cheats, Controls, Achievements); right of
 * them the section's rows, ROW_H tall, scrolled by dragging and flung on like the battle lists; a footer with the
 * chosen row's description. A setting of a few values steps with the arrows at its value's ends (or a tap on the
 * row: the next); one of more than CHOICES_INLINE values opens a list of them over the rows; an Off/On setting is a
 * switch; a volume is a slider, set where the finger touches it and dragged; an action (Quit to title, a dump, Log in) is pressed as A. The menu's questions show as a panel with Yes and
 * No, the only things touchable meanwhile.
 *
 * Nothing changes here: a touch becomes system_menu.c's sysmenu_press, sysmenu_pick, sysmenu_go or sysmenu_answer, the
 * same paths as the keys, which also still move the menu's cursor (the frame follows it, and its section is shown).
 *
 * Rows partly scrolled out are drawn whole into a scratch buffer and copied clipped to the list. */
#include "touch_menu.h"

#include <stdlib.h>

#include <SDL3/SDL.h>

#include "battle_ui.h"
#include "controls.h"
#include "display.h"
#include "modern_menu.h"
#include "rt.h"
#include "second_display.h"
#include "ui_font.h"
#include "ui_panel.h"
#include "ui_text.h"

/* Open, and this design's (not the modern menus'). */
static int here(void) { return sysmenu_is_open() && !mm_covers(); }

enum {
    HEAD_H = 24,      /* the header bar */
    FOOT_H = 26,      /* the footer bar */
    ROW_H = 24,       /* a row, with its 2-row gap */
    ACH_H = 36,       /* an achievement's row: its badge */
    CHOICE_H = 18,    /* an entry of the choice list */
    BADGE = 29,       /* CHEEVOS_BADGE */
    CHOICES_INLINE = 5, /* more values than this: the choice list */
    MAX_ROWS = 320,
    MAX_HITS = 160,
    SCRATCH_W = 2048,
    SCRATCH_H = 48,
};

typedef struct Hit {
    UiRect r;
    TmHit h;
    int kind, count; /* the row's (SM_ROW_*), its values */
} Hit;

static struct {
    int was_open;
    int sec, settings_sec;        /* the section shown; the settings page's last (back from a page) */
    unsigned present;             /* sections with rows (as the settings page last listed them) */
    int last_lit;                 /* the row the menu's cursor was on */
    float offset, max;            /* the rows' scroll */
    BuiScroll scroll;
    int choice;                   /* the row whose choice list is open (-1: none) */
    float coffset, cmax;
    BuiScroll cscroll;
    int pressed, dragged, ignore, in_list;
    Hit start;                    /* what the press began on */
    TmLayout lay;
    Hit hits[MAX_HITS];
    int nhits;
    int on_sections;              /* keys move between the sections (left), else through the rows (right) */
    uint32_t held;                /* keys taken here, kept from the menu until let go */
} T = {.present = ~0u, .choice = -1, .last_lit = -1, .on_sections = 1};

static uint32_t scratch[SCRATCH_W * 192]; /* 192 rows: ui_draw_text_in clips to them */

float tmenu_offset(void) { return T.offset; }
int tmenu_choice_row(void) { return T.choice; }

void tmenu_layout(int w, int h, TmLayout *l) {
    int lw = SDL_clamp(w * 30 / 100, 72, 120);
    l->w = w, l->h = h;
    l->back = (UiRect){3, 3, lw - 6, HEAD_H - 6};
    int top = HEAD_H + 2, avail = h - top - 2, sh = SDL_min(22, (avail - 2 * (SM_SEC_COUNT - 1)) / SM_SEC_COUNT);
    for (int i = 0; i < SM_SEC_COUNT; i++) l->sections[i] = (UiRect){3, top + i * (sh + 2), lw - 6, sh};
    l->list = (UiRect){lw, HEAD_H + 2, w - lw - 3, h - HEAD_H - 2 - FOOT_H - 2};
    l->footer = (UiRect){lw - 3, h - FOOT_H, w - lw + 3, FOOT_H};
    l->rows_shown = l->list.h / ROW_H;
}

static void add_hit(UiRect r, int what, int index, int kind, int count) {
    if (T.nhits < MAX_HITS) T.hits[T.nhits++] = (Hit){r, {what, index}, kind, count};
}

static int inside(UiRect r, int x, int y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

static UiRect clip(UiRect a, UiRect b) {
    int x0 = SDL_max(a.x, b.x), y0 = SDL_max(a.y, b.y), x1 = SDL_min(a.x + a.w, b.x + b.w), y1 = SDL_min(a.y + a.h, b.y + b.h);
    return (UiRect){x0, y0, SDL_max(x1 - x0, 0), SDL_max(y1 - y0, 0)};
}

static Hit hit_at(int x, int y) {
    for (int i = T.nhits - 1; i >= 0; i--) /* the last added is on top */
        if (inside(T.hits[i].r, x, y)) return T.hits[i];
    return (Hit){{0, 0, 0, 0}, {TM_HIT_NONE, -1}, 0, 0};
}

TmHit tmenu_hit(int x, int y) { return hit_at(x, y).h; }

/* text cut to at most w pixels, ending in ".." when cut (a buffer shared by every call) */
static const char *fit(const char *text, int w) {
    static char buf[256];
    if (!text) return "";
    if (ui_text_width(text) <= w) return text;
    for (size_t n = SDL_min(SDL_strlen(text), sizeof buf - 3);; n--) {
        if ((text[n] & 0xC0) == 0x80) continue; /* a whole UTF-8 character */
        SDL_memcpy(buf, text, n);
        SDL_memcpy(buf + n, "..", 3);
        if (n == 0 || ui_text_width(buf) <= w) break;
    }
    return buf;
}

static void text(uint32_t *s, int sw, const char *t, int x, int y, int w, uint32_t color) {
    ui_draw_text_in(s, sw, fit(t, w), x, y, color);
}

static void text_centred(uint32_t *s, int sw, const char *t, UiRect r, uint32_t color) {
    const char *f = fit(t, r.w - 4);
    ui_draw_text_in(s, sw, f, r.x + (r.w - ui_text_width(f)) / 2, r.y + (r.h - UI_FONT_H) / 2, color);
}

/* The scratch's sw x sh picture (0: none) copied to the layer at (x, y), clipped to c. */
static void put(uint32_t *layer, int w, UiRect c, int x, int y, int sw, int sh) {
    for (int py = SDL_max(y, c.y); py < SDL_min(y + sh, c.y + c.h); py++)
        for (int px = SDL_max(x, c.x); px < SDL_min(x + sw, c.x + c.w); px++) {
            uint32_t p = scratch[(py - y) * sw + px - x];
            if (p) layer[py * w + px] = p;
        }
}

static void clear_scratch(int sw, int sh) { SDL_memset(scratch, 0, (size_t)sw * (size_t)sh * sizeof *scratch); }

static void button(uint32_t *s, int sw, UiRect r, int lit) {
    ui_design_panel_in(s, sw, r, lit ? UI_SKIN_LIT : UI_SKIN_BUTTON);
    if (lit) ui_cursor_in(s, sw, r);
}

/* An achievement's badge at (x, y): coloured, or greyed and darkened; over the panel by its alpha. */
static void badge(uint32_t *s, int sw, const uint32_t *b, int grey, int x, int y) {
    for (int py = 0; py < BADGE; py++)
        for (int px = 0; px < BADGE; px++) {
            uint32_t *d = &s[(y + py) * sw + x + px], c = b ? b[py * BADGE + px] : 0xFF101010u;
            if (grey) {
                uint32_t l = ((c & 0xFF) * 77 + (c >> 8 & 0xFF) * 150 + (c >> 16 & 0xFF) * 29) >> 9;
                c = (c & 0xFF000000u) | l << 16 | l << 8 | l;
            }
            uint32_t al = c >> 24, out = 0xFF000000u;
            for (int k = 0; k < 24; k += 8) out |= (((c >> k & 0xFF) * al + (*d >> k & 0xFF) * (255 - al)) / 255) << k;
            *d = out;
        }
}

static int row_height(const SmRow *r) { return r->kind == SM_ROW_ACHIEVEMENT ? ACH_H : ROW_H; }

/* Row `id` drawn into the scratch (rw wide), its hits added at the layer's (x, y) clipped to the list. */
static void draw_row(int id, const SmRow *r, int rw, int x, int y) {
    int rh = row_height(r) - 2, ty = (rh - UI_FONT_H) / 2;
    clear_scratch(rw, rh);
    UiRect lc = T.lay.list, whole = clip((UiRect){x, y, rw, rh}, lc);
    uint32_t label = r->lit ? UI_WHITE : UI_GREY, value = r->lit ? UI_YELLOW : UI_WHITE;
    if (r->kind == SM_ROW_HEADING) {
        text_centred(scratch, rw, r->title, (UiRect){0, 0, rw, rh}, r->lit ? UI_YELLOW : UI_WHITE);
        return;
    }
    button(scratch, rw, (UiRect){0, 0, rw, rh}, r->lit);
    switch (r->kind) {
    case SM_ROW_CHOICE: {
        int vw = SDL_clamp(rw * 45 / 100, 60, 120);
        UiRect box = {rw - vw - 3, 3, vw, rh - 6};
        ui_design_panel_in(scratch, rw, box, UI_SKIN_BUTTON);
        if (r->lit) ui_cursor_in(scratch, rw, box);
        text(scratch, rw, r->title, 6, ty, box.x - 9, label);
        text_centred(scratch, rw, r->value, (UiRect){box.x + 14, box.y, box.w - 28, box.h}, value);
        ui_draw_text_in(scratch, rw, "<", box.x + 5, ty, UI_WHITE);
        ui_draw_text_in(scratch, rw, ">", box.x + box.w - 9, ty, UI_WHITE);
        int many = r->count > CHOICES_INLINE;
        add_hit(whole, many ? TM_HIT_ROW : TM_HIT_RIGHT, id, r->kind, r->count);
        add_hit(clip((UiRect){x + box.x, y, 18, rh}, lc), TM_HIT_LEFT, id, r->kind, r->count);
        add_hit(clip((UiRect){x + box.x + box.w - 18, y, 21, rh}, lc), TM_HIT_RIGHT, id, r->kind, r->count);
        return;
    }
    case SM_ROW_SLIDER: {
        int tw = ui_text_width("100%");
        UiRect bar = {rw * 45 / 100, 0, rw - rw * 45 / 100 - tw - 10, rh};
        text(scratch, rw, r->title, 6, ty, bar.x - 9, label);
        ui_slider_in(scratch, rw, bar, r->current, r->count - 1, r->lit);
        ui_draw_text_in(scratch, rw, r->value, rw - 6 - ui_text_width(r->value), ty, value);
        add_hit(whole, TM_HIT_ROW, id, r->kind, r->count);
        add_hit(clip((UiRect){x + bar.x, y, bar.w, rh}, lc), TM_HIT_SLIDER, id, r->kind, r->count);
        return;
    }
    case SM_ROW_SWITCH: {
        UiRect sw = {rw - 43, 2, 40, rh - 4}; /* as tall as the game's buttons allow: a design's edges need it */
        int on = r->current != 0;
        ui_design_panel_in(scratch, rw, sw, on ? UI_SKIN_LIT : UI_SKIN_BUTTON);
        text_centred(scratch, rw, r->value, sw, on ? UI_WHITE : UI_GREY);
        text(scratch, rw, r->title, 6, ty, sw.x - 9, label);
        break;
    }
    case SM_ROW_FIELD: {
        int vw = SDL_clamp(rw * 55 / 100, 60, 160);
        UiRect box = {rw - vw - 3, 3, vw, rh - 6};
        ui_design_panel_in(scratch, rw, box, UI_SKIN_BUTTON);
        if (r->lit || r->current) ui_cursor_in(scratch, rw, box);
        text(scratch, rw, r->title, 6, ty, box.x - 9, label);
        text_centred(scratch, rw, r->value, box, value);
        break;
    }
    case SM_ROW_BINDING: {
        int cw = SDL_clamp(rw * 28 / 100, 40, 90);
        UiRect cells[2] = {{rw - 2 * cw - 7, 3, cw, rh - 6}, {rw - cw - 3, 3, cw, rh - 6}};
        text(scratch, rw, r->title, 6, ty, cells[0].x - 9, label);
        for (int c = 0; c < 2; c++) {
            ui_design_panel_in(scratch, rw, cells[c], UI_SKIN_BUTTON);
            if (r->lit && r->current == c) ui_cursor_in(scratch, rw, cells[c]);
            text_centred(scratch, rw, c ? r->value2 : r->value, cells[c], r->lit && r->current == c ? UI_YELLOW : UI_WHITE);
            add_hit(clip((UiRect){x + cells[c].x, y, cells[c].w, rh}, lc), TM_HIT_ROW, id | (c ? 0x100 : 0), r->kind, 0);
        }
        return;
    }
    case SM_ROW_ACHIEVEMENT: {
        badge(scratch, rw, r->badge, r->grey, 3, 3);
        int tx = BADGE + 8, rwid = ui_text_width(r->value);
        uint32_t c = r->unlocked ? (r->lit ? UI_YELLOW : UI_WHITE) : (r->lit ? UI_WHITE : UI_GREY);
        text(scratch, rw, r->title, tx, 5, rw - tx - rwid - 12, c);
        ui_draw_text_in(scratch, rw, r->value, rw - rwid - 6, 5, c);
        text(scratch, rw, r->value2, tx, 19, rw - tx - 6, r->lit ? UI_WHITE : UI_GREY);
        break;
    }
    default: { /* an action: its value, and an arrow */
        int vw = r->value[0] ? SDL_min(ui_text_width(r->value), rw / 2) : 0;
        text(scratch, rw, r->title, 6, ty, rw - vw - 24, label);
        text(scratch, rw, r->value, rw - vw - 16, ty, vw, value);
        ui_draw_text_in(scratch, rw, ">", rw - 10, ty, UI_WHITE);
        break;
    }
    }
    add_hit(whole, TM_HIT_ROW, id, r->kind, r->count);
}

/* The sections' page, for those that are one (else the settings page). */
static int page_of(int sec) {
    switch (sec) {
    case SM_SEC_STEAM: return SM_PAGE_STEAM;
    case SM_SEC_CHEATS: return SM_PAGE_CHEATS;
    case SM_SEC_CONTROLS: return SM_PAGE_CONTROLS;
    case SM_SEC_ACHIEVEMENTS: return SM_PAGE_ACHIEVEMENTS;
    default: return SM_PAGE_SETTINGS;
    }
}

/* The rows shown: the page's, on the settings page those of the section shown. Returns how many. */
static int view_rows(int *rows) {
    int all[MAX_ROWS], n = sysmenu_rows(all, MAX_ROWS), k = 0;
    int settings = sysmenu_page() == SM_PAGE_SETTINGS;
    if (settings) {
        unsigned present = 0;
        for (int i = 0; i < n; i++) present |= 1u << sysmenu_section_of(all[i]);
        T.present = present;
    }
    for (int i = 0; i < n; i++)
        if (!settings || sysmenu_section_of(all[i]) == T.sec) rows[k++] = all[i];
    return k;
}

/* The section shown follows the menu: its page, or on the settings page the cursor's row's section when the cursor
 * moved there (by keys, or a section tapped). */
static void follow_menu(void) {
    int page = sysmenu_page();
    if (page != SM_PAGE_SETTINGS) {
        static const int sec_of[] = {[SM_PAGE_STEAM] = SM_SEC_STEAM, [SM_PAGE_CHEATS] = SM_SEC_CHEATS,
                                     [SM_PAGE_CONTROLS] = SM_SEC_CONTROLS, [SM_PAGE_ACHIEVEMENTS] = SM_SEC_ACHIEVEMENTS,
                                     [SM_PAGE_AUDIO] = SM_SEC_SOUND};
        if (T.sec != sec_of[page]) T.sec = sec_of[page], T.offset = 0, T.scroll = (BuiScroll){0};
        return;
    }
    int all[MAX_ROWS], n = sysmenu_rows(all, MAX_ROWS), lit = -1;
    for (int i = 0; i < n && lit < 0; i++)
        if (sysmenu_row(all[i], 8).lit) lit = all[i];
    int sec = lit >= 0 ? sysmenu_section_of(lit) : T.settings_sec;
    if (page_of(sec) != SM_PAGE_SETTINGS) sec = T.settings_sec; /* on a page's row (back from it): the last section */
    if (sec != T.sec) T.sec = sec, T.offset = 0, T.scroll = (BuiScroll){0};
    T.settings_sec = sec;
}

static void backdrop(uint32_t *layer, int w, int h) {
    for (int y = 0; y < h; y++) {
        uint32_t c = ui_design_back(y);
        for (int x = 0; x < w; x++) layer[y * w + x] = c;
    }
}

/* Two lines at most of text w pixels wide in r, broken between words. */
static void lines(uint32_t *layer, int w, const char *t, UiRect r) {
    if (!t || !t[0]) return;
    int tw = r.w - 12;
    if (ui_text_width(t) <= tw) {
        ui_draw_text_in(layer, w, t, r.x + 6, r.y + (r.h - UI_FONT_H) / 2, UI_WHITE);
        return;
    }
    char line[256];
    size_t len = SDL_strlcpy(line, t, sizeof line), cut = 0;
    for (size_t i = 1; i < len && i < sizeof line - 1; i++) {
        if (line[i] != ' ') continue;
        line[i] = 0;
        int fits = ui_text_width(line) <= tw;
        line[i] = ' ';
        if (!fits) break;
        cut = i;
    }
    if (!cut) {
        text(layer, w, t, r.x + 6, r.y + (r.h - UI_FONT_H) / 2, tw, UI_WHITE);
        return;
    }
    line[cut] = 0;
    ui_draw_text_in(layer, w, line, r.x + 6, r.y + 4, UI_WHITE);
    text(layer, w, line + cut + 1, r.x + 6, r.y + 14, tw, UI_WHITE);
}

static void draw_choices(uint32_t *layer, int w) {
    UiRect p = T.lay.list;
    ui_design_panel_in(layer, w, p, UI_SKIN_BAR);
    SmRow r = sysmenu_row(T.choice, 8);
    int n = r.count, cur = r.current;
    UiRect in = {p.x + 4, p.y + 4, p.w - 8, p.h - 8};
    T.cmax = SDL_max((float)(n * CHOICE_H - in.h), 0.0f);
    T.coffset = SDL_clamp(T.coffset, 0.0f, T.cmax);
    for (int i = 0; i < n; i++) {
        int y = in.y + i * CHOICE_H - (int)T.coffset;
        if (y + CHOICE_H <= in.y || y >= in.y + in.h) continue;
        clear_scratch(in.w, CHOICE_H - 2);
        button(scratch, in.w, (UiRect){0, 0, in.w, CHOICE_H - 2}, i == cur);
        text_centred(scratch, in.w, sysmenu_choice_label(T.choice, i), (UiRect){0, 0, in.w, CHOICE_H - 2}, i == cur ? UI_YELLOW : UI_WHITE);
        put(layer, w, in, in.x, y, in.w, CHOICE_H - 2);
        add_hit(clip((UiRect){in.x, y, in.w, CHOICE_H - 2}, in), TM_HIT_CHOICE, i, 0, n);
    }
}

static void draw_question(uint32_t *layer, int w, int h, const char **q, int n, int yes) {
    int pw = SDL_min(w - 20, 240), ph = 20 + 12 * n + 34;
    UiRect p = {(w - pw) / 2, (h - ph) / 2, pw, ph};
    ui_design_panel_in(layer, w, p, UI_SKIN_BAR);
    for (int i = 0; i < n; i++) text_centred(layer, w, q[i], (UiRect){p.x, p.y + 8 + 12 * i, p.w, UI_FONT_H + 2}, UI_WHITE);
    for (int i = 0; i < 2; i++) {
        UiRect b = {p.x + p.w / 2 - 70 + 76 * i, p.y + p.h - 30, 64, 22};
        int lit = (i == 0) == (yes != 0);
        button(layer, w, b, lit);
        text_centred(layer, w, ui_text(i == 0 ? "Yes" : "No"), b, lit ? UI_WHITE : UI_GREY);
        add_hit(b, i == 0 ? TM_HIT_YES : TM_HIT_NO, 0, 0, 0);
    }
}

static void forget(void) {
    T.choice = -1, T.offset = T.coffset = 0, T.scroll = T.cscroll = (BuiScroll){0};
    T.last_lit = -1, T.sec = T.settings_sec = SM_SEC_GAME, T.nhits = 0, T.on_sections = 1;
}

int tmenu_compose(uint32_t *layer, int w, int h) {
    if (!here()) {
        if (T.was_open) forget();
        T.was_open = 0;
        return 0;
    }
    if (!T.was_open && sysmenu_row(SET_UI_STYLE, 8).lit) T.on_sections = 0; /* changed in the modern menus' */
    T.was_open = 1;
    if (w > SCRATCH_W) return 0;
    tmenu_layout(w, h, &T.lay);
    TmLayout *l = &T.lay;
    T.nhits = 0;
    follow_menu();
    backdrop(layer, w, h);
    if (sysmenu_asking_load()) { /* the pad's Quick load: its question alone, over the whole screen */
        const char *q[3];
        int yes, nq = sysmenu_question(q, 3, &yes);
        T.choice = -1;
        draw_question(layer, w, h, q, nq, yes);
        return 1;
    }

    /* the rows */
    int rows[MAX_ROWS], n = view_rows(rows), content = 0, lit = -1;
    const char *about = "";
    static char about_buf[256];
    for (int i = 0; i < n; i++) {
        SmRow r = sysmenu_row(rows[i], 120);
        if (r.lit) {
            lit = rows[i];
            if (T.on_sections) r.description = ui_text("{A} open.  {B} back to game.");
            SDL_strlcpy(about_buf, r.description ? r.description : "", sizeof about_buf), about = about_buf;
            if (rows[i] != T.last_lit) T.last_lit = rows[i], T.offset = (float)SDL_clamp((int)T.offset, content + row_height(&r) - l->list.h, content);
            if (sysmenu_typing()) T.offset = (float)content; /* the field typed in at the top: the keyboard covers the bottom */
        }
        content += row_height(&r);
    }
    /* a choice list stays only over its row: keys that moved the cursor or the page close it */
    if (T.choice >= 0 && (sysmenu_page() != SM_PAGE_SETTINGS || lit != T.choice)) T.choice = -1;
    T.max = SDL_max((float)(content - l->list.h), 0.0f);
    T.offset = SDL_clamp(T.offset, 0.0f, T.max);
    for (int i = 0, y = l->list.y - (int)T.offset; i < n; i++) {
        SmRow r = sysmenu_row(rows[i], 120);
        int rh = row_height(&r);
        if (y + rh > l->list.y && y < l->list.y + l->list.h) {
            int vw = SDL_clamp(l->list.w * 45 / 100, 60, 120) - 28; /* the value's room in a choice's box */
            r = sysmenu_row(rows[i], vw);
            if (T.on_sections) r.lit = 0; /* the frame is on the sections */
            draw_row(rows[i], &r, l->list.w, l->list.x, y);
            put(layer, w, l->list, l->list.x, y, l->list.w, rh - 2);
        }
        y += rh;
    }

    /* the header, the sections, the footer */
    ui_design_panel_in(layer, w, (UiRect){0, 0, w, HEAD_H}, UI_SKIN_BAR);
    button(layer, w, l->back, 0);
    text_centred(layer, w, ui_text("{SELECT} Back to game"), l->back, UI_WHITE);
    add_hit(l->back, TM_HIT_BACK, 0, 0, 0);
    text_centred(layer, w, sysmenu_section_title(T.sec), (UiRect){l->list.x, 0, l->list.w, HEAD_H}, UI_WHITE);
    for (int s = 0, slot = 0; s < SM_SEC_COUNT; s++) {
        if (!(T.present >> s & 1)) continue;
        UiRect b = l->sections[slot++];
        if (s == T.sec && !T.on_sections) ui_design_panel_in(layer, w, b, UI_SKIN_LIT); /* shown, the keys in the rows */
        else button(layer, w, b, s == T.sec);
        text_centred(layer, w, sysmenu_section_title(s), b, s == T.sec ? UI_WHITE : UI_GREY);
        add_hit(b, TM_HIT_SECTION, s, 0, 0);
    }
    ui_design_panel_in(layer, w, l->footer, UI_SKIN_BAR);
    lines(layer, w, about, l->footer);

    /* over them: the choice list, a question (only they take touches then) */
    const char *q[3];
    int yes, nq = sysmenu_question(q, 3, &yes);
    if (nq) {
        T.nhits = 0, T.choice = -1;
        draw_question(layer, w, h, q, nq, yes);
    } else if (T.choice >= 0) {
        T.nhits = 0;
        draw_choices(layer, w);
    }
    return 1;
}

static void open_section(int s) {
    int page = page_of(s);
    if (page != SM_PAGE_SETTINGS) {
        sysmenu_go(page);
        return;
    }
    if (sysmenu_page() != SM_PAGE_SETTINGS) sysmenu_go(SM_PAGE_SETTINGS);
    T.sec = T.settings_sec = s, T.offset = 0, T.scroll = (BuiScroll){0};
    int all[MAX_ROWS], n = sysmenu_rows(all, MAX_ROWS);
    for (int i = 0; i < n; i++)
        if (sysmenu_section_of(all[i]) == s) {
            sysmenu_press(all[i], 0); /* the cursor there: its description in the footer */
            T.last_lit = all[i];
            break;
        }
}

static void act(const Hit *h) {
    const char *q[3];
    int yes;
    if (sysmenu_typing() && h->h.what != TM_HIT_BACK) { /* a tap elsewhere ends the typing (and hides the keyboard) */
        sysmenu_stop_typing();
        return;
    }
    if (sysmenu_question(q, 3, &yes)) { /* Back is No */
        if (h->h.what == TM_HIT_YES || h->h.what == TM_HIT_NO || h->h.what == TM_HIT_BACK) sysmenu_answer(h->h.what == TM_HIT_YES);
        return;
    }
    if (T.choice >= 0) {
        if (h->h.what == TM_HIT_CHOICE) sysmenu_pick(T.choice, h->h.index);
        T.choice = -1;
        return;
    }
    int id = h->h.index;
    if (h->h.what != TM_HIT_SECTION && h->h.what != TM_HIT_BACK) T.on_sections = 0;
    switch (h->h.what) {
    case TM_HIT_BACK: sysmenu_f1(); break; /* Back to game: closed from any page */
    case TM_HIT_SECTION: T.on_sections = 1, open_section(id); break;
    case TM_HIT_LEFT: sysmenu_press(id, KEY_LEFT); break;
    case TM_HIT_RIGHT: sysmenu_press(id, KEY_RIGHT); break;
    case TM_HIT_ROW:
        switch (h->kind) {
        case SM_ROW_SWITCH: sysmenu_press(id, KEY_RIGHT); break;
        case SM_ROW_CHOICE:
            sysmenu_press(id, 0);
            T.choice = id, T.cscroll = (BuiScroll){0};
            T.coffset = (float)(sysmenu_row(id, 8).current * CHOICE_H - (T.lay.list.h - 8) / 2); /* the value in view */
            break;
        case SM_ROW_HEADING: break;
        case SM_ROW_ACHIEVEMENT: sysmenu_press(id, 0); break;
        default: sysmenu_press(id, KEY_A); break; /* an action, a field, a binding */
        }
        break;
    }
}

/* Nothing for the sections' keys to do: a question, a choice list, typing or a key being bound has them. */
static int busy(void) {
    const char *q[3];
    int yes;
    return T.choice >= 0 || sysmenu_typing() || controls_capturing() || sysmenu_question(q, 3, &yes);
}

/* The phone's Back, as B: the rows back to the sections, the sections back to the game. */
void tmenu_back(void) {
    if (!here()) return;
    if (busy()) {
        if (sysmenu_typing()) sysmenu_stop_typing();
        else if (T.choice >= 0) T.choice = -1;
        else sysmenu_answer(0); /* a question: No */
    } else if (!T.on_sections) T.on_sections = 1;
    else sysmenu_f1();
}

uint32_t tmenu_keys(uint32_t keys) {
    static uint32_t prev;
    uint32_t pressed = keys & ~prev;
    prev = keys;
    if (!here()) return T.held = keys, keys; /* those down as it opens are not presses in it */
    T.held &= keys;
    if (busy()) return keys & ~T.held;
    if (T.on_sections) {
        if (pressed & (KEY_UP | KEY_DOWN)) tmenu_section_step(pressed & KEY_UP ? -1 : 1);
        if (pressed & (KEY_A | KEY_RIGHT)) T.on_sections = 0;
        T.held |= pressed & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT | KEY_A);
        return keys & ~T.held & ~(KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT | KEY_A);
    }
    if (pressed & KEY_B) T.on_sections = 1, T.held |= KEY_B;
    return keys & ~T.held;
}

void tmenu_section_step(int dir) {
    const char *q[3];
    int yes;
    if (!here() || T.choice >= 0 || sysmenu_typing() || sysmenu_question(q, 3, &yes)) return;
    for (int i = 1, s; i < SM_SEC_COUNT; i++) /* round: past the last, the first */
        if (T.present >> (s = (T.sec + dir * i + SM_SEC_COUNT) % SM_SEC_COUNT) & 1) {
            open_section(s);
            rt_menu_cursor_sound(); /* sysmenu_press moves the cursor before it compares, and a page change is silent */
            return;
        }
}

/* The slider pressed (h) set to where the finger is across it. */
static void slide(const Hit *h, int x) {
    int travel = h->r.w - 1 - 2 * UI_SLIDER_PAD, n = h->count - 1;
    int v = (SDL_clamp(x - h->r.x - UI_SLIDER_PAD, 0, travel) * n + travel / 2) / travel;
    if (v != sysmenu_row(h->h.index, 8).current) sysmenu_pick(h->h.index, v);
}

void tmenu_finger(int down, int x, float y, uint64_t ms) {
    if (!here()) { /* closed: the next opening starts afresh */
        if (T.was_open) forget();
        T.was_open = 0;
        T.ignore = down, T.pressed = 0;
        return;
    }
    if (T.ignore) { /* the press that opened the menu */
        if (!down) T.ignore = 0;
        return;
    }
    int choices = T.choice >= 0;
    if (down && !T.pressed) {
        T.pressed = 1, T.dragged = 0;
        T.start = hit_at(x, (int)y);
        T.in_list = inside(T.lay.list, x, (int)y);
    }
    if (T.pressed && T.start.h.what == TM_HIT_SLIDER) {
        T.on_sections = 0;
        if (down) slide(&T.start, x);
        else T.pressed = 0;
        return;
    }
    float *off = choices ? &T.coffset : &T.offset, max = choices ? T.cmax : T.max;
    if (battle_ui_scroll(choices ? &T.cscroll : &T.scroll, off, max, down && T.pressed && T.in_list, y, ms)) T.dragged = 1;
    if (!down && T.pressed) {
        T.pressed = 0;
        if (!T.dragged) act(&T.start);
    }
}
