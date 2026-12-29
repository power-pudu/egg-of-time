/* The field's text box and the battles' messages in the modern style (mm_dialog.h).
 *
 * The game's box (overlay 0; the object is `BOX` below) is a band of scan lines on which its software HDMA shows two
 * other maps, the frame and the text, the letters drawn into a tile buffer copied to VRAM. Its routines are wrapped:
 *   - 0x02107b5c opens it: the style is chosen here, and kept until the box closes;
 *   - 0x02107ca0, each frame: opening and closing, and the text's next letters. Done here for a modern box, as the
 *     game does but for the table of lines it fills. A letter comes to mm_dialog_letter instead of the tile buffer,
 *     which is then not copied either;
 *   - 0x02108110, each VBlank: sets the HDMA up. Told that the box is not to be seen, it writes the room's registers
 *     alone, as when the box is closed;
 *   - 0x021080a4: the hand at a choice, a sprite: not asked for.
 * So with a modern box the screen is the room, drawn as if there were no box, and the host thread draws the panel over
 * the picture. The letters are in save states: one saved in a modern box goes on in it, one saved in a DS box in that.
 *
 * A battle's message is a bar of sprites, its text drawn at once into the tiles of one of the game's text sprites
 * (MESSAGE_TEXT), and a byte says whether it is up:
 *   - 0x0203c0b8 draws a text sprite's text: the message's style is chosen here, and its letters kept;
 *   - 0x0203c6a8 copies the text to the sprite's tiles: not done;
 *   - overlay 0's 0x0211018c shows or hides the bar and its text each frame, 0x0210ec70 and 0x0210da58 keep the
 *     effects' windows off its lines: told that no message is up. */
#include "mm_dialog.h"

#include <string.h>

#include "attract.h"
#include "dispatch.h"
#include "gfx_font.h"
#include "mm_data.h"
#include "mm_draw.h"
#include "modern_menu.h"
#include "video.h"

#define OPEN GAME_ADDR(0x02107b5cu, 0x02107b7cu)
#define UPDATE GAME_ADDR(0x02107ca0u, 0x02107cc0u)
#define LINES GAME_ADDR(0x02108110u, 0x02108130u)
#define HAND GAME_ADDR(0x021080a4u, 0x021080c4u)
#define START GAME_ADDR(0x02107facu, 0x02107fccu)

/* The box's fields. */
enum { STATE = 4 /* 1: open, or on its way */, OPENED = 8, OPENING = 0xc /* 0 to FULL */, SPEED = 0xe,
       DISPCNT_ROOM = 0xb8, BGCNT_ROOM = 0xbc /* BG0's and BG1's */, BLDCNT_ROOM = 0xc4, TABLES = 0xc8 /* two, a frame each */, TABLE_SIZE = 0xd80,
       TABLE = 0x1bc8 /* the one being filled */, SCROLL_OWN = 0x1bcd, CLOSING = 0x1bce, SCROLL_BG1 = 0x1bd0,
       MIDDLE = 0x1bd8 /* its middle line */, CHOOSING = 0x1bdc /* 2: a choice */, CHOICE = 0x1bdd /* its line; bit 7: none */ };
enum { FULL = 0x200 /* 16ths of a line, each way */ };

