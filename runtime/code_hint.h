/* The code doors' hint (code_hint.c): while the game waits for a code typed with the DS's buttons (Lara's
 * password, the Zabie door lock's passcode), a box at the window's bottom left lists the DS's L, R, A, B, X and Y
 * with the gamepad buttons they are mapped to (a gamepad other than a Nintendo one connected), or with the keyboard's
 * keys (no gamepad). The code itself is never shown. So does a text naming the DS's buttons while it is open (the
 * crane control codes). */
#pragma once

#include <stdint.h>

/* Each frame (VBlank, game thread), with the DS keys held (KEY_*): follows the field's text box and a code's prompt. */
void ch_frame(uint32_t keys);
/* The hint is shown now (any thread). */
int ch_shown(void);
/* Its lines ("Code buttons", then "L: {PAD:n}" or "L: Q"...: ui_buttons.h's tokens), n of them; 0 when not shown. */
int ch_lines(const char *lines[], int max);
