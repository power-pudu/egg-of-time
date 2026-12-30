/* The virtual gamepad: touch controls over the picture on phones, in play on one screen (ss_pad_wanted: the field, the
 * world map, Classic-mode battles; menus and DS-mode battles are touched directly).
 *
 * Landscape, drawn see-through by the display over the finished picture (no work on the game thread):
 *   - the left half: a stick that appears where the thumb lands, shown while it is held; the thumb's offset from where
 *     it landed is the D-pad (eight ways), the stick following a thumb that goes past its rim;
 *   - bottom right: A, B, X and Y as the DS has them (A right, B bottom, X top, Y left), L and R above them;
 *   - bottom centre: SELECT and START; top centre: the extra buttons turned on in System Settings (Quick save, Quick
 *     load, System Settings, Fast forward), host actions rather than DS keys.
 * Pad: Layout on Modern draws the buttons in the modern menus' style (mm_pad.c), icons on the extra ones; on Classic,
 * grey with words. Customize lets a finger move and resize each (vpad_edit_start).
 * Sizes follow the display's content scale (Android: dp), a button about 9 mm across on any phone. Every finger is its
 * own (multi-touch): one steers while another presses. A finger keeps what it landed on until it lifts. A key or
 * gamepad press hides the pad until the screen is touched again.
 *
 * TV mode (second_display_tv: the game on a TV, the bottom screen on the phone): the pad is drawn over the phone's
 * picture instead (vpad_phone_frame), shown throughout (menus are steered with it: the TV's have no touch), with its
 * System Settings button; the stick starts only beside the bottom screen, which a finger landing on it touches. */
#include "attract.h"
#include "display.h"
#include "rt.h"
#include "second_display.h"
#include "mm_ages.h"
#include "mm_arena_battle.h"
#include "mm_pad.h"
#include "modern_menu.h"
#include "single_screen.h"
#include "system_menu.h"
#include "ui_font.h"
#include "video.h"
#include "vpad.h"

enum { B_A, B_B, B_X, B_Y, B_L, B_R, B_SELECT, B_START, B_SAVE, B_LOAD, B_MENU, B_FF, B_COUNT };
static const char *const labels[B_COUNT] = {"A", "B", "X", "Y", "L", "R", "SELECT", "START", "SAVE", "LOAD", "MENU", "FF"};
static const uint32_t ds_keys[B_COUNT] = {KEY_A, KEY_B, KEY_X, KEY_Y, KEY_L, KEY_R, KEY_SELECT, KEY_START};
static const uint32_t actions[B_COUNT] = {[B_SAVE] = VPAD_SAVE, [B_LOAD] = VPAD_LOAD, [B_MENU] = VPAD_MENU, [B_FF] = VPAD_FF};
static const int extra_setting[B_COUNT] = {[B_SAVE] = SET_PAD_SAVE, [B_LOAD] = SET_PAD_LOAD, [B_MENU] = SET_PAD_MENU, [B_FF] = SET_PAD_FF};

#define UNIT_DP 58.0f /* a button's width: about 9 mm (160 dp to the inch) */

typedef struct Shape { float x, y, w, h; int shown; } Shape; /* centre and size; w == h: a circle, else a pill */
static Shape shapes[B_COUNT];
static float grown[B_COUNT]; /* each one's size in Customize, 1 as laid out */
static float out_w, out_h, unit; /* the window's output pixels as last drawn, the button size */
static float strip = -1;        /* Portrait: where the pad's strip starts (output pixels); -1 over the picture */

enum { ROLE_NONE, ROLE_STICK, ROLE_BUTTON, ROLE_HELD }; /* HELD: nothing under it, kept so its lifting is known */
typedef struct Finger { SDL_FingerID id; int role, button; float x, y; } Finger;
static Finger fingers[10];
static float stick_x, stick_y; /* the stick's centre while a finger steers */
static SDL_AtomicInt device_used; /* a key or gamepad was pressed since the last touch: the pad is hidden */
static Uint64 pressed_until[B_COUNT]; /* a press holds its button at least PRESS_MS: a quick tap still reaches the game */
#define PRESS_MS 60
#define GROWN_MIN 0.5f /* a button in Customize, by its usual size */
#define GROWN_MAX 2.5f

int vpad_enabled(void) {
#ifdef __ANDROID__
    return 1;
#else
    static int on = -1;
    if (on < 0) {
        on = SDL_getenv("EGG_VPAD") && SDL_atoi(SDL_getenv("EGG_VPAD"));
        if (on) SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "1"); /* tests: the mouse touches */
    }
    return on;
#endif
}

