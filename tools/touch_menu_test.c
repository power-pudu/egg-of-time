/* touch_menu_test: the steel System Settings screen (runtime/touch_menu.c) on a fake menu: its layout, what a touch
 * hits, the list's scrolling, the choice list, questions, long labels and a menu closed under it. The menu
 * (system_menu.c) and the pixel font are stubbed here; the font draws each letter as a 5x7 magenta box. */
#include <SDL3/SDL.h>
#include <stdio.h>

#include "../runtime/rt.h"
#include "../runtime/system_menu.h"
#include "../runtime/touch_menu.h"
#include "../runtime/ui_font.h"

static int fails;
#define CHECK(c, ...)                                                                                                  \
    do {                                                                                                               \
        if (!(c)) {                                                                                                    \
            fails++;                                                                                                   \
            printf("FAIL %s:%d: ", __func__, __LINE__);                                                                \
            printf(__VA_ARGS__);                                                                                       \
            printf("\n");                                                                                              \
        }                                                                                                              \
    } while (0)

/* ---- the fake menu: one settings section of 12 rows ---- */
enum { FAKE_ROWS = 12, MAGENTA = 0xFFFF00FF };
static int fake_open = 1, fake_question, last_press_row = -1, last_pick_row = -1, last_pick_value = -1;
static uint32_t last_press_keys;
static int fake_typing, typing_stopped;
static const char *long_title = "A label far too long to fit in its row, sixty letters or so!";

int sysmenu_is_open(void) { return fake_open; }
int mm_covers(void) { return 0; }
int controls_capturing(void) { return 0; }
void sysmenu_f1(void) {}
void rt_menu_cursor_sound(void) {}
/* the game's memory, empty: battle_ui.c reads the design from it */
RT_API uint8_t rt_main_ram[RT_MAIN_RAM_SIZE];
RT_API uint32_t rt_dtcm_base;
RT_API uint32_t rt_r8_slow(uint32_t a) { return (void)a, 0; }
RtRom rt_rom;
static int fake_page = SM_PAGE_SETTINGS, answered = -1;
int sysmenu_page(void) { return fake_page; }
void sysmenu_go(int page) { (void)page; }
int sysmenu_rows(int *rows, int max) {
    int n = SDL_min(FAKE_ROWS, max);
    for (int i = 0; i < n; i++) rows[i] = i;
    return n;
}
SmRow sysmenu_row(int row, int value_w) {
    (void)value_w;
    SmRow r = {SM_ROW_CHOICE, "Row", "Value", "What it does.", 3, 0, row == 0, "", NULL, 0, 0};
    if (row == 0) r.count = 24;
    if (row == 1) r.count = 4;
    if (row == 2) r.kind = SM_ROW_SWITCH, r.count = 2;
    if (row == 3) r.kind = SM_ROW_ACTION, r.count = 0;
    if (row == 4) r.kind = SM_ROW_SLIDER, r.count = 21, r.current = 20, r.value = "100%";
    if (row == 5) r.title = long_title;
    return r;
}
const char *sysmenu_choice_label(int row, int value) {
    (void)row;
    static char b[16];
    SDL_snprintf(b, sizeof b, "Choice %d", value);
    return b;
}
void sysmenu_press(int row, uint32_t keys) { last_press_row = row, last_press_keys = keys; }
void sysmenu_pick(int row, int value) { last_pick_row = row, last_pick_value = value; }
int sysmenu_question(const char **lines, int max, int *yes) {
    (void)max;
    *yes = 0;
    if (!fake_question) return 0;
    lines[0] = "Sure?";
    return 1;
}
int sysmenu_asking_load(void) { return 0; }
void sysmenu_answer(int yes) { answered = yes; }
static int two_sections; /* row 11 in Sound too */
int sysmenu_section_of(int row) { return two_sections && row == 11 ? SM_SEC_SOUND : row >= 0 ? SM_SEC_PICTURE : SM_SEC_GAME; }
const char *sysmenu_section_title(int sec) { return sec == SM_SEC_PICTURE ? "Picture" : "Other"; }
int sysmenu_typing(void) { return fake_typing; }
void sysmenu_stop_typing(void) { fake_typing = 0, typing_stopped++; }

const char *ui_text(const char *en) { return en; }

