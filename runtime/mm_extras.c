/* The modern menus' Extras (mm_ui.h): the title's Theater, Art Gallery, Music Box, Dojo, Item Encyclopedia, Ending Log and
 * Treasure Atlas; the Bestiary is the field menu's (mm_beast.c). The DS menu's tables are read from overlay 9's file in the
 * ROM, which the game never loads for these; the addresses are its own, the same in every version. */
#include <math.h>
#include <string.h>

#include "display.h"
#include "gfx_rom.h"
#include "mm_ui.h"

/* extra.msg's strings */
enum { X_EXTRAS = 0, X_PAGE = 9, X_UNKNOWN = 17, X_TRACK, X_PLAY = 20, X_TIMING, X_NOTES, X_STOP = 24, X_MP, X_TECHS, X_EFFECTS = 35, X_ATTACK, X_DEFENSE, X_USABLE,
       X_PURCHASE, X_SELL, X_G, X_ERA, X_ABOUT = 51, X_SELECT = 59 };
static const uint32_t *X(int s) { return mm_text(MMT_EXTRA, s); }
static const uint32_t *unknown(void) { return X(X_UNKNOWN); }

static int got(int from, int i) { return D->found[from + i / 8] >> (i & 7) & 1; }

#define CODE 0x021216e0u
#define THEATER_ORDER 0x021410acu /* u32 a row: its movie */
#define TRACKS 0x0214155cu        /* u32 a track: the game's number */
#define SOLD 0x02153138u          /* 29 shops' 40 items, u16 each */
#define TECH_FILES 0x021522bcu    /* a tech's picture: where its two files' names are */
#define ERAS 0x0214852cu          /* u16 a row of the atlas: which era's things are its */
#define ERA_MAPS 0x02141b94u      /* u16 an era: its map */
#define ERA_FILES 0x02149d64u     /* 12 bytes an era: its parchment's three names */
#define PLACES 0x02148454u        /* 8 bytes an era: where its places are (4 bytes: the name in map.msg, the map), how many */
#define MAPS 0x02141bb4u          /* the maps, one after the other (map_at) */
#define MAPS_END 0x02148344u
#define ROOM_FILES 0x02148854u    /* 10 bytes a map: itself, its picture and which of several, its parchment and which */
#define SHEETS 0x0214b288u        /* 10 bytes a parchment: + 2 the one whose tiles it uses */
static uint32_t code_size;
static const uint8_t *code(void) {
    static uint8_t *all;
    if (!all) all = gfx_overlay(9, &code_size);
    return all;
}
static int inside(uint32_t a, uint32_t n) { return code() && a >= CODE && a - CODE + n <= code_size; }
static int c16(uint32_t a) { return inside(a, 2) ? (int16_t)gfx_le16(code() + a - CODE) : 0; }
static uint32_t c32(uint32_t a) { return inside(a, 4) ? gfx_le32(code() + a - CODE) : 0; }
static void file_name(char *to, size_t size, uint32_t at) { SDL_strlcpy(to, inside(at, 56) ? (const char *)code() + at - CODE + 1 : "", size); }

static uint32_t since; /* when the row was chosen: its picture is read once it stays */
static int stays(void) { return mmd.now - since >= 80; }
static uint32_t now(void) { return (uint32_t)SDL_GetTicks(); }

/* ---- shared pieces ---- */

static const uint32_t *page_name(int i) { return X(X_PAGE + i); }

static void logo(float cx, float y, float k) {
    static const uint8_t at[9][2] = {{7, 15}, {57, 38}, {76, 38}, {90, 38}, {112, 38}, {129, 38}, {38, 63}, {13, 56}, {234, 80}}, order[] = {1, 2, 3, 4, 5, 0, 7, 6, 8};
    for (int i = 0; i < 9; i++) mmd_art_scaled(MM_LOGO + order[i], 0, cx + ((float)at[order[i]][0] - 125) * k, y + (float)at[order[i]][1] * k, k);
}

/* A name in w: large where that is asked for and it fits. */
static void name_in(const uint32_t *t, float x, float y, float h, float w, int big, uint32_t color) {
    if (big && 2 * mmd_text_width(t) <= w) {
        mmd_text_big(t, x, roundf(y + h / 2 - 2 * mmd_text_middle()), color);
        return;
    }
    if (big && h >= 48) { /* on two lines, then */
        static uint32_t kept[MMT_CAP + 1];
        int at = 0;
        ui_kept(kept, t);
        while (kept[at] != MMT_END && kept[at] != mm_letter(' ')) at++;
        if (kept[at] != MMT_END) {
            kept[at] = MMT_END;
            if (2 * SDL_max(mmd_text_width(kept), mmd_text_width(kept + at + 1)) <= w) {
                name_in(kept, x, y + h / 2 - 22, 22, w, 1, color), mmd_text_big(kept + at + 1, x, roundf(y + h / 2 + 11 - 2 * mmd_text_middle()), color);
                return;
            }
        }
    }
    mmd_text(t, x, roundf(y + h / 2 - mmd_text_middle()), w, color);
}

/* Eight buttons: in a column, or with both screens shown in two over the whole touch screen. */
typedef struct Buttons { int cur; const uint32_t *(*name)(int); int (*open)(int); int (*icon)(int); } Buttons;
static float buttons_w(const Buttons *b) { return b->icon ? mmd.std ? 132 : 150 : 122; }
static void buttons_key(Buttons *b, uint32_t k) {
    int was = b->cur, two = display_both_shown();
    if (has(k, KEY_UP | KEY_DOWN)) b->cur = (b->cur + (has(k, KEY_DOWN) ? 1 : 7) * (two ? 2 : 1)) & 7;
    else if (two && has(k, KEY_LEFT | KEY_RIGHT)) b->cur ^= 1;
    if (b->cur != was) since = mmd.now, mm_sound(MM_SOUND_CURSOR);
}
static void buttons_draw(const Buttons *b) {
    int two = display_both_shown(), rows = two ? 4 : 8;
    float w = two ? (page_w() - 14) / 2 : buttons_w(b), step = ((float)(mmd.touch ? FULL_H : two ? 291 : 283) + (two ? 8 : 5)) / (float)rows, h = step - (two ? 8 : 5), k = two ? 2 : 1;
    for (int i = 0; i < 8; i++) {
        int on = i == b->cur, col = two ? i % 2 : 0, art = b->icon ? b->icon(i) : 0;
        float x = page_x() + (float)col * (w + 14) + (float)(on && !two) * 3, y = (float)TOP + (float)(two ? i / 2 : i) * step, tx = x + 12;
        ui_touch(i, x - 6, y - 2, w + 12, step);
        if (on) mmd_lit(x + ui_shaken(), y, w, h);
        else mmd_panel(x, y, w, h);
        float a = mmd_alpha(b->open(i) ? 1 : 0.4f);
        if (art) mmd_art_scaled(art, 0, x + (two ? 14 : 8), y + (h - 16 * k) / 2, k), tx = x + (two ? 58 : 31);
        name_in(b->open(i) ? b->name(i) : unknown(), tx, y, h, x + w - tx - 6, two, MM_WHITE);
        mmd_alpha(a);
        if (on) mmd_cursor(x - 14 - (float)!two * 2, y + (h - 14) / 2);
    }
}

