/* The attract mode's rules that need nothing of the game's state (attract.h). */
#include "attract.h"

/* The steps its hub's script knows are 0x01, 0x2C, 0x38, 0x39, 0x40, 0x48, 0x4A, 0x4C and 0x50; at each it writes the next one
 * and leaves for that step's scenes, which use the byte for themselves meanwhile. */
int attract_step(int left, int step) {
    int next = left ? left : step;
    return next <= 0 || next > 0x50 ? -1 : next;
}

/* The SNES program copies the file's part from 0x4250 to 0x7E6C50. Before it are two tables of five addresses there: each
 * card's names, then its headings. A list is lines up to 0xFF: a name's place is a cell of the 32 x 32 tile map (0x400
 * on), a heading's its x and y in pixels; then the letters, up to 0. */
int attract_card(const uint8_t *file, size_t size, int card, AttractLine out[ATTRACT_LINES]) {
    enum { TABLES = 0x423C, TEXT = 0x4250, TEXT_RAM = 0x6C50, MAP = 0x400 };
    int n = 0;
    if (card < 0 || card >= 5 || size < TEXT) return 0;
    for (int small = 0; small < 2; small++) {
        const uint8_t *t = file + TABLES + 10 * small + 2 * card;
        size_t at = (size_t)(t[0] | t[1] << 8) - TEXT_RAM + TEXT;
        for (; at < size && file[at] != 0xFF; at++) {
            if (n == ATTRACT_LINES || size - at < 3) return 0;
            AttractLine *l = &out[n++];
            int cell = (file[at] | file[at + 1] << 8) - MAP, len = 0;
            *l = small ? (AttractLine){file[at], file[at + 1], 1, ""} : (AttractLine){cell % 32 * 8, cell / 32 * 8, 0, ""};
            for (at += 2; at < size && file[at]; at++) {
                if (len == (int)sizeof l->text - 1 || file[at] < 0x20 || file[at] > 0x7E) return 0;
                l->text[len++] = (char)file[at];
            }
        }
        if (at >= size) return 0;
    }
    return n;
}
