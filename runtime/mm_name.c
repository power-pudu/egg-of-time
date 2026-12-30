/* The modern menus' name entry (mm_ui.h): the game's letters, a page of them for each tab, and the character on the ground
 * the game has for them; Accept plays the game's own animation of theirs. The name goes to the game only then. */
#include "mm_ui.h"

#include <math.h>

#include "display.h"
#include "ui_text.h"

enum { COLS = 10, ROWS = 5, TABS = 3, MOST = 6, SPACE = 0x8140, EPOCH = 7, TAB = 0x100 /* a touch: + which; else a key */, FADE_MS = 250 };
static int tab, small, cx, cy; /* small: a Japanese tab's other page */
static int alphabet;           /* the game's own order of the letters, else QWERTY; kept until the game is closed */
static uint16_t name[MOST + 1];
static int len;
static uint32_t given_ms, over_ms; /* when it was accepted, and its animation ended */
static int gone;

static int japanese(void) { return D->level == 0; }
static int page_of(int t) { return japanese() ? 2 * t + small : 6 + t; }
/* QWERTY: the same keys of the ABC and abc tabs, elsewhere. A tab of accents and the Japanese ones have only the game's order. */
static const char rows[ROWS][COLS + 1] = {"1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm", "........."}; /* .: the marks, in the game's order */
static const int shift[ROWS] = {0, 0, 1, 3, 1};                                                             /* a row's start, in half keys */
static int can_qwerty(void) { return !japanese() && tab < 2; }
static int qwerty(void) { return can_qwerty() && !alphabet; }
static uint16_t key_at(int x, int y) {
    if (!qwerty()) return mm_name_key(page_of(tab), y * COLS + x);
    char c = x < (int)SDL_strlen(rows[y]) ? rows[y][x] : 0;
    return !c ? SPACE : mm_name_key(page_of(tab), c == '.' ? 40 + x : c <= '9' ? 30 + c - '0' : c - 'a');
}

static void start_with(const uint8_t *s) {
    for (len = 0; len < MOST && s[2 * len]; len++) name[len] = (uint16_t)(s[2 * len] << 8 | s[2 * len + 1]);
    name[len] = 0;
}
static void default_name(void) { start_with(D->again & 2 ? mm_name_default(japanese() ? 0 : D->level == 3 ? 2 : 1, D->mode) : mm_name_given(D->mode)); }

static void name_open(void) {
    tab = small = cx = gone = 0, cy = qwerty() /* on Q, or A */, given_ms = over_ms = 0;
    default_name();
}
/* Off a place without a letter. */
static void settle(void) {
    while (key_at(cx, cy) == SPACE) {
        if (cx) cx--;
        else cx = COLS - 1, cy = (cy + ROWS - 1) % ROWS;
    }
}
static void to_tab(int t) { tab = t, small = 0, settle(); }
/* The other order, the hand still on its letter. */
static void switch_order(void) {
    uint16_t c = key_at(cx, cy);
    alphabet ^= 1;
    for (int i = 0; i < COLS * ROWS; i++) if (key_at(i % COLS, i / COLS) == c) cx = i % COLS, cy = i / COLS;
}
/* To the key below or above, as the rows are drawn. */
static void to_row(int down) {
    int from = cy;
    cy = (cy + (down ? 1 : ROWS - 1)) % ROWS;
    cx = SDL_clamp((2 * cx + shift[from] - shift[cy] + down) / 2, 0, COLS - 1), settle();
}
static void type(uint16_t c) {
    if (len == MOST) len--; /* the last one is replaced, as in the game */
    name[len++] = c, name[len] = 0;
}

static void name_key(uint32_t k) {
    if (given_ms || gone) return;
    if (has(k, KEY_START)) {
        int c[3] = {0};
        for (int i = 0; i < len; i++) c[i / 2] |= (int)((uint32_t)name[i] << 16 * (i & 1));
        ui_ask((MmReq){MM_REQ_NAME, c[0], c[1], c[2]});
        return;
    }
    if (has(k, KEY_UP | KEY_DOWN) && qwerty()) to_row(has(k, KEY_DOWN) != 0);
    else if (has(k, KEY_UP | KEY_DOWN)) do cy = (cy + (has(k, KEY_DOWN) ? 1 : ROWS - 1)) % ROWS; while (key_at(cx, cy) == SPACE);
    else if (has(k, KEY_LEFT | KEY_RIGHT)) do cx = (cx + (has(k, KEY_RIGHT) ? 1 : COLS - 1)) % COLS; while (key_at(cx, cy) == SPACE);
    else if (has(k, KEY_L | KEY_R)) to_tab((tab + (has(k, KEY_R) ? 1 : TABS - 1)) % TABS);
    else if (has(k, KEY_X) && japanese()) small ^= 1, settle();
    else if (has(k, KEY_X) && can_qwerty()) switch_order();
    else if (has(k, KEY_A)) type(key_at(cx, cy));
    else if (has(k, KEY_Y)) type(SPACE);
    else if (has(k, KEY_SELECT)) default_name();
    else if (has(k, KEY_B) && len) name[--len] = 0;
    else {
        if (has(k, KEY_B)) mm_sound(MM_SOUND_REFUSED);
        return;
    }
    mm_sound(MM_SOUND_CURSOR);
}
static uint32_t name_touch(int id, float at) {
    (void)at;
    if (id >= TAB) return to_tab(id - TAB), mm_sound(MM_SOUND_CURSOR), 0;
    cx = id % COLS, cy = id / COLS;
    return KEY_A;
}
static void name_done(int ok) {
    if (ok) given_ms = mmd.now ? mmd.now : 1, mm_sound(MM_SOUND_CURSOR);
    else ui_shake();
}