static SDL_AtomicInt touched_away; /* a menu on another display was, since: for its looks alone, the pad stays hidden */
void vpad_touched_away(void) { SDL_SetAtomicInt(&touched_away, 1); }
static void used_device(void) { SDL_SetAtomicInt(&device_used, 1), SDL_SetAtomicInt(&touched_away, 0); }
int vpad_touching(void) { return vpad_enabled() && (!SDL_GetAtomicInt(&device_used) || SDL_GetAtomicInt(&touched_away)); }

/* A DS-mode battle on one screen: the battle UI takes the screen, the pad keeps its Save/Load/Fast forward buttons. */
static int in_battle(void) { return !second_display_tv() && !ss_pad_wanted() && (ss_battle_ui_wanted() || ss_battle_touch()); }
static int shown(void) {
    if (attract_running()) return 0; /* a touch anywhere ends it */
    if (second_display_tv()) return vpad_enabled() && !SDL_GetAtomicInt(&device_used);
    return vpad_enabled() && !SDL_GetAtomicInt(&device_used) && (ss_pad_wanted() || ss_battle_ui_wanted() || ss_battle_touch()) && !sysmenu_is_open() && !mm_is_open() && !mm_arena_battle_shown() && !mm_ages_shown();
}
/* Extra button b is on (its setting; TV mode: System Settings always, the TV's menu having no other way in by touch). */
static int extra_on(int b) { return display_setting_get(extra_setting[b]) != 0 || (b == B_MENU && second_display_tv()); }

static int modern_look(void) { return display_setting_get(SET_PAD_LAYOUT) == PAD_MODERN; }

/* An extra button's size: with the modern look an icon's, not a word's. */
static float extra_w(float u) { return (modern_look() ? 0.92f : 1.3f) * u; }
static float extra_h(float u) { return (modern_look() ? 0.65f : 0.55f) * u; }

#define STRIP_NEED 4.8f /* units: the pad's height in Portrait's strip (L/R over A/B/X/Y) */

static void lay_out(float w, float h, float u, float strip_y) {
    strip = strip_y < 0 ? -1 : SDL_clamp(SDL_min(strip_y, h - STRIP_NEED * u), 0, h); /* too short: up over the picture */
    if (strip >= 0) { /* Portrait: in the strip below the screens */
        float cx = w - 2.0f * u, cy = h - 2.0f * u, s = 1.05f * u, top = strip + 0.3f * u + 0.4f * u;
        shapes[B_A] = (Shape){cx + s, cy, u, u, 1};
        shapes[B_B] = (Shape){cx, cy + s, u, u, 1};
        shapes[B_X] = (Shape){cx, cy - s, u, u, 1};
        shapes[B_Y] = (Shape){cx - s, cy, u, u, 1};
        shapes[B_L] = (Shape){0.3f * u + 0.9f * u, top, 1.8f * u, 0.8f * u, 1}; /* the strip's top corners */
        shapes[B_R] = (Shape){w - 0.3f * u - 0.9f * u, top, 1.8f * u, 0.8f * u, 1};
        float mid = (cx - s - 0.6f * u) / 2; /* SELECT, START: across the room left of A/B/X/Y, at the bottom */
        shapes[B_SELECT] = (Shape){mid - 0.75f * u, h - 0.45f * u, 1.3f * u, 0.55f * u, 1};
        shapes[B_START] = (Shape){mid + 0.75f * u, h - 0.45f * u, 1.3f * u, 0.55f * u, 1};
        int n = 0;
        for (int b = B_SAVE; b < B_COUNT; b++) n += extra_on(b);
        float room = w - 2 * (2.1f * u + 0.15f * u), step = n ? SDL_min(extra_w(u) + 0.15f * u, room / (float)n) : 0; /* between L and R */
        for (int b = B_SAVE, k = 0; b < B_COUNT; b++) {
            int on = extra_on(b);
            shapes[b] = (Shape){w / 2 + ((float)k - (float)(n - 1) / 2) * step, top, step - 0.15f * u, SDL_min(extra_h(u), step - 0.15f * u), on}; /* never taller than wide (big buttons: little room) */
            k += on;
        }
        return;
    }
    float cx = w - 2.0f * u, cy = h - 2.0f * u, s = 1.05f * u;
    shapes[B_A] = (Shape){cx + s, cy, u, u, 1};
    shapes[B_B] = (Shape){cx, cy + s, u, u, 1};
    shapes[B_X] = (Shape){cx, cy - s, u, u, 1};
    shapes[B_Y] = (Shape){cx - s, cy, u, u, 1};
    shapes[B_L] = (Shape){0.3f * u + 0.9f * u, 0.3f * u + 0.4f * u, 1.8f * u, 0.8f * u, 1}; /* the top corners */
    shapes[B_R] = (Shape){w - 0.3f * u - 0.9f * u, 0.3f * u + 0.4f * u, 1.8f * u, 0.8f * u, 1};
    shapes[B_SELECT] = (Shape){w / 2 - 0.8f * u, h - 0.45f * u, 1.3f * u, 0.55f * u, 1};
    shapes[B_START] = (Shape){w / 2 + 0.8f * u, h - 0.45f * u, 1.3f * u, 0.55f * u, 1};
    int n = 0;
    for (int b = B_SAVE; b < B_COUNT; b++) n += extra_on(b);
    float step = n ? SDL_min(extra_w(u) + 0.15f * u, (w - 2 * (2.1f * u + 0.15f * u)) / (float)n) : 0; /* between L and R */
    for (int b = B_SAVE, k = 0; b < B_COUNT; b++) {
        int on = extra_on(b);
        shapes[b] = (Shape){w / 2 + ((float)k - (float)(n - 1) / 2) * step, 0.175f * u + extra_h(u) / 2, step - 0.15f * u, SDL_min(extra_h(u), step - 0.15f * u), on};
        k += on;
    }
}

