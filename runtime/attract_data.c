/* The attract mode's rules that need nothing of the game's state (attract.h). */
#include "attract.h"

/* The steps its hub's script knows are 0x01, 0x2C, 0x38, 0x39, 0x40, 0x48, 0x4A, 0x4C and 0x50; at each it writes the next one
 * and leaves for that step's scenes, which use the byte for themselves meanwhile. */
int attract_step(int left, int step) {
    int next = left ? left : step;
    return next <= 0 || next > 0x50 ? -1 : next;
}
