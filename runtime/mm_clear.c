/* The modern menus' page after the credits (mm_ui.h): the party in the pose they win with, how many times the game was
 * completed, what is new, and whether to save it. What it is at is the game's (MmData.clear), and so is what follows. */
#include "mm_ui.h"

#include "display.h"

enum { YES = 0x5000, NO, ON /* touches */, SAVING_MS = 1000 /* its text is seen */, SAVED_MS = 2000 };
enum { S_COMPLETED = 0x5d, S_COUNT, S_COUNT_END, S_ENDING, S_NEW /* and the line after the name */, S_SAVE = 0x63, S_OVERWRITE, S_TITLE, S_SAVING, S_SAVED, S_VORTEX = 0x6d, S_SWORD = 0x70 }; /* start.msg's */
enum { ENDING_LOG = 0xf /* of extra.msg */, ENDINGS = 0x19 /* ex_ending.msg's names, from the first ending on */, LINES = 4 };

static int no; /* the answer the cursor is on */
static int was = -1, sent;
static uint32_t since; /* when it came to be at this */

/* What it is at; once it is over, what it was at: it stays up until the next scene. */
static int state(void) { return D->clear.state == MM_CLEAR_OVER && was >= 0 ? was : D->clear.state; }
static int asks(void) { return state() >= MM_CLEAR_SAVE && state() <= MM_CLEAR_TITLE; }
static int tells(void) { return state() <= MM_CLEAR_EXTRAS || state() == MM_CLEAR_SWORD; }

static void clear_open(void) { no = D->clear.no, was = -1; }
static void send(void) { mm_sound(MM_SOUND_CURSOR), ui_ask((MmReq){MM_REQ_CLEAR, no, 0, 0}); }
static void clear_done(int ok) {
    no = D->clear.no;
    if (ok == 2) ui_close(0, 0);
}
static void clear_key(uint32_t pressed) {
    if (asks() && has(pressed, KEY_LEFT | KEY_RIGHT)) no ^= 1, mm_sound(MM_SOUND_CURSOR);
    else if ((asks() || tells()) && has(pressed, KEY_A)) send();
}
static uint32_t clear_touch(int id, float at) {
    (void)at;
    if (id == YES || id == NO) no = id == NO;
    return KEY_A;
}

/* ---- */

static void letters(const uint32_t *t, float x, float y, float k) {
    for (; *t != MMT_END && *t != MMT_BREAK; t++) x += mmd_letter(*t, x, y, k, MM_WHITE);
}
/* A line with its middle at (cx, cy), k times the size or as large as fits. n: a number after it, -1 none. */
static void line(const uint32_t *t, int n, const uint32_t *end, float cx, float cy, float k, float room) {
    char s[16];
    const uint32_t *number = n < 0 ? NULL : mm_words((SDL_snprintf(s, sizeof s, "%d", n), s));
    float w = mmd_text_width(t), nw = number ? 4 + mmd_text_width(number) : 0, all = w + nw + (end ? mmd_text_width(end) : 0);
    k = SDL_min(k, room / SDL_max(all, 1));
    float x = cx - all * k / 2, y = cy - mmd_text_middle() * k;
    letters(t, x, y, k);
    if (number) letters(number, x + (w + 4) * k, y, k);
    if (end) letters(end, x + (w + nw) * k, y, k);
}

/* The title, the party and the count: their middles, and where the feet are. */
static void head(float title, float feet, float gap, float k, float count, float count_k) {
    float cx = mmd.w / 2;
    title = SDL_min(title, feet - 45 * k); /* clear of a raised arm */
    line(mm_text(MMT_START, S_COMPLETED), -1, NULL, cx, title, 2, mmd.w - 24);
    for (int i = 0; i < D->clear.members; i++) mmd_victory(D->clear.member[i], mmd.now, cx + ((float)i - (float)(D->clear.members - 1) / 2) * gap, feet, k);
    line(mm_text(MMT_START, S_COUNT), D->clear.count, mm_text(MMT_START, S_COUNT_END), cx, count, count_k, mmd.w - 24);
}

