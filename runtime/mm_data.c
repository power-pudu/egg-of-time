/* The modern menus' copy of the game's state and texts (mm_data.h).
 *
 * The game's state is at 0x02072088: character c's record of 0x60 bytes at +0x88c + 0x60 c, the bag's 347 pairs of an
 * item and how many at +0xb2c, the techs learned at +0x109f (a byte a character, from its top bit; the dual ones'
 * and the triple ones' after), the gold at +0x1174, the seconds played at +0x117c, the settings at +0x880 (Window Design:
 * the second's low three bits). Who is in each place is asked of the game (0x0202a834). */
#include "mm_data.h"
#include "mm_draw.h"

#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "discord_presence.h"
#include "modern_menu.h"
#include "rt.h"
#include "steam_text.h"
#include "ui_font.h"
#include "ui_text.h"

#define STATE GAME_ADDR(0x02072088u, 0x020720a8u)
#define PLACE GAME_ADDR(0x0202a834u, 0x0202a830u)
#define CAN_SAVE GAME_ADDR(0x0203f3acu, 0x0203f3dcu)
#define PLAY_TIME GAME_ADDR(0x0202c95cu, 0x0202c958u) /* brings the seconds up to now */
#define FLAG GAME_ADDR(0x0202cb6cu, 0x0202cb68u)
#define LAST_FILE (rt_r32(GAME_ADDR(0x020708dcu, 0x020708fcu)) + 0x1f)
#define NAMES GAME_ADDR(0x02073150u, 0x02073170u)     /* 16 bytes each: the names the player gave */
#define FORCED GAME_ADDR(0x0207321du, 0x0207323du)
#define ITEM_BASE GAME_ADDR(0x0205fb2cu, 0x0205fb4cu) /* u16 by kind: its first item's string */
#define SHOP (rt_r32(GAME_ADDR(0x020708dcu, 0x020708fcu)) + 0x20)
#define SHOP_RATE (rt_r32(rt_r32(GAME_ADDR(0x020708d4u, 0x020708f4u))) + 0x1cd) /* u16, 0 the usual prices */
#define SHOP_TABLE GAME_ADDR(0x35f84u, 0x35fe4u) /* in overlay 12: 20 items a shop, u16 each */
#define NAME_CODE GAME_ADDR(0x177u, 0x5e6u)           /* + k: name k in a text */
#define CODE_BREAK GAME_ADDR(0x11u, 0x0au)
#define CODE_NONE GAME_ADDR(0x3eu, 0x63u) /* the item names' icon */

static const char *const FILES[MMT_FILES] = {"menu", "map", "item", "item_mes", "item_sub", "item_mes2", "tech", "tec_mes",
                                             "ex_mon", "ex_monspot", "ex_montec", "start", "ev_title", "zukan", "system", "battle", "monster", "wireless1", "wireless_mon", "wireless_tec",
                                             "extra", "ex_ending", "ex_illust", "ex_item", "ex_itemget", "bgm"};
typedef struct Texts {
    uint8_t *file[MMT_FILES];
    uint32_t size[MMT_FILES];
    int language;
    int steam; /* the player's Steam copy's */
} Texts;

static SDL_Mutex *lock;
static SDL_AtomicInt ready;
static MmData fresh, shown;    /* fresh: written by the game thread, under the lock */
static uint8_t fresh_names[8][16], names[8][16];
static Texts *fresh_texts, *texts; /* the first until the host has taken it */
static int has_fresh, loaded_language = -1;
static char loaded_served[16];
static GfxBlob font_blob;
static GfxFont font = {.height = UI_FONT_H + 3}; /* until it is read: a line of the runtime's own letters (mm_draw.c) */

/* ---- game thread ---- */

int mm_texts_old(void) { return loaded_language >= 0 && strcmp(loaded_served, st_served()); }

static void load_texts(void) {
    int language = (int)rt_language();
    if (language == loaded_language && !strcmp(loaded_served, st_served())) return;
    loaded_language = language;
    SDL_strlcpy(loaded_served, st_served(), sizeof loaded_served);
    Texts *t = calloc(1, sizeof *t);
    if (!t) return;
    t->language = language, t->steam = *loaded_served != 0;
    for (int i = 0; i < MMT_FILES; i++) {
        char path[48];
        SDL_snprintf(path, sizeof path, "msg/big/%s.msg", FILES[i]);
        uint32_t size = 0;
        const uint8_t *b = st_file_bytes(path, &size);
        if (!b || size < 16 || memcmp(b, "\0\0\0\0TEXT", 8) || !(t->file[i] = malloc(size))) continue;
        memcpy(t->file[i], b, size), t->size[i] = size;
    }
    SDL_LockMutex(lock);
    Texts *old = fresh_texts;
    fresh_texts = t;
    SDL_UnlockMutex(lock);
    if (old) {
        for (int i = 0; i < MMT_FILES; i++) free(old->file[i]);
        free(old);
    }
}