/* A list of things found or not: number, name, and what the page adds before and after the name. */
typedef struct Things {
    int first; /* the first one's number, 0 without them */
    int (*seen)(int);
    const uint32_t *(*name)(int);
    float (*before)(int i, float x, float middle); /* what it takes */
    float (*after)(int i, float end, float middle);
} Things;
static void things_draw(UiList *l, const Things *t, float w) {
    int both = display_both_shown(), last, big = both && mmd.touch;
    l->wide = both;
    float x = page_x(), y = (float)TOP, bar = both ? 20 : 7, off;
    int first = ui_list_begin(l, x, y, w, FIT, &last, &off);
    for (int i = first; i < last; i++) {
        float ry = y + 1 + (float)(i * ROW_H) - off, end = x + w - bar - 4, nx = x + 8, middle = ry + (float)ROW_H / 2;
        int seen = t->seen(i);
        ui_touch(i, x, ry, w, (float)ROW_H);
        if (i == l->cur) mmd_lit(x + 1 + ui_shaken(), ry, w - bar, (float)ROW_H);
        float a = mmd_alpha(seen ? 1 : i == l->cur ? 0.9f : 0.6f);
        if (t->first) {
            char s[8];
            SDL_snprintf(s, sizeof s, "%03d", t->first + i);
            mmd_text(mm_words(s), x + (mmd.std ? 4 : 6), ry + ROW_Y, 0, mml.dim), nx = x + (mmd.std ? 25 : 29) + (float)big * 6;
        }
        if (seen && t->before) nx += t->before(i, nx, middle);
        if (seen && t->after) end -= t->after(i, end, middle);
        name_in(seen ? t->name(i) : unknown(), nx, ry, (float)ROW_H, end - nx, big, seen ? MM_WHITE : mml.dim);
        mmd_alpha(a);
    }
    ui_list_end(l, x, y, w, FIT);
    mmd_cursor(x - 13, y + ROW_Y + (float)((l->cur - l->top) * ROW_H));
}
/* Up, down, and by whole pages. */
static int things_key(UiList *l, uint32_t k, uint32_t pages) {
    int was = l->cur;
    if (ui_list_move(l, k)) return since = mmd.now, 1;
    if (!has(k, pages)) return 0;
    int by = has(k, pages & (KEY_RIGHT | KEY_R)) ? FIT : -FIT;
    l->cur = SDL_clamp(l->cur + by, 0, l->n - 1), l->top += by;
    if (l->cur != was) since = mmd.now, mm_sound(MM_SOUND_CURSOR);
    return 1;
}
static void things_touch(UiList *l, int id) { l->cur = id, since = mmd.now, mm_sound(MM_SOUND_CURSOR); }
static void things_drag(UiList *l, int rows) {
    int was = l->cur;
    ui_list_drag(l, FIT, rows);
    if (l->cur != was) since = mmd.now;
}
static float list_w(void) { return display_both_shown() ? page_w() : mmd.std ? 170 : 192; }
enum { WAYS = KEY_LEFT | KEY_RIGHT | KEY_L | KEY_R };

/* What a page tells of the thing chosen: beside its list, or on the other screen under its name. */
static void beside(float lw, void (*details)(float x, float y, float w, float h)) {
    if (display_both_shown()) return;
    float x = page_x() + lw + (mmd.std ? 6 : 8);
    details(x, (float)TOP, page_x() + page_w() - x, (float)FULL_H);
}
static void above(const uint32_t *title, void (*details)(float x, float y, float w, float h)) {
    ui_top(title);
    mmd_page(1);
    details(page_x(), (float)TOP, page_w(), (float)(ABOVE_FOOT - TOP));
}
static uint32_t above_key(int cur) { return (uint32_t)cur << 1 | (now() - since >= 80); }

static void share(float x, int part, int of) {
    char s[8];
    SDL_snprintf(s, sizeof s, "%d%%", SDL_min(part * 100 / of, 100)); /* an edited save has more found than there is */
    mmd_text(mm_words(s), ui_separator(x), BAR_Y, 0, mml.dim);
}

static int next_break(const uint32_t *t, int i) {
    while (t[i] != MMT_END && t[i] != MMT_BREAK) i++;
    return i;
}
/* Its lines, `step` apart; those of a heading dimmed. Returns the y after them. */
static float lines(const uint32_t *text, float x, float y, float w, float step, int headings) {
    static uint32_t kept[MMT_CAP + 1];
    const uint32_t *t = ui_kept(kept, text);
    for (int i = 0;; i++) {
        int to = next_break(t, i), end = kept[to] == MMT_END;
        kept[to] = MMT_END;
        mmd_text(t + i, x, y, w, headings && to > i && t[i] != mm_letter(' ') && t[i] != GAME_ADDR(MMT_END, 0x0du) ? mml.dim : MM_WHITE);
        y += step, i = to;
        if (end) return y;
    }
}

/* ---- the first page ---- */

enum { THEATER, ART, MUSIC, DOJO, BESTIARY, ITEMS, ENDINGS, ATLAS };
static const uint8_t home_pages[] = {MM_THEATER, MM_ART_GALLERY, MM_MUSIC_BOX, MM_DOJO, MM_BESTIARY, MM_ITEMS, MM_ENDING_LOG, MM_ATLAS};
static int quiet; /* the Music Box ended the music: this page starts it again */

static int any(const uint8_t *bits, int n) {
    for (int i = 0; i < n; i++) if (bits[i]) return 1;
    return 0;
}
static int home_open(int i) {
    static const struct { uint8_t from, n; } at[] = {{MM_FOUND_MOVIES, 2}, {MM_FOUND_ART, 4}, {MM_FOUND_MUSIC, 9}, {MM_FOUND_TECHS, 15}, {0, 0}, {MM_FOUND_ITEMS, 44}, {MM_FOUND_ENDINGS, 2}, {MM_FOUND_ERAS, 1}};
    return i == BESTIARY ? any(D->seen, sizeof D->seen) : any(D->found + at[i].from, at[i].n);
}
static int home_icon(int i) {
    static const uint16_t art[] = {MM_START + 3, MM_EXTRA, MM_EXTRA + 1, MM_ENTRY + MM_TECHS, MM_ENTRY + MM_BESTIARY, MM_ENTRY + MM_INVENTORY, MM_EXTRA + 2, MM_EXTRA + 3};
    return art[i];
}
static Buttons entries = {0, page_name, home_open, home_icon};
static void home_enter(void) { entries.cur = 0, quiet = 0; }
static void home_key(uint32_t k) {
    buttons_key(&entries, k);
    if (has(k, KEY_A)) {
        if (home_open(entries.cur)) mm_sound(MM_SOUND_CURSOR), ui_go(home_pages[entries.cur]);
        else ui_shake();
    } else if (has(k, KEY_B)) ui_leave();
}
static uint32_t home_touch(int id, float across) { return (void)across, entries.cur = id, KEY_A; }
static void home_draw(void) {
    if (quiet) quiet = 0, ui_ask((MmReq){MM_REQ_MUSIC, -1, 0, 0});
    ui_top(X(X_EXTRAS));
    mmd_page(1);
    buttons_draw(&entries);
    float bw = buttons_w(&entries);
    if (!display_both_shown()) logo(page_x() + bw + (page_w() - bw) / 2 + 6, mmd.touch ? 40 : 90, mmd.std ? 1.15f : 1.6f);
    int open = home_open(entries.cur);
    ui_foot_usual(open ? X(X_ABOUT + entries.cur) : unknown(), !open);
}
static void logo_details(float x, float y, float w, float h) {
    float k = SDL_min(1.6f, w / 262);
    logo(x + w / 2, y + h / 2 - 66 * k, k);
}
static void home_above(void) { above(X(X_EXTRAS), logo_details); }
static uint32_t logo_key(void) { return 1; }
const Page extras_page = {home_enter, home_key, home_draw, NULL, home_touch, NULL, home_above, logo_key};