/* Customize's changes, across and upright: the centre as a share of the window (moved), the size as a multiple (0: 1). */
typedef struct Place { int moved; float x, y, size; } Place;
static Place places[2][B_COUNT];

static void keep_inside(Shape *s, float w, float h) {
    s->x = SDL_clamp(s->x, s->w / 2, w - s->w / 2), s->y = SDL_clamp(s->y, s->h / 2, h - s->h / 2);
}

void vpad_lay_out(float w, float h, float u, float strip_y) {
    lay_out(w, h, u, strip_y);
    for (int b = 0; b < B_COUNT; b++) {
        const Place *p = &places[strip >= 0][b];
        Shape *s = &shapes[b];
        grown[b] = p->size > 0 ? p->size : 1, s->w *= grown[b], s->h *= grown[b];
        if (p->moved) s->x = p->x * w, s->y = p->y * h;
        if (p->moved || p->size > 0) keep_inside(s, w, h);
    }
}

void vpad_places_read(int upright, const char *text) {
    SDL_memset(places[upright], 0, sizeof places[upright]);
    for (; text; text = SDL_strchr(text, ',')) {
        char name[8];
        int x, y, size;
        text += *text == ',';
        if (SDL_sscanf(text, " %7s %d %d %d", name, &x, &y, &size) != 4) continue;
        for (int b = 0; b < B_COUNT; b++)
            if (!SDL_strcmp(name, labels[b]))
                places[upright][b] = (Place){x >= 0 && y >= 0, (float)x / 10000, (float)y / 10000, size == 100 ? 0 : SDL_clamp((float)size / 100, GROWN_MIN, GROWN_MAX)};
    }
}

int vpad_places_write(int upright, char *text, size_t size) {
    size_t n = 0;
    text[0] = 0;
    for (int b = 0; b < B_COUNT; b++) {
        const Place *p = &places[upright][b];
        if (!p->moved && !(p->size > 0)) continue;
        int k = SDL_snprintf(text + n, size - n, "%s%s %d %d %d", n ? ", " : "", labels[b], p->moved ? (int)SDL_lroundf(p->x * 10000) : -1,
                             p->moved ? (int)SDL_lroundf(p->y * 10000) : -1, p->size > 0 ? (int)SDL_lroundf(p->size * 100) : 100);
        if (k < 0 || (size_t)k >= size - n) return 0;
        n += (size_t)k;
    }
    return n > 0;
}

void vpad_lay_out_battle(float w, float h, float u) {
    (void)h;
    for (int b = 0; b < B_COUNT; b++) shapes[b].shown = 0, grown[b] = 1;
    for (int b = B_SAVE, k = 0; b < B_COUNT; b++) {
        if (b == B_MENU || !extra_on(b)) continue;
        shapes[b] = (Shape){w - 0.3f * u - extra_w(u) / 2, 0.3f * u + extra_h(u) / 2 + (float)k * (extra_h(u) + (modern_look() ? 0.08f : 0.15f) * u), extra_w(u), extra_h(u), 1};
        k++;
    }
}

int vpad_shape(int b, SDL_FRect *r) {
    const Shape *s = &shapes[b];
    *r = (SDL_FRect){s->x - s->w / 2, s->y - s->h / 2, s->w, s->h};
    return s->shown;
}