static MmCardFile files[3];
struct MmFront mm_front;

/* A file is a copy of the state in pieces (0x0202cca0): the story's count at +0x228, the location at +0x428, the
 * characters' records at +0x45c, the names, places, gold and time at +0xc98. */
void mm_file_read(int i, int state, uint32_t at) {
    MmCardFile *f = &files[i];
    *f = (MmCardFile){.state = state};
    if (state != MM_FILE_GOOD) return;
    uint32_t more = at + 0xc98;
    f->chapter = location_chapter((int)rt_r8(at + 0x228));
    if (!location_strings((int)rt_r16(at + 0x428), &f->era, &f->area)) f->era = f->area = -1;
    f->gold = (int)rt_r32(more + 0xac), f->seconds = (int)rt_r32(more + 0xb4);
    for (uint32_t p = 0; p < 9; p++) {
        int c = (int)rt_r8(more + 0xa0 + p);
        f->place[p] = c < MM_CHARACTERS ? c : -1;
    }
    for (uint32_t c = 0; c < MM_CHARACTERS; c++) {
        uint32_t r = at + 0x45c + 0x60 * c;
        f->ch[c] = (MmChar){.level = rt_r8(r + 0x19), .hp_max = (int)rt_r16(r + 0x8), .hp = (int)rt_r16(r + 0xa), .mp_max = (int)rt_r16(r + 0xc), .mp = (int)rt_r16(r + 0xe)};
    }
    for (uint32_t b = 0; b < 128; b++) f->names[b / 16][b % 16] = (uint8_t)rt_r8(more + b);
}

void mm_font_load(void) {
    if (font.data) return;
    if (!gfx_find("msg/big/msgcmn.fnt")) gfx_list_files();
    const GfxFile *f = gfx_find("msg/big/msgcmn.fnt");
    if (f) font_blob = gfx_open(f), gfx_read_font(&font_blob, &font), mmd_drop();
}
void mm_font_drop(void) {
    if (font.data) gfx_close(&font_blob);
    font = (GfxFont){.height = UI_FONT_H + 3}, mmd_drop();
}

static void prepare(void) {
    if (!lock) {
        mm_font_load();
        lock = SDL_CreateMutex();
    }
    load_texts();
}

static void read_config(MmData *d) {
    for (uint32_t i = 0; i < sizeof d->config; i++) d->config[i] = (uint8_t)rt_r8(STATE + 0x880 + i);
    d->design = d->config[1] & 7, d->language = (int)rt_language();
    d->seconds = (int)rt_r32(STATE + 0x117c), d->location = (int)rt_r16(STATE + 0x18);
    if (!location_strings(d->location, &d->era, &d->area)) d->era = d->area = -1;
}

static void read_names(void) {
    for (uint32_t i = 0; i < sizeof fresh_names; i++) fresh_names[i / 16][i % 16] = (uint8_t)rt_r8(NAMES + i);
}

void mm_refresh(void) {
    prepare();
    SDL_LockMutex(lock);
    if (!has_fresh) fresh = shown;
    read_config(&fresh), read_names(), has_fresh = 1;
    SDL_UnlockMutex(lock);
    SDL_SetAtomicInt(&ready, 1);
}

/* The shop the game goes into. Its table is read from the ROM's file: the game loads overlay 12 only for its own menus. */
static void read_shop(MmData *d) {
    enum { SHOPS = 28 };
    static uint8_t table[SHOPS * MM_STOCK * 2];
    static int have;
    if (!have) {
        uint32_t size = 0;
        uint8_t *code = gfx_overlay(12, &size);
        if (code && size >= SHOP_TABLE + sizeof table) memcpy(table, code + SHOP_TABLE, sizeof table), have = 1;
        SDL_free(code);
    }
    uint32_t shop = rt_r8(SHOP), rate = rt_r8(SHOP_RATE) | (uint32_t)rt_r8(SHOP_RATE + 1) << 8;
    for (uint32_t i = 0; shop < SHOPS && i < MM_STOCK; i++) d->stock[i] = (uint16_t)gfx_le16(table + 2 * (shop * MM_STOCK + i));
    d->rate = rate ? (int)rate : 256;
}