/* ---- */

/* Their picture: of the animation, once the name is accepted; standing after it. */
static int frame(void) {
    int f = given_ms ? mmd_named_frame(D->mode, mmd.now - given_ms) : 0;
    return SDL_max(f, 0);
}
/* The character on their ground, k times its size, its middle at (x, y); the Epoch is much larger: `ship` times. */
static void scene(float x, float y, float k, float ship) {
    MmPicture p = {.x = 72, .y = 68, .w = 112, .h = 72, .clear = 1};
    int c = D->mode, wings = D->again & 1;
    float up = 0;
    if (c == EPOCH) {
        k = ship, up = 12 * k, p.x = 16, p.y = 16, p.w = 224, p.h = 160; /* it is 12 above its ground's middle */
        SDL_snprintf(p.tiles, sizeof p.tiles, "menu/bg/bg_name_back_slv%02d_ncg.bin", wings);
        SDL_snprintf(p.colors, sizeof p.colors, "menu/bg/bg_name_back_slv%02d_ncl.bin", wings);
        SDL_strlcpy(p.screen, "menu/bg/bg_name_back_slv_nsc.bin", sizeof p.screen);
    } else {
        SDL_snprintf(p.tiles, sizeof p.tiles, "menu/bg/bg_name_back_%02d_ncg.bin", c);
        SDL_snprintf(p.colors, sizeof p.colors, "menu/bg/bg_name_back_%02d_ncl.bin", c);
        SDL_strlcpy(p.screen, "menu/bg/bg_name_back_nsc.bin", sizeof p.screen);
    }
    mmd_picture(0, &p, x - (float)p.w / 2 * k, y - (float)p.h / 2 * k, k);
    mmd_named(c == EPOCH ? c + wings : c, frame(), x, y - up, k);
}
static float width_of(int i) { return mmd_text_width(mm_name_letter(name[i])); }
/* The name in its places, each underlined, the next one more. */
static void places(float x, float y, float k) {
    float step = (japanese() ? 10.5f : 9) * k;
    x -= step * MOST / 2;
    for (int i = 0; i < MOST; i++, x += step) {
        int next = !given_ms && i == SDL_min(len, MOST - 1);
        if (i < len) mmd_letter(*mm_name_letter(name[i]), x + (step - width_of(i) * k) / 2, y, k, MM_WHITE);
        mmd_fill(x + 1, y + 11 * k, step - 2, next ? 2 : 1, next ? mml.hand : mml.edge);
    }
}
static void keys(float x, float y, float w, float h) {
    float gap = mmd.touch ? 4 : 3, mid = qwerty() ? 0 : 8, kw = (w - 9 * gap - mid) / COLS, kh = (h - 4 * gap) / ROWS;
    for (int i = 0; i < COLS * ROWS; i++) {
        int c = i % COLS, r = i / COLS, on = c == cx && r == cy && !mmd.touch;
        uint16_t letter = key_at(c, r);
        if (letter == SPACE) continue;
        float kx = x + (float)c * (kw + gap) + (c >= COLS / 2 ? mid : 0) + (qwerty() ? (float)shift[r] * (kw + gap) / 2 : 0), ky = y + (float)r * (kh + gap);
        const uint32_t *t = mm_name_letter(letter);
        ui_touch(i, kx - gap / 2, ky - gap / 2, kw + gap, kh + gap);
        if (on) mmd_lit(kx, ky, kw, kh);
        else mmd_panel(kx, ky, kw, kh);
        mmd_text_big(t, kx + (kw - 2 * mmd_text_width(t)) / 2, ky + kh / 2 - 2 * mmd_text_middle(), MM_WHITE);
        if (on) mmd_cursor(kx - 13 + ui_shaken(), ky + kh / 2 - 6);
    }
}
static void tabs(void) {
    static const char *const words[2][TABS] = {{"ABC", "abc", NULL}, {"Hiragana", "Katakana", "Letters"}};
    float w = mmd.touch ? 58 : 44, x = mmd.w - page_x() - TABS * (w + 4) + 4;
    if (!mmd.touch) x -= 22, ui_lr(x - 22, 1), ui_lr(x + TABS * (w + 4) + 1, 0);
    for (int i = 0; i < TABS; i++, x += w + 4) {
        const char *word = words[japanese()][i];
        uint32_t accents[] = {*mm_name_letter(0x8502), *mm_name_letter(0x8519), MMT_END};
        const uint32_t *t = word ? mm_words(japanese() ? ui_text(word) : word) : accents;
        if (i == tab) mmd_lit(x, 4, w, (float)TOP_H - 8);
        else mmd_panel(x, 4, w, (float)TOP_H - 8);
        mmd_text(t, x + (w - mmd_text_width(t)) / 2, (float)BAR_Y, 0, i == tab ? MM_WHITE : mml.dim);
        ui_touch(TAB + i, x - 2, 0, w + 4, (float)TOP_H);
    }
}