typedef struct Said { const uint32_t *t; int n; } Said;
static int blank(const uint32_t *t) {
    for (; *t != MMT_END && *t != MMT_BREAK; t++) if (mmd_text_width((uint32_t[]){*t, MMT_END}) > 6 || *t != mm_words(" ")[0]) return 0;
    return 1;
}
static int said(Said *l) {
    int n = 0, s = state();
    #define SAY(FILE, S) do { \
        const uint32_t *t = mm_text(FILE, S); \
        for (int more = 1; more && n < LINES;) { \
            if (!blank(t)) l[n++] = (Said){t, -1}; \
            while (*t != MMT_END && *t != MMT_BREAK) t++; \
            more = *t++ == MMT_BREAK; \
        } \
    } while (0)
    switch (s) {
    case MM_CLEAR_VORTEX: case MM_CLEAR_SWORD:
        for (int i = 0; i < 3; i++) SAY(MMT_START, (s == MM_CLEAR_SWORD ? S_SWORD : S_VORTEX) + i);
        break;
    case MM_CLEAR_ENDING:
        l[n++] = (Said){mm_text(MMT_START, S_ENDING), D->clear.ending};
        SAY(MMT_EXTRA_ENDING, ENDINGS + D->clear.ending);
        break;
    case MM_CLEAR_EXTRAS: SAY(MMT_START, S_NEW); SAY(MMT_EXTRA, ENDING_LOG); SAY(MMT_START, S_NEW + 1); break;
    case MM_CLEAR_FAILED: SAY(MMT_START, D->clear.error); break;
    default: if (s >= MM_CLEAR_SAVE && s <= MM_CLEAR_SAVED) SAY(MMT_START, S_SAVE + s - MM_CLEAR_SAVE);
    }
    #undef SAY
    return n;
}

static void button(int i, float x, float y, float w, float h, float k) {
    (no == i ? mmd_lit : mmd_panel)(x, y, w, h);
    line(mm_text(MMT_START, 15 + i), -1, NULL, x + w / 2, y + h / 2, k, w - 8);
    ui_touch(YES + i, x, y, w, h);
}

static void clear_draw(void) {
    Said l[LINES];
    int both = display_both_shown();
    if (state() != was) was = state(), since = mmd.now, sent = 0;
    if (!sent && (was == MM_CLEAR_SAVING || was == MM_CLEAR_SAVED) && mmd.now - since >= (was == MM_CLEAR_SAVING ? SAVING_MS : SAVED_MS)) sent = 1, ui_ask((MmReq){MM_REQ_CLEAR, 0, 0, 0});
    mmd_page(0);
    if (!both) head(mmd.h * 0.125f, mmd.h * 0.51f, 100, 3, mmd.h * 0.595f, 1);
    int n = said(l); /* after the head: mm_text's last few are kept */
    float cx = mmd.w / 2, x, y, w, h, bh = both ? 70 : mmd.touch ? 34 : 24, gap = both ? 12 : 8, k = both ? 2 : 1;
    if (both) x = 20, y = 20, w = mmd.w - 40, h = mmd.h - 40 - (asks() ? bh + gap : 0);
    else {
        w = 300;
        for (int i = 0; i < n; i++) w = SDL_max(w, mmd_text_width(l[i].t) + 48);
        w = SDL_min(w, mmd.w - 16), h = SDL_max(34, 20 + 14 * (float)n), x = cx - w / 2;
        y = SDL_min(mmd.h * 0.70f, mmd.h - 8 - bh - gap - h);
    }
    mmd_panel(x, y, w, h);
    for (int i = 0; both && i < n; i++) k = SDL_min(k, (w - 24) / SDL_max(mmd_text_width(l[i].t) + (l[i].n >= 0 ? 16 : 0), 1)); /* all of one size */
    for (int i = 0; i < n; i++) line(l[i].t, l[i].n, NULL, cx, y + h / 2 + ((float)i - (float)(n - 1) / 2) * 14 * k, k, w - 12);
    if (tells() && !mmd.touch) mmd_key(x + w - (both ? 24 : 20), both ? y + h - 23 : y + h / 2 - 6.5f, 14, ui_key_label("A"), 1);
    if (tells()) ui_touch(ON, x, y, w, h);
    for (int i = 0; asks() && i < 2; i++) button(i, x + (float)i * (w + gap) / 2, y + h + gap, (w - gap) / 2, bh, both ? 2 : 1);
}

static void clear_above(void) { mmd_page(0), head(mmd.h * 0.17f, mmd.h * 0.74f, mmd.std ? 100 : 130, 4, mmd.h * 0.84f, 2); }
static uint32_t clear_above_key(void) {
    uint32_t key = (uint32_t)D->clear.count;
    for (int i = 0; i < D->clear.members; i++) key = key * 32 + (uint32_t)mmd_victory_frame(D->clear.member[i], (uint32_t)SDL_GetTicks());
    return key;
}

const Page clear_page = {clear_open, clear_key, clear_draw, clear_done, clear_touch, NULL, clear_above, clear_above_key};