void vpad_clear(SDL_FRect *box, float gap, float right, float bottom) {
    SDL_FRect r, best = *box;
    int found = 0;
    for (int i = -1; i < B_COUNT; i++) { /* the box's own row or under button i, its own column or right of button k */
        for (int k = -1; k < B_COUNT; k++) {
            SDL_FRect at = *box;
            if (i >= 0) { if (!vpad_shape(i, &r)) continue; at.y = SDL_max(at.y, r.y + r.h + gap); }
            if (k >= 0) { if (!vpad_shape(k, &r)) continue; at.x = SDL_max(at.x, r.x + r.w + gap); }
            if (at.x + at.w > right || at.y + at.h > bottom) continue;
            int hit = 0;
            for (int b = 0; b < B_COUNT && !hit; b++) hit = vpad_shape(b, &r) && SDL_HasRectIntersectionFloat(&at, &r);
            if (!hit && (!found || at.y < best.y || (at.y == best.y && at.x < best.x))) best = at, found = 1;
        }
    }
    *box = best;
}
int vpad_over_picture(void) { return shown() && !second_display_tv(); }

/* The button under a point (a little beyond its edge counts), or -1. */
static int button_at(float x, float y) {
    float m = 0.12f * unit;
    for (int b = 0; b < B_COUNT; b++) {
        const Shape *s = &shapes[b];
        if (!s->shown) continue;
        if (s->w == s->h) {
            float dx = x - s->x, dy = y - s->y, r = s->w / 2 + m;
            if (dx * dx + dy * dy <= r * r) return b;
        } else if (SDL_fabsf(x - s->x) <= s->w / 2 + m && SDL_fabsf(y - s->y) <= s->h / 2 + m) {
            return b;
        }
    }
    return -1;
}

/* ---- Customize ---- */

static int editing, chosen = -1; /* chosen: the button last touched, with the dot that resizes it */
enum { GRAB_NONE, GRAB_MOVE, GRAB_SIZE, GRAB_RESET, GRAB_DONE };
/* The finger at work: where it landed, and the button's centre, size and distance to the finger then. */
static struct { int what, button, live; SDL_FingerID id; float x0, y0, x, y, size, far_; } grab;

int vpad_editing(void) { return editing; }

void vpad_edit_start(void) {
    editing = 1, chosen = -1, grab.what = GRAB_NONE;
    for (size_t i = 0; i < SDL_arraysize(fingers); i++) fingers[i].role = ROLE_NONE;
    mm_pad_drop(); /* its words, in the language of now */
}

void vpad_edit_end(void) {
    if (!editing) return;
    editing = 0;
    display_save_settings();
}

void vpad_edit_keys(uint32_t keys) {
    static uint32_t was = ~0u;
    if (keys & ~was & (KEY_B | KEY_SELECT)) vpad_edit_end();
    was = editing ? keys : ~0u;
}

/* The dot: the corner of the button's box towards the window's middle, clear of its edges. */
static SDL_FPoint dot_of(const Shape *s) {
    return (SDL_FPoint){s->x + (s->x > out_w / 2 ? -0.5f : 0.5f) * s->w, s->y + (s->y > out_h / 2 ? -0.5f : 0.5f) * s->h};
}

/* Its lines and buttons, in the middle of the window (upright: of the screens above the strip): face MM_PAD_WORDS + i. */
static SDL_FRect tool_box(int i) {
    float y = strip > 2 * unit ? strip / 2 : out_h / 2, w = SDL_min(4.2f * unit, out_w * 0.9f);
    if (i < 2) return (SDL_FRect){(out_w - w) / 2, y - (1.0f - 0.4f * (float)i) * unit, w, 0.4f * unit};
    return (SDL_FRect){out_w / 2 + (i == 2 ? -1.6f : 0.1f) * unit, y, 1.5f * unit, 0.65f * unit};
}
static int tool_at(float x, float y) {
    SDL_FPoint p = {x, y};
    for (int i = 0; i < 2; i++) {
        SDL_FRect r = tool_box(2 + i);
        if (SDL_PointInRectFloat(&p, &r)) return GRAB_RESET + i;
    }
    return GRAB_NONE;
}

static float apart(float x, float y, float x1, float y1) { return SDL_sqrtf((x - x1) * (x - x1) + (y - y1) * (y - y1)); }

