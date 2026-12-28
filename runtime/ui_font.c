/* Small pixel font for the runtime's own texts (UTF-8): printable ASCII and the accented letters they use (French,
 * German, Italian, Spanish), variable width (mostly 4 pixels), 8 rows; and the Japanese, Korean and Chinese characters
 * of ui_text.c, 10 rows, starting a row higher. "{A}" and the like draw the button's icon (ui_buttons.h). */
#include <string.h>

#include <SDL3/SDL.h>

#include "display.h"
#include "ui_buttons.h"
#include "ui_font.h"
#include "ui_text.h"
#include "video.h"

typedef struct Glyph { unsigned c; const char *rows[UI_FONT_H]; } Glyph;

/* '#' = pixel. Capitals and digits use rows 0-6, small letters rows 2-6, descenders row 7. */
static const Glyph font[] = {
    {' ', {"..", "..", "..", "..", "..", "..", "..", ".."}},
    {'!', {"#", "#", "#", "#", "#", ".", "#", "."}},
    {'"', {"#.#", "#.#", "...", "...", "...", "...", "...", "..."}},
    {'#', {".#.#.", "#####", ".#.#.", ".#.#.", "#####", ".#.#.", ".....", "....."}},
    {'%', {"##..#", "##.#.", "..#..", ".#...", "#..##", "...##", ".....", "....."}},
    {'&', {".##.", "#..#", ".##.", ".#..", "#.##", "#..#", ".##.", "...."}},
    {'\'', {"#", "#", ".", ".", ".", ".", ".", "."}},
    {'(', {".#", "#.", "#.", "#.", "#.", "#.", ".#", ".."}},
    {')', {"#.", ".#", ".#", ".#", ".#", ".#", "#.", ".."}},
    {'*', {"...", "#.#", ".#.", "#.#", "...", "...", "...", "..."}},
    {'+', {"...", "...", ".#.", "###", ".#.", "...", "...", "..."}},
    {',', {"..", "..", "..", "..", "..", ".#", ".#", "#."}},
    {'-', {"...", "...", "...", "###", "...", "...", "...", "..."}},
    {'.', {".", ".", ".", ".", ".", ".", "#", "."}},
    {'/', {"...#", "...#", "..#.", ".#..", "#...", "#...", "....", "...."}},
    {'0', {".##.", "#..#", "#.##", "##.#", "#..#", "#..#", ".##.", "...."}},
    {'1', {".#.", "##.", ".#.", ".#.", ".#.", ".#.", "###", "..."}},
    {'2', {".##.", "#..#", "...#", "..#.", ".#..", "#...", "####", "...."}},
    {'3', {"###.", "...#", "...#", ".##.", "...#", "...#", "###.", "...."}},
    {'4', {"..#.", ".##.", "#.#.", "#.#.", "####", "..#.", "..#.", "...."}},
    {'5', {"####", "#...", "###.", "...#", "...#", "#..#", ".##.", "...."}},
    {'6', {".##.", "#...", "#...", "###.", "#..#", "#..#", ".##.", "...."}},
    {'7', {"####", "...#", "..#.", "..#.", ".#..", ".#..", ".#..", "...."}},
    {'8', {".##.", "#..#", "#..#", ".##.", "#..#", "#..#", ".##.", "...."}},
    {'9', {".##.", "#..#", "#..#", ".###", "...#", "...#", ".##.", "...."}},
    {':', {".", ".", "#", ".", ".", "#", ".", "."}},
    {';', {"..", "..", ".#", "..", "..", ".#", ".#", "#."}},
    {'<', {"...", "..#", ".#.", "#..", ".#.", "..#", "...", "..."}},
    {'=', {"...", "...", "###", "...", "###", "...", "...", "..."}},
    {'>', {"...", "#..", ".#.", "..#", ".#.", "#..", "...", "..."}},
    {'?', {".##.", "#..#", "...#", "..#.", ".#..", "....", ".#..", "...."}},
    {'A', {".##.", "#..#", "#..#", "####", "#..#", "#..#", "#..#", "...."}},
    {'B', {"###.", "#..#", "#..#", "###.", "#..#", "#..#", "###.", "...."}},
    {'C', {".###", "#...", "#...", "#...", "#...", "#...", ".###", "...."}},
    {'D', {"###.", "#..#", "#..#", "#..#", "#..#", "#..#", "###.", "...."}},
    {'E', {"####", "#...", "#...", "###.", "#...", "#...", "####", "...."}},
    {'F', {"####", "#...", "#...", "###.", "#...", "#...", "#...", "...."}},
    {'G', {".###", "#...", "#...", "#.##", "#..#", "#..#", ".###", "...."}},
    {'H', {"#..#", "#..#", "#..#", "####", "#..#", "#..#", "#..#", "...."}},
    {'I', {"###", ".#.", ".#.", ".#.", ".#.", ".#.", "###", "..."}},
    {'J', {"...#", "...#", "...#", "...#", "...#", "#..#", ".##.", "...."}},
    {'K', {"#..#", "#.#.", "##..", "#...", "##..", "#.#.", "#..#", "...."}},
    {'L', {"#...", "#...", "#...", "#...", "#...", "#...", "####", "...."}},
    {'M', {"#...#", "##.##", "#.#.#", "#.#.#", "#...#", "#...#", "#...#", "....."}},
    {'N', {"#..#", "##.#", "##.#", "#.##", "#.##", "#..#", "#..#", "...."}},
    {'O', {".##.", "#..#", "#..#", "#..#", "#..#", "#..#", ".##.", "...."}},
    {'P', {"###.", "#..#", "#..#", "###.", "#...", "#...", "#...", "...."}},
    {'Q', {".##.", "#..#", "#..#", "#..#", "#..#", "#.#.", ".#.#", "...."}},
    {'R', {"###.", "#..#", "#..#", "###.", "#.#.", "#..#", "#..#", "...."}},
    {'S', {".###", "#...", "#...", ".##.", "...#", "...#", "###.", "...."}},
    {'T', {"###", ".#.", ".#.", ".#.", ".#.", ".#.", ".#.", "..."}},
    {'U', {"#..#", "#..#", "#..#", "#..#", "#..#", "#..#", ".##.", "...."}},
    {'V', {"#..#", "#..#", "#..#", "#..#", "#..#", ".##.", ".##.", "...."}},
    {'W', {"#...#", "#...#", "#...#", "#.#.#", "#.#.#", "##.##", "#...#", "....."}},
    {'X', {"#..#", "#..#", ".##.", ".##.", ".##.", "#..#", "#..#", "...."}},
    {'Y', {"#.#", "#.#", "#.#", ".#.", ".#.", ".#.", ".#.", "..."}},
    {'Z', {"####", "...#", "..#.", ".#..", "#...", "#...", "####", "...."}},
    {'[', {"##", "#.", "#.", "#.", "#.", "#.", "##", ".."}},
    {']', {"##", ".#", ".#", ".#", ".#", ".#", "##", ".."}},
    {'_', {"####", "....", "....", "....", "....", "....", "....", "####"}},
    {'a', {"....", "....", ".###", "...#", ".###", "#..#", ".###", "...."}},
    {'b', {"#...", "#...", "###.", "#..#", "#..#", "#..#", "###.", "...."}},
    {'c', {"...", "...", ".##", "#..", "#..", "#..", ".##", "..."}},
    {'d', {"...#", "...#", ".###", "#..#", "#..#", "#..#", ".###", "...."}},
    {'e', {"....", "....", ".##.", "#..#", "####", "#...", ".###", "...."}},
    {'f', {"..#", ".#.", "###", ".#.", ".#.", ".#.", ".#.", "..."}},
    {'g', {"....", "....", ".###", "#..#", "#..#", ".###", "...#", ".##."}},
    {'h', {"#...", "#...", "###.", "#..#", "#..#", "#..#", "#..#", "...."}},
    {'i', {"#", ".", "#", "#", "#", "#", "#", "."}},
    {'j', {".#", "..", ".#", ".#", ".#", ".#", ".#", "#."}},
    {'k', {"#..", "#..", "#.#", "##.", "#..", "##.", "#.#", "..."}},
    {'l', {"#", "#", "#", "#", "#", "#", "#", "."}},
    {'m', {".....", ".....", "####.", "#.#.#", "#.#.#", "#.#.#", "#.#.#", "....."}},
    {'n', {"....", "....", "###.", "#..#", "#..#", "#..#", "#..#", "...."}},
    {'o', {"....", "....", ".##.", "#..#", "#..#", "#..#", ".##.", "...."}},
    {'p', {"....", "....", "###.", "#..#", "#..#", "###.", "#...", "#..."}},
    {'q', {"....", "....", ".###", "#..#", "#..#", ".###", "...#", "...#"}},
    {'r', {"...", "...", "#.#", "##.", "#..", "#..", "#..", "..."}},
    {'s', {"....", "....", ".###", "#...", ".##.", "...#", "###.", "...."}},
    {'t', {".#.", ".#.", "###", ".#.", ".#.", ".#.", "..#", "..."}},
    {'u', {"....", "....", "#..#", "#..#", "#..#", "#..#", ".###", "...."}},
    {'v', {"...", "...", "#.#", "#.#", "#.#", "#.#", ".#.", "..."}},
    {'w', {".....", ".....", "#...#", "#...#", "#.#.#", "#.#.#", ".#.#.", "....."}},
    {'x', {"...", "...", "#.#", "#.#", ".#.", "#.#", "#.#", "..."}},
    {'y', {"....", "....", "#..#", "#..#", "#..#", ".###", "...#", ".##."}},
    {'z', {"....", "....", "####", "..#.", ".#..", "#...", "####", "...."}},
    {0xC1, {"..#.", ".#..", ".##.", "#..#", "####", "#..#", "#..#", "...."}}, /* Á */
    {0xC9, {"..#.", ".#..", "####", "#...", "###.", "#...", "####", "...."}}, /* É */
    {0xE0, {".#..", "..#.", ".###", "#..#", "#..#", "#..#", ".###", "...."}}, /* à */
    {0xE2, {".##.", "#..#", ".###", "#..#", "#..#", "#..#", ".###", "...."}}, /* â */
    {0xE7, {"....", "....", ".###", "#...", "#...", ".###", "..#.", ".##."}}, /* ç */
    {0xE8, {".#..", "..#.", ".##.", "#..#", "####", "#...", ".###", "...."}}, /* è */
    {0xE9, {"..#.", ".#..", ".##.", "#..#", "####", "#...", ".###", "...."}}, /* é */
    {0xEA, {".##.", "#..#", ".##.", "#..#", "####", "#...", ".###", "...."}}, /* ê */
    {0xF4, {".##.", "#..#", ".##.", "#..#", "#..#", "#..#", ".##.", "...."}}, /* ô */
    {0xA1, {".", "#", ".", "#", "#", "#", "#", "#"}}, /* ¡ */
    {0xBF, {"....", ".#..", "....", ".#..", "#...", "#..#", ".##.", "...."}}, /* ¿ */
    {0xDC, {"#..#", "....", "#..#", "#..#", "#..#", "#..#", ".##.", "...."}}, /* Ü */
    {0xDF, {".##.", "#..#", "#.#.", "#..#", "#..#", "#..#", "#.#.", "...."}}, /* ß */
    {0xE1, {"..#.", ".#..", ".###", "...#", ".###", "#..#", ".###", "...."}}, /* á */
    {0xE4, {"#..#", "....", ".###", "...#", ".###", "#..#", ".###", "...."}}, /* ä */
    {0xEC, {"#.", ".#", "#.", "#.", "#.", "#.", "#.", ".."}}, /* ì */
    {0xEE, {".#.", "#.#", "...", ".#.", ".#.", ".#.", ".#.", "..."}}, /* î */
    {0xED, {".#", "#.", ".#", ".#", ".#", ".#", ".#", ".."}}, /* í */
    {0xF1, {".#.#", "#.#.", "###.", "#..#", "#..#", "#..#", "#..#", "...."}}, /* ñ */
    {0xF2, {".#..", "..#.", ".##.", "#..#", "#..#", "#..#", ".##.", "...."}}, /* ò */
    {0xF3, {"..#.", ".#..", ".##.", "#..#", "#..#", "#..#", ".##.", "...."}}, /* ó */
    {0xF6, {"#..#", "....", ".##.", "#..#", "#..#", "#..#", ".##.", "...."}}, /* ö */
    {0xF9, {".#..", "..#.", "#..#", "#..#", "#..#", "#..#", ".###", "...."}}, /* ù */
    {0xFA, {"..#.", ".#..", "#..#", "#..#", "#..#", "#..#", ".###", "...."}}, /* ú */
    {0xFC, {"#..#", "....", "#..#", "#..#", "#..#", "#..#", ".###", "...."}}, /* ü */
};

