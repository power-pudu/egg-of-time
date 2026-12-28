/* The attract mode's own rules (runtime/attract_data.c): the step its hub plays each time it comes up, and the credit cards
 * read from the player's own PS_BIN/SpecialEvent.bin. Built on request:
 *   cmake --build build --target attract_test && build/attract_test.exe extract/files/PS_BIN/SpecialEvent.bin */
#include <stdio.h>
#include <string.h>

#include "../runtime/attract.h"

static int failed;
static void step(int left, int now, int want) {
    int got = attract_step(left, now);
    if (got != want) printf("attract FAIL: %02x left, %02x now: got %d, want %d\n", (unsigned)left, (unsigned)now, got, want), failed = 1;
}

static void is(int ok, const char *what) {
    if (!ok) printf("attract FAIL: %s\n", what), failed = 1;
}
static void cards(const uint8_t *file, size_t size) {
    AttractLine l[ATTRACT_LINES];
    for (int c = 0; c < 5; c++) {
        int n = attract_card(file, size, c, l), small = 0;
        for (int i = 0; i < n; i++) {
            small += l[i].small;
            is(l[i].x >= 0 && l[i].x < 256 && l[i].y >= 0 && l[i].y < 224 && l[i].text[0], "a line's place");
        }
        is(n >= 3 && small >= 1 && small < n, "a card's headings and names");
        if (c == 0) is(small == 2 && n == 6, "the first card's lines");
        if (c == 0) is(l[4].small && !strcmp(l[4].text, "PRODUCER") && l[4].x == 54 && l[4].y == 60, "its first heading");
        if (c == 0) is(!l[0].small && l[0].x == 64 && l[0].y == 72, "its first name");
    }
    is(!attract_card(file, size, 5, l), "no sixth card");
    is(!attract_card(file, 0x4260, 0, l), "a file cut short");
    is(!attract_card(file, 0, 0, l), "no file");
}

int main(int argc, char **argv) {
    static uint8_t file[0x20000];
    FILE *f = argc > 1 ? fopen(argv[1], "rb") : NULL;
    is(f != NULL, "SpecialEvent.bin given");
    if (f) cards(file, fread(file, 1, sizeof file, f)), fclose(f);
    step(0, 0x01, 0x01);    /* the start */
    step(0x2C, 0x00, 0x2C); /* the scenes used its byte for themselves */
    step(0x38, 0x07, 0x38);
    step(0x50, 0x50, 0x50);
    step(0x58, 0x00, -1);
    step(0, 0, -1);
    if (!failed) printf("attract: ok\n");
    return failed;
}