const uint32_t *mm_extras_name(int page) {
    for (int i = 0; i < 8; i++) if (home_pages[i] == page) return page_name(i);
    return X(X_EXTRAS);
}

/* ---- Theater ---- */

static UiList movies = {.n = 10};
static int movie(int i) { return (int)c32(THEATER_ORDER + 4 * (uint32_t)i); }
static int movie_seen(int i) { return got(MM_FOUND_MOVIES, movie(i)); }
static const uint32_t *movie_name(int i) { return mm_text(MMT_EXTRA_ART, 30 + movie(i)); }
static void theater_key(uint32_t k) {
    if (things_key(&movies, k, WAYS)) return;
    if (has(k, KEY_B)) ui_leave();
    else if (has(k, KEY_A)) {
        if (movie_seen(movies.cur)) mm_sound(MM_SOUND_CURSOR), ui_away((MmReq){MM_REQ_MOVIE, movies.cur, 0, 0});
        else ui_shake();
    }
}
static uint32_t theater_touch(int id, float across) { return (void)across, things_touch(&movies, id), 0; }
static void theater_drag(int rows) { things_drag(&movies, rows); }
static void theater_draw(void) {
    ui_top(page_name(THEATER));
    mmd_page(1);
    things_draw(&movies, &(Things){1, movie_seen, movie_name, NULL, NULL}, list_w());
    beside(list_w(), logo_details);
    float r = ui_foot_key("B", T(T_BACK), ui_foot(), 0);
    ui_foot_line(X(X_SELECT), ui_foot_key("A", X(X_PLAY), r, !movie_seen(movies.cur)));
}
static void theater_above(void) { above(page_name(THEATER), logo_details); }
const Page theater_page = {NULL, theater_key, theater_draw, NULL, theater_touch, theater_drag, theater_above, logo_key};

/* ---- Art Gallery ---- */

static UiList arts = {.n = 30};
static int art_shown;
static int art_seen(int i) { return got(MM_FOUND_ART, i); }
static const uint32_t *art_name(int i) { return mm_text(MMT_EXTRA_ART, i); }
static void art_open(void) { art_shown = arts.cur; }
static void art_key(uint32_t k) {
    if (has(k, KEY_B)) ui_leave();
    else things_key(&arts, k, WAYS);
}
static uint32_t art_touch(int id, float across) { return (void)across, things_touch(&arts, id), 0; }
static void art_drag(int rows) { things_drag(&arts, rows); }

/* A picture with an edge as large as it can be in the box, its left end where that leaves it in the middle; its height. */
static float framed(const MmPicture *p, float x, float y, float w, float h) {
    float k = SDL_min((w - 2) / (float)p->w, (h - 2) / (float)p->h), pw = (float)p->w * k + 2, ph = (float)p->h * k + 2;
    x += floorf((w - pw) / 2);
    mmd_box(x, y, pw, ph, 0, mml.edge);
    if (*p->tiles) mmd_picture(0, p, x + 1, y + 1, k);
    return ph;
}
static MmPicture numbered(const char *form, const char *screen, int n, int w, int h) {
    MmPicture p = {.w = w, .h = h};
    SDL_snprintf(p.tiles, sizeof p.tiles, form, n, "ncg"), SDL_snprintf(p.colors, sizeof p.colors, form, n, "ncl");
    SDL_strlcpy(p.screen, screen, sizeof p.screen);
    return p;
}
static void art_details(float x, float y, float w, float h) {
    if (stays()) art_shown = arts.cur;
    MmPicture p = numbered("menu/Extra/illust/%03d_%s.bin", "menu/Extra/illust/bg_pct_illust_nsc.bin", art_shown, 256, 192);
    if (!art_seen(arts.cur) || !art_seen(art_shown)) *p.tiles = 0;
    float k = SDL_min((w - 2) / 256, (h - 2) / 192);
    framed(&p, x, y + floorf((h - 192 * k - 2) / 2) * (float)display_both_shown(), w, h);
}
static void art_draw(void) {
    ui_top(page_name(ART));
    mmd_page(1);
    things_draw(&arts, &(Things){1, art_seen, art_name, NULL, NULL}, list_w());
    beside(list_w(), art_details);
    ui_foot_usual(X(X_SELECT + 1), 1);
}
static void art_above(void) { above(art_seen(arts.cur) ? art_name(arts.cur) : unknown(), art_details); }
static uint32_t art_above_key(void) { return above_key(arts.cur); }
const Page art_page = {art_open, art_key, art_draw, NULL, art_touch, art_drag, art_above, art_above_key};

/* ---- Music Box ---- */