/* Name entry's, in overlay 12: the names (three languages of eight), and its rows of ten letters, each ended by a 0, but for
 * the accents' five, one after the other. */
enum { NAME_ROWS = 27, NAME_ROW = 21, ACCENTS = 100 };
static uint8_t default_names[3 * 8 * 16], letter_rows[NAME_ROWS * NAME_ROW], accents[ACCENTS];
static const uint8_t *find_bytes(const uint8_t *in, uint32_t size, const void *what, uint32_t n, uint32_t whole) {
    for (uint32_t o = 0; in && o + whole <= size; o++) if (!memcmp(in + o, what, n)) return in + o;
    return NULL;
}
int mm_name_read(void) {
    static int have;
    if (have) return 1;
    static const uint8_t crono[18] = {0x83, 0x4e, 0x83, 0x8d, 0x83, 0x6d, [16] = 0x83, 0x7d} /* and Marle's first */,
                         kana[] = {0x82, 0xa0, 0x82, 0xa2, 0x82, 0xa4, 0x82, 0xa6}, first_accents[] = {0x85, 0x02, 0x85, 0x07, 0x85, 0x0b, 0x85, 0x10};
    uint32_t size = 0;
    uint8_t *code = gfx_overlay(12, &size);
    const uint8_t *n = find_bytes(code, size, crono, sizeof crono, sizeof default_names), *r = find_bytes(code, size, kana, sizeof kana, sizeof letter_rows),
                  *a = find_bytes(code, size, first_accents, sizeof first_accents, ACCENTS);
    if (n && r && a) memcpy(default_names, n, sizeof default_names), memcpy(letter_rows, r, sizeof letter_rows), memcpy(accents, a, ACCENTS), have = 1;
    SDL_free(code);
    return have;
}
const uint8_t *mm_name_default(int language, int c) { return default_names + (language * 8 + c) * 16; }
uint16_t mm_name_key(int page, int i) {
    static const uint8_t row[6][5] = {{0, 1, 2, 3, 4}, {5, 6, 7, 8, 9}, {10, 11, 12, 13, 14}, {15, 16, 17, 18, 9}, {19, 20, 21, 22, 23}, {24, 25, 26, 22, 23}};
    if (page == 6 || page == 7) { /* the fourth and fifth, with the marks other languages have */
        if (i == 47 || i == 48) return (uint16_t)(0x8500 + i - 47);
        page -= 2;
    }
    const uint8_t *k = page == 8 ? accents + 2 * i : letter_rows + row[page][i / 10] * NAME_ROW + i % 10 * 2;
    return (uint16_t)(k[0] << 8 | k[1]);
}

/* The Arena's shop sells what monsters are trained with, at the usual shops' rate. */
static void read_arena_shop(MmData *d) {
    for (int i = 0; i < MM_TRAININGS; i++) d->stock[i] = (uint16_t)(MM_TRAINING + i);
    uint32_t rate = rt_r8(SHOP_RATE) | (uint32_t)rt_r8(SHOP_RATE + 1) << 8;
    d->rate = rate ? (int)rate : 256;
}

/* The Arena's monster: its record, and overlay 13's tables of the kinds (24 bytes each: +2 its sprite, +4 its palette, +6 its
 * name, +10 its element), the techs (8 bytes: +2 the name, +4 the element) and the messages by state, from the ROM's file. */
