/* Discord shows what the player is doing in the game (issue #133): the area and its era, exploring or in battle, the
 * party, and the play time, through the Discord app's local RPC pipe (discord-ipc-0..9: a named pipe on Windows, a
 * Unix socket elsewhere), as the Discord application "Egg of Time (Chrono Trigger DS)". Nothing is sent while
 * Discord is not running; it is looked for again every few seconds.
 *
 * Names are the game's own, read from the ROM once: the per-location table in overlay 12 (USA file offset 0x374B8,
 * found by its first bytes: 0x29D locations x u8 era, a string of msg/big/menu.msg, and u8 area, of msg/big/map.msg;
 * 0xFF none), the strings in the language the game runs in. A string is UTF-8 over glyph numbers of
 * msg/big/msgcmn.fnt; the font's ASCII table names most, the rest (French accents, Japanese kana and kanji) are
 * listed below, read off the fonts (tools/location_names.py, docs/location-names.md). With a Steam language served
 * (steam_text.c) they come from the Steam copy's own text instead: map.txt's line n is map.msg's string n, and the
 * eras are menu.txt's lines 42-47 (menu.msg's strings 0x27-0x2C); player.txt's lines 0-7 are the default names.
 *
 * The game thread reads the location, battle, party and play time each frame and posts a line when they change; a
 * thread of its own talks to Discord (its pipe may block), at most once every few seconds. */
#include "discord_presence.h"

#include <string.h>

#include <SDL3/SDL.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h> /* before rt.h, whose macros name Windows' fields */
static unsigned process_id(void) { return (unsigned)GetCurrentProcessId(); }
#else
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
static unsigned process_id(void) { return (unsigned)getpid(); }
#endif

#include "blz.h"
#include "dispatch.h"
#include "display.h"
#include "gfx_rom.h"
#include "rt.h"
#include "steam_text.h"
#include "ui_text.h"

#define APP_ID "1584034134676742318"
#define LOCATION GAME_ADDR(0x020720a0u, 0x020720c0u) /* u16: the location id */
#define PARTY_LIVE GAME_ADDR(0x020728fcu, 0x0207291cu) /* u32: pointer to the live party (3 x u8), changed at once */
#define PARTY GAME_ADDR(0x020731f0u, 0x02073210u)    /* 3 x u8: the party's characters, 0xff none (save +0xd38): as of the last save */

int game_party(int slot) {
    uint32_t live = rt_r32(PARTY_LIVE), at = live >= 0x02000000u && live < 0x02400000u ? live : PARTY;
    uint8_t c = rt_r8(at + (uint32_t)slot);
    return c == 0xff ? -1 : c;
}
#define NAMES GAME_ADDR(0x02073150u, 0x02073170u)    /* 16 bytes each: the names the player gave (save +0xc98) */
#define PLAY_TIME GAME_ADDR(0x02073204u, 0x02073224u) /* u32: seconds played (save +0xd4c) */
#define LOCATIONS 0x29D
#define NAME_CODE_USA 0x177 /* + k: name k the player gave, in a text (Crono 0 .. Magus 6, Epoch 7) */
#define NAME_CODE_JP 0x5E6
#define ERA_VORTEX 0x2C   /* empty in menu.msg's French slot: map.msg has it */
#define ERA_VORTEX_MAP 106
#define ERA_FIRST 0x27      /* Prehistory: menu.msg's eras are 0x27-0x2C */
#define STEAM_ERA_LINE 42   /* its line in the Steam copy's menu.txt */
#define SEND_GAP_MS 5000  /* Discord takes a few updates a minute */
#define RETRY_MS 10000    /* looking for Discord again */
#define LINE 128