static UiList tracks = {.n = MM_TRACKS};
static int playing = -1;
static uint32_t play_ms;
static int track_seen(int i) { return got(MM_FOUND_MUSIC, i); }
static const uint32_t *track_name(int i) { return mm_text(MMT_BGM, i); }
static int plays(int i) { return playing == i && (mm_music() || now() - play_ms < 1000); } /* it takes a moment to begin */
static void play(int i) { playing = i, play_ms = now(), ui_ask((MmReq){MM_REQ_MUSIC, i < 0 ? 0 : (int)c32(TRACKS + 4 * (uint32_t)i), 0, 0}); }
static void music_open(void) { quiet = 1, play(-1); }
static void music_key(uint32_t k) {
    if (things_key(&tracks, k, WAYS)) return;
    if (has(k, KEY_B)) ui_leave();
    else if (has(k, KEY_A)) {
        if (track_seen(tracks.cur)) play(plays(tracks.cur) ? -1 : tracks.cur);
        else ui_shake();
    }
}
static uint32_t music_touch(int id, float across) { return (void)across, things_touch(&tracks, id), 0; }
static void music_drag(int rows) { things_drag(&tracks, rows); }
static float music_mark(int i, float end, float middle) { return plays(i) ? mmd_arrow(end - 7, middle - 4, 1, MARK_COLOR), 12 : 0; }
static void music_details(float x, float y, float w, float h) {
    int i = tracks.cur, seen = track_seen(i), on = plays(i);
    float k = SDL_min(1.6f, SDL_min(w / 262, (h - 88) / 130)), py = y + h - 78;
    char s[8];
    logo(x + w / 2, y + (h - 78) / 2 - 66 * k, k);
    mmd_panel(x, py, w, 78);
    SDL_snprintf(s, sizeof s, "%03d", i + 1);
    float n = mmd_text(X(X_TRACK), x + 12, py + 10, 0, mml.dim);
    mmd_text(mm_words(s), x + 18 + n, py + 10, 0, MM_WHITE);
    name_in(seen ? track_name(i) : unknown(), x + 12, py + 26, 20, w - 24, 1, MM_WHITE);
    mmd_fill(x + 1, py + 52, w - 2, 1, mml.edge);
    float a = mmd_alpha(seen ? 1 : 0.4f);
    if (on) mmd_fill(x + 13, py + 60, 10, 10, MARK_COLOR);
    else for (int c = 0; c < 6; c++) mmd_fill(x + 14 + (float)c, py + 59 + (float)c, 1, (float)(12 - 2 * c), MARK_COLOR);
    mmd_text(X(on ? X_STOP : X_PLAY), x + 29, py + 60, 0, MM_WHITE);
    mmd_alpha(a);
    if (!display_both_shown()) ui_touch(UI_KEYS | KEY_A, x, py + 46, w, 34);
}
static void music_draw(void) {
    ui_top(page_name(MUSIC));
    mmd_page(1);
    things_draw(&tracks, &(Things){1, track_seen, track_name, NULL, music_mark}, list_w());
    beside(list_w(), music_details);
    float r = ui_foot_key("B", T(T_BACK), ui_foot(), 0);
    ui_foot_line(X(X_SELECT + 2), ui_foot_key("A", X(plays(tracks.cur) ? X_STOP : X_PLAY), r, !track_seen(tracks.cur)));
}
static void music_above(void) { above(page_name(MUSIC), music_details); }
static uint32_t music_above_key(void) { return (uint32_t)tracks.cur << 1 | (uint32_t)plays(tracks.cur); }
const Page music_page = {music_open, music_key, music_draw, NULL, music_touch, music_drag, music_above, music_above_key};

/* ---- Dojo ---- */

enum { TAB = 1000 /* + a tab, touched */ };
static UiList techs[3] = {{.n = 56}, {.n = 45}, {.n = 15}};
static int group, tech_shown;
static const uint8_t group_first[] = {1, 57, 102};
static int tech_of(int i) { return group_first[group] + i; }
static int tech_seen(int i) { return got(MM_FOUND_TECHS, tech_of(i) - 1); }
static const uint32_t *tech_name(int i) { return mm_tech_name(tech_of(i)); }
static MmTech tech(int id) { /* nobody's gear lowers its costs here */
    static const MmData none;
    return mmr_tech(&none, id);
}
static void turn(int *tab, int n, uint32_t k) { *tab = (*tab + (has(k, KEY_R) ? 1 : n - 1)) % n, since = mmd.now, mm_sound(MM_SOUND_CURSOR); }
static void dojo_open(void) { tech_shown = tech_of(techs[group].cur); }
static void dojo_key(uint32_t k) {
    if (has(k, KEY_B)) ui_leave();
    else if (has(k, KEY_L | KEY_R)) turn(&group, 3, k);
    else things_key(&techs[group], k, KEY_LEFT | KEY_RIGHT);
}
static uint32_t dojo_touch(int id, float across) {
    (void)across;
    if (id >= TAB) group = id - TAB, since = mmd.now, mm_sound(MM_SOUND_CURSOR);
    else things_touch(&techs[group], id);
    return 0;
}
static void dojo_drag(int rows) { things_drag(&techs[group], rows); }
static float dojo_faces(int i, float end, float middle) {
    MmTech t = tech(tech_of(i));
    float w = 19 * (float)t.n;
    for (int k = 0; k < t.n; k++) mmd_art(MM_SMALL + t.users[k], 0, end - w + 2 + 19 * (float)k, roundf(middle - 8));
    return w;
}
static void dojo_details(float x, float y, float w, float h) {
    int i = techs[group].cur, id = tech_of(i), seen = tech_seen(i);
    if (stays()) tech_shown = id;
    float k = SDL_min((h - 42) / 128, (w - 150) / 144), pw = 144 * k + 2, ph = 128 * k + 2, mx = x + pw + 8, mw = w - pw - 8, mh = (ph - 1) / 3;
    MmPicture p = {.screen = "menu/Extra/skill/bg_pct_skill_nsc.bin", .x = 8, .y = 32, .w = 144, .h = 128};
    file_name(p.tiles, sizeof p.tiles, c32(TECH_FILES + 8 * (uint32_t)(tech_shown - 1))), file_name(p.colors, sizeof p.colors, c32(TECH_FILES + 8 * (uint32_t)(tech_shown - 1) + 4));
    if (!seen || !got(MM_FOUND_TECHS, tech_shown - 1)) *p.tiles = 0;
    framed(&p, x, y, pw, ph);
    mmd_panel(mx, y, mw, ph);
    MmTech t = tech(id);
    for (int u = 0; u < t.n && seen; u++) {
        float ry = y + (float)u * mh, ty = roundf(ry + (mh - 24) / 2);
        if (u) mmd_fill(mx + 1, ry, mw - 2, 1, mml.edge);
        mmd_art(MM_SMALL + t.users[u], 0, mx + 8, roundf(ry + (mh - 16) / 2));
        mmd_text(mm_tech_name(t.part[u]), mx + 30, ty, mw - 34, MM_WHITE);
        mmd_number(t.cost[u], mx + 34 + mmd_text(X(X_MP), mx + 30, ty + 14, 0, mml.dim), ty + 14, MM_WHITE);
    }
    if (!seen) mmd_text(unknown(), mx + 10, y + 10, 0, MM_WHITE);
    static uint32_t kept[MMT_CAP + 1];
    const uint32_t *d = seen ? ui_kept(kept, mm_text(MMT_TECH_MES, id)) : unknown(), *end = d;
    while (*end != MMT_END) end++;
    mmd_panel(x, y + ph + 8, w, 32);
    ui_marked(d, end, x + 10, y + ph + 19, w - 20, MM_WHITE);
}
static void dojo_draw(void) {
    int found = 0;
    for (int i = 0; i < MM_TECHS_COUNT; i++) found += got(MM_FOUND_TECHS, i);
    share(ui_top(page_name(DOJO)), found, MM_TECHS_COUNT);
    float x = mmd.w - mmd.ox - (mmd.std ? 16 : mmd.touch ? 14 : 20) - (mmd.touch ? 0 : 16);
    ui_lr(x, 0);
    for (int i = 2; i >= 0; i--) {
        const uint32_t *t = X(X_TECHS + i);
        float tw = mmd_text_width(t), w = tw + (mmd.touch ? 18 : 12);
        x -= w;
        ui_touch(TAB + i, x, 0, w, (float)TOP_H);
        if (i == group) mmd_box(x + 1, 4, w - 3, (float)(TOP_H - 9), mml.lit, MARK_COLOR);
        mmd_text(t, x + (w - tw) / 2 - 0.5f, BAR_Y, 0, i == group ? MM_WHITE : mml.dim);
    }
    ui_lr(x - 20, 1);
    mmd_page(1);
    float lw = display_both_shown() ? page_w() : mmd.std ? 178 : 216;
    things_draw(&techs[group], &(Things){group_first[group], tech_seen, tech_name, NULL, dojo_faces}, lw);
    beside(lw, dojo_details);
    ui_foot_usual(X(X_SELECT + 3), 1);
}
static void dojo_above(void) { above(tech_seen(techs[group].cur) ? tech_name(techs[group].cur) : unknown(), dojo_details); }
static uint32_t dojo_above_key(void) { return above_key(tech_of(techs[group].cur)); }
const Page dojo_page = {dojo_open, dojo_key, dojo_draw, NULL, dojo_touch, dojo_drag, dojo_above, dojo_above_key};