/* ---- the fake font ---- */
int ui_text_width(const char *s) { return 6 * (int)SDL_strlen(s); }
void ui_draw_text_in(uint32_t *screen, int width, const char *s, int x, int y, uint32_t color) {
    (void)color;
    for (; *s; s++, x += 6)
        for (int py = y; py < y + 7; py++)
            for (int px = x; px < x + 5; px++)
                if (px >= 0 && px < width && py >= 0 && py < 192) screen[py * width + px] = MAGENTA;
}

static uint32_t layer[1024 * 192];
static uint64_t now_ms = 1000;

static void frame(int w, int h) {
    tmenu_compose(layer, w, h);
    now_ms += 16;
}

/* A finger down at (x, y), moved to (x2, y2) over `steps` frames, let go, then `after` frames. */
static void touch(int w, int h, int x, int y, int x2, int y2, int steps, int after) {
    for (int i = 0; i <= steps; i++) {
        tmenu_finger(1, x + (x2 - x) * i / SDL_max(steps, 1), (float)(y + (y2 - y) * i / SDL_max(steps, 1)), now_ms);
        frame(w, h);
    }
    for (int i = 0; i <= after; i++) {
        tmenu_finger(0, x2, (float)y2, now_ms);
        frame(w, h);
    }
}

static void tap(int w, int h, int x, int y) { touch(w, h, x, y, x, y, 1, 1); }

/* The y of row `row`'s middle, the list scrolled to its top. */
static int row_mid(const TmLayout *l, int row) { return l->list.y + row * 24 + 11; }