enum { KINDS = 64, TECHS = 124 };
static uint8_t kinds[KINDS * 24], techs[TECHS * 8], messages[(MM_MONSTER_STATES - MM_AWAY) * 2];
static void read_kinds(void) {
    enum { AT = 0x021216e0, KIND_TABLE = 0x02149628 - AT, TECH_TABLE = 0x02148d48 - AT, MESSAGES = 0x02145588 - AT };
    static int have;
    if (have) return;
    uint32_t size = 0;
    uint8_t *code = gfx_overlay(13, &size);
    if (code && size >= KIND_TABLE + sizeof kinds) memcpy(kinds, code + KIND_TABLE, sizeof kinds), memcpy(techs, code + TECH_TABLE, sizeof techs), memcpy(messages, code + MESSAGES, sizeof messages), have = 1;
    SDL_free(code);
}
int mm_monster_name(int kind) { return read_kinds(), (int)gfx_le16(kinds + kind % KINDS * 24 + 6); }
static void read_monster(MmMonster *m) {
    static const uint8_t at[MM_TRAITS] = {0x18, 0x38, 0x20, 0x40, 0x28, 0x48, 0x30, 0x50}; /* as mm_arena.c has them */
    read_kinds();
    const uint32_t r = MM_MONSTER_AT;
    *m = (MmMonster){.state = rt_r8(r + 4), .fresh = mm_front.number == MM_ARENA && mm_front.mode, .kind = rt_r8(r) % KINDS, .element = rt_r8(r + 2)};
    const uint8_t *k = kinds + m->kind * 24;
    m->sprite = (int)gfx_le16(k + 2), m->palette = (int)gfx_le16(k + 4), m->name = (int)gfx_le16(k + 6);
    int back = m->state > MM_AWAY && m->state < MM_MONSTER_STATES;
    if (back || m->state == MM_AWAY) m->message = (int)gfx_le16(messages + 2 * (m->state - MM_AWAY));
    m->item = (int)rt_r16(r + 0x58), m->found = (int)rt_r16(r + 0x60), m->eras = rt_r8(r + 0x5f);
    m->wins_now = (int)rt_r16(r + 8), m->wins = SDL_min((int)rt_r16(r + 6) + m->wins_now, 999);
    m->hp = (int16_t)rt_r16(r + 0x10), m->hp_was = back ? (int16_t)rt_r16(r + 0x12) : -1;
    for (int i = 0; i < MM_TRAITS; i++) m->trait[i] = (int16_t)rt_r16(r + at[i]), m->was[i] = back ? (int16_t)rt_r16(r + at[i] + 2) : -1;
    for (uint32_t i = 0; i < 3; i++) {
        uint32_t t = rt_r8(r + 0x5a + i);
        if (t && t < TECHS) m->tech[i].name = (int)gfx_le16(techs + 8 * t + 2), m->tech[i].element = techs[8 * t + 4];
    }
}

static void read_clear(MmData *d) {
    uint32_t o = (uint32_t)mm_front.level + MM_CLEAR_AT;
    d->clear.state = rt_r8(o + 0x2), d->clear.no = rt_r8(o + 0x6), d->clear.ending = rt_r8(o);
    d->clear.count = (int)rt_r16(STATE + 0x1184), d->clear.error = mm_front.mode;
    d->clear.members = SDL_min((int)rt_r8(o - 4), 3);
    for (uint32_t i = 0; i < 3; i++) d->clear.member[i] = SDL_min((int)rt_r8(o - 3 + i), MM_CHARACTERS - 1);
}