enum { JA_ROWS = 10 };
typedef struct JaGlyph { unsigned c; int w; unsigned short rows[JA_ROWS]; } JaGlyph;
static const JaGlyph ja_font[] = {
#include "ui_font_ja.inc"
};
static const JaGlyph ko_font[] = {
#define CJK_KO
#include "ui_font_cjk.inc"
#undef CJK_KO
};
static const JaGlyph hans_font[] = {
#define CJK_ZH_HANS
#include "ui_font_cjk.inc"
#undef CJK_ZH_HANS
};
static const JaGlyph hant_font[] = {
#define CJK_ZH_HANT
#include "ui_font_cjk.inc"
#undef CJK_ZH_HANT
};

/* The UTF-8 character at *p, advancing *p past it. */
static unsigned next_char(const char **p) {
    const unsigned char *u = (const unsigned char *)*p;
    unsigned c = u[0];
    *p += 1;
    if ((c & 0xE0) == 0xC0 && (u[1] & 0xC0) == 0x80) {
        c = (c & 0x1F) << 6 | (u[1] & 0x3F);
        *p += 1;
    } else if ((c & 0xF0) == 0xE0 && (u[1] & 0xC0) == 0x80 && (u[2] & 0xC0) == 0x80) {
        c = (c & 0x0F) << 12 | (u[1] & 0x3F) << 6 | (u[2] & 0x3F);
        *p += 2;
    }
    return c;
}