static void edit_finger(const SDL_Event *e) {
    float x = e->tfinger.x * out_w, y = e->tfinger.y * out_h;
    if (e->type == SDL_EVENT_FINGER_DOWN) {
        if (grab.what || !out_w) return;
        int b = button_at(x, y), what = tool_at(x, y);
        if (!what && chosen >= 0 && shapes[chosen].shown) { /* the dot, where it is nearer than the middle of its button */
            SDL_FPoint d = dot_of(&shapes[chosen]);
            float to = apart(x, y, d.x, d.y);
            if (to < 0.45f * unit && to < apart(x, y, shapes[chosen].x, shapes[chosen].y)) what = GRAB_SIZE, b = chosen;
        }
        if (!what) what = b >= 0 ? GRAB_MOVE : GRAB_NONE, chosen = b;
        grab.what = what, grab.button = b, grab.live = 0, grab.id = e->tfinger.fingerID, grab.x0 = x, grab.y0 = y;
        if (b >= 0) grab.x = shapes[b].x, grab.y = shapes[b].y, grab.size = grown[b], grab.far_ = SDL_max(apart(x, y, grab.x, grab.y), 1);
        return;
    }
    if (!grab.what || grab.id != e->tfinger.fingerID) return;
    if (e->type == SDL_EVENT_FINGER_MOTION) {
        if (!grab.live && apart(x, y, grab.x0, grab.y0) < 0.1f * unit) return; /* a tap: nothing moves */
        grab.live = 1;
        if (grab.what >= GRAB_RESET && grab.button >= 0) grab.what = GRAB_MOVE, chosen = grab.button; /* a button under Reset or Done */
        if (grab.what >= GRAB_RESET) return;
        Place *p = &places[strip >= 0][grab.button];
        Shape s = shapes[grab.button];
        if (grab.what == GRAB_SIZE) {
            p->size = SDL_clamp(grab.size * apart(x, y, grab.x, grab.y) / grab.far_, GROWN_MIN, GROWN_MAX);
        } else {
            s.x = grab.x + x - grab.x0, s.y = grab.y + y - grab.y0;
            keep_inside(&s, out_w, out_h);
            p->moved = 1, p->x = s.x / out_w, p->y = s.y / out_h;
        }
        return;
    }
    int what = grab.what;
    grab.what = GRAB_NONE;
    if (what < GRAB_RESET || e->type != SDL_EVENT_FINGER_UP || tool_at(x, y) != what) return;
    if (what == GRAB_DONE) vpad_edit_end();
    else SDL_memset(places[strip >= 0], 0, sizeof places[0]), chosen = -1;
}

static Finger *finger(SDL_FingerID id, int add) {
    for (size_t i = 0; i < SDL_arraysize(fingers); i++) if (fingers[i].role && fingers[i].id == id) return &fingers[i];
    if (!add) return NULL;
    for (size_t i = 0; i < SDL_arraysize(fingers); i++) if (!fingers[i].role) return &fingers[i];
    return NULL;
}

static float stick_radius(void) { return 1.1f * unit; }

/* TV mode: (x, y) of the pad's output is on the phone's bottom screen picture. */
static int on_picture(float x, float y) {
    int sw, sh;
    second_display_size(&sw, &sh);
    SDL_FRect r = second_display_picture();
    if (sw <= 0 || out_w <= 0) return 0;
    float k = out_w / (float)sw;
    return x >= r.x * k && x < (r.x + r.w) * k && y >= r.y * k && y < (r.y + r.h) * k;
}

int vpad_owns(SDL_FingerID id) {
    if (editing) return 1;
    Finger *f = finger(id, 0);
    return f && (f->role == ROLE_STICK || f->role == ROLE_BUTTON);
}

void vpad_event(const SDL_Event *e) {
    if (!vpad_enabled()) return;
    if (editing && e->type >= SDL_EVENT_FINGER_DOWN && e->type <= SDL_EVENT_FINGER_CANCELED) {
        edit_finger(e);
        return;
    }
    switch (e->type) {
    case SDL_EVENT_KEY_DOWN:
        if (!e->key.repeat && e->key.scancode != SDL_SCANCODE_AC_BACK) used_device();
        return;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: used_device(); return;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (e->gaxis.value > 16000 || e->gaxis.value < -16000) used_device();
        return;
    case SDL_EVENT_FINGER_DOWN: {
        SDL_SetAtomicInt(&device_used, 0);
        if (!out_w || !shown()) return;
        Finger *f = finger(e->tfinger.fingerID, 1);
        if (!f) return;
        float x = e->tfinger.x * out_w, y = e->tfinger.y * out_h;
        int b = button_at(x, y);
        int steering = 0;
        for (size_t i = 0; i < SDL_arraysize(fingers); i++) steering |= fingers[i].role == ROLE_STICK;
        *f = (Finger){e->tfinger.fingerID, ROLE_NONE, -1, x, y};
        if (b >= 0) f->role = ROLE_BUTTON, f->button = b, pressed_until[b] = SDL_GetTicks() + PRESS_MS;
        else if (in_battle()) f->role = ROLE_HELD; /* the battle UI's: no stick */
        else if (second_display_tv() && on_picture(x, y)) f->role = ROLE_HELD; /* the bottom screen's touch */
        else if (x < out_w / 2 && y >= strip && !steering) f->role = ROLE_STICK, stick_x = x, stick_y = y; /* Portrait: the strip's */
        else f->role = ROLE_HELD;
        return;
    }
    case SDL_EVENT_FINGER_MOTION: {
        Finger *f = finger(e->tfinger.fingerID, 0);
        if (!f) return;
        f->x = e->tfinger.x * out_w, f->y = e->tfinger.y * out_h;
        if (f->role == ROLE_STICK) { /* past the rim the stick follows the thumb */
            float dx = f->x - stick_x, dy = f->y - stick_y, d = SDL_sqrtf(dx * dx + dy * dy), r = stick_radius();
            if (d > r) stick_x = f->x - dx * r / d, stick_y = f->y - dy * r / d;
        }
        return;
    }
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED: {
        Finger *f = finger(e->tfinger.fingerID, 0);
        if (f) f->role = ROLE_NONE;
        return;
    }
    default: return;
    }
}