/* ---- Item Encyclopedia ---- */

#define ITEM_LISTS GAME_ADDR(0x0205fb44u, 0x0205fb64u) /* by kind: where its real items' numbers are, u16 each */
enum { ITEM_STRINGS = 347, REAL_ITEMS = 259 };
static const uint8_t tab_kind[] = {MM_CONSUMABLE, MM_WEAPON, MM_HELM, MM_ARMOR, MM_ACCESSORY, MM_KEY_ITEM};
static UiList items[6] = {{.n = 32}, {.n = 82}, {.n = 28}, {.n = 39}, {.n = 46}, {.n = 32}};
static int tab;
static int item_of(int i) { return (int)rt_r16(rt_r32(ITEM_LISTS + 4u * tab_kind[tab]) + 2 * (uint32_t)i); }
static int item_seen(int i) { return got(MM_FOUND_ITEMS, mm_item_string(item_of(i))); }
static const uint32_t *item_name(int i) { return mm_item_name(item_of(i)); }
static float item_icon(int i, float x, float middle) {
    if (MM_KIND(item_of(i)) > MM_ACCESSORY) return 0;
    ui_item_icon(item_of(i), -1, x + 7, middle);
    return 18;
}
static int is_sold(int item) {
    enum { SHOPS = 29, MOST = 40, TOMA = 0x500c /* his grave's drink: the game shows its price too */ };
    if (item == TOMA) return 1;
    for (uint32_t s = 0; s < SHOPS; s++)
        for (uint32_t i = 0; i < MOST; i++) {
            int sold = c16(SOLD + 2 * (s * MOST + i)) & 0xffff;
            if (!sold) break;
            if (sold == item) return 1;
        }
    return 0;
}
static const uint32_t *from_text(int item) { /* where it is from; the file has the key items after fewer consumables */
    enum { FIRST = 0x12e, IN_FILE = 0x124 };
    int s = mm_item_string(item);
    return mm_text(MMT_EXTRA_FROM, MM_KIND(item) == MM_KEY_ITEM ? s - FIRST + IN_FILE : s);
}
static void items_key(uint32_t k) {
    if (has(k, KEY_B)) ui_leave();
    else if (has(k, KEY_L | KEY_R)) turn(&tab, 6, k);
    else things_key(&items[tab], k, KEY_LEFT | KEY_RIGHT);
}
static uint32_t items_touch(int id, float across) {
    (void)across;
    if (id >= TAB) tab = id - TAB, since = mmd.now, mm_sound(MM_SOUND_CURSOR);
    else things_touch(&items[tab], id);
    return 0;
}
static void items_drag(int rows) { things_drag(&items[tab], rows); }
static void price(int label, int v, int seen, float x, float y, float w) {
    mmd_text(X(label), x, y, 0, mml.dim);
    if (!seen || v < 0) mmd_text_right(seen ? mm_words("---") : unknown(), x + w, y, 0, MM_WHITE);
    else mmd_number_right(v, x + w - mmd_text_right(X(X_G), x + w, y, 0, MM_WHITE), y, MM_WHITE);
}
static void items_details(float x, float y, float w, float h) {
    int item = item_of(items[tab].cur), kind = MM_KIND(item), seen = item_seen(items[tab].cur), named = !display_both_shown(), std = mmd.std;
    float bar = named && std ? 50 : 34, py = y + bar - 22, px = named && !std ? x + w * 0.44f : x + 10, half = (x + w - 10 - px - 16) / 2;
    mmd_panel(x, y, w, bar);
    if (named) {
        float in = seen && kind <= MM_ACCESSORY ? 20 : 0;
        if (in > 0) ui_item_icon(item, -1, x + 16, y + 17);
        mmd_text(seen ? mm_item_name(item) : unknown(), x + 10 + in, y + 12, (std ? x + w : px) - x - 20 - in, MM_WHITE);
    }
    price(X_PURCHASE, is_sold(item) ? mmr_cost(D, item, 0) : -1, seen, px, py, half);
    price(X_SELL, mmr_sellable(item) ? mmr_cost(D, item, 1) : -1, seen, px + half + 16, py, half);

    y += bar + 8, h -= bar + 8;
    float lw = floorf((w - 8) / 2), ty = y + 9, x2 = x + lw + 8;
    mmd_panel(x, y, lw, h);
    ty += 15 * (float)(mmd_text(X(X_EFFECTS), x + 10, ty, 0, mml.dim) > 0);
    const uint32_t *e = seen ? mm_item_effect(item) : unknown();
    ty = lines(*e == MMT_END ? mm_words("---") : e, x + 16, ty, lw - 24, 14, 0) + 4;
    if (kind < MM_ACCESSORY) {
        int v = mmr_power(item), stat = kind == MM_WEAPON ? MM_ATTACK : MM_DEFENSE;
        mmd_fill(x + 1, ty, lw - 2, 1, mml.edge), ty += 9;
        mmd_art_at(MM_STAT + stat, 0, x + 15, ty + 5), mmd_text(X(kind == MM_WEAPON ? X_ATTACK : X_DEFENSE), x + 26, ty, 0, mml.dim);
        if (seen && v > 0) mmd_number_right(v, x + lw - 10, ty, MM_WHITE);
        else mmd_text_right(seen ? mm_words("---") : unknown(), x + lw - 10, ty, 0, MM_WHITE);
        ty += 19;
    }
    if (kind <= MM_ACCESSORY) {
        mmd_fill(x + 1, ty, lw - 2, 1, mml.edge), ty += 9;
        mmd_text(X(X_USABLE), x + 10, ty, 0, mml.dim), ty += 15;
        float step = SDL_min(20, (lw - 20) / 7), at = x + 10;
        for (int c = 0; c < MM_CHARACTERS && seen; c++) if (D->met & 0x80 >> c && mmr_can_wear(c, item)) mmd_art(MM_SMALL + c, 0, at, ty), at += step;
        if (!seen) mmd_text(unknown(), x + 16, ty, 0, MM_WHITE);
    }
    mmd_panel(x2, y, lw, h);
    lines(seen ? from_text(item) : unknown(), x2 + 10, y + 9, lw - 20, 15, seen);
}
static void items_draw(void) {
    int found = 0, first = 1;
    for (int i = 0; i < ITEM_STRINGS; i++) found += got(MM_FOUND_ITEMS, i);
    for (int i = 0; i < tab; i++) first += items[i].n;
    share(ui_top(page_name(ITEMS)), found, REAL_ITEMS);
    ui_tabs(TAB, 6, tab);
    mmd_page(1);
    things_draw(&items[tab], &(Things){first, item_seen, item_name, item_icon, NULL}, list_w());
    beside(list_w(), items_details);
    int i = items[tab].cur;
    ui_foot_usual(item_seen(i) ? mm_letters(mm_item_line(item_of(i))) : X(X_SELECT + 4), 1);
}
static void items_above(void) { above(item_seen(items[tab].cur) ? item_name(items[tab].cur) : unknown(), items_details); }
static uint32_t items_above_key(void) { return above_key(tab << 7 | items[tab].cur); }
const Page items_page = {NULL, items_key, items_draw, NULL, items_touch, items_drag, items_above, items_above_key};

