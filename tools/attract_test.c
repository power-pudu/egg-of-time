/* The attract mode's own rules (runtime/attract_data.c): the step its hub plays each time it comes up. Built on request:
 *   cmake --build build --target attract_test && build/attract_test.exe */
#include <stdio.h>

#include "../runtime/attract.h"

static int failed;
static void step(int left, int now, int want) {
    int got = attract_step(left, now);
    if (got != want) printf("attract FAIL: %02x left, %02x now: got %d, want %d\n", (unsigned)left, (unsigned)now, got, want), failed = 1;
}

int main(void) {
    step(0, 0x01, 0x01);    /* the start */
    step(0x2C, 0x00, 0x2C); /* the scenes used its byte for themselves */
    step(0x38, 0x07, 0x38);
    step(0x50, 0x50, 0x50);
    step(0x58, 0x00, -1);
    step(0, 0, -1);
    if (!failed) printf("attract: ok\n");
    return failed;
}
