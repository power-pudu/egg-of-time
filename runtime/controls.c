/* Button mapping: one keyboard key and one gamepad input per action (controls.h). Gamepad inputs are SDL
 * gamepad buttons, or the two triggers (PAD_LT, PAD_RT), which SDL reports as axes. The defaults map the DS face
 * buttons by position: A is the right button, as on Nintendo controllers. controls.ini, next to eggoftime.ini,
 * holds the mapping as "key.<action> = <SDL scancode name>" and "pad.<action> = <SDL gamepad button or axis
 * name>" lines ("none": unbound). */
#include <stdio.h>
#include <string.h>

#include "controls.h"
#include "rt.h"

#define PAD_LT CTL_PAD_LT
#define PAD_RT CTL_PAD_RT
#define PAD_NONE (-1)
#define AXIS_PRESSED 16000 /* stick and trigger travel that counts as a press */
#define CAPTURE_MS 5000
#define BACK_MS 100 /* a press of Android's Back lasts at least this */
#ifdef __ANDROID__
#define SETTINGS_KEY SDL_SCANCODE_AC_BACK
#else
#define SETTINGS_KEY SDL_SCANCODE_UNKNOWN /* F1 always opens it */
#endif

typedef struct Binding { SDL_Scancode key; int pad; } Binding;

static const struct { const char *name, *ini; uint32_t ds; } actions[CTL_COUNT] = {
    [CTL_A] = {"A", "a", KEY_A},
    [CTL_B] = {"B", "b", KEY_B},
    [CTL_X] = {"X", "x", KEY_X},
    [CTL_Y] = {"Y", "y", KEY_Y},
    [CTL_L] = {"L", "l", KEY_L},
    [CTL_R] = {"R", "r", KEY_R},
    [CTL_START] = {"START", "start", KEY_START},
    [CTL_SELECT] = {"SELECT", "select", KEY_SELECT},
    [CTL_UP] = {"Up", "up", KEY_UP},
    [CTL_DOWN] = {"Down", "down", KEY_DOWN},
    [CTL_LEFT] = {"Left", "left", KEY_LEFT},
    [CTL_RIGHT] = {"Right", "right", KEY_RIGHT},
    [CTL_FAST_FORWARD] = {"Fast forward", "fastforward", 0},
    [CTL_SAVE_STATE] = {"Save state", "savestate", 0},
    [CTL_LOAD_STATE] = {"Load state", "loadstate", 0},
    [CTL_SETTINGS] = {"System Settings", "settings", 0},
    [CTL_EXIT_GAME] = {"Exit game", "exitgame", 0},
};

static const Binding defaults[CTL_COUNT] = {
    [CTL_A] = {SDL_SCANCODE_X, SDL_GAMEPAD_BUTTON_EAST},
    [CTL_B] = {SDL_SCANCODE_Z, SDL_GAMEPAD_BUTTON_SOUTH},
    [CTL_X] = {SDL_SCANCODE_S, SDL_GAMEPAD_BUTTON_NORTH},
    [CTL_Y] = {SDL_SCANCODE_A, SDL_GAMEPAD_BUTTON_WEST},
    [CTL_L] = {SDL_SCANCODE_Q, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},
    [CTL_R] = {SDL_SCANCODE_W, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER},
    [CTL_START] = {SDL_SCANCODE_RETURN, SDL_GAMEPAD_BUTTON_START},
    [CTL_SELECT] = {SDL_SCANCODE_BACKSPACE, SDL_GAMEPAD_BUTTON_BACK},
    [CTL_UP] = {SDL_SCANCODE_UP, SDL_GAMEPAD_BUTTON_DPAD_UP},
    [CTL_DOWN] = {SDL_SCANCODE_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN},
    [CTL_LEFT] = {SDL_SCANCODE_LEFT, SDL_GAMEPAD_BUTTON_DPAD_LEFT},
    [CTL_RIGHT] = {SDL_SCANCODE_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT},
    [CTL_FAST_FORWARD] = {SDL_SCANCODE_LSHIFT, PAD_RT},
    [CTL_SAVE_STATE] = {SDL_SCANCODE_UNKNOWN, PAD_NONE},
    [CTL_LOAD_STATE] = {SDL_SCANCODE_UNKNOWN, PAD_NONE},
    [CTL_SETTINGS] = {SETTINGS_KEY, PAD_NONE},
    [CTL_EXIT_GAME] = {SDL_SCANCODE_ESCAPE, SDL_GAMEPAD_BUTTON_BACK}, /* the gamepad's SELECT, held */
};