/* ---- Ending Log ---- */

static UiList endings = {.n = 13};
static int ending_shown;
static int ending_seen(int i) { return got(MM_FOUND_ENDINGS, i); }
static const uint32_t *ending_name(int i) { return mm_text(MMT_EXTRA_ENDING, 26 + i); }
static void endings_open(void) { ending_shown = endings.cur; }
static void endings_key(uint32_t k) {
    if (has(k, KEY_B)) ui_leave();
    else things_key(&endings, k, WAYS);
}
static uint32_t endings_touch(int id, float across) { return (void)across, things_touch(&endings, id), 0; }
static void endings_drag(int rows) { things_drag(&endings, rows); }
static void endings_details(float x, float y, float w, float h) {
    int i = endings.cur, seen = ending_seen(i);
    if (stays()) ending_shown = i;
    MmPicture p = numbered("menu/Extra/ending/%03d_NEW_%s.bin", "menu/Extra/ending/bg_pct_end_nsc.bin", ending_shown, 256, 192);
    if (!seen || !ending_seen(ending_shown)) *p.tiles = 0;
    float ty = y + framed(&p, x, y, w, h - 78) + 6, label = SDL_max(mmd_text_width(X(X_TIMING)), mmd_text_width(X(X_NOTES))) + 12;
    mmd_panel(x, ty, w, y + h - ty);
    for (int part = 0; part < 2; part++) {
        float ly = ty + 7 + (float)part * 34;
        if (part) mmd_fill(x + 1, ly - 5, w - 2, 1, mml.edge);
        mmd_text(X(X_TIMING + part), x + 10, ly, 0, mml.dim);
        lines(seen ? mm_text(MMT_EXTRA_ENDING, i + 13 * part) : unknown(), x + 10 + label, ly, w - 16 - label, 13, 0);
    }
}
static void endings_draw(void) {
    ui_top(page_name(ENDINGS));
    mmd_page(1);
    things_draw(&endings, &(Things){1, ending_seen, ending_name, NULL, NULL}, list_w());
    beside(list_w(), endings_details);
    ui_foot_usual(X(X_SELECT + 5), 1);
}
static void endings_above(void) { above(ending_seen(endings.cur) ? ending_name(endings.cur) : unknown(), endings_details); }
static uint32_t endings_above_key(void) { return above_key(endings.cur); }
const Page endings_page = {endings_open, endings_key, endings_draw, NULL, endings_touch, endings_drag, endings_above, endings_above_key};

/* ---- Treasure Atlas ----
 * A map: 2 an era's or 1 a room, the era, its size (a room's in pixels, an era's in tiles), how wide its picture's data is, in 16 tiles; then how
 * many treasures and 4 numbers each (1 an item, 2 a capsule, 3 gold; which; where), how many ways out and 6 each (0: none
 * now; the map it goes to; where; where to there), and the same of those that only come in. */

enum { MAP_COUNT = 523, FIRST_LATER = 384 /* from this map on the treasures are items' own numbers */, NEAR = 8, BOX_X = 26, BOX_Y = 26, BOX_W = 204, BOX_H = 140,
       EDGE = 4 /* the hand stays that far inside a room */ };
enum { AT_ERAS, AT_PLACES, IN_ROOM, TOUCH_ROOM = 2000 };
static int level, map;
static UiList places;
static float hand_px, hand_py, view_x, view_y; /* in the room's pixels: the hand's tip, what is in the middle */
static uint32_t moved_ms;

static uint32_t map_at(int m) {
    static uint32_t at[MAP_COUNT];
    if (!at[0]) {
        uint32_t a = MAPS;
        for (int i = 0; i < MAP_COUNT && a < MAPS_END; i++) {
            at[i] = a, a += 10;
            for (int part = 0; part < 3; part++) a += 2 + 2 * (uint32_t)c16(a) * (part ? 6 : 4);
        }
    }
    return m >= 0 && m < MAP_COUNT ? at[m] : 0;
}
static int map_size(int m, int field) { return c16(map_at(m) + 2 * (uint32_t)field); }
static uint32_t treasures(int m, int *n) { return *n = c16(map_at(m) + 10), map_at(m) + 12; }
static uint32_t ways(int m, int *n) {
    int t;
    uint32_t a = treasures(m, &t) + 8 * (uint32_t)t;
    return *n = c16(a), a + 2;
}

static int era_of(int row) { return c16(ERAS + 2 * (uint32_t)row); }
static const uint32_t *era_name(int row) { return X(X_ERA + row); }
static int era_open(int row) { return D->found[MM_FOUND_ERAS] >> row & 1; }
static Buttons eras = {0, era_name, era_open, NULL};
static int one_room(int era) { return era == 7 || era == 8; } /* End of Time, the Black Omen */
static uint32_t place_at(int i) { return c32(PLACES + 8 * (uint32_t)era_of(eras.cur)) + 4 * (uint32_t)i; }
static const uint32_t *place_name(int i) { return mm_text(MMT_MAP, c16(place_at(i))); }
static int place_seen(int i) { return (void)i, 1; }

