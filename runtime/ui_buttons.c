/* The pad's buttons as the runtime's texts show them: the tokens ("{A}", "{PAD:n}"), and each pad family's look of
 * its buttons (controls.h's CTL_ICONS_*). Face buttons go by position: SDL's South, East, West and North are the
 * bottom, right, left and top buttons on every pad, only their letters or symbols differ. */
#include "ui_buttons.h"

#include <stdlib.h>
#include <string.h>

#include "controls.h"

static const char *const names[] = {"A", "B", "X", "Y", "L", "R", "START", "SELECT"}; /* CTL_A.. CTL_SELECT */

#define GREY 0xFFD8D8D8u /* the DS's and Nintendo pads' buttons */
#define INK 0xFF383838u
#define DARK 0xFF6A6A6Au /* Xbox, PlayStation and Steam shoulder and menu buttons */
#define WHITE 0xFFFFFFFFu

/* The DS's own buttons: an action with no gamepad button shows the DS button it is. */
static const UiButtonFace ds[] = {
    {"A", UI_BTN_ROUND, GREY, INK, 0},       {"B", UI_BTN_ROUND, GREY, INK, 0},
    {"X", UI_BTN_ROUND, GREY, INK, 0},       {"Y", UI_BTN_ROUND, GREY, INK, 0},
    {"L", UI_BTN_SHOULDER, GREY, INK, 0},    {"R", UI_BTN_SHOULDER, GREY, INK, 0},
    {"START", UI_BTN_PILL, GREY, INK, 0},    {"SELECT", UI_BTN_PILL, GREY, INK, 0},
};

/* A family's look: its face buttons (South, East, West, North) and the names of the others. */
typedef struct Family {
    UiButtonFace face[4];
    uint32_t fill, ink; /* the other buttons' */
    const char *shoulder[4], *start, *back, *guide, *stick[2], *misc;
    const char *pill[2]; /* START and SELECT's names that fit the game's own small pills (button_art.c) */
} Family;

static const Family families[CTL_ICONS_COUNT] = {
    [CTL_ICONS_NINTENDO] = {{{"B", UI_BTN_ROUND, GREY, INK, 0}, {"A", UI_BTN_ROUND, GREY, INK, 0},
                             {"Y", UI_BTN_ROUND, GREY, INK, 0}, {"X", UI_BTN_ROUND, GREY, INK, 0}},
                            GREY, INK, {"L", "R", "ZL", "ZR"}, "+", "-", "HOME", {"LS", "RS"}, "CAPTURE", {"+", "-"}},
    [CTL_ICONS_XBOX] = {{{"A", UI_BTN_ROUND, 0xFF107C10u, WHITE, 0}, {"B", UI_BTN_ROUND, 0xFF2311E8u, WHITE, 0},
                         {"X", UI_BTN_ROUND, 0xFFE06F1Eu, WHITE, 0}, {"Y", UI_BTN_ROUND, 0xFF00B9FFu, INK, 0}},
                        DARK, WHITE, {"LB", "RB", "LT", "RT"}, "MENU", "VIEW", "GUIDE", {"LS", "RS"}, "SHARE", {"MENU", "VIEW"}},
    [CTL_ICONS_PLAYSTATION] = {{{"", UI_BTN_ROUND, 0xFF585858u, 0xFFE8B27Cu, UI_SYM_CROSS},
                                {"", UI_BTN_ROUND, 0xFF585858u, 0xFF6666FFu, UI_SYM_CIRCLE},
                                {"", UI_BTN_ROUND, 0xFF585858u, 0xFFC999E3u, UI_SYM_SQUARE},
                                {"", UI_BTN_ROUND, 0xFF585858u, 0xFFB0E040u, UI_SYM_TRIANGLE}},
                               DARK, WHITE, {"L1", "R1", "L2", "R2"}, "OPTIONS", "SHARE", "PS", {"L3", "R3"}, "MIC", {"OPT", "SHR"}},
    [CTL_ICONS_STEAM] = {{{"A", UI_BTN_ROUND, 0xFF6A6A6Au, WHITE, 0}, {"B", UI_BTN_ROUND, 0xFF6A6A6Au, WHITE, 0},
                          {"X", UI_BTN_ROUND, 0xFF6A6A6Au, WHITE, 0}, {"Y", UI_BTN_ROUND, 0xFF6A6A6Au, WHITE, 0}},
                         DARK, WHITE, {"L1", "R1", "L2", "R2"}, "MENU", "VIEW", "STEAM", {"L3", "R3"}, "...", {"MENU", "VIEW"}},
};

UiButtonFace ui_pad_face(int family, int n, int small) {
    const Family *f = &families[family];
    switch (n) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return f->face[0];
    case SDL_GAMEPAD_BUTTON_EAST: return f->face[1];
    case SDL_GAMEPAD_BUTTON_WEST: return f->face[2];
    case SDL_GAMEPAD_BUTTON_NORTH: return f->face[3];
    default: break;
    }
    UiButtonFace other = {"?", UI_BTN_PILL, f->fill, f->ink, 0};
    switch (n) {
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: other.label = f->shoulder[0], other.shape = UI_BTN_SHOULDER; break;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: other.label = f->shoulder[1], other.shape = UI_BTN_SHOULDER; break;
    case CTL_PAD_LT: other.label = f->shoulder[2], other.shape = UI_BTN_SHOULDER; break;
    case CTL_PAD_RT: other.label = f->shoulder[3], other.shape = UI_BTN_SHOULDER; break;
    case SDL_GAMEPAD_BUTTON_START: other.label = small ? f->pill[0] : f->start; break;
    case SDL_GAMEPAD_BUTTON_BACK: other.label = small ? f->pill[1] : f->back; break;
    case SDL_GAMEPAD_BUTTON_GUIDE: other.label = f->guide; break;
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: other.label = f->stick[0]; break;
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: other.label = f->stick[1]; break;
    case SDL_GAMEPAD_BUTTON_MISC1: other.label = f->misc; break;
    case SDL_GAMEPAD_BUTTON_DPAD_UP: other.label = "UP"; break;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: other.label = "DOWN"; break;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: other.label = "LEFT"; break;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: other.label = "RIGHT"; break;
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1: other.label = "P1"; break;
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE1: other.label = "P2"; break;
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2: other.label = "P3"; break;
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE2: other.label = "P4"; break;
    case SDL_GAMEPAD_BUTTON_TOUCHPAD: other.label = "TOUCH"; break;
    default: break;
    }
    return other;
}

/* Gamepad input n's icon in the family in use (valid until the next call). */
static const UiButtonFace *pad_face(int n) {
    static UiButtonFace face;
    face = ui_pad_face(controls_icons_shown(), n, 0);
    return &face;
}

const UiButtonFace *ui_button_token(const char *s, int *len) {
    if (s[0] != '{') return NULL;
    if (!strncmp(s + 1, "PAD:", 4)) {
        char *end;
        long n = strtol(s + 5, &end, 10);
        if (end == s + 5 || *end != '}') return NULL;
        *len = (int)(end + 1 - s);
        return pad_face((int)n);
    }
    for (int i = 0; i < (int)(sizeof names / sizeof *names); i++) {
        size_t n = strlen(names[i]);
        if (!strncmp(s + 1, names[i], n) && s[1 + n] == '}') {
            *len = (int)n + 2;
            int pad = controls_pad_input(CTL_A + i);
            return pad >= 0 ? pad_face(pad) : &ds[i];
        }
    }
    return NULL;
}