static const Glyph *glyph(unsigned c) {
    for (size_t i = 0; i < sizeof font / sizeof font[0]; i++) {
        if (font[i].c == c) return &font[i];
    }
    return &font[0]; /* unknown characters: a space */
}

static const JaGlyph *find(const JaGlyph *t, size_t n, unsigned c) {
    size_t lo = 0, hi = n;
    while (lo < hi) { /* the table is sorted */
        size_t mid = (lo + hi) / 2;
        if (t[mid].c == c) return &t[mid];
        if (t[mid].c < c) lo = mid + 1;
        else hi = mid;
    }
    return NULL;
}

/* Character c from the menu language's own table first (a Chinese character drawn the Chinese way), then the
 * others (the Language setting lists each language by its own name). */
static const JaGlyph *ja_glyph(unsigned c) {
    if (c < 0x3000) return NULL;
    typedef struct Table { const JaGlyph *t; size_t n; } Table;
    static const Table ja = {ja_font, SDL_arraysize(ja_font)},
        ko = {ko_font, SDL_arraysize(ko_font)}, hans = {hans_font, SDL_arraysize(hans_font)},
        hant = {hant_font, SDL_arraysize(hant_font)};
    int l = display_ui_language();
    const Table *order[4] = {&ja, &hans, &hant, &ko};
    if (l == LANGUAGE_ID_KOREAN) order[0] = &ko, order[3] = &ja;
    if (l == LANGUAGE_ID_CHINESE_S) order[0] = &hans, order[1] = &hant, order[2] = &ja;
    if (l == LANGUAGE_ID_CHINESE_T) order[0] = &hant, order[1] = &hans, order[2] = &ja;
    for (int i = 0; i < 4; i++) {
        const JaGlyph *g = find(order[i]->t, order[i]->n, c);
        if (g) return g;
    }
    return NULL;
}