static Binding binds[CTL_COUNT];
static int icons, pad_family = CTL_ICONS_NINTENDO; /* icons chosen; the family of the last gamepad read */
static SDL_Gamepad *family_of; /* the gamepad pad_family was found for */
static const char *const icons_ini[CTL_ICONS_COUNT] = {"auto", "nintendo", "xbox", "playstation", "steam"};
static int capture_action = -1, capture_pad, capture_conflict = -1;
static Uint64 capture_until, back_until;
static char ini_path[1024];

/* ---- controls.ini ---- */

static const char *pad_ini_name(int pad) {
    if (pad == PAD_LT) return SDL_GetGamepadStringForAxis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
    if (pad == PAD_RT) return SDL_GetGamepadStringForAxis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
    const char *s = pad >= 0 ? SDL_GetGamepadStringForButton((SDL_GamepadButton)pad) : NULL;
    return s ? s : "none";
}

static void save(void) {
    FILE *f = fopen(ini_path, "w");
    if (!f) return;
    fprintf(f, "# Egg of Time controls (System Settings > Controls): SDL key and gamepad button names, or none\n");
    for (int i = 0; i < CTL_COUNT; i++) {
        const char *k = binds[i].key != SDL_SCANCODE_UNKNOWN ? SDL_GetScancodeName(binds[i].key) : "";
        fprintf(f, "key.%s = %s\n", actions[i].ini, *k ? k : "none");
    }
    for (int i = 0; i < CTL_COUNT; i++) fprintf(f, "pad.%s = %s\n", actions[i].ini, pad_ini_name(binds[i].pad));
    fprintf(f, "icons = %s\n", icons_ini[icons]);
    fclose(f);
}

static void load(void) {
    FILE *f = fopen(ini_path, "r");
    if (!f) return;
    char line[160], dev[4], act[16], val[64];
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, " icons = %63[a-z]", val) == 1) {
            for (int i = 0; i < CTL_ICONS_COUNT; i++)
                if (!strcmp(val, icons_ini[i])) icons = i;
            continue;
        }
        if (sscanf(line, " %3[a-z].%15[a-z] = %63[^\r\n]", dev, act, val) != 3) continue;
        for (size_t n = strlen(val); n && val[n - 1] == ' '; n--) val[n - 1] = 0;
        for (int i = 0; i < CTL_COUNT; i++) {
            if (strcmp(act, actions[i].ini)) continue;
            int none = !strcmp(val, "none");
            if (!strcmp(dev, "key")) {
                SDL_Scancode sc = SDL_GetScancodeFromName(val);
                if (none || sc != SDL_SCANCODE_UNKNOWN) binds[i].key = sc;
            } else if (!strcmp(dev, "pad")) {
                SDL_GamepadButton b = SDL_GetGamepadButtonFromString(val);
                SDL_GamepadAxis a = SDL_GetGamepadAxisFromString(val);
                if (none) binds[i].pad = PAD_NONE;
                else if (b != SDL_GAMEPAD_BUTTON_INVALID) binds[i].pad = b;
                else if (a == SDL_GAMEPAD_AXIS_LEFT_TRIGGER) binds[i].pad = PAD_LT;
                else if (a == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) binds[i].pad = PAD_RT;
            }
        }
    }
    fclose(f);
}