/* The game's texts, and in it the box's reader (code_hint.c) and the buffers. */
#define TEXTS GAME_ADDR(0x02070908u, 0x02070928u)
#define READER_FLAGS (TEXTS + 0x5a8) /* 1 busy, 2 a new page, 4 letter by letter, 0x400 waits at a page's end, 0x2000 done */
#define READER (TEXTS + 0x510)
enum { R_TEXT = 4, R_SIZE = 0x10, R_AT = 0x14, R_Y = 0x20, R_TOP = 0x24 }; /* its bytes, how many, the next; the line it is at and the first */
#define BUFFER_USED (TEXTS + 0x64c)
#define BUFFER_CHANGED(i) (TEXTS + 0x108 + 0x88 * (i))
#define NEXT_PAGE GAME_ADDR(0x0203aef4u, 0x0203af1cu)
#define NEXT_LETTERS GAME_ADDR(0x0203ae34u, 0x0203ae5cu)
#define FONT_CODE GAME_ADDR(0x0203d4c8u, 0x0203d4f8u) /* a font's code of a character */
#define FIRST_NAME rt_r32(GAME_ADDR(0x02038b5cu, 0x02038b7cu)) /* the reader's own: the code its others are told by */
#define BUSY rt_r32(GAME_ADDR(0x020708d4u, 0x020708f4u))   /* +0x5e: a text is being shown */
#define BUTTONS rt_r32(GAME_ADDR(0x020708d8u, 0x020708f8u)) /* +6: bit 7 hurries the text, bit 0 moves the box */
#define TEXT_PUT GAME_ADDR(0x0203c0b8u, 0x0203c0e8u)
#define TEXT_COPY GAME_ADDR(0x0203c6a8u, 0x0203c6d8u)
#define MESSAGE_SHOW GAME_ADDR(0x0211018cu, 0x021101acu)
#define MESSAGE_WINDOW GAME_ADDR(0x0210ec70u, 0x0210ec90u)
#define ROOM rt_r32(GAME_ADDR(0x0207b518u, 0x0207b538u))
#define MESSAGE_UP (ROOM + 0xacec)
enum { MESSAGE_TEXT = 0x41 };
#define CAMERA rt_r32(GAME_ADDR(0x020708e0u, 0x02070900u))
#define DESIGN GAME_ADDR(0x02072909u, 0x02072929u)

typedef struct Letter { uint16_t glyph; int16_t x, y, color; } Letter; /* x, y: in the DS box's pixels */
enum { LETTERS = 256, LINE = 13 /* a line's height */, LINES_MAX = 4 };
typedef struct Text { int32_t modern, count; Letter letter[LETTERS]; } Text;
static Text box, message; /* the game thread's */
static int page_lines = 1; /* the box's page: how many lines it will have */
static Text *reading; /* whose letters the game is drawing */

typedef struct Shown { uint64_t frame; int lines, opening, middle, choice, design, count; Letter letter[LETTERS]; } Shown;
enum { BOX, MESSAGE, KINDS };
static Shown shown[KINDS]; /* frame: when it was last to be seen, 0 never */
static SDL_SpinLock lock;

/* ---- game thread ---- */

int mm_dialog_letter(uint32_t glyph, int x, int y, int color) {
    if (!reading) return 0;
    if (reading->count < LETTERS) reading->letter[reading->count++] = (Letter){(uint16_t)glyph, (int16_t)x, (int16_t)y, (int16_t)color};
    return 1;
}

int mm_dialog_top(void) {
    const Shown *b = &shown[BOX];
    return box.modern && b->frame && rt_frame_count - b->frame < 2 ? b->middle - b->opening / 16 : SCREEN_H;
}

void mm_dialog_state(RtStateIO *s) {
    static struct { const char *id; Text *text; } const texts[] = {{"mm_dialog", &box}, {"mm_message", &message}};
    for (int i = 0; i < (int)SDL_arraysize(texts); i++) {
        Text *t = texts[i].text;
        if (rt_state_loading(s)) t->modern = t->count = 0;
        rt_state_optional(s, texts[i].id, t, sizeof *t);
        if (rt_state_loading(s)) t->count = SDL_clamp(t->count, 0, LETTERS);
    }
    for (int i = 0; rt_state_loading(s) && i < KINDS; i++) shown[i].frame = 0;
}

static int modern_now(void) { return mm_modern() && !attract_running(); }

/* The game's text t for the host thread, in the panel as set in s. */
static void show(Shown *s, const Text *t, int lines, int opening, int middle, int choice) {
    if (!mm_ready()) mm_refresh(); /* the font */
    SDL_LockSpinlock(&lock);
    s->frame = rt_frame_count, s->lines = lines, s->opening = opening, s->middle = middle, s->choice = choice;
    s->design = rt_r8(DESIGN) & 7, s->count = t->count;
    memcpy(s->letter, t->letter, (size_t)t->count * sizeof *t->letter);
    SDL_UnlockSpinlock(&lock);
}