static int overlap(UiRect a, UiRect b) {
    return a.w > 0 && b.w > 0 && a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

/* The menu closed for a frame, as the game does it: no compose while closed, only the finger told. */
static void close_and_reopen(void) {
    fake_open = 0;
    tmenu_finger(0, 0, 0, now_ms);
    fake_open = 1;
    frame(340, 192);
}

static void fresh(void) {
    fake_question = 0, fake_typing = 0, fake_page = SM_PAGE_SETTINGS, answered = -1;
    close_and_reopen();
    fake_open = 1;
    frame(340, 192);
    last_press_row = last_pick_row = last_pick_value = -1, last_press_keys = 0;
}

static void expect_layout_sizes(void) {
    static const int sizes[][2] = {{340, 192}, {256, 192}, {455, 192}};
    for (int s = 0; s < 3; s++) {
        int w = sizes[s][0], h = sizes[s][1];
        TmLayout l;
        tmenu_layout(w, h, &l);
        CHECK(l.back.x + l.back.w <= w * 32 / 100 + 1, "%dx%d: back reaches %d", w, h, l.back.x + l.back.w);
        for (int i = 0; i < SM_SEC_COUNT; i++) {
            CHECK(l.sections[i].x + l.sections[i].w <= l.list.x, "%dx%d: section %d into the list", w, h, i);
            CHECK(l.sections[i].y + l.sections[i].h <= h, "%dx%d: section %d below the screen", w, h, i);
            CHECK(l.sections[i].h >= 12, "%dx%d: section %d only %d rows", w, h, i, l.sections[i].h);
            CHECK(!overlap(l.sections[i], l.back), "%dx%d: section %d over Back", w, h, i);
            if (i) CHECK(!overlap(l.sections[i], l.sections[i - 1]), "%dx%d: sections %d, %d overlap", w, h, i - 1, i);
        }
        CHECK(l.list.x + l.list.w <= w - 2, "%dx%d: list to %d", w, h, l.list.x + l.list.w);
        CHECK(l.list.y + l.list.h <= h - 20, "%dx%d: no room for the footer", w, h);
        CHECK(l.rows_shown == l.list.h / 24 && l.rows_shown >= 4, "%dx%d: rows_shown %d", w, h, l.rows_shown);
    }
}

static void expect_row_hits(void) {
    fresh();
    TmLayout l;
    tmenu_layout(340, 192, &l);
    TmHit h = tmenu_hit(l.list.x + l.list.w / 2, row_mid(&l, 2));
    CHECK(h.what == TM_HIT_ROW && h.index == 2, "row 2's middle: %d %d", h.what, h.index);
    int left = 0, right = 0, row = 0;
    for (int x = l.list.x; x < l.list.x + l.list.w; x++) {
        TmHit k = tmenu_hit(x, row_mid(&l, 1));
        left |= k.what == TM_HIT_LEFT && k.index == 1, right |= k.what == TM_HIT_RIGHT && k.index == 1;
        row |= k.what == TM_HIT_ROW;
    }
    CHECK(left && right && !row, "row 1 (4 choices): left %d right %d row %d", left, right, row);
    h = tmenu_hit(l.back.x + l.back.w / 2, l.back.y + l.back.h / 2);
    CHECK(h.what == TM_HIT_BACK, "Back: %d", h.what);
    tap(340, 192, l.list.x + l.list.w / 2, row_mid(&l, 2));
    CHECK(last_press_row == 2 && last_press_keys == KEY_RIGHT, "switch tapped: row %d keys %x", last_press_row, last_press_keys);
    tap(340, 192, l.list.x + 10, row_mid(&l, 3));
    CHECK(last_press_row == 3 && last_press_keys == KEY_A, "action tapped: row %d keys %x", last_press_row, last_press_keys);
}

static void expect_slider(void) {
    fresh();
    TmLayout l;
    tmenu_layout(340, 192, &l);
    int y = row_mid(&l, 4), x0 = -1, x1 = -1;
    for (int x = l.list.x; x < l.list.x + l.list.w; x++)
        if (tmenu_hit(x, y).what == TM_HIT_SLIDER) x1 = x, x0 = x0 < 0 ? x : x0;
    CHECK(x1 - x0 > 40, "slider from %d to %d", x0, x1);
    tap(340, 192, (x0 + x1) / 2, y);
    CHECK(last_pick_row == 4 && last_pick_value == 10, "middle: row %d value %d", last_pick_row, last_pick_value);
    touch(340, 192, (x0 + x1) / 2, y, 0, y - 60, 10, 5); /* dragged past its start, off the row */
    CHECK(last_pick_row == 4 && last_pick_value == 0, "start: row %d value %d", last_pick_row, last_pick_value);
    CHECK(tmenu_offset() == 0 && last_press_row == -1, "the slider's drag scrolled to %.1f, pressed %d", tmenu_offset(), last_press_row);
}

static void expect_scroll_limits(void) {
    fresh();
    TmLayout l;
    tmenu_layout(340, 192, &l);
    int x = l.list.x + 10, y = l.list.y + l.list.h / 2;
    float max = (float)(FAKE_ROWS * 24 - l.list.h);
    touch(340, 192, x, y, x, y - 1000, 20, 60);
    CHECK(SDL_fabsf(tmenu_offset() - max) < 0.5f, "dragged up: offset %.1f, max %.1f", tmenu_offset(), max);
    touch(340, 192, x, y, x, y + 1000, 20, 60);
    CHECK(SDL_fabsf(tmenu_offset()) < 0.5f, "dragged down: offset %.1f", tmenu_offset());
    CHECK(last_press_row == -1, "a drag pressed row %d", last_press_row);
}

static void expect_choice_list(void) {
    fresh();
    TmLayout l;
    tmenu_layout(340, 192, &l);
    tap(340, 192, l.list.x + l.list.w - 50, row_mid(&l, 0)); /* the value of 24 choices */
    CHECK(tmenu_choice_row() == 0, "choice list for row %d", tmenu_choice_row());
    int cx = -1, cy = -1;
    for (int y = 0; y < 192 && cx < 0; y++)
        for (int x = 0; x < 340; x++) {
            TmHit k = tmenu_hit(x, y);
            if (k.what == TM_HIT_CHOICE && k.index == 2) { cx = x + 4, cy = y + 4; break; }
        }
    CHECK(cx >= 0, "choice 2 not shown");
    if (cx >= 0) tap(340, 192, cx, cy);
    CHECK(last_pick_row == 0 && last_pick_value == 2, "picked row %d value %d", last_pick_row, last_pick_value);
    CHECK(tmenu_choice_row() == -1, "list still open after a pick");
    tap(340, 192, l.list.x + l.list.w - 50, row_mid(&l, 1)); /* the value of 4 choices: steps */
    CHECK(tmenu_choice_row() == -1 && last_press_row == 1 && last_press_keys == KEY_RIGHT, "4 choices: list %d press %d %x",
          tmenu_choice_row(), last_press_row, last_press_keys);
}

static void expect_question(void) {
    fresh();
    fake_question = 1;
    frame(340, 192);
    int yes = 0, no = 0, other = 0;
    for (int y = 0; y < 192; y++)
        for (int x = 0; x < 340; x++) {
            TmHit k = tmenu_hit(x, y);
            yes |= k.what == TM_HIT_YES, no |= k.what == TM_HIT_NO;
            other |= k.what != TM_HIT_YES && k.what != TM_HIT_NO && k.what != TM_HIT_NONE;
        }
    CHECK(yes && no && !other, "question: yes %d no %d other %d", yes, no, other);
    fake_question = 0;
}

static void expect_labels_fit(void) {
    fresh();
    TmLayout l;
    tmenu_layout(340, 192, &l);
    int y0 = l.list.y + 5 * 24, bad = 0;
    for (int y = y0; y < y0 + 24 && y < 192; y++)
        for (int x = l.list.x + l.list.w; x < 340; x++) bad += layer[y * 340 + x] == MAGENTA;
    CHECK(!bad, "row 5's label: %d pixels past the row", bad);
}

static void expect_reset_on_close(void) {
    fresh();
    TmLayout l;
    tmenu_layout(340, 192, &l);
    tap(340, 192, l.list.x + l.list.w - 50, row_mid(&l, 0));
    CHECK(tmenu_choice_row() == 0, "the list did not open");
    close_and_reopen();
    CHECK(tmenu_choice_row() == -1, "reopened: list %d", tmenu_choice_row());
    touch(340, 192, l.list.x + 10, l.list.y + 40, l.list.x + 10, l.list.y - 30, 10, 0);
    CHECK(tmenu_offset() > 0, "no scroll to forget");
    close_and_reopen();
    CHECK(tmenu_choice_row() == -1 && tmenu_offset() == 0, "reopened: list %d offset %.1f", tmenu_choice_row(), tmenu_offset());
}

static void expect_press_before_open(void) {
    fresh();
    TmLayout l;
    tmenu_layout(340, 192, &l);
    fake_open = 0;
    tmenu_finger(1, l.list.x + 10, (float)row_mid(&l, 3), now_ms); /* the finger that opened the menu */
    frame(340, 192);
    fake_open = 1;
    for (int i = 0; i < 3; i++) frame(340, 192), tmenu_finger(1, l.list.x + 10, (float)row_mid(&l, 3), now_ms);
    tmenu_finger(0, l.list.x + 10, (float)row_mid(&l, 3), now_ms), frame(340, 192);
    CHECK(last_press_row == -1, "the opening finger pressed row %d", last_press_row);
}

static void expect_tap_ends_typing(void) {
    fresh();
    TmLayout l;
    tmenu_layout(340, 192, &l);
    fake_typing = 1, typing_stopped = 0;
    tap(340, 192, l.list.x + 10, row_mid(&l, 3));
    CHECK(typing_stopped == 1 && !fake_typing, "typing stopped %d times", typing_stopped);
    CHECK(last_press_row == -1, "the tap that ended the typing pressed row %d", last_press_row);
}

static void expect_list_closed_off_page(void) {
    fresh();
    TmLayout l;
    tmenu_layout(340, 192, &l);
    tap(340, 192, l.list.x + l.list.w - 50, row_mid(&l, 0));
    CHECK(tmenu_choice_row() == 0, "the list did not open");
    fake_page = SM_PAGE_CONTROLS; /* keys took the menu to another page */
    frame(340, 192);
    CHECK(tmenu_choice_row() == -1, "list of row %d left open on another page", tmenu_choice_row());
    fake_page = SM_PAGE_SETTINGS;
}

static void expect_question_holds_sections(void) {
    two_sections = 1;
    fresh();
    tmenu_section_step(1); /* to Sound: the section step works at all */
    CHECK(last_press_row == 11, "L/R stepped to row %d", last_press_row);
    tmenu_section_step(-1);
    last_press_row = -1;
    fake_question = 1;
    frame(340, 192);
    tmenu_section_step(1);
    CHECK(last_press_row == -1, "L/R under a question pressed row %d", last_press_row);
    fake_question = 0, fake_typing = 1;
    tmenu_section_step(1);
    CHECK(last_press_row == -1, "L/R while typing pressed row %d", last_press_row);
    fake_typing = 0, two_sections = 0;
}

static void expect_back_answers_no(void) {
    fresh();
    fake_question = 1;
    frame(340, 192);
    tmenu_back();
    CHECK(answered == 0, "Back on a question answered %d", answered);
    fake_question = 0;
}

int main(void) {
    expect_layout_sizes();
    expect_row_hits();
    expect_slider();
    expect_scroll_limits();
    expect_choice_list();
    expect_question();
    expect_labels_fit();
    expect_reset_on_close();
    expect_press_before_open();
    expect_tap_ends_typing();
    expect_list_closed_off_page();
    expect_question_holds_sections();
    expect_back_answers_no();
    if (fails) {
        printf("touch_menu: %d failed\n", fails);
        return 1;
    }
    printf("touch_menu: all passed\n");
    return 0;
}