void controls_init(void) {
    snprintf(ini_path, sizeof ini_path, "%scontrols.ini", rt_data_dir());
    memcpy(binds, defaults, sizeof binds);
    load();
    /* A controls.ini from before System Settings was an action may have its default key on another one. */
    for (int i = 0; i < CTL_SETTINGS; i++)
        if (binds[i].key == binds[CTL_SETTINGS].key) binds[CTL_SETTINGS].key = SDL_SCANCODE_UNKNOWN;
}

void controls_reset(void) {
    memcpy(binds, defaults, sizeof binds);
    save();
}

/* ---- reading ---- */

static int pad_held(SDL_Gamepad *pad, int b) {
    if (!pad || b == PAD_NONE) return 0;
    if (b == PAD_LT) return SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > AXIS_PRESSED;
    if (b == PAD_RT) return SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > AXIS_PRESSED;
    return SDL_GetGamepadButton(pad, (SDL_GamepadButton)b);
}

int controls_held(SDL_Gamepad *pad, int action) {
    SDL_Scancode k = binds[action].key;
    if (k == SDL_SCANCODE_AC_BACK && SDL_GetTicks() < back_until) return 1;
    return (k != SDL_SCANCODE_UNKNOWN && SDL_GetKeyboardState(NULL)[k]) || pad_held(pad, binds[action].pad);
}

void controls_back_pressed(void) { back_until = SDL_GetTicks() + BACK_MS; }

int controls_back_action(void) {
    for (int i = 0; i < CTL_COUNT; i++)
        if (binds[i].key == SDL_SCANCODE_AC_BACK) return i;
    return -1;
}

/* A gamepad's family, for its button icons: by SDL's type, Valve's (the Steam Deck, the Steam Controller) by
 * their maker, as Steam shows them as Xbox pads. Handheld PCs with Xbox buttons (ROG Ally, Legion Go) are Xbox
 * pads to SDL, and so is a pad SDL can't tell. */
static int family(SDL_Gamepad *pad) {
    const char *name = SDL_GetGamepadName(pad);
    if (SDL_GetGamepadVendor(pad) == 0x28DE || (name && SDL_strcasestr(name, "steam"))) return CTL_ICONS_STEAM;
    switch (SDL_GetGamepadType(pad)) {
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5: return CTL_ICONS_PLAYSTATION;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return CTL_ICONS_NINTENDO;
    default: return CTL_ICONS_XBOX;
    }
}

uint32_t controls_read(SDL_Gamepad *pad) {
    uint32_t keys = 0;
    for (int i = 0; i < CTL_COUNT; i++) {
        if (actions[i].ds && controls_held(pad, i)) keys |= actions[i].ds;
    }
    if (pad) {
        if (pad != family_of) family_of = pad, pad_family = family(pad);
        int ax = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX), ay = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
        if (ax < -AXIS_PRESSED) keys |= KEY_LEFT;
        if (ax > AXIS_PRESSED) keys |= KEY_RIGHT;
        if (ay < -AXIS_PRESSED) keys |= KEY_UP;
        if (ay > AXIS_PRESSED) keys |= KEY_DOWN;
    }
    if ((keys & (KEY_LEFT | KEY_RIGHT)) == (KEY_LEFT | KEY_RIGHT)) keys &= ~(KEY_LEFT | KEY_RIGHT);
    if ((keys & (KEY_UP | KEY_DOWN)) == (KEY_UP | KEY_DOWN)) keys &= ~(KEY_UP | KEY_DOWN);
    return keys;
}

/* ---- labels ---- */

const char *controls_name(int action) { return actions[action].name; }

const char *controls_key_label(int action) {
    if (binds[action].key == SDL_SCANCODE_AC_BACK) return "Back"; /* SDL: "AC Back" */
    const char *s = binds[action].key != SDL_SCANCODE_UNKNOWN ? SDL_GetScancodeName(binds[action].key) : "";
    return *s ? s : "-";
}