RT_API void rt_ct_box_open(CPU *cpu);
void rt_ct_box_open(CPU *cpu) {
    if (!rt_r32(R[0] + STATE)) box.modern = modern_now(), box.count = 0;
    rt_call_wrapped(cpu, "ov000", OPEN);
}

static void buffer_unchanged(void) { rt_w8(BUFFER_CHANGED(rt_r16(BUFFER_USED)), 0); }

RT_API void rt_ct_box_start(CPU *cpu);
void rt_ct_box_start(CPU *cpu) { /* a new text, with its first letter */
    if (box.modern) reading = &box, box.count = 0;
    rt_call_wrapped(cpu, "ov000", START);
    if (reading) reading = NULL, buffer_unchanged();
}

static void next_letters(CPU *cpu) {
    uint32_t flags = rt_r16(READER_FLAGS);
    if (flags & 2 && flags & 1 && !(flags & 0x400)) rt_w16(READER_FLAGS, (uint16_t)(flags & ~2u)), box.count = 0; /* the game would empty the buffer */
    reading = &box;
    rt_call_game(cpu, NEXT_LETTERS, TEXTS, 0x1000, 0);
    reading = NULL;
    buffer_unchanged();
}

/* How many lines the page will have, for its text to stand in the box's middle from its first letter on: those it has,
 * and those still to come, read ahead up to the page's end. */
static int count_lines(CPU *cpu) {
    uint32_t flags = rt_r16(READER_FLAGS), top = rt_r16(READER + R_TOP), first = FIRST_NAME;
    int lines = box.count ? (box.letter[box.count - 1].y - (int)top) / LINE + 1 : 1;
    if (!(flags & 1) || flags & 0x402) return SDL_clamp(lines, 1, LINES_MAX); /* all there; or left as it is until the next */
    rt_call_game(cpu, FONT_CODE, TEXTS + 0x8a4 + 4u * rt_r8(TEXTS + rt_r16(TEXTS + 0x64a) + 0x84c), '\n', 0);
    uint32_t text = rt_r32(READER + R_TEXT), size = rt_r32(READER + R_SIZE), newline = R[0];
    int line = (int)(rt_r16(READER + R_Y) - top) / LINE + 1, waiting = 0;
    for (uint32_t i = rt_r32(READER + R_AT); i + 1 < size && lines < LINES_MAX;) { /* the last byte ends it */
        uint32_t c = rt_r8(text + i++);
        if (c >= 0xe0 && c < 0xf0) c = (c & 15) << 12 | (rt_r8(text + i) & 63) << 6 | (rt_r8(text + i + 1) & 63), i += 2;
        else if (c >= 0x80 && c < 0xe0) c = (c & 31) << 6 | (rt_r8(text + i++) & 63);
        if (c == first + 9 || c == first + 0x21 || c == first + 0x22) break; /* waits for a button, a new page, the end */
        if (c == first + 0x1f || c == first + 0x20) waiting = c == first + 0x1f; /* a pause: its digits */
        else if (c == newline) line++;
        else if (!waiting && (c < first - 7 || c >= first) && c != first + 10) lines = SDL_max(lines, line); /* not a color, nor the indent */
    }
    return SDL_clamp(lines, 1, LINES_MAX);
}