const MmData *mm_snapshot(CPU *cpu) {
    prepare();
    static MmData d;
    d = (MmData){0};
    rt_call_game(cpu, PLAY_TIME, STATE, 0, 0);
    d.can_save = mm_front.number < MM_LOAD && rt_call_game(cpu, CAN_SAVE, 0, 0, 0) != 0;
    for (int c = 0; c < MM_CHARACTERS; c++) {
        uint32_t r = STATE + 0x88c + 0x60u * (uint32_t)c;
        MmChar *m = &d.ch[c];
        m->hp_max = (int)rt_r16(r + 0x8), m->hp = (int)rt_r16(r + 0xa), m->mp_max = (int)rt_r16(r + 0xc), m->mp = (int)rt_r16(r + 0xe);
        m->level = rt_r8(r + 0x19), m->exp = (int)rt_r32(r + 0x1c), m->exp_next = (int)rt_r16(r + 0x3a), m->tp_next = (int)rt_r16(r + 0x3c);
        for (int k = 0; k < 4; k++) m->gear[k] = (uint16_t)rt_r16(r + 0x32 + 2u * (uint32_t)k);
        static const uint8_t at[MM_STATS] = {0x4b, 0x4c, 0x4a, 0x44, 0x47, 0x45, 0x46, 0x48, 0x49};
        static const uint8_t base[MM_STATS] = {0, 0, 0x18, 0x12, 0x15, 0x13, 0x14, 0x16, 0x17};
        for (int s = 0; s < MM_STATS; s++) m->stat[s] = rt_r8(r + at[s]), m->base[s] = base[s] ? rt_r8(r + base[s]) : 0;
    }
    for (int i = 0; i < 9; i++) {
        uint32_t c = rt_call_game(cpu, PLACE, STATE, (uint32_t)i, 0) & 0xff;
        d.place[i] = c < MM_CHARACTERS ? (int)c : -1;
        d.members += c < MM_CHARACTERS;
        d.fixed[i] = i < 3 && c < MM_CHARACTERS && rt_call_game(cpu, FLAG, STATE, 0xeff - c, 0) != 0; /* as 0x02141ccc */
    }
    for (int i = 0; i < MM_BAG; i++) {
        uint32_t e = STATE + 0xb2c + 4u * (uint32_t)i;
        d.bag[i].item = (uint16_t)rt_r16(e), d.bag[i].count = rt_r8(e + 2);
    }
    d.gold = (int)rt_r32(STATE + 0x1174);
    d.number = mm_front.number, d.mode = mm_front.mode, d.level = mm_front.level, d.again = mm_front.again, d.forced = !rt_r8(FORCED);
    for (uint32_t i = 0; i < sizeof d.techs; i++) d.techs[i] = (uint8_t)rt_r8(STATE + 0x109f + i);
    for (uint32_t i = 0; i < sizeof d.seen; i++) d.seen[i] = (uint8_t)rt_r8(STATE + 0x24d3 + i);
    for (uint32_t i = 0; i < sizeof d.found; i++) d.found[i] = (uint8_t)rt_r8(STATE + 0x2486 + i);
    d.met = (uint8_t)rt_r8(STATE + 0x1171), d.rate = 256;
    if (d.number == MM_SHOP) read_shop(&d);
    if (d.number == MM_ARENA_SHOP) read_arena_shop(&d);
    if (d.number == MM_ARENA || d.number == MM_ARENA_SHOP) read_monster(&d.monster);
    if (d.number == MM_CLEAR) read_clear(&d);
    read_config(&d);
    memcpy(d.file, files, sizeof files), d.last_file = (int)rt_r8(LAST_FILE);
    SDL_LockMutex(lock);
    fresh = d, has_fresh = 1;
    read_names();
    SDL_UnlockMutex(lock);
    SDL_SetAtomicInt(&ready, 1);
    return &d;
}

/* ---- host thread ---- */

const MmData *mm_data(void) {
    if (!lock) return &shown;
    SDL_LockMutex(lock);
    if (has_fresh) shown = fresh, memcpy(names, fresh_names, sizeof names), has_fresh = 0;
    Texts *old = fresh_texts ? texts : NULL;
    if (fresh_texts) mmd_drop(), texts = fresh_texts, fresh_texts = NULL; /* another language's letters come with them */
    SDL_UnlockMutex(lock);
    if (old) {
        for (int i = 0; i < MMT_FILES; i++) free(old->file[i]);
        free(old);
    }
    return &shown;
}

int mm_ready(void) { return SDL_GetAtomicInt(&ready); }
const GfxFont *mm_font(void) { return &font; }

/* The buffers mm_text and mm_words hand out in turn. */
static unsigned next_buffer;
static uint32_t *buffer(void) {
    static uint32_t ring[8][MMT_CAP + 1];
    return ring[next_buffer++ & 7];
}

static uint32_t letter_of(uint32_t c) {
    if (font.data && c < 128) {
        uint32_t g = gfx_le16(font.data + 12 + 2 * c);
        if (g < (uint32_t)font.count) return g;
    }
    /* the USA and European font's French letters */
    static const struct { uint16_t c, g; } more[] = {{0xe9, 25}, {0xe8, 59}, {0xea, 64}, {0xe2, 74}, {0xf4, 79}, {0xc2, 95}, {0xb0, 103}};
    for (size_t i = 0; font.data && !RT_JAPAN && i < SDL_arraysize(more); i++) if (more[i].c == c) return more[i].g;
    return MMT_CHAR + c;
}

const uint32_t *mm_words(const char *s) {
    uint32_t *t = buffer();
    int n = 0;
    for (uint32_t c; n < MMT_CAP && (c = SDL_StepUTF8(&s, NULL)) != 0;) t[n++] = c == '\n' ? MMT_BREAK : letter_of(c);
    t[n] = MMT_END;
    return t;
}

uint32_t mm_letter(uint32_t c) { return letter_of(c); }

/* The name the player gave character k: Shift-JIS. Its letters are in system.msg, a string for each kind, as the game's
 * text drawer reads them (main 0x02039e78): the 0x8500 ones are the French letters. */
