/* The pad's buttons as the runtime's texts show them: the tokens ("{A}"), and each pad's look of its buttons. The
 * DS's look only for now: another pad (PlayStation, Xbox) is another table of faces, chosen in ui_button_face. */
#include "ui_buttons.h"

#include <string.h>

static const char *const names[UI_BTN_COUNT] = {"A", "B", "X", "Y", "L", "R", "START", "SELECT"};

int ui_button_token(const char *s, UiButton *b) {
    if (s[0] != '{') return 0;
    for (int i = 0; i < UI_BTN_COUNT; i++) {
        size_t n = strlen(names[i]);
        if (!strncmp(s + 1, names[i], n) && s[1 + n] == '}') {
            *b = (UiButton)i;
            return (int)n + 2;
        }
    }
    return 0;
}

#define FACE_GREY 0xFFD8D8D8u
#define FACE_INK 0xFF383838u

/* The DS: grey buttons with their letters. */
static const UiButtonFace ds[UI_BTN_COUNT] = {
    [UI_BTN_A] = {"A", UI_BTN_ROUND, FACE_GREY, FACE_INK},
    [UI_BTN_B] = {"B", UI_BTN_ROUND, FACE_GREY, FACE_INK},
    [UI_BTN_X] = {"X", UI_BTN_ROUND, FACE_GREY, FACE_INK},
    [UI_BTN_Y] = {"Y", UI_BTN_ROUND, FACE_GREY, FACE_INK},
    [UI_BTN_L] = {"L", UI_BTN_SHOULDER, FACE_GREY, FACE_INK},
    [UI_BTN_R] = {"R", UI_BTN_SHOULDER, FACE_GREY, FACE_INK},
    [UI_BTN_START] = {"START", UI_BTN_PILL, FACE_GREY, FACE_INK},
    [UI_BTN_SELECT] = {"SELECT", UI_BTN_PILL, FACE_GREY, FACE_INK},
};

const UiButtonFace *ui_button_face(UiButton b) { return &ds[b]; }