static const uint8_t TABLE_START[] = {0xff, 0x5d, 0x2a, 0x00, 0x2a, 0x00, 0x2a, 0x01, 0x2a, 0x01}; /* locations 0-4 */
static const uint8_t CHAPTERS_START[] = {0, 12, 16, 39, 45, 51, 60}; /* the count of the story each chapter starts at */
enum { CHAPTERS = 26 };
static const uint16_t fr_codes[] = {25, 59, 64, 74, 79, 95, 103};
static const char *const fr_chars[] = {"é", "è", "ê", "â", "ô", "Â", "°"};
static const uint16_t ja_codes[] = {21, 24, 30, 32, 36, 40, 42, 45, 46, 51, 53, 54, 58, 59, 63, 64, 66, 71, 77, 79, 80, 82, 83, 85, 87, 89, 90, 91, 94, 101, 105, 108, 109, 111, 113, 114, 117, 118, 123, 125, 126, 129, 130, 131, 132, 133, 134, 135, 136, 140, 143, 146, 147, 148, 151, 152, 153, 158, 159, 160, 162, 163, 168, 169, 170, 175, 177, 179, 182, 183, 188, 192, 201, 204, 206, 207, 212, 213, 215, 216, 219, 222, 224, 225, 227, 229, 230, 231, 232, 234, 237, 238, 239, 241, 248, 251, 252, 253, 262, 265, 266, 267, 268, 272, 274, 278, 279, 284, 288, 292, 300, 302, 304, 307, 309, 313, 316, 322, 324, 325, 329, 332, 333, 335, 343, 345, 348, 351, 353, 355, 360, 362, 376, 377, 378, 379, 380, 381, 382, 387, 393, 394, 400, 404, 405, 407, 408, 411, 415, 416, 418, 422, 427, 435, 438, 442, 447, 448, 457, 466, 469, 470, 478, 496, 510, 522, 525, 545, 549, 571, 579, 596, 627, 633, 634, 646, 656, 658, 684, 690, 705, 740, 745, 772, 790, 898, 903, 950, 1014, 1028, 1156, 1157};
static const char ja_chars[] = "のいーなたてかしにンがこれらまスも？ッおルトイラよりきさアけえシドリマクみやガジデレ人プサムロカテネィナオ魔バ大メ１フエボ時来者ハグノョャュ中城チパ技ビブ場ツ神村２代屋ゴへ黒ほ世山火竜げゲケ殿ゆ所下３思夢ポ最地元死ェ天年水家道底光原森恐ヘ修現空海広未次町始不号無跡ぽ自虹６器層闘化古窟里北民刑鳥橋廃墟名工果小巨太残洞々務議ゼ暗院砂陽闇西宮巣漠裏岩究活平万氷塔研緑岬視監遺湿樹細滝雪渓谷"; /* 3 bytes each */
static const char *const default_names[2][8] = {{"Crono", "Marle", "Lucca", "Robo", "Frog", "Ayla", "Magus", "Epoch"},
                                                 {"クロノ", "マール", "ルッカ", "ロボ", "カエル", "エイラ", "魔王", "シルバード"}};

typedef struct Text { const uint8_t *b; uint32_t size, strings; int slots; } Text;

static struct {
    int tried, ok, slot, japan;
    uint8_t table[2 * LOCATIONS];
    Text menu, map;
    const uint8_t *font; /* its ASCII table at +12 */
    uint32_t font_count;
    uint8_t chapters[CHAPTERS];
} names;

static SDL_Mutex *lock;
static SDL_Condition *wake;
static char posted[2][LINE];      /* details, state: the latest from the game thread */
static int64_t posted_start;      /* the play's start, Unix seconds */
static int posted_on, posted_new; /* lock held */
static int game_on = -1;          /* game thread: the setting as last seen */
static uint32_t last_key, last_time;

static uint32_t le32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static const uint8_t *rom_file(const char *path, uint32_t *size) {
    const GfxFile *f = gfx_find(path);
    if (!f || (uint64_t)f->offset + f->size > rt_rom.size) return NULL;
    *size = f->size;
    return rt_rom.data + f->offset;
}

static int open_text(Text *t, const char *path) {
    t->b = rom_file(path, &t->size);
    if (!t->b || t->size < 16 || memcmp(t->b, "\0\0\0\0TEXT", 8)) return 0;
    t->slots = t->b[8], t->strings = t->b[9] | t->b[10] << 8 | (uint32_t)t->b[11] << 16;
    return t->slots && 16 + 4ull * (uint64_t)t->slots * t->strings <= t->size;
}