/* ---- button icons ("{A}": ui_buttons.h), 9 rows from the row above the capitals ---- */

enum { ICON_H = 9, ICON_PAD = 3 };

static int plain_width(const char *s);

static int icon_width(const UiButtonFace *f) {
    return f->shape == UI_BTN_ROUND ? ICON_H : plain_width(f->label) + 2 * ICON_PAD;
}

/* Whether pixel (x, r) of an icon w wide is in its shape. */
static int in_icon(const UiButtonFace *f, int w, int x, int r) {
    int dy = 2 * r - (ICON_H - 1);
    if (f->shape == UI_BTN_SHOULDER) /* corners cut */
        return !((x == 0 || x == w - 1) && (r == 0 || r == ICON_H - 1));
    int cx = f->shape == UI_BTN_ROUND || x < ICON_H / 2 ? ICON_H / 2 : x > w - 1 - ICON_H / 2 ? w - 1 - ICON_H / 2 : x;
    int dx = 2 * (x - cx);
    return dx * dx + dy * dy <= ICON_H * ICON_H - 1;
}

static void draw(uint32_t *screen, int width, const char *s, int x, int y, uint32_t color, int shadow);

static void draw_icon(uint32_t *screen, int width, const UiButtonFace *f, int x, int y, int shadow) {
    int w = icon_width(f);
    for (int pass = !shadow; pass < 2; pass++) { /* shadow, then the face */
        int o = pass ? 0 : 1;
        for (int r = 0; r < ICON_H; r++)
            for (int c = 0; c < w; c++)
                if (in_icon(f, w, c, r)) {
                    int px = x + c + o, py = y - 1 + r + o;
                    if (px >= 0 && px < width && py >= 0 && py < VIDEO_ROWS_MAX)
                        screen[py * width + px] = pass ? f->fill : 0xFF000000u;
                }
    }
    if (f->symbol) { /* 5 x 5, in the round face's middle */
        static const char *const sym[][5] = {
            [UI_SYM_CROSS] = {"#...#", ".#.#.", "..#..", ".#.#.", "#...#"},
            [UI_SYM_CIRCLE] = {".###.", "#...#", "#...#", "#...#", ".###."},
            [UI_SYM_SQUARE] = {"#####", "#...#", "#...#", "#...#", "#####"},
            [UI_SYM_TRIANGLE] = {"..#..", ".#.#.", ".#.#.", "#...#", "#####"},
        };
        for (int r = 0; r < 5; r++)
            for (int c = 0; c < 5; c++)
                if (sym[f->symbol][r][c] == '#') {
                    int px = x + 2 + c, py = y + 1 + r;
                    if (px >= 0 && px < width && py >= 0 && py < VIDEO_ROWS_MAX) screen[py * width + px] = f->ink;
                }
        return;
    }
    draw(screen, width, f->label, x + (w - plain_width(f->label) + 1) / 2, y, f->ink, 0);
}