/* A room's parchment; none: no tiles. */
static MmPicture parchment(int m) {
    MmPicture p = {.colors = "menu/bg/minimap_001_ncl.bin", .x = BOX_X, .y = BOX_Y, .w = BOX_W, .h = BOX_H};
    uint32_t r = ROOM_FILES + 10 * (uint32_t)m;
    int n = c16(r + 6), which = c16(r + 8), sheet = c16(SHEETS + 10 * (uint32_t)n + 2);
    char part[8] = "";
    if (which) SDL_snprintf(part, sizeof part, "_%d", which);
    SDL_snprintf(p.screen, sizeof p.screen, "menu/bg/minimap_%03d%s_nsc.bin", n, part);
    for (int i = 0; i < 4; i++) { /* the tiles are another's, or not of one part alone */
        SDL_snprintf(p.tiles, sizeof p.tiles, "menu/bg/minimap_%03d%s_ncg.bin", i & 1 ? n : sheet, i & 2 ? "" : part);
        if (gfx_find(p.tiles)) break;
    }
    if (!gfx_find(p.tiles) || !gfx_find(p.screen)) *p.tiles = 0;
    return p;
}
static void era_map(float x, float y, float w, float h) {
    if (!era_open(eras.cur)) return;
    int v = era_of(eras.cur), m = c16(ERA_MAPS + 2 * (uint32_t)v), n;
    MmPicture p = {.x = BOX_X, .y = BOX_Y, .w = BOX_W, .h = BOX_H};
    uint32_t f = ERA_FILES + 12 * (uint32_t)v, a = ways(m, &n);
    file_name(p.screen, sizeof p.screen, c32(f)), file_name(p.tiles, sizeof p.tiles, c32(f + 4)), file_name(p.colors, sizeof p.colors, c32(f + 8));
    float k = SDL_min(w / BOX_W, h / BOX_H);
    x += (w - BOX_W * k) / 2, y += (h - BOX_H * k) / 2;
    mmd_picture(1, &p, x, y, k);
    if (map_size(m, 1) >= 7) return;
    int tw = map_size(m, 2) + 1, th = map_size(m, 3) + 1, chosen = level == AT_PLACES ? c16(place_at(places.cur) + 2) : -1;
    float pin_x = 0, pin_y = 0;
    for (int i = 0; i < n; i++, a += 12) {
        if (!c16(a)) continue;
        float mx = x + ((float)c16(a + 4) / (float)tw * 196 - 14) * k, my = y + ((float)c16(a + 6) / (float)th * 132 - 14) * k;
        mmd_art_scaled(MM_MARK + MM_MARK_PLACE, 0, mx, my, k);
        if (c16(a + 2) == chosen) pin_x = mx, pin_y = my - 9 * k;
    }
    if (pin_x > 0) mmd_art_scaled(MM_MARK + MM_MARK_CHOSEN, 0, pin_x, pin_y, k); /* a pin in the chosen place, over the others */
}
static void room_map(float x, float y, float w, float h) {
    MmPicture p = parchment(map);
    float k = SDL_min(w / BOX_W, h / BOX_H);
    if (*p.tiles) mmd_picture(1, &p, x + (w - BOX_W * k) / 2, y + (h - BOX_H * k) / 2, k);
}

static void go_to(int m, int x, int y) {
    map = m, hand_px = view_x = (float)x, hand_py = view_y = (float)y;
    level = IN_ROOM, since = mmd.now, mmd_cursor_jump();
}
/* The first way out leads to where the DS menu puts the hand. */
static void go_into(int m) {
    int v = era_of(eras.cur), n, x = 128, y = 96;
    uint32_t a = ways(c16(ERA_MAPS + 2 * (uint32_t)v), &n);
    for (int i = 0; i < n; i++, a += 12) if (c16(a) && c16(a + 2) == m) { x = c16(a + 8), y = c16(a + 10); break; }
    go_to(m, SDL_min(x, map_size(m, 2)), SDL_min(y, map_size(m, 3)));
}

/* What is nearest the hand: 1 a treasure, 2 a way out, 0 nothing within `most`; `at` its numbers. */
static int nearest(float most, uint32_t *at) {
    int kind = 0;
    for (int part = 1; part < 3; part++) {
        int n;
        uint32_t a = part == 1 ? treasures(map, &n) : ways(map, &n);
        for (int i = 0; i < n; i++, a += part == 1 ? 8 : 12) {
            if (part == 2 && !c16(a)) continue;
            float far = SDL_max(fabsf((float)c16(a + 4) - hand_px), fabsf((float)c16(a + 6) - hand_py));
            if (far < most) most = far, kind = part, *at = a;
        }
    }
    return kind;
}
static void leave_room(void) { level = one_room(era_of(eras.cur)) ? AT_ERAS : AT_PLACES, since = mmd.now, mm_sound(MM_SOUND_CURSOR), mmd_cursor_jump(); }
static void take_way(void) {
    uint32_t a;
    if (nearest(NEAR, &a) != 2) return;
    int to = c16(a + 2);
    if (map_size(to, 0) != 1) mm_sound(MM_SOUND_REFUSED); /* out to the era's map */
    else mm_sound(MM_SOUND_CURSOR), go_to(to, c16(a + 8), c16(a + 10));
}

static void atlas_open(void) {
    level = AT_ERAS;
    if (!era_open(eras.cur)) for (eras.cur = 0; eras.cur < 7 && !era_open(eras.cur);) eras.cur++;
}
static void atlas_key(uint32_t k) {
    if (level == IN_ROOM) {
        if (has(k, KEY_B)) leave_room();
        else if (has(k, KEY_A)) take_way();
        return;
    }
    if (level == AT_PLACES) {
        if (has(k, KEY_B)) level = AT_ERAS, mm_sound(MM_SOUND_CURSOR), mmd_cursor_jump();
        else if (has(k, KEY_A)) mm_sound(MM_SOUND_CURSOR), go_into(c16(place_at(places.cur) + 2));
        else things_key(&places, k, WAYS);
        return;
    }
    buttons_key(&eras, k);
    if (has(k, KEY_B)) ui_leave();
    else if (has(k, KEY_A)) {
        int v = era_of(eras.cur);
        if (!era_open(eras.cur)) {
            ui_shake();
            return;
        }
        mm_sound(MM_SOUND_CURSOR), mmd_cursor_jump();
        places = (UiList){.n = c16(PLACES + 8 * (uint32_t)v + 4)};
        if (one_room(v)) go_into(c16(place_at(0) + 2));
        else level = AT_PLACES;
    }
}

static float room_k(void) { return SDL_min((mmd.h - (float)(TOP_H + FOOT_H)) / 192, mmd.w / 256); }
enum { CORNER_W = 123, CORNER_H = 84 }; /* the parchment in the room's corner */
/* Where the room's corner is in the window, the view kept on it: all of it can be seen beside the parchment. */
static void place_view(float *x, float *y, float k) {
    float free_w = mmd.w - (display_both_shown() ? 0 : mmd.ox + 20 + CORNER_W + 8);
    float w = (float)map_size(map, 2), h = (float)map_size(map, 3), vw = free_w / k, vh = (mmd.h - (float)(TOP_H + FOOT_H)) / k;
    view_x = w <= vw ? w / 2 : SDL_clamp(view_x, vw / 2, w - vw / 2), view_y = h <= vh ? h / 2 : SDL_clamp(view_y, vh / 2, h - vh / 2);
    *x = free_w / 2 - view_x * k, *y = (float)TOP_H + (vh / 2 - view_y) * k;
}
static int panned;
/* The hand goes where the keys say, 6 pixels a 60th, twice as fast with L or R, and onto what it is let go beside; a
 * finger moves the room. */