/* Overlay 12's per-location table, from the ROM. */
static int read_table(void) {
    const uint8_t *rom = rt_rom.data;
    uint32_t ovt = le32(rom + 0x50), ovt_size = le32(rom + 0x54), fat = le32(rom + 0x48), e = ovt + 32 * 12;
    if (ovt_size < 32 * 13 || (uint64_t)e + 32 > rt_rom.size) return 0;
    uint32_t file = le32(rom + e + 24), packed = le32(rom + e + 28);
    if ((uint64_t)fat + 8ull * file + 8 > rt_rom.size) return 0;
    uint32_t start = le32(rom + fat + 8 * file), end = le32(rom + fat + 8 * file + 4), size = end - start;
    if (end < start || end > rt_rom.size) return 0;
    uint8_t *ov = packed >> 24 & 1 ? blz_decompress(rom + start, size, &size) : NULL;
    const uint8_t *code = ov ? ov : packed >> 24 & 1 ? NULL : rom + start;
    int ok = 0;
    for (uint32_t o = 0; code && !ok && o + sizeof names.table <= size; o += 2)
        if (!memcmp(code + o, TABLE_START, sizeof TABLE_START)) memcpy(names.table, code + o, sizeof names.table), ok = 1;
    for (uint32_t o = 0; code && o + sizeof names.chapters <= size; o++)
        if (!memcmp(code + o, CHAPTERS_START, sizeof CHAPTERS_START)) { memcpy(names.chapters, code + o, sizeof names.chapters); break; }
    SDL_free(ov);
    return ok;
}

static void load_names(void) {
    names.tried = 1;
    if (!gfx_find("msg/big/map.msg")) gfx_list_files();
    uint32_t font_size;
    names.font = rom_file("msg/big/msgcmn.fnt", &font_size);
    if (!names.font || font_size < 12 + 256 || memcmp(names.font, "\0\0\0\0FONT", 8)) return;
    names.font_count = names.font[10] | names.font[11] << 8;
    if (!open_text(&names.menu, "msg/big/menu.msg") || !open_text(&names.map, "msg/big/map.msg") || !read_table()) return;
    names.japan = names.map.slots < 4;
    names.ok = 1;
}

int location_chapter(int story) {
    if (!names.tried) load_names();
    int i = CHAPTERS - 1;
    while (i > 0 && names.chapters[i] > story) i--; /* as 0x0214b0c8 */
    return i;
}

int location_strings(int location, int *era, int *area) {
    if (!names.tried) load_names();
    if (!names.ok || location < 0 || location >= LOCATIONS) return 0;
    int e = names.table[2 * location], a = names.table[2 * location + 1];
    *era = e == 0xff ? -1 : e, *area = a == 0xff ? -1 : a;
    return 1;
}

/* Appends s to out (cap bytes, NUL-terminated). */
static void put(char *out, size_t cap, const char *s) {
    size_t n = strlen(out);
    if (n + 1 < cap) SDL_strlcpy(out + n, s, cap - n);
}

/* The name the player gave character k, as UTF-8: its ASCII and full-width Latin letters; else the default name. */
static void player_name(int k, char *out, size_t cap) {
    char s[24] = "";
    int n = 0, plain = 1;
    for (uint32_t a = NAMES + 16u * (uint32_t)k, end = a + 16; a < end && n + 1 < (int)sizeof s;) {
        int c = rt_r8(a++);
        if (!c) break;
        if (c >= 0x80) {
            int w = c << 8 | rt_r8(a++);
            c = w == 0x8140                  ? ' '
                : w >= 0x824F && w <= 0x8258 ? '0' + (w - 0x824F)
                : w >= 0x8260 && w <= 0x8279 ? 'A' + (w - 0x8260)
                : w >= 0x8281 && w <= 0x829A ? 'a' + (w - 0x8281)
                                             : -1;
        }
        if (c < 0x20 || c > 0x7e) plain = 0;
        else s[n++] = (char)c;
    }
    s[n] = 0;
    char steam[48];
    put(out, cap, plain && n ? s : st_line("player", k & 7, steam, sizeof steam) && steam[0] ? steam : default_names[names.japan][k & 7]);
}

/* Line `line` of the Steam text file `base` in the language served, as UTF-8 into out: <NAME_xxx> the name the player
 * gave that character, a line break a space (one), other tags left out. */
static void steam_string(const char *base, int line, char *out, size_t cap) {
    static const char tag_names[8][4] = {"CRO", "MAR", "LUC", "ROB", "FRO", "AYL", "MAG", "EPO"};
    char in[LINE];
    out[0] = 0;
    if (!st_line(base, line, in, sizeof in)) return;
    for (const char *p = in; *p;) {
        const char *close = *p == '<' ? strchr(p, '>') : NULL;
        if (close) {
            for (int k = 0; k < 8; k++)
                if (close - p == 10 && !strncmp(p + 1, "NAME_", 5) && !strncmp(p + 6, tag_names[k], 3)) player_name(k, out, cap);
            p = close + 1;
            continue;
        }
        size_t n = strlen(out);
        char one[2] = {*p == '\\' ? ' ' : *p, 0};
        if (*p != '\\' || (n && out[n - 1] != ' ' && p[1] != ' ')) put(out, cap, one); /* one space at a break */
        p++;
    }
}