/* The stick's direction as D-pad keys (eight ways, a dead zone in the middle). */
static uint32_t stick_keys(void) {
    for (size_t i = 0; i < SDL_arraysize(fingers); i++) {
        if (fingers[i].role != ROLE_STICK) continue;
        float dx = fingers[i].x - stick_x, dy = fingers[i].y - stick_y, r = stick_radius();
        if (dx * dx + dy * dy < 0.09f * r * r) return 0;
        float t = 0.4142f; /* tan 22.5 degrees */
        uint32_t k = 0;
        if (dx > SDL_fabsf(dy) * t) k |= KEY_RIGHT;
        if (-dx > SDL_fabsf(dy) * t) k |= KEY_LEFT;
        if (dy > SDL_fabsf(dx) * t) k |= KEY_DOWN;
        if (-dy > SDL_fabsf(dx) * t) k |= KEY_UP;
        return k;
    }
    return 0;
}

static int held(int b) {
    if (SDL_GetTicks() < pressed_until[b]) return 1;
    for (size_t i = 0; i < SDL_arraysize(fingers); i++) if (fingers[i].role == ROLE_BUTTON && fingers[i].button == b) return 1;
    return 0;
}

static int bright(int b) { return editing ? b == chosen : held(b); }

uint32_t vpad_keys(void) {
    if (!shown()) return 0;
    uint32_t k = stick_keys();
    for (int b = 0; b < B_COUNT; b++) if (ds_keys[b] && held(b)) k |= ds_keys[b];
    return k;
}

uint32_t vpad_actions(void) {
    if (!shown()) return 0;
    uint32_t a = 0;
    for (int b = 0; b < B_COUNT; b++) if (actions[b] && shapes[b].shown && held(b)) a |= actions[b];
    return a;
}

/* ---- drawing ---- */

/* A filled shape (circle, or pill: two half circles and the band between), as a triangle fan. */
static void fill(SDL_Renderer *ren, const Shape *s, float grow, SDL_FColor c) {
    enum { SEG = 20 };
    SDL_Vertex v[2 * SEG + 4];
    int idx[3 * (2 * SEG + 2)], n = 0, m = 0;
    float r = s->h / 2 + grow, half = s->w / 2 - s->h / 2;
    v[n++] = (SDL_Vertex){{s->x, s->y}, c, {0, 0}};
    for (int side = 0; side < 2; side++) {
        float ox = side ? -half : half;
        for (int i = 0; i <= SEG; i++) {
            float a = SDL_PI_F * ((float)i / SEG - 0.5f) + (side ? SDL_PI_F : 0);
            v[n++] = (SDL_Vertex){{s->x + ox + r * SDL_cosf(a), s->y + r * SDL_sinf(a)}, c, {0, 0}};
        }
    }
    for (int i = 1; i < n; i++) idx[m++] = 0, idx[m++] = i, idx[m++] = i + 1 < n ? i + 1 : 1;
    SDL_RenderGeometry(ren, NULL, v, n, idx, m);
}

