/* The field's text box in the modern style (mm_dialog.h).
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
 * the picture. The letters are in save states: one saved in a modern box goes on in it, one saved in a DS box in that. */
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
#define BUFFER_USED (TEXTS + 0x64c)
#define BUFFER_CHANGED(i) (TEXTS + 0x108 + 0x88 * (i))
#define NEXT_PAGE GAME_ADDR(0x0203aef4u, 0x0203af1cu)
#define NEXT_LETTERS GAME_ADDR(0x0203ae34u, 0x0203ae5cu)
#define BUSY rt_r32(GAME_ADDR(0x020708d4u, 0x020708f4u))   /* +0x5e: a text is being shown */
#define BUTTONS rt_r32(GAME_ADDR(0x020708d8u, 0x020708f8u)) /* +6: bit 7 hurries the text, bit 0 moves the box */
#define CAMERA rt_r32(GAME_ADDR(0x020708e0u, 0x02070900u))
#define DESIGN GAME_ADDR(0x02072909u, 0x02072929u)

typedef struct Letter { uint16_t glyph; int16_t x, y, color; } Letter; /* x, y: in the DS box's pixels */
enum { LETTERS = 256 };
static struct { int32_t modern, count; Letter letter[LETTERS]; } box; /* the game thread's */
static int reading; /* the box's text is: letters are its */

typedef struct Shown { uint64_t frame; int opening, middle, choice, design, count; Letter letter[LETTERS]; } Shown;
static Shown shown; /* frame: when it was last to be seen, 0 never */
static SDL_SpinLock lock;

/* ---- game thread ---- */

int mm_dialog_letter(uint32_t glyph, int x, int y, int color) {
    if (!reading) return 0;
    if (box.count < LETTERS) box.letter[box.count++] = (Letter){(uint16_t)glyph, (int16_t)x, (int16_t)y, (int16_t)color};
    return 1;
}

int mm_dialog_top(void) { return box.modern && shown.frame && rt_frame_count - shown.frame < 2 ? shown.middle - shown.opening / 16 : SCREEN_H; }

void mm_dialog_state(RtStateIO *s) {
    if (rt_state_loading(s)) box.modern = box.count = 0;
    rt_state_optional(s, "mm_dialog", &box, sizeof box);
    if (rt_state_loading(s)) box.count = SDL_clamp(box.count, 0, LETTERS), shown.frame = 0;
}

RT_API void rt_ct_box_open(CPU *cpu);
void rt_ct_box_open(CPU *cpu) {
    if (!rt_r32(R[0] + STATE)) box.modern = mm_modern() && !attract_running(), box.count = 0;
    rt_call_wrapped(cpu, "ov000", OPEN);
}

static void buffer_unchanged(void) { rt_w8(BUFFER_CHANGED(rt_r16(BUFFER_USED)), 0); }

RT_API void rt_ct_box_start(CPU *cpu);
void rt_ct_box_start(CPU *cpu) { /* a new text, with its first letter */
    if (box.modern) reading = 1, box.count = 0;
    rt_call_wrapped(cpu, "ov000", START);
    if (reading) reading = 0, buffer_unchanged();
}

static void next_letters(CPU *cpu) {
    uint32_t flags = rt_r16(READER_FLAGS);
    if (flags & 2 && flags & 1 && !(flags & 0x400)) rt_w16(READER_FLAGS, (uint16_t)(flags & ~2u)), box.count = 0; /* the game would empty the buffer */
    reading = 1;
    rt_call_game(cpu, NEXT_LETTERS, TEXTS, 0x1000, 0);
    reading = 0;
    buffer_unchanged();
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
        if (!mm_ready()) mm_refresh(); /* the font */
        SDL_LockSpinlock(&lock);
        shown.frame = R[1] ? rt_frame_count : 0;
        shown.opening = SDL_clamp((int16_t)rt_r16(b + OPENING), 0, FULL), shown.middle = (int)rt_r32(b + MIDDLE);
        shown.choice = rt_r8(b + CHOOSING) == 2 && !(rt_r8(b + CHOICE) & 0x80) ? (int)rt_r8(b + CHOICE) : -1;
        shown.design = rt_r8(DESIGN) & 7;
        shown.count = box.count;
        memcpy(shown.letter, box.letter, (size_t)box.count * sizeof *box.letter);
        SDL_UnlockSpinlock(&lock);
        R[1] = 0;
    }
    rt_call_wrapped(cpu, "ov000", LINES);
    if (box.modern && !rt_r32(b + STATE)) shown.frame = 0; /* closed */
}

RT_API void rt_ct_box_hand(CPU *cpu);
void rt_ct_box_hand(CPU *cpu) {
    if (box.modern) RT_RETURN(R[14]);
    else rt_call_wrapped(cpu, "ov000", HAND);
}

/* ---- host thread ---- */

int mm_dialog_shown(void) { return shown.frame && rt_frame_count - shown.frame <= 2 && mm_ready(); }

/* A panel with room for the DS box's four lines of 240 pixels, at the picture's top or bottom, opening from its
 * middle line as the DS one does. */
void mm_dialog_draw(SDL_Renderer *ren, const SDL_Rect *area) {
    static Shown d;
    static int chosen = -1;
    enum { LINE = 13, LEFT = 8, TOP = 9, COLUMNS = 240 }; /* the DS box's: a line's height, its text's corner and width */
    static const uint32_t colors[] = {MM_WHITE, 0xb4b4b4, 0x7cc0ff, MM_UP, 0xf8f878, MM_DOWN}; /* the box's, light enough for every design */
    SDL_LockSpinlock(&lock);
    d = shown;
    SDL_UnlockSpinlock(&lock);
    mm_data(); /* takes the texts just read, and with them the font */
    if (!mmd_begin(ren, area, d.design)) return;
    float k = SDL_max(1.5f, 1 / mmd.scale); /* a shader's few pixels: one to a letter's */
    float w = COLUMNS * k + 32, h = 4 * LINE * k + 20, x = (mmd.w - w) / 2, y = d.middle > SCREEN_H / 2 ? mmd.h - h - 10 : 10;
    float open = h * (float)d.opening / FULL;
    if (open >= 2) mmd_panel(x, y + (h - open) / 2, w, open);
    if (d.opening == FULL) {
        float tx = x + 16, ty = y + 10;
        if (d.choice >= 0) mmd_lit(x + 6, ty + (float)d.choice * LINE * k - 1, w - 12, LINE * k + 1);
        for (int i = 0; i < d.count; i++) {
            const Letter *l = &d.letter[i];
            uint32_t code = l->glyph < GFXFONT_EXTRA ? l->glyph : MMT_CHAR + (l->glyph >= 0xe000 ? l->glyph - 0xe000u : l->glyph);
            mmd_letter(code, tx + (float)(l->x - LEFT) * k, ty + (float)(l->y - TOP) * k, k, l->color < (int)SDL_arraysize(colors) ? colors[l->color] : MM_WHITE);
        }
        if (d.choice >= 0) {
            if (chosen < 0) mmd_cursor_jump();
            mmd_cursor(tx + 2 * k, ty + ((float)d.choice + 0.5f) * LINE * k - 12);
        }
    }
    chosen = d.opening == FULL ? d.choice : -1;
    mmd_end();
}