/* String s of t, in the game's language, as UTF-8 into out. */
static void text_string(const Text *t, int s, char *out, size_t cap) {
    out[0] = 0;
    if (s < 0 || (uint32_t)s >= t->strings) return;
    uint32_t i = (uint32_t)(s * t->slots + names.slot), total = (uint32_t)t->slots * t->strings;
    uint32_t a = le32(t->b + 16 + 4 * i), b = i + 1 < total ? le32(t->b + 20 + 4 * i) : t->size;
    if (a > b || b > t->size) return;
    int name_code = names.japan ? NAME_CODE_JP : NAME_CODE_USA;
    for (uint32_t p = a; p < b;) {
        const uint8_t *m = t->b;
        uint32_t c = m[p];
        if (c < 0x80 || c >= 0xF0) p++;
        else if (c < 0xE0 && p + 1 < b) c = (c & 0x1F) << 6 | (m[p + 1] & 0x3F), p += 2;
        else if (p + 2 < b) c = (c & 0x0F) << 12 | (uint32_t)(m[p + 1] & 0x3F) << 6 | (m[p + 2] & 0x3F), p += 3;
        else p++;
        if (p >= b) break; /* the end code */
        if ((int)c >= name_code && (int)c < name_code + 8) {
            player_name((int)c - name_code, out, cap);
            continue;
        }
        char one[4] = "";
        for (int a2 = 0x20; a2 < 0x7f && !one[0]; a2++)
            if ((names.font[12 + 2 * a2] | names.font[13 + 2 * a2] << 8) == (int)c) one[0] = (char)a2;
        if (!one[0] && names.japan) {
            for (size_t k = 0; k < SDL_arraysize(ja_codes); k++)
                if (ja_codes[k] == c) SDL_memcpy(one, ja_chars + 3 * k, 3);
        } else if (!one[0]) {
            for (size_t k = 0; k < SDL_arraysize(fr_codes); k++)
                if (fr_codes[k] == c) SDL_strlcpy(one, fr_chars[k], sizeof one);
        }
        put(out, cap, one); /* a glyph not named: left out */
    }
}

/* Exploring, in battle, the title screen: in the Steam language served, else the game's. */
static const char *word(int which) {
    static const struct { const char *lang, *w[3]; } words[] = {
        {"en", {"Exploring", "In battle", "Title screen"}},
        {"fr", {"Exploration", "En combat", "Écran titre"}},
        {"ja", {"探索中", "戦闘中", "タイトル画面"}},
        {"de", {"Erkundung", "Im Kampf", "Titelbildschirm"}},
        {"es", {"Explorando", "En combate", "Pantalla de título"}},
        {"it", {"Esplorazione", "In battaglia", "Schermata del titolo"}},
        {"ko", {"탐험 중", "전투 중", "타이틀 화면"}},
        {"zh-Hans", {"探索中", "战斗中", "标题画面"}},
        {"zh-Hant", {"探索中", "戰鬥中", "標題畫面"}},
    };
    const char *lang = st_served()[0] ? st_served() : names.japan ? "ja" : names.slot == 3 ? "fr" : "en";
    for (size_t i = 0; i < SDL_arraysize(words); i++)
        if (!strcmp(words[i].lang, lang)) return words[i].w[which];
    return words[0].w[which];
}

/* ---- Discord's pipe (the worker thread) ---- */