/* Black, more and more, once the animation is over; then back to the game. */
static float dark(void) { return over_ms ? SDL_min((float)(mmd.now - over_ms) / FADE_MS, 1) : 0; }
static void darken(void) {
    if (!over_ms) return;
    float a = mmd_alpha(gone ? 1 : dark());
    mmd_page(0), mmd_fill(0, 0, mmd.w, mmd.h, 0);
    mmd_alpha(a);
}

static void name_above(void) {
    float k = 3, w = 0;
    mmd_page(1);
    scene(mmd.pw / 2, 150 - (D->mode == EPOCH ? 20 : 0), 4, 1.5f);
    for (int i = 0; i < len; i++) w += width_of(i) * k;
    float x = (mmd.pw - w) / 2;
    for (int i = 0; i < len; x += width_of(i++) * k) mmd_letter(*mm_name_letter(name[i]), x, 270, k, MM_WHITE);
    darken();
}
static uint32_t name_above_key(void) {
    int now[] = {D->mode, D->again, D->level, frame(), (int)(dark() * 255), gone};
    return SDL_crc32(SDL_crc32(0, now, sizeof now), name, sizeof *name * (size_t)len);
}

static void name_draw(void) {
    ui_top(mm_words(ui_text("Name")));
    tabs();
    float f = ui_foot();
    f = ui_foot_key("START", mm_words(ui_text("Accept")), f, 0);
    f = ui_foot_key("B", mm_words(ui_text("Delete")), f, 0);
    f = ui_foot_key("Y", mm_words(ui_text("Space")), f, 0);
    if (japanese()) f = ui_foot_key("X", mm_words(tab == 2 ? "A/a" : ui_text("Marks/Small")), f, 0);
    if (can_qwerty()) f = ui_foot_key("X", mm_words(alphabet ? "QWERTY" : "A-Z"), f, 0);
    ui_foot_key("SELECT", mm_words(ui_text("Default")), f, 0);
    mmd_page(1);
    float x = page_x(), w = mmd.pw - 2 * x, y = (float)TOP, h = (float)FULL_H;
    int c = D->mode;
    if (display_both_shown()) {
        mmd_panel(x, y, w, 52);
        mmd_art(MM_FACE + c, 0, x + 5, y + 5);
        places(x + w / 2, y + 10, 2.5f);
        keys(x, y + 58, w, h - 58);
    } else {
        float lw = mmd.std ? 128 : 190, left = x + 7 + FACE_W, ship = (lw - 6) / 224;
        mmd_panel(x, y, lw, h);
        scene(x + lw / 2, y + (h - 62) / 2 + (c == EPOCH ? 0 : 12), mmd.std ? 1.5f : 2, ship);
        mmd_fill(x + 1, y + h - 62, lw - 2, 1, mml.edge);
        mmd_art(MM_FACE + c, 0, x + 7, y + h - 53);
        places((left + x + lw) / 2, y + h - 40, mmd.std ? (japanese() ? 1.1f : 1.2f) : 2);
        keys(x + lw + 14, y, w - lw - 14, h);
    }
    if (given_ms && !over_ms && mmd_named_frame(c, mmd.now - given_ms) < 0) over_ms = mmd.now ? mmd.now : 1;
    if (over_ms && !gone && dark() >= 1) gone = 1, ui_close(0, 0);
    darken();
}
const Page name_page = {name_open, name_key, name_draw, name_done, name_touch, NULL, name_above, name_above_key};
