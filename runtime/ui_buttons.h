/* The pad's buttons as the runtime's texts show them (ui_buttons.c): "{A}" in a text (ui_font.c) draws the A
 * button's icon, as the pad in use labels it. */
#pragma once

#include <stdint.h>

typedef enum UiButton { UI_BTN_A, UI_BTN_B, UI_BTN_X, UI_BTN_Y, UI_BTN_L, UI_BTN_R, UI_BTN_START, UI_BTN_SELECT, UI_BTN_COUNT } UiButton;

/* An icon's shape: a round face button, a shoulder button (rounded corners), a small pill (START, SELECT). */
enum { UI_BTN_ROUND, UI_BTN_SHOULDER, UI_BTN_PILL };

/* How a button looks on a pad: its label (drawn in the font), shape and colours
 * (the screens' ABGR8888). */
typedef struct UiButtonFace {
    const char *label;
    int shape;
    uint32_t fill, ink;
} UiButtonFace;

/* The button whose token starts s ("{A}", "{SELECT}"...): its length in bytes, 0 if none starts there. */
int ui_button_token(const char *s, UiButton *b);
/* How button b looks on the pad in use. */
const UiButtonFace *ui_button_face(UiButton b);
