/* The code doors' hint (code_hint.h). The field's text box keeps what it shows in RAM (USA and Europe): the text file
 * it reads (the game's copy of a msg/big file), the string shown and that string's number. The game reads a code
 * once its prompt's box closes ("Enter password." at Lara's machine, "Please enter passcode." at the Zabie door
 * lock), so the hint is shown from then while the code is typed. The file is told by its header and table of strings, which differ from file to file, against the bytes it is served with (steam_text.h:
 * the language chosen, or the ROM's). */
#include "code_hint.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "controls.h"
#include "rt.h"
#include "steam_text.h"
#include "ui_text.h"
#include "video.h"

#define TEXT_FILE 0x02070e18u   /* the box's text file in RAM */
#define TEXT_NUMBER 0x02070e20u /* the number of the string it shows */

static const struct { const char *file; uint32_t number; } prompts[] = {
    {"msg/big/mesk3.msg", 23}, /* Lara: "Enter password." */
    {"msg/big/mess0.msg", 57}, /* "ZABIE door lock system operational. Please enter passcode." */
};

static SDL_AtomicInt prompt_shown;

/* The text file at addr in RAM is `path` as served: its header and its table of strings match. */
static int file_is(uint32_t addr, const char *path) {
    uint32_t size;
    const uint8_t *b = st_file_bytes(path, &size);
    if (!b || size < 16) return 0;
    uint32_t table = 16 + 4u * b[8] * (b[9] | (uint32_t)b[10] << 8 | (uint32_t)b[11] << 16);
    if (table > size || !RT_IS_MAIN(addr) || (addr & (RT_MAIN_RAM_SIZE - 1)) + table > RT_MAIN_RAM_SIZE) return 0;
    return !memcmp(&rt_main_ram[addr & (RT_MAIN_RAM_SIZE - 1)], b, table);
}

/* The prompt's box shown arms the hint; once it closes, the hint shows until CODE_LEN of the code's buttons are
 * pressed (the codes are 4 long) or the box opens again (the game's answer). */
void ch_frame(uint32_t keys) {
    enum { CODE_LEN = 4, CODE_KEYS = KEY_L | KEY_R | KEY_A | KEY_B | KEY_X | KEY_Y };
    static uint32_t last_file, last_number, last_match; /* the last string checked, whether it was a prompt */
    static uint32_t held;
    static int armed, pressed;
    int on = SDL_GetAtomicInt(&prompt_shown);
    uint32_t down = keys & ~held & CODE_KEYS;
    held = keys;
    if (RT_JAPAN) return;
    if (video_box_top() < SCREEN_H) {
        uint32_t file = rt_r32(TEXT_FILE), number = rt_r32(TEXT_NUMBER);
        if (file != last_file || number != last_number) {
            last_file = file, last_number = number, last_match = 0;
            for (size_t i = 0; i < SDL_arraysize(prompts); i++)
                if (number == prompts[i].number && file_is(file, prompts[i].file)) last_match = 1;
        }
        armed = (int)last_match, on = 0;
    } else if (armed) {
        armed = 0, on = 1, pressed = 0;
    } else if (on && down) {
        for (; down; down &= down - 1) pressed++;
        if (pressed >= CODE_LEN) on = 0;
    }
    SDL_SetAtomicInt(&prompt_shown, on);
}

int ch_shown(void) {
    return SDL_GetAtomicInt(&prompt_shown) && (!SDL_HasGamepad() || controls_icons_shown() != CTL_ICONS_NINTENDO);
}

int ch_lines(const char *lines[], int max) {
    static const int order[] = {CTL_L, CTL_R, CTL_A, CTL_B, CTL_X, CTL_Y}; /* as the game's codes use them */
    static const char *const names[] = {"L", "R", "A", "B", "X", "Y"};
    static char text[SDL_arraysize(order)][32];
    int n = 0;
    if (!ch_shown() || max < 1) return 0;
    lines[n++] = ui_text("Code buttons");
    for (size_t i = 0; i < SDL_arraysize(order) && n < max; i++) {
        const char *input = SDL_HasGamepad() ? controls_pad_label(order[i]) : controls_key_label(order[i]);
        snprintf(text[i], sizeof text[i], "%s: %s", names[i], input);
        lines[n++] = text[i];
    }
    return n;
}