#ifdef _WIN32
static HANDLE pipe_h = INVALID_HANDLE_VALUE;
static int pipe_open(void) {
    for (int i = 0; i < 10 && pipe_h == INVALID_HANDLE_VALUE; i++) {
        char path[32];
        SDL_snprintf(path, sizeof path, "\\\\.\\pipe\\discord-ipc-%d", i);
        pipe_h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    }
    return pipe_h != INVALID_HANDLE_VALUE;
}
static void pipe_close(void) {
    if (pipe_h != INVALID_HANDLE_VALUE) CloseHandle(pipe_h);
    pipe_h = INVALID_HANDLE_VALUE;
}
static int pipe_write(const void *b, uint32_t n) {
    DWORD w;
    return WriteFile(pipe_h, b, n, &w, NULL) && w == n;
}
/* Reads what Discord answered, without waiting; 0 when the pipe is gone. */
static int pipe_drain(void) {
    DWORD avail;
    char buf[1024];
    while (PeekNamedPipe(pipe_h, NULL, 0, NULL, &avail, NULL)) {
        if (!avail) return 1;
        DWORD r;
        if (!ReadFile(pipe_h, buf, avail < sizeof buf ? avail : sizeof buf, &r, NULL)) return 0;
    }
    return 0;
}
#else
static int sock = -1;
static int pipe_open(void) {
    static const char *const dirs[] = {"XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP"};
    static const char *const subs[] = {"", "app/com.discordapp.Discord/", "snap.discord/", ".flatpak/dev.vencord.Vesktop/xdg-run/"};
    for (int d = 0; d <= (int)SDL_arraysize(dirs) && sock < 0; d++) {
        const char *dir = d < (int)SDL_arraysize(dirs) ? SDL_getenv(dirs[d]) : "/tmp";
        for (int s = 0; dir && s < (int)SDL_arraysize(subs) && sock < 0; s++)
            for (int i = 0; i < 10 && sock < 0; i++) {
                struct sockaddr_un a = {.sun_family = AF_UNIX};
                SDL_snprintf(a.sun_path, sizeof a.sun_path, "%s/%sdiscord-ipc-%d", dir, subs[s], i);
                int fd = socket(AF_UNIX, SOCK_STREAM, 0);
                if (fd < 0) return 0;
                if (connect(fd, (struct sockaddr *)&a, sizeof a) == 0) sock = fd;
                else close(fd);
            }
    }
    return sock >= 0;
}
static void pipe_close(void) {
    if (sock >= 0) close(sock);
    sock = -1;
}
static int pipe_write(const void *b, uint32_t n) {
#ifdef MSG_NOSIGNAL
    return send(sock, b, n, MSG_NOSIGNAL) == (ssize_t)n;
#else
    return send(sock, b, n, 0) == (ssize_t)n;
#endif
}
static int pipe_drain(void) {
    char buf[1024];
    for (;;) {
        ssize_t r = recv(sock, buf, sizeof buf, MSG_DONTWAIT);
        if (r > 0) continue;
        return r < 0; /* 0: closed; -1: nothing more (EAGAIN) */
    }
}
#endif

static int frame_send(uint32_t op, const char *json) {
    uint32_t n = (uint32_t)strlen(json);
    uint8_t head[8] = {(uint8_t)op, (uint8_t)(op >> 8), (uint8_t)(op >> 16), (uint8_t)(op >> 24),
                       (uint8_t)n, (uint8_t)(n >> 8), (uint8_t)(n >> 16), (uint8_t)(n >> 24)};
    return pipe_write(head, 8) && pipe_write(json, n);
}

/* s as a JSON string's contents. */
static void json_escape(const char *s, char *out, size_t cap) {
    size_t n = 0;
    for (; *s && n + 3 < cap; s++) {
        if (*s == '"' || *s == '\\') out[n++] = '\\';
        if ((uint8_t)*s >= 0x20) out[n++] = *s;
    }
    out[n] = 0;
}

static int SDLCALL worker(void *unused) {
    (void)unused;
    int connected = 0, nonce = 0;
    uint64_t next_try = 0;
    for (;;) {
        char details[LINE], state[LINE];
        int64_t start;
        int on;
        SDL_LockMutex(lock);
        while (!posted_new) SDL_WaitConditionTimeout(wake, lock, 2000);
        posted_new = 0;
        on = posted_on, start = posted_start;
        SDL_strlcpy(details, posted[0], sizeof details), SDL_strlcpy(state, posted[1], sizeof state);
        SDL_UnlockMutex(lock);

        if (connected && !pipe_drain()) pipe_close(), connected = 0;
        if (!connected && on && SDL_GetTicks() >= next_try) {
            next_try = SDL_GetTicks() + RETRY_MS;
            connected = pipe_open() && frame_send(0, "{\"v\":1,\"client_id\":\"" APP_ID "\"}");
            if (!connected) pipe_close();
            else SDL_Log("Discord: connected");
        }
        if (connected) {
            char d[LINE * 2], s[LINE * 2], json[1024];
            json_escape(details, d, sizeof d), s[0] = 0;
            if (state[0]) { /* Discord refuses the whole activity for an empty state, so leave it out */
                char e[LINE * 2];
                json_escape(state, e, sizeof e);
                SDL_snprintf(s, sizeof s, ",\"state\":\"%s\"", e);
            }
            if (on)
                SDL_snprintf(json, sizeof json,
                             "{\"cmd\":\"SET_ACTIVITY\",\"nonce\":\"%d\",\"args\":{\"pid\":%u,\"activity\":{"
                             "\"details\":\"%s\"%s,\"timestamps\":{\"start\":%lld},"
                             "\"assets\":{\"large_image\":\"banner\",\"small_image\":\"eotlogo\"}}}}", /* the app's art assets */
                             ++nonce, process_id(), d, s, (long long)start);
            else
                SDL_snprintf(json, sizeof json, "{\"cmd\":\"SET_ACTIVITY\",\"nonce\":\"%d\",\"args\":{\"pid\":%u}}",
                             ++nonce, process_id());
            if (!frame_send(1, json)) pipe_close(), connected = 0;
            else SDL_Log("Discord: %s | %s", on ? details : "(cleared)", state);
            if (!on && connected) pipe_close(), connected = 0;
        }
        SDL_Delay(SEND_GAP_MS); /* Discord's rate limit; the latest line is sent next */
    }
    return 0;
}