#define NAME_SYMBOLS GAME_ADDR(0x02056354u, 0x02056384u) /* u16 each, 0xffff after the last */
static int codes_of(const uint8_t *s, uint32_t *t, int cap) {
    static const struct { uint16_t first, count; } kinds[] = {{0x824f, 10}, {0x8260, 26}, {0x8281, 26}, {0x829f, 83}, {0x8340, 87}, {0, 0}, {0x8500, 49}};
    int n = 0;
    for (int i = 0; i < 16 && s[i] && n < cap;) {
        uint32_t c = s[i++];
        if (c < 0x80 || i == 16) { t[n++] = letter_of(c < 0x80 ? c : '?'); continue; }
        c = c << 8 | s[i++];
        if (c == 0x8140) { t[n++] = letter_of(' '); continue; }
        uint32_t kind = 0, at;
        while (kind < SDL_arraysize(kinds) && c - kinds[kind].first >= kinds[kind].count) kind++;
        if (kind < SDL_arraysize(kinds)) at = c - kinds[kind].first;
        else for (kind = 5, at = 0; rt_r16(NAME_SYMBOLS + 2 * at) != c; at++) if (rt_r16(NAME_SYMBOLS + 2 * at) == 0xffff) { at = 2; break; } /* "?", as there */
        const uint32_t *row = mm_text(MMT_SYSTEM, (int)kind);
        uint32_t k = 0;
        while (k < at && row[k] != MMT_END) k++;
        t[n++] = row[k] != MMT_END ? row[k] : letter_of('?');
        next_buffer--; /* the row's again: a text with two names would come back round to its own */
    }
    return n;
}

static int name_codes(int k, uint32_t *t, int cap) { return codes_of(names[k], t, cap); }

const uint32_t *mm_text(int file, int s) {
    static const uint32_t none[] = {MMT_END};
    if (!texts || !texts->file[file]) return none;
    const uint8_t *m = texts->file[file];
    uint32_t size = texts->size[file], slots = m[8], strings = m[9] | (uint32_t)m[10] << 8 | (uint32_t)m[11] << 16;
    if (s < 0 || (uint32_t)s >= strings || !slots || 16 + 4ull * slots * strings > size) return none;
    uint32_t slot = slots < 4 ? slots > 1 && texts->language == LANGUAGE_ID_ENGLISH : texts->language == LANGUAGE_ID_FRENCH ? 3 : 1;
    uint32_t i = (uint32_t)s * slots + slot, a = gfx_le32(m + 16 + 4 * i), b = i + 1 < slots * strings ? gfx_le32(m + 20 + 4 * i) : size;
    if (a > b || b > size) return none;
    uint32_t *t = buffer();
    int n = 0;
    for (uint32_t p = a; p < b && n < MMT_CAP;) { /* UTF-8 over the font's glyph numbers; the last byte ends it */
        uint32_t c = m[p];
        if (c < 0x80 || c >= 0xF0) p++;
        else if (c < 0xE0 && p + 1 < b) c = (c & 0x1F) << 6 | (m[p + 1] & 0x3F), p += 2;
        else if (p + 2 < b) c = (c & 0x0F) << 12 | (uint32_t)(m[p + 1] & 0x3F) << 6 | (m[p + 2] & 0x3F), p += 3;
        else p++;
        if (p >= b) break;
        if (c == CODE_NONE) continue;
        if (c == CODE_BREAK) t[n++] = MMT_BREAK;
        else if (c >= NAME_CODE && c < NAME_CODE + 8) n += name_codes((int)(c - NAME_CODE), t + n, MMT_CAP - n);
        else if (c >= 0xE000 && c <= 0xEFFF) t[n++] = MMT_CHAR + (c - 0xE000); /* a letter past the font's (gfx_font.h) */
        else if (c >= 0x1000) t[n++] = MMT_CHAR + c;
        else t[n++] = c < (uint32_t)font.count ? c : MMT_CODE + c;
    }
    t[n] = MMT_END;
    return t;
}

const uint32_t *mm_name_letter(uint16_t c) {
    const uint8_t s[16] = {(uint8_t)(c >> 8), (uint8_t)c};
    uint32_t *t = buffer();
    t[codes_of(s, t, MMT_CAP)] = MMT_END;
    return t;
}
const uint8_t *mm_name_given(int c) { return names[c]; }