static void move_hand(void) {
    static uint32_t before, keys_were;
    static int was_down;
    static float fx, fy;
    uint32_t keys = ui_held(), at;
    float ms = (float)SDL_min(mmd.now - before, 50u), by = ms * 0.36f * (has(keys, KEY_L | KEY_R) ? 2 : 1), x, y;
    before = mmd.now;
    keys &= KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT;
    if (keys && mmd.now - since > 150) { /* the press that chose the room is not for the hand */
        hand_px = SDL_clamp(hand_px + (float)(has(keys, KEY_RIGHT) - has(keys, KEY_LEFT)) * by, 0, (float)map_size(map, 2) - EDGE);
        hand_py = SDL_clamp(hand_py + (float)(has(keys, KEY_DOWN) - has(keys, KEY_UP)) * by, 0, (float)map_size(map, 3) - EDGE);
        view_x = hand_px, view_y = hand_py, moved_ms = mmd.now;
    } else if (keys_were && !keys && nearest(NEAR, &at)) hand_px = (float)c16(at + 4), hand_py = (float)c16(at + 6), view_x = hand_px, view_y = hand_py;
    keys_were = keys;
    int down = ui_finger(&x, &y);
    if (down && !was_down) fx = x, fy = y, panned = 0;
    if (down && (panned || fabsf(x - fx) + fabsf(y - fy) > 8)) view_x -= (x - fx) / room_k(), view_y -= (y - fy) / room_k(), fx = x, fy = y, panned = 1;
    was_down = down;
}
static uint32_t atlas_touch(int id, float across) {
    (void)across;
    if (id != TOUCH_ROOM) {
        if (level == AT_ERAS) eras.cur = id;
        else places.cur = id, since = mmd.now;
        return KEY_A;
    }
    if (panned || level != IN_ROOM) return 0;
    float x, y, ox, oy, k = room_k();
    uint32_t at;
    ui_finger(&x, &y), place_view(&ox, &oy, k);
    hand_px = SDL_clamp((x + mmd.ox - ox) / k - 4, 0, (float)map_size(map, 2) - EDGE), hand_py = SDL_clamp((y + mmd.oy - oy) / k - 4, 0, (float)map_size(map, 3) - EDGE);
    int kind = nearest(16, &at);
    if (kind) hand_px = (float)c16(at + 4), hand_py = (float)c16(at + 6);
    return kind == 2 ? KEY_A : 0;
}
static void atlas_drag(int rows) { if (level == AT_PLACES) things_drag(&places, rows); }

static const uint32_t *treasure_name(uint32_t at) {
    enum { MOST_GOLD = 252, SOME = 0x4021 /* two of each capsule, five Megalixirs */, SOME_TEXT = 0xf8, GOLD = 3 };
    int what = c16(at + 2) & 0xffff;
    if (c16(at) == GOLD) {
        static uint32_t t[MMT_CAP + 1];
        char s[16];
        if (what * 10 > 9999) return mm_text(MMT_EXTRA_ITEM, MOST_GOLD);
        SDL_snprintf(s, sizeof s, "%d", what * 10);
        int n = 0;
        for (const uint32_t *p = mm_words(s); *p != MMT_END; p++) t[n++] = *p;
        for (const uint32_t *p = X(X_G); *p != MMT_END && n < MMT_CAP; p++) t[n++] = *p;
        t[n] = MMT_END;
        return t;
    }
    if (map < FIRST_LATER) return mm_text(MMT_EXTRA_ITEM, what);
    return what == SOME || what == SOME + 1 ? mm_text(MMT_EXTRA_ITEM, SOME_TEXT + what - SOME) : mm_item_name(what);
}
static void room_draw(void) {
    float k = room_k(), x, y, h = mmd.h - (float)(TOP_H + FOOT_H);
    int n;
    move_hand();
    mmd_page(0);
    mmd_fill(0, (float)TOP_H, mmd.w, h, 0);
    ui_touch(TOUCH_ROOM, 0, (float)TOP_H, mmd.w, h);
    mmd_clip(0, (float)TOP_H, mmd.w, h);
    place_view(&x, &y, k);
    uint32_t r = ROOM_FILES + 10 * (uint32_t)map, a;
    MmPicture p = {.w = map_size(map, 2), .h = map_size(map, 3), .row = 16 * map_size(map, 4)};
    int which = c16(r + 4), picture = c16(r + 2);
    char part[8] = "";
    if (which) SDL_snprintf(part, sizeof part, "_%d", which);
    SDL_snprintf(p.tiles, sizeof p.tiles, "menu/Extra/treasure/%03d%s_ncg.bin", picture, part), SDL_snprintf(p.colors, sizeof p.colors, "menu/Extra/treasure/%03d_ncl.bin", picture);
    mmd_picture(0, &p, x, y, k);
    a = treasures(map, &n);
    for (int i = 0; i < n; i++, a += 8) mmd_art_scaled(MM_MARK + MM_MARK_TREASURE + (int)(mmd.now / 133 % 4), 0, x + (float)c16(a + 4) * k, y + (float)c16(a + 6) * k, k);
    a = ways(map, &n);
    for (int i = 0; i < n; i++, a += 12) if (c16(a)) mmd_art_scaled(MM_MARK + MM_MARK_WAY, 0, x + ((float)c16(a + 4) - 4) * k, y + ((float)c16(a + 6) - 4) * k, k);
    if (!display_both_shown()) room_map(mmd.w - mmd.ox - 20 - CORNER_W, (float)TOP_H + 8, CORNER_W, CORNER_H);
    float hx = x + (hand_px + 4) * k, hy = y + (hand_py + 4) * k;
    if (nearest(NEAR, &a) == 1) {
        const uint32_t *t = treasure_name(a);
        float tw = mmd_text_width(t) + 16, bx = SDL_clamp(hx - tw / 2, 4, mmd.w - tw - 4), by = hy - 34 < (float)TOP_H + 4 ? hy + 18 : hy - 34;
        mmd_panel(bx, by, tw, 22), mmd_text(t, bx + 8, by + 6, 0, MM_WHITE);
    }
    mmd_art(MM_HAND, 0, hx - 15, hy - 4);
    mmd_clip(0, 0, 0, 0);
}
static void atlas_draw(void) {
    if (level == IN_ROOM) room_draw(); /* the bars over it */
    float x = ui_top(page_name(ATLAS));
    if (level != AT_ERAS) {
        x = ui_separator(x), x += mmd_text(era_name(eras.cur), x, BAR_Y, 0, level == IN_ROOM ? mml.dim : MM_WHITE) + 8;
        if (level == IN_ROOM && !one_room(era_of(eras.cur))) mmd_text(place_name(places.cur), ui_separator(x), BAR_Y, 0, MM_WHITE);
    }
    mmd_page(1);
    if (level == IN_ROOM) {
        uint32_t a;
        ui_foot_usual(mm_words(""), nearest(NEAR, &a) != 2);
        return;
    }
    int both = display_both_shown();
    float w = level == AT_ERAS ? buttons_w(&eras) + 4 : list_w(), mx = page_x() + w + 8;
    if (level == AT_ERAS) buttons_draw(&eras);
    else things_draw(&places, &(Things){0, place_seen, place_name, NULL, NULL}, w);
    if (!both) era_map(mx, (float)TOP, page_x() + page_w() - mx, (float)(mmd.touch ? FULL_H : 283));
    ui_foot_usual(X(X_SELECT + (level == AT_ERAS ? 6 : 7)), level == AT_ERAS && !era_open(eras.cur));
}
static void atlas_above(void) {
    int open = era_open(eras.cur);
    above(level == IN_ROOM && !one_room(era_of(eras.cur)) ? place_name(places.cur) : open ? era_name(eras.cur) : unknown(), level == IN_ROOM ? room_map : era_map);
}
static uint32_t atlas_above_key(void) { return (uint32_t)level << 24 | (uint32_t)eras.cur << 20 | (uint32_t)places.cur << 12 | (uint32_t)(level == IN_ROOM ? map : 0); }
const Page atlas_page = {atlas_open, atlas_key, atlas_draw, NULL, atlas_touch, atlas_drag, atlas_above, atlas_above_key};