/* In the modern menus' style. */
static void draw_modern(SDL_Renderer *ren, float o) {
    mm_want_letters();
    mm_pad_begin(ren, SDL_min(out_w, out_h) / 288, o);
    for (int b = 0; b < B_COUNT; b++) {
        SDL_FRect r;
        if (!vpad_shape(b, &r)) continue;
        mm_pad_shape(r, b == B_L ? MM_PAD_LEFT : b == B_R ? MM_PAD_RIGHT : b < B_L ? MM_PAD_ROUND : MM_PAD_BOX, bright(b));
        mm_pad_face(b, r, SDL_max((int)((b < B_SELECT ? 0.047f : 0.0235f) * unit * grown[b]), 1)); /* the menus' letters by touch, twice the size on the large ones */
    }
    for (size_t i = 0; i < SDL_arraysize(fingers); i++) {
        if (fingers[i].role != ROLE_STICK) continue;
        float r = stick_radius(), dx = fingers[i].x - stick_x, dy = fingers[i].y - stick_y, d = SDL_max(SDL_sqrtf(dx * dx + dy * dy), r);
        mm_pad_shape((SDL_FRect){stick_x - r, stick_y - r, 2 * r, 2 * r}, MM_PAD_ROUND, 0);
        mm_pad_shape((SDL_FRect){stick_x + dx * r / d - unit / 2, stick_y + dy * r / d - unit / 2, unit, unit}, MM_PAD_ROUND, 1);
    }
}

static SDL_Texture *label_tex; /* the labels, one a row (ui_font), white on clear */
static SDL_Renderer *label_ren; /* the renderer it was made for (TV mode: the phone's) */
static int label_w[B_COUNT];
#define LABEL_ROW 10

static void make_labels(SDL_Renderer *ren) {
    static uint32_t px[SCREEN_W * SCREEN_H];
    SDL_memset(px, 0, sizeof px);
    for (int b = 0; b < B_COUNT; b++) {
        label_w[b] = ui_text_width(labels[b]);
        ui_draw_text_flat(px, labels[b], 0, b * LABEL_ROW, 0xFFFFFFFFu);
    }
    label_tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, SCREEN_W, SCREEN_H);
    if (!label_tex) return;
    SDL_UpdateTexture(label_tex, NULL, px, SCREEN_W * 4);
    SDL_SetTextureBlendMode(label_tex, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(label_tex, SDL_SCALEMODE_NEAREST);
}

static void draw_classic(SDL_Renderer *ren, float o);

static void draw_edit(SDL_Renderer *ren) {
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(ren, 16, 16, 20, 255);
    SDL_RenderClear(ren);
    if (strip > 0) { /* upright: where the screens are */
        SDL_SetRenderDrawColor(ren, 34, 34, 42, 255);
        SDL_RenderFillRect(ren, &(SDL_FRect){0, 0, out_w, strip});
    }
    (modern_look() ? draw_modern : draw_classic)(ren, 1);
    mm_want_letters();
    mm_pad_begin(ren, SDL_min(out_w, out_h) / 288, 1);
    if (chosen >= 0 && shapes[chosen].shown) {
        SDL_FPoint d = dot_of(&shapes[chosen]);
        mm_pad_shape((SDL_FRect){d.x - 0.17f * unit, d.y - 0.17f * unit, 0.34f * unit, 0.34f * unit}, MM_PAD_ROUND, 1);
    }
    for (int i = 0; i < 4; i++) {
        SDL_FRect r = tool_box(i);
        if (i >= 2) mm_pad_shape(r, MM_PAD_BOX, grab.what == GRAB_RESET + i - 2);
        mm_pad_face(MM_PAD_WORDS + i, r, SDL_max((int)(0.0235f * unit), 1));
    }
}

void vpad_draw(SDL_Renderer *ren, float scale) {
    int w, h;
    if (!vpad_enabled() || !SDL_GetRenderOutputSize(ren, &w, &h)) return;
    out_w = (float)w, out_h = (float)h;
    float strip_y = display_pad_strip();
    unit = SDL_min(UNIT_DP * (scale > 0 ? scale : 1), strip_y < 0 ? out_h / 6 : out_w / 7.5f); /* upright: 7.5 across */
    /* Buttons size: bigger only while the pad still fits (A/B/X/Y below L/R; upright, SELECT/START beside them) */
    unit = SDL_min(unit * display_pad_size(), strip_y < 0 ? out_h / 4.8f : out_w / 6.5f);
    if (editing && !sysmenu_is_open()) vpad_edit_end(); /* the game left the place the menu was opened in */
    if (in_battle() && !editing) vpad_lay_out_battle(out_w, out_h, unit);
    else vpad_lay_out(out_w, out_h, unit, strip_y);
    if (editing) {
        draw_edit(ren);
        return;
    }
    if (!shown()) {
        for (size_t i = 0; i < SDL_arraysize(fingers); i++) fingers[i].role = ROLE_NONE;
        return;
    }
    (modern_look() ? draw_modern : draw_classic)(ren, display_pad_opacity());
}