const uint32_t *mm_char_name(int c) {
    uint32_t *t = buffer();
    t[name_codes(c, t, MMT_CAP)] = MMT_END;
    return t;
}

const uint32_t *mm_file_name(int file, int c) {
    uint32_t *t = buffer();
    t[codes_of(shown.file[file].names[c], t, MMT_CAP)] = MMT_END;
    return t;
}

/* What a Steam copy has not (its menus are others): English there, or "Dummy". */
const uint32_t *mm_menu_text(int s) {
    static const struct { uint8_t s; const char *en; } lacks[] = {
        {34, "Bestiary"}, {85, "Game Mode"}, {90, "Status Bars"}, {91, "Battle Gauges"}, {93, "Window Design"}, {94, "Movies"},
        {95, "Shortcut Assignments"}, {103, "Accept"}, {104, "Cancel/Toggle Run"}, {105, "Main Menu"}, {106, "Warp"}, {116, "System"},
        {144, "Change character equipment."}, {145, "View or use items."}, {146, "View or use known techs."}, {147, "Adjust game settings."},
        {148, "Change party members."}, {152, "View enemy data."}, {153, "Toggle screen layout mode."}, {157, "Set cursor memory level."},
        {158, "Toggle display of status bars."}, {159, "Set battle gauge display."}, {160, "Toggle display of help messages."},
        {161, "Modify button assignments."}, {162, "Toggle default movement type."}, {163, "Modify layout of shortcut icons."},
        {165, "Toggle movie playback."}, {166, "Set window type."},
    };
    static const char *const latin[] = {"LV", "HP", "MP", NULL, NULL, "TIME", "G"}; /* full-width in the Japanese game */
    if (RT_JAPAN && s < 7 && latin[s]) return mm_words(latin[s]);
    if (RT_JAPAN && (s == 55 || s == 56)) return mm_words(s == 55 ? "EXP" : "Next");
    for (size_t i = 0; texts && texts->steam && i < SDL_arraysize(lacks) && lacks[i].s <= s; i++) if (lacks[i].s == s) return mm_words(ui_text(lacks[i].en));
    return mm_text(MMT_MENU, s);
}

int mm_item_string(int item) { return (int)rt_r16(ITEM_BASE + 2u * (uint32_t)MM_KIND(item)) + (item & 0xfff); }
const uint32_t *mm_item_name(int item) { return mm_text(MMT_ITEM, mm_item_string(item)); }
const uint32_t *mm_item_line(int item) { return mm_text(MM_KIND(item) == MM_KEY_ITEM ? MMT_ITEM_MES2 : MMT_ITEM_MES, mm_item_string(item)); }

static int starred(const uint32_t *name) {
    enum { CURE = 12 }; /* magic in every language: its first letter is the star */
    uint32_t star = mm_text(MMT_TECH, CURE)[0];
    return star != MMT_END && name[0] == star;
}
const uint32_t *mm_tech_plain(int id) {
    const uint32_t *name = mm_text(MMT_TECH, id);
    return name + starred(name);
}
const uint32_t *mm_tech_name(int id) {
    const uint32_t *name = mm_text(MMT_TECH, id);
    if (!starred(name)) return name;
    uint32_t *t = buffer();
    int n = 0;
    t[n++] = *name++, t[n++] = letter_of(' ');
    while (*name != MMT_END && n < MMT_CAP) t[n++] = *name++;
    t[n] = MMT_END;
    return t;
}

const uint32_t *mm_item_effect(int item) { return mm_text(MMT_ITEM_SUB, mm_item_string(item)); }

const uint32_t *mm_letters(const uint32_t *t) {
    uint32_t *out = buffer(), space = letter_of(' ');
    int n = 0;
    for (; *t != MMT_END; t++) if (*t < MMT_CODE) out[n++] = *t == MMT_BREAK ? space : *t;
    out[n] = MMT_END;
    return out;
}

const uint32_t *mm_after_colon(const uint32_t *t) {
    /* the Japanese game's is a slash, and a wide space after it */
    uint32_t colon = letter_of(':'), wide = RT_JAPAN ? 0x79u : letter_of(0xff1a), space = letter_of(' ');
    for (const uint32_t *p = t; *p != MMT_END; p++) {
        if (*p != colon && *p != wide) continue;
        for (p++; *p == space; p++) {}
        return *p == MMT_END ? t : p;
    }
    return t;
}