static void update(CPU *cpu, uint32_t b) {
    int speed = (int16_t)rt_r16(b + SPEED);
    if (speed) {
        int opening = (int16_t)rt_r16(b + OPENING) + speed;
        if (speed > 0 && opening >= FULL) opening = FULL, rt_w16(b + SPEED, 0), rt_w32(b + OPENED, 1);
        if (speed < 0 && opening <= 0) rt_w8(b + CLOSING, 1);
        rt_w16(b + OPENING, (uint16_t)opening);
    } else if (rt_r8(BUTTONS + 6) & 0x80) {
        uint32_t flags = rt_r16(READER_FLAGS);
        if (flags & 0x400) rt_call_game(cpu, NEXT_PAGE, TEXTS, 0, 0);
        else if (!((flags | rt_r16(READER_FLAGS + 0x9c)) & 1)) rt_w16(BUSY + 0x5e, 0);
        else rt_w16(READER_FLAGS, (uint16_t)(flags & ~4u)), next_letters(cpu);
    } else {
        next_letters(cpu);
        if (rt_r16(READER_FLAGS) & 0x2000) rt_w16(BUSY + 0x5e, 0);
    }
    page_lines = count_lines(cpu);
    /* The room's registers, for the VBlank: the first line of the table it reads when nothing is to be seen. */
    uint32_t t = b + TABLES + TABLE_SIZE * (1 - rt_r32(b + TABLE)), c = CAMERA;
    int own = rt_r8(b + SCROLL_OWN) != 0;
    uint32_t bg1 = own ? rt_r16(c + 0x84) | rt_r16(c + 0x86) << 16 : rt_r32(b + SCROLL_BG1);
    rt_w32(t, rt_r32(b + DISPCNT_ROOM)), rt_w32(t + 0x300, rt_r32(b + BGCNT_ROOM)), rt_w16(t + 0x600, rt_r16(b + BLDCNT_ROOM));
    rt_w32(t + 0x780, bg1 & 0x01ff01ff), rt_w32(t + 0x784, (rt_r16(c + 0x7c) | rt_r16(c + 0x7e) << 16) & 0x01ff01ff);
    if (!rt_r16(b + SPEED) && rt_r8(BUTTONS + 6) & 1) rt_w32(b + MIDDLE, rt_r32(b + MIDDLE) == 0x22 ? 0xa0 : 0x22);
}

RT_API void rt_ct_box_update(CPU *cpu);
void rt_ct_box_update(CPU *cpu) {
    uint32_t b = R[0], lr = R[14];
    if (!box.modern) {
        rt_call_wrapped(cpu, "ov000", UPDATE);
        return;
    }
    if (rt_r32(b + STATE) == 1) update(cpu, b);
    RT_RETURN(lr);
}

RT_API void rt_ct_box_lines(CPU *cpu);
void rt_ct_box_lines(CPU *cpu) {
    uint32_t b = R[0];
    if (box.modern && rt_r32(b + STATE)) {
        int choice = rt_r8(b + CHOOSING) == 2 && !(rt_r8(b + CHOICE) & 0x80) ? (int)rt_r8(b + CHOICE) : -1;
        if (R[1]) show(&shown[BOX], &box, page_lines, SDL_clamp((int16_t)rt_r16(b + OPENING), 0, FULL), (int)rt_r32(b + MIDDLE), choice);
        else shown[BOX].frame = 0;
        R[1] = 0;
    }
    rt_call_wrapped(cpu, "ov000", LINES);
    if (box.modern && !rt_r32(b + STATE)) shown[BOX].frame = 0; /* closed */
}

RT_API void rt_ct_box_hand(CPU *cpu);
void rt_ct_box_hand(CPU *cpu) {
    if (box.modern) RT_RETURN(R[14]);
    else rt_call_wrapped(cpu, "ov000", HAND);
}

/* The battles' messages. */

RT_API void rt_ct_text_put(CPU *cpu);
void rt_ct_text_put(CPU *cpu) {
    Text *t = R[0] != TEXTS ? NULL : R[1] == MESSAGE_TEXT && rt_overlay_resident(3) ? &message : NULL;
    if (t) t->modern = modern_now(), t->count = 0;
    if (t && t->modern) reading = t;
    rt_call_wrapped(cpu, "main", TEXT_PUT);
    reading = NULL;
}

RT_API void rt_ct_text_copy(CPU *cpu);
void rt_ct_text_copy(CPU *cpu) {
    if (reading) RT_RETURN(R[14]);
    else rt_call_wrapped(cpu, "main", TEXT_COPY);
}

void mm_message_unseen(CPU *cpu, const char *module, uint32_t addr) {
    uint32_t at = MESSAGE_UP, up = message.modern ? rt_r8(at) : 0;
    if (up) rt_w8(at, 0);
    rt_call_wrapped(cpu, module, addr);
    if (up) rt_w8(at, up);
}