static int plain_width(const char *s) {
    int w = 0;
    for (const char *p = s; *p;) {
        unsigned c = next_char(&p);
        const JaGlyph *ja = ja_glyph(c);
        w += ja ? ja->w : (int)strlen(glyph(c)->rows[0]) + 1;
    }
    return w > 0 ? w - 1 : 0;
}

int ui_text_width(const char *s) {
    int w = 0;
    for (const char *p = s; *p;) {
        int n;
        const UiButtonFace *f = ui_button_token(p, &n);
        if (f) {
            w += icon_width(f) + 1, p += n;
            continue;
        }
        unsigned c = next_char(&p);
        const JaGlyph *ja = ja_glyph(c);
        w += ja ? ja->w : (int)strlen(glyph(c)->rows[0]) + 1;
    }
    return w > 0 ? w - 1 : 0;
}

static void put(uint32_t *screen, int width, int x, int y, uint32_t color) {
    if (x >= 0 && x < width && y >= 0 && y < VIDEO_ROWS_MAX) screen[y * width + x] = color;
}

static void draw(uint32_t *screen, int width, const char *s, int x, int y, uint32_t color, int shadow) {
    for (const char *p = s; *p;) {
        int n;
        const UiButtonFace *f = ui_button_token(p, &n);
        if (f) {
            draw_icon(screen, width, f, x, y, shadow);
            x += icon_width(f) + 1, p += n;
            continue;
        }
        unsigned ch = next_char(&p);
        const JaGlyph *ja = ja_glyph(ch);
        const Glyph *g = ja ? NULL : glyph(ch);
        int gw = ja ? ja->w : (int)strlen(g->rows[0]);
        for (int pass = !shadow; pass < 2; pass++) { /* shadow, then the text */
            int o = pass ? 0 : 1;
            uint32_t ink = pass ? color : 0xFF000000u;
            for (int r = 0; r < (ja ? JA_ROWS : UI_FONT_H); r++) {
                for (int c = 0; c < gw; c++) {
                    if (ja ? ja->rows[r] >> c & 1 : g->rows[r][c] == '#') put(screen, width, x + c + o, y + r + o - (ja != NULL), ink);
                }
            }
        }
        x += ja ? gw : gw + 1;
    }
}

void ui_draw_text(uint32_t *screen, const char *s, int x, int y, uint32_t color) {
    draw(screen, SCREEN_W, s, x, y, color, 1);
}
void ui_draw_text_flat(uint32_t *screen, const char *s, int x, int y, uint32_t color) {
    draw(screen, SCREEN_W, s, x, y, color, 0);
}
void ui_draw_text_in(uint32_t *screen, int width, const char *s, int x, int y, uint32_t color) {
    draw(screen, width, s, x, y, color, 1);
}
