/* The pad's buttons as the runtime's texts show them (ui_buttons.c): "{A}" in a text (ui_font.c) draws the icon
 * of the gamepad button the DS's A is mapped to, as the pad in use (or the style chosen in Controls) shows it;
 * "{PAD:n}" draws gamepad input n's (controls.h: an SDL gamepad button, CTL_PAD_LT or CTL_PAD_RT). */
#pragma once

#include <stdint.h>

/* An icon's shape: a round face button, a shoulder button (rounded corners), a small pill (START, SELECT). */
enum { UI_BTN_ROUND, UI_BTN_SHOULDER, UI_BTN_PILL };
/* A drawn symbol instead of a label (a PlayStation face button's). */
enum { UI_SYM_NONE, UI_SYM_CROSS, UI_SYM_CIRCLE, UI_SYM_SQUARE, UI_SYM_TRIANGLE };

/* How a button looks on a pad: its label (drawn in the font) or symbol, shape and colours
 * (the screens' ABGR8888). */
typedef struct UiButtonFace {
    const char *label;
    int shape;
    uint32_t fill, ink;
    int symbol;
} UiButtonFace;

/* The icon whose token starts s ("{A}", "{SELECT}", "{PAD:0}"...), *len its length in bytes; NULL if none
 * starts there. */
const UiButtonFace *ui_button_token(const char *s, int *len);
/* Gamepad input n's icon (controls.h: an SDL button, CTL_PAD_LT, CTL_PAD_RT) in a family (CTL_ICONS_*, not Auto);
 * small: START and SELECT by short names (OPT for OPTIONS), for the game's own small icons. */
UiButtonFace ui_pad_face(int family, int n, int small);