/* Grey, with words. */
static void draw_classic(SDL_Renderer *ren, float o) {
    if (label_tex && label_ren != ren) SDL_DestroyTexture(label_tex), label_tex = NULL;
    if (!label_tex) make_labels(ren), label_ren = ren;
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    const SDL_FColor rim = {1, 1, 1, 0.45f * o}, body = {0.1f, 0.1f, 0.12f, 0.45f * o}, lit = {0.85f, 0.85f, 0.9f, 0.6f * o};
    for (int b = 0; b < B_COUNT; b++) {
        const Shape *s = &shapes[b];
        if (!s->shown) continue;
        float edge = SDL_max(1.0f, 0.05f * unit);
        fill(ren, s, 0, rim);
        Shape in = *s;
        in.w -= 2 * edge, in.h -= 2 * edge;
        fill(ren, &in, 0, bright(b) ? lit : body);
        if (!label_tex) continue;
        float k = SDL_max(1.0f, SDL_floorf((b < B_L ? 0.42f : 0.3f) * unit * grown[b] / UI_FONT_H));
        while (label_w[b] * k > s->w * 0.85f && k > 1) k -= 1;
        SDL_FRect src = {0, (float)(b * LABEL_ROW), (float)label_w[b], UI_FONT_H};
        SDL_FRect dst = {SDL_roundf(s->x - label_w[b] * k / 2), SDL_roundf(s->y - UI_FONT_H * k / 2), label_w[b] * k, UI_FONT_H * k};
        SDL_SetTextureAlphaModFloat(label_tex, 0.85f * o);
        SDL_RenderTexture(ren, label_tex, &src, &dst);
    }
    for (size_t i = 0; i < SDL_arraysize(fingers); i++) { /* the stick, while a thumb steers */
        if (fingers[i].role != ROLE_STICK) continue;
        float r = stick_radius(), dx = fingers[i].x - stick_x, dy = fingers[i].y - stick_y, d = SDL_sqrtf(dx * dx + dy * dy);
        if (d > r) dx *= r / d, dy *= r / d;
        fill(ren, &(Shape){stick_x, stick_y, 2 * r, 2 * r, 1}, 0, (SDL_FColor){0.1f, 0.1f, 0.12f, 0.35f * o});
        fill(ren, &(Shape){stick_x + dx, stick_y + dy, unit, unit, 1}, 0, (SDL_FColor){0.85f, 0.85f, 0.9f, 0.55f * o});
    }
}

/* TV mode: the pad drawn on a canvas of half the phone's size by SDL's software renderer, sent to the second display
 * as its overlay when it changed (the phone's picture is drawn by second_display.c's own GPU context). */
void vpad_phone_frame(void) {
    static SDL_Surface *canvas;
    static SDL_Renderer *soft;
    static uint32_t *last;
    int sw, sh;
    second_display_size(&sw, &sh);
    if (!second_display_tv() || sw <= 0 || sh <= 0) {
        if (soft) {
            if (label_ren == soft) SDL_DestroyTexture(label_tex), label_tex = NULL, label_ren = NULL;
            mm_pad_drop(), SDL_DestroyRenderer(soft), soft = NULL;
            SDL_DestroySurface(canvas), canvas = NULL;
            SDL_free(last), last = NULL;
        }
        return;
    }
    int w = sw / 2, h = sh / 2;
    if (canvas && (canvas->w != w || canvas->h != h)) {
        if (label_ren == soft) SDL_DestroyTexture(label_tex), label_tex = NULL, label_ren = NULL;
        mm_pad_drop(), SDL_DestroyRenderer(soft), soft = NULL;
        SDL_DestroySurface(canvas), canvas = NULL;
        SDL_free(last), last = NULL;
    }
    if (!canvas) {
        canvas = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_ABGR8888);
        soft = canvas ? SDL_CreateSoftwareRenderer(canvas) : NULL;
        last = SDL_calloc((size_t)w * h, 4);
        if (!soft || !last) {
            mm_pad_drop(), SDL_DestroyRenderer(soft), soft = NULL;
            SDL_DestroySurface(canvas), canvas = NULL;
            SDL_free(last), last = NULL;
            return;
        }
    }
    SDL_SetRenderDrawBlendMode(soft, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(soft, 0, 0, 0, 0);
    SDL_RenderClear(soft);
    vpad_draw(soft, 0.5f * SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay())); /* the phone's dp, at half size */
    SDL_RenderPresent(soft);
    size_t n = (size_t)w * h * 4;
    if (canvas->pitch != w * 4 || !SDL_memcmp(last, canvas->pixels, n)) return; /* nothing changed */
    SDL_memcpy(last, canvas->pixels, n);
    second_display_overlay(canvas->pixels, w, h);
}