/* ---- the game thread ---- */

void dp_frame(void) {
#ifdef __ANDROID__
    return;
#endif
    int on = display_setting_get(SET_DISCORD);
    if (!on && game_on <= 0) {
        game_on = on;
        return;
    }
    if (!lock) {
        lock = SDL_CreateMutex(), wake = SDL_CreateCondition();
        if (!lock || !wake) return;
        SDL_Thread *t = SDL_CreateThread(worker, "discord", NULL);
        if (t) SDL_DetachThread(t);
    }
    if (!names.tried) load_names();
    int battle = rt_overlay_resident(0) && rt_overlay_resident(3);
    uint32_t party = ((uint32_t)game_party(0) & 0xff) | ((uint32_t)game_party(1) & 0xff) << 8 | ((uint32_t)game_party(2) & 0xff) << 16;
    uint32_t loc = rt_r16(LOCATION);
    uint32_t key = loc ^ party << 10 ^ (uint32_t)battle << 31 ^ (uint32_t)on << 30, time = rt_r32(PLAY_TIME);
    /* the play time steps each second: sent again when it no longer follows the clock (a save loaded) */
    int jumped = time < last_time || time > last_time + 2;
    last_time = time;
    static char last_lang[16];
    int relang = strcmp(last_lang, st_served()) != 0; /* a Steam language chosen in System Settings */
    if (key == last_key && on == game_on && !jumped && !relang) return;
    last_key = key, game_on = on;
    SDL_strlcpy(last_lang, st_served(), sizeof last_lang);

    names.slot = names.japan ? 0 : rt_language() == LANGUAGE_ID_FRENCH ? 3 : 1; /* a state loaded may change it */
    char details[LINE] = "", state[LINE] = "", era[64] = "", area[64] = "";
    if (names.ok && loc < LOCATIONS) {
        int e = names.table[2 * loc], a = names.table[2 * loc + 1];
        if (st_served()[0]) {
            if (e >= ERA_FIRST && e <= ERA_VORTEX) steam_string("menu", STEAM_ERA_LINE + e - ERA_FIRST, era, sizeof era);
            if (a != 0xff) steam_string("map", a, area, sizeof area);
        }
        if (e != 0xff && !era[0]) text_string(&names.menu, e, era, sizeof era);
        if (e == ERA_VORTEX && !era[0]) text_string(&names.map, ERA_VORTEX_MAP, era, sizeof era);
        if (a != 0xff && !area[0]) text_string(&names.map, a, area, sizeof area);
    }
    int members = 0;
    char who[LINE] = "";
    for (int i = 0; i < 3; i++) {
        int c = (int)(party >> 8 * i & 0xff);
        if (c >= 7) continue;
        if (members++) put(who, sizeof who, ", ");
        player_name(c, who, sizeof who);
    }
    if (!members || !time) {
        SDL_strlcpy(details, word(2), sizeof details);
    } else {
        SDL_snprintf(details, sizeof details, "%s%s%s", word(battle), area[0] ? " | " : "", area);
        SDL_snprintf(state, sizeof state, "%s%s%s", era, era[0] ? " | " : "", who);
    }
    SDL_LockMutex(lock);
    SDL_strlcpy(posted[0], details, LINE), SDL_strlcpy(posted[1], state, LINE);
    SDL_Time now = 0;
    SDL_GetCurrentTime(&now);
    posted_start = (int64_t)(now / SDL_NS_PER_SECOND) - (members && time ? (int64_t)time : 0);
    posted_on = on, posted_new = 1;
    SDL_SignalCondition(wake);
    SDL_UnlockMutex(lock);
}