RT_API void rt_ct_message_show(CPU *cpu);
void rt_ct_message_show(CPU *cpu) {
    if (message.modern && rt_r8(MESSAGE_UP)) show(&shown[MESSAGE], &message, 1, FULL, (int)rt_r8(R[0]) /* its first line */, -1);
    else shown[MESSAGE].frame = 0;
    mm_message_unseen(cpu, "ov000", MESSAGE_SHOW);
}

RT_API void rt_ct_message_window(CPU *cpu);
void rt_ct_message_window(CPU *cpu) { mm_message_unseen(cpu, "ov000", MESSAGE_WINDOW); }

/* ---- host thread ---- */

static int seen(const Shown *s) { return s->frame && rt_frame_count - s->frame <= 2; }
int mm_dialog_shown(void) { return (seen(&shown[BOX]) || seen(&shown[MESSAGE])) && mm_ready(); }

static uint32_t code_of(const Letter *l) { return l->glyph < GFXFONT_EXTRA ? l->glyph : MMT_CHAR + (l->glyph >= 0xe000 ? l->glyph - 0xe000u : l->glyph); }

/* A panel at the picture's top or bottom. The box's has room for the DS one's four lines of 240 pixels, and opens from
 * its middle line as that one does, its lines in the middle of its height; a message's for one, in the middle both ways. */
static void draw(SDL_Renderer *ren, const SDL_Rect *area, int kind) {
    static Shown d;
    static int chosen = -1;
    enum { COLUMNS = 240 }; /* the DS box's text's width */
    static const uint32_t colors[] = {MM_WHITE, 0xb4b4b4, 0x7cc0ff, MM_UP, 0xf8f878, MM_DOWN}; /* the box's, light enough for every design */
    SDL_LockSpinlock(&lock);
    d = shown[kind];
    SDL_UnlockSpinlock(&lock);
    if (!mmd_begin(ren, area, d.design)) return;
    float k = SDL_max(1.5f, 1 / mmd.scale); /* a shader's few pixels: one to a letter's */
    int left = kind == BOX ? 8 : 0, top = kind == BOX ? 9 : 7; /* the text's corner in the DS box, in a message's tiles */
    float w = COLUMNS * k + 32, h = (float)(kind == BOX ? LINES_MAX : 1) * LINE * k + 16, x = (mmd.w - w) / 2, y = d.middle > SCREEN_H / 2 ? mmd.h - h - 10 : 10;
    float open = h * (float)d.opening / FULL;
    if (open >= 2) mmd_panel(x, y + (h - open) / 2, w, open);
    if (d.opening == FULL) {
        float tx = x + 16, ty = y + h / 2 - ((float)(d.lines - 1) * LINE / 2 + mmd_text_middle()) * k;
        if (kind == MESSAGE && d.count) {
            const Letter *last = &d.letter[d.count - 1];
            left = d.letter[0].x;
            tx = (mmd.w - ((float)(last->x - left) + mmd_text_width((uint32_t[]){code_of(last), MMT_END})) * k) / 2;
        }
        if (d.choice >= 0) mmd_lit(x + 6, ty + ((float)d.choice * LINE + mmd_text_middle() - LINE / 2.0f) * k, w - 12, LINE * k);
        for (int i = 0; i < d.count; i++) {
            const Letter *l = &d.letter[i];
            mmd_letter(code_of(l), tx + (float)(l->x - left) * k, ty + (float)(l->y - top) * k, k, l->color < (int)SDL_arraysize(colors) ? colors[l->color] : MM_WHITE);
        }
        if (d.choice >= 0) {
            if (chosen < 0) mmd_cursor_jump();
            mmd_cursor(tx + 2 * k, ty + ((float)d.choice * LINE + mmd_text_middle()) * k - 8);
        }
    }
    if (kind == BOX) chosen = d.opening == FULL ? d.choice : -1;
    mmd_end();
}

void mm_dialog_draw(SDL_Renderer *ren, const SDL_Rect *area) {
    mm_data(); /* takes the texts just read, and with them the font */
    for (int kind = 0; kind < KINDS; kind++) if (seen(&shown[kind])) draw(ren, area, kind);
}