const char *controls_pad_label(int action) {
    static char buf[16];
    if (binds[action].pad == PAD_NONE) return "-";
    snprintf(buf, sizeof buf, "{PAD:%d}", binds[action].pad);
    return buf;
}

int controls_pad_input(int action) { return binds[action].pad; }

int controls_pad_default(int action) { return defaults[action].pad; }

int controls_icons(void) { return icons; }

void controls_set_icons(int i) {
    icons = (i % CTL_ICONS_COUNT + CTL_ICONS_COUNT) % CTL_ICONS_COUNT;
    save();
}

int controls_icons_shown(void) { return icons != CTL_ICONS_AUTO ? icons : pad_family; }

const char *controls_icons_name(int i) {
    static const char *const names[CTL_ICONS_COUNT] = {"Auto", "Nintendo", "Xbox", "PlayStation", "Steam Deck"};
    return names[i];
}

/* ---- rebinding ---- */

void controls_capture_start(int action, int pad) {
    capture_action = action;
    capture_pad = pad;
    capture_conflict = -1;
    capture_until = SDL_GetTicks() + CAPTURE_MS;
}

void controls_capture_cancel(void) { capture_action = -1; }

int controls_capturing(void) {
    if (capture_action >= 0 && SDL_GetTicks() >= capture_until) capture_action = -1;
    return capture_action >= 0;
}

const char *controls_capture_conflict(void) { return capture_conflict >= 0 ? actions[capture_conflict].name : NULL; }

static int is_slot(int a) { return a == CTL_SAVE_STATE || a == CTL_LOAD_STATE || a == CTL_SETTINGS; } /* may be empty */

/* Gives action a the input, swapping as controls.h says; 0 if it is refused (capture_conflict: whose it is). */
static int bind_key(int a, SDL_Scancode k) {
    for (int i = 0; i < CTL_COUNT; i++) {
        if (i == a || i == CTL_EXIT_GAME || a == CTL_EXIT_GAME || binds[i].key != k) continue;
        if (!is_slot(i) && is_slot(a) && binds[a].key == SDL_SCANCODE_UNKNOWN) {
            capture_conflict = i;
            return 0;
        }
        binds[i].key = is_slot(i) ? SDL_SCANCODE_UNKNOWN : binds[a].key;
    }
    binds[a].key = k;
    return 1;
}

static int bind_pad(int a, int b) {
    for (int i = 0; i < CTL_COUNT; i++) {
        if (i == a || i == CTL_EXIT_GAME || a == CTL_EXIT_GAME || binds[i].pad != b) continue;
        if (!is_slot(i) && is_slot(a) && binds[a].pad == PAD_NONE) {
            capture_conflict = i;
            return 0;
        }
        binds[i].pad = is_slot(i) ? PAD_NONE : binds[a].pad;
    }
    binds[a].pad = b;
    return 1;
}

int controls_capture(const SDL_Event *e) {
    if (!controls_capturing()) return 0;
    int b = PAD_NONE;
    if (e->type == SDL_EVENT_KEY_DOWN) {
        SDL_Scancode k = e->key.scancode;
        if (k == SDL_SCANCODE_ESCAPE) capture_action = -1;
        else if ((!capture_pad || k == SDL_SCANCODE_AC_BACK) && !e->key.repeat && k != SDL_SCANCODE_UNKNOWN && !(k >= SDL_SCANCODE_F1 && k <= SDL_SCANCODE_F12)) {
            if (bind_key(capture_action, k)) {
                capture_action = -1;
                save();
            }
        }
        return 1;
    }
    if (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) b = e->gbutton.button;
    else if (e->type == SDL_EVENT_GAMEPAD_AXIS_MOTION && e->gaxis.value > AXIS_PRESSED) {
        if (e->gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER) b = PAD_LT;
        if (e->gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) b = PAD_RT;
    }
    if (b == PAD_NONE) return 0;
    if (capture_pad && bind_pad(capture_action, b)) {
        capture_action = -1;
        save();
    }
    return 1;
}
